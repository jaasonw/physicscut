#include "exporter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QVariantMap>
#include <algorithm>

#include "captions.h"
#include "export_plan.h"
#include "timeline.h"

namespace {

QString Tool(const char* name) {
  return QStandardPaths::findExecutable(QString::fromLatin1(name));
}

QStringList ToQt(const std::vector<std::string>& args) {
  QStringList out;
  out.reserve(static_cast<qsizetype>(args.size()));
  for (const std::string& a : args) out.append(QString::fromStdString(a));
  return out;
}

// Captions moved onto the output timeline, optionally with speaker names.
std::vector<physicscut::Caption> OutputCaptions(
    const CaptionList* captions,
    const std::vector<physicscut::Range>& out_clips, bool names) {
  if (captions == nullptr) return {};
  auto out = physicscut::Remap(captions->items(), out_clips);
  std::erase_if(out,
                [](const physicscut::Caption& c) { return c.text.empty(); });
  return names ? physicscut::WithSpeakerNames(out, captions->speakerNames())
               : out;
}

}  // namespace

Exporter::Exporter(QObject* parent) : QObject(parent) {
  connect(&probe_, &QProcess::finished, this, [this](int code) {
    if (code == 0) {
      keyframes_ = physicscut::ParseKeyframes(
          probe_.readAllStandardOutput().toStdString());
    }
    probed_ = true;  // even when empty: no keyframes means no snapping
    emit stateChanged();
  });
  connect(&run_, &QProcess::readyReadStandardOutput, this, [this] {
    while (run_.canReadLine()) {
      const QByteArray line = run_.readLine().trimmed();
      if (const auto ms = physicscut::ParseProgress(line.toStdString());
          ms && total_ > 0) {
        progress_ = std::min(
            1.0, static_cast<double>(*ms) / static_cast<double>(total_));
        emit progressChanged();
      }
    }
  });
  connect(&run_, &QProcess::readyReadStandardError, this, [this] {
    stderr_tail_ += run_.readAllStandardError();
    if (stderr_tail_.size() > 4096) stderr_tail_ = stderr_tail_.right(4096);
  });
  connect(&run_, &QProcess::finished, this, &Exporter::OnRunFinished);
  connect(&run_, &QProcess::errorOccurred, this,
          [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) Fail("Could not start ffmpeg.");
          });
}

QVariantList Exporter::encoders() {
  QVariantList out;
  for (const physicscut::Encoder& e : physicscut::kEncoders) {
    out.append(QVariantMap{
        {"name", QString::fromUtf8(e.name.data(),
                                   static_cast<qsizetype>(e.name.size()))},
        {"label", QString::fromUtf8(e.label.data(),
                                    static_cast<qsizetype>(e.label.size()))}});
  }
  return out;
}

void Exporter::probe(const QUrl& source) {
  probe_.kill();
  probe_.waitForFinished();
  keyframes_.clear();
  probed_ = false;
  emit stateChanged();
  const QString ffprobe = Tool("ffprobe");
  if (ffprobe.isEmpty()) {
    probed_ = true;  // lossless falls back to unsnapped starts
    emit stateChanged();
    return;
  }
  probe_.start(ffprobe, {"-v", "error", "-select_streams", "v:0",
                         "-show_entries", "packet=pts_time,flags", "-of",
                         "csv=p=0", source.toLocalFile()});
}

qint64 Exporter::maxSnap(Timeline* timeline) const {
  if (timeline == nullptr) return 0;
  return physicscut::MaxSnap(
      physicscut::MergeTouching(timeline->edit().clips()), keyframes_);
}

bool Exporter::start(const QUrl& source, const QUrl& output, Timeline* timeline,
                     CaptionList* captions, const QVariantMap& options) {
  if (busy() || timeline == nullptr) return false;
  error_.clear();
  stderr_tail_.clear();
  canceled_ = false;
  progress_ = 0;
  emit progressChanged();

  const bool lossless = options.value("lossless", true).toBool();
  const bool soft = options.value("soft").toBool();
  const bool burn = options.value("burn").toBool();
  sidecar_srt_ = options.value("srt").toBool();
  sidecar_vtt_ = options.value("vtt").toBool();

  const QString src = source.toLocalFile();
  output_ = output.toLocalFile();
  if (output_.isEmpty()) {
    Fail("Choose where to save the export.");
    return false;
  }
  if (QFileInfo(output_) == QFileInfo(src)) {
    Fail("Pick a different file than the source.");
    return false;
  }
  if (lossless && burn) {
    Fail("Burning captions in needs Re-encode.");
    return false;
  }
  const auto clips = physicscut::MergeTouching(timeline->edit().clips());
  if (clips.empty()) {
    Fail("Nothing to export: every part is cut.");
    return false;
  }
  const QString ffmpeg = Tool("ffmpeg");
  if (ffmpeg.isEmpty()) {
    Fail("ffmpeg was not found on PATH.");
    return false;
  }

  // Lossless output starts at the snapped keyframes, so captions follow those.
  const auto out_clips =
      lossless ? physicscut::SnapStarts(clips, keyframes_) : clips;
  captions_ =
      OutputCaptions(captions, out_clips, options.value("names").toBool());
  physicscut::Subtitles subs;
  run_.setWorkingDirectory({});
  if (!captions_.empty() && (soft || burn)) {
    subs_ = std::make_unique<QTemporaryFile>(
        QDir::temp().filePath("physicscut-XXXXXX.srt"));
    if (!subs_->open()) {
      Fail("Could not write a temporary file.");
      return false;
    }
    subs_->write(physicscut::ToSrt(captions_).c_str());
    subs_->close();
    const QFileInfo info(subs_->fileName());
    if (soft) subs.soft = info.absoluteFilePath().toStdString();
    if (burn) {
      subs.burn = info.fileName().toStdString();
      run_.setWorkingDirectory(info.absolutePath());
    }
  }

  total_ = 0;
  for (const physicscut::Range& r : out_clips) total_ += r.end - r.start;
  std::vector<std::string> args;
  if (lossless) {
    script_ = std::make_unique<QTemporaryFile>();
    if (!script_->open()) {
      Fail("Could not write a temporary file.");
      return false;
    }
    script_->write(
        physicscut::ConcatScript(src.toStdString(), out_clips).c_str());
    script_->close();
    args = physicscut::LosslessArgs(script_->fileName().toStdString(),
                                    output_.toStdString(), subs.soft);
  } else {
    args = physicscut::ReencodeArgs(
        src.toStdString(), clips, options.value("audioTracks").toInt(),
        options.value("encoder", "libx264").toString().toStdString(),
        output_.toStdString(), subs);
  }
  run_.start(ffmpeg, ToQt(args));
  emit stateChanged();
  return true;
}

void Exporter::cancel() {
  if (!busy()) return;
  canceled_ = true;
  run_.kill();
}

void Exporter::WriteSidecars() {
  const QFileInfo out(output_);
  const QString base = out.absoluteDir().filePath(out.completeBaseName());
  const auto write = [this](const QString& path, const std::string& text) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        f.write(text.c_str(), static_cast<qint64>(text.size())) < 0) {
      error_ = "Saved the video, but could not write " + path;
    }
  };
  if (sidecar_srt_) write(base + ".srt", physicscut::ToSrt(captions_));
  if (sidecar_vtt_) write(base + ".vtt", physicscut::ToVtt(captions_));
}

void Exporter::Fail(const QString& message) {
  error_ = message;
  emit stateChanged();
  emit finished(false, {});
}

void Exporter::OnRunFinished(int code, QProcess::ExitStatus status) {
  script_ = nullptr;
  subs_ = nullptr;
  const bool ok = !canceled_ && status == QProcess::NormalExit && code == 0;
  if (ok && !captions_.empty()) WriteSidecars();
  if (!ok) {
    QFile::remove(output_);
    if (canceled_) {
      error_.clear();
    } else {
      // Last few stderr lines carry ffmpeg's actual complaint.
      const QList<QByteArray> lines = stderr_tail_.trimmed().split('\n');
      error_ = QString::fromUtf8(
          lines.mid(std::max<qsizetype>(0, lines.size() - 4)).join('\n'));
      if (error_.isEmpty()) error_ = "ffmpeg failed.";
    }
  }
  progress_ = ok ? 1.0 : 0.0;
  emit progressChanged();
  emit stateChanged();
  emit finished(ok, ok ? QUrl::fromLocalFile(output_) : QUrl());
}
