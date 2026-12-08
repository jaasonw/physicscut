#include "exporter.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QStandardPaths>
#include <QTimer>
#include <QVariantMap>
#include <algorithm>
#include <mutex>
#include <optional>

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

// Captions moved onto the output timeline, dropping empty lines.
std::vector<physicscut::Caption> OutputCaptions(
    const CaptionList* captions,
    const std::vector<physicscut::Range>& out_clips) {
  if (captions == nullptr) return {};
  auto out = physicscut::Remap(captions->items(), out_clips);
  std::erase_if(out,
                [](const physicscut::Caption& c) { return c.text.empty(); });
  return out;
}

// Existing video display rotation (CCW degrees as ffprobe reports), or 0.
int ReadSourceRotation(const QString& ffprobe, const QString& src) {
  if (ffprobe.isEmpty()) return 0;
  QProcess p;
  p.start(ffprobe,
          {"-v", "error", "-select_streams", "v:0", "-show_entries",
           "stream_tags=rotate:stream_side_data=rotation", "-of", "json", src});
  if (!p.waitForFinished(5'000) || p.exitCode() != 0) return 0;
  const QJsonArray streams = QJsonDocument::fromJson(p.readAllStandardOutput())
                                 .object()
                                 .value("streams")
                                 .toArray();
  if (streams.isEmpty()) return 0;
  const QJsonObject s = streams.first().toObject();
  int rot = -s.value("tags").toObject().value("rotate").toString().toInt();
  for (const QJsonValue sd : s.value("side_data_list").toArray()) {
    const QJsonObject obj = sd.toObject();
    if (obj.contains("rotation")) rot = obj.value("rotation").toInt();
  }
  return rot;
}

// Process-wide cache keyed by ffmpeg path so GPU probes run once.
struct EncoderCache {
  std::mutex mu;
  QString ffmpeg;
  std::vector<physicscut::Encoder> encoders;
  bool valid = false;
};

EncoderCache& SharedEncoderCache() {
  static EncoderCache cache;
  return cache;
}

bool WaitWithCancel(QProcess& p, const std::atomic<bool>& cancel,
                    qint64 timeout_ms) {
  QElapsedTimer timer;
  timer.start();
  while (p.state() != QProcess::NotRunning) {
    if (cancel || timer.elapsed() >= timeout_ms) {
      p.kill();
      p.waitForFinished();
      return false;
    }
    p.waitForFinished(50);
  }
  return true;
}

std::vector<physicscut::Encoder> FallbackEncoders() {
  return {physicscut::kEncoders[0]};
}

bool WaitAll(const std::vector<std::unique_ptr<QProcess>>& procs,
             const std::atomic<bool>& cancel, qint64 timeout_ms) {
  QElapsedTimer timer;
  timer.start();
  while (true) {
    const auto active = std::ranges::find_if(procs, [](const auto& p) {
      return p->state() != QProcess::NotRunning;
    });
    if (active == procs.end()) return true;
    if (cancel || timer.elapsed() >= timeout_ms) {
      for (const auto& p : procs) {
        if (p->state() != QProcess::NotRunning) {
          p->kill();
          p->waitForFinished();
        }
      }
      return !cancel;
    }
    (*active)->waitForFinished(50);
  }
}

std::optional<std::vector<physicscut::Encoder>> DetectEncoders(
    const QString& ffmpeg, const std::atomic<bool>& cancel) {
  if (ffmpeg.isEmpty()) return FallbackEncoders();

  QProcess list;
  list.start(ffmpeg, {"-hide_banner", "-encoders"});
  if (!WaitWithCancel(list, cancel, 5'000)) {
    return cancel ? std::nullopt : std::optional{FallbackEncoders()};
  }
  if (list.exitStatus() != QProcess::NormalExit || list.exitCode() != 0) {
    return FallbackEncoders();
  }
  const auto candidates =
      physicscut::ParseEncoders(list.readAllStandardOutput().toStdString());
  if (candidates.empty()) return FallbackEncoders();

  // Probe hardware candidates in parallel so total wait is max(probe), not sum.
  std::vector<std::unique_ptr<QProcess>> probes;
  for (const physicscut::Encoder& e : candidates) {
    if (e.kind == physicscut::EncoderKind::kCpu) continue;
    auto p = std::make_unique<QProcess>();
    p->start(ffmpeg, ToQt(physicscut::EncoderProbeArgs(e.name)));
    probes.push_back(std::move(p));
  }
  if (!WaitAll(probes, cancel, 5'000)) return std::nullopt;

  std::vector<physicscut::Encoder> out;
  std::size_t probe_i = 0;
  for (const physicscut::Encoder& e : candidates) {
    if (e.kind == physicscut::EncoderKind::kCpu) {
      out.push_back(e);
      continue;
    }
    const QProcess& p = *probes.at(probe_i++);
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
      out.push_back(e);
    }
  }
  if (out.empty()) out = FallbackEncoders();

  auto& cache = SharedEncoderCache();
  const std::scoped_lock lock(cache.mu);
  cache.ffmpeg = ffmpeg;
  cache.encoders = out;
  cache.valid = true;
  return out;
}

}  // namespace

Exporter::Exporter(QObject* parent) : QObject(parent) {
  const QString ffmpeg = Tool("ffmpeg");
  {
    auto& cache = SharedEncoderCache();
    const std::scoped_lock lock(cache.mu);
    if (cache.valid && cache.ffmpeg == ffmpeg) {
      encoders_ = cache.encoders;
      encoders_ready_ = true;
    }
  }
  if (!encoders_ready_) {
    encoders_ = {physicscut::kEncoders[0]};
    encoder_probe_ = std::jthread([this, ffmpeg] {
      auto detected = DetectEncoders(ffmpeg, cancel_encoder_probe_);
      if (!detected || cancel_encoder_probe_) return;
      QMetaObject::invokeMethod(
          this,
          [this, list = std::move(*detected)]() mutable {
            encoders_ = std::move(list);
            encoders_ready_ = true;
            emit encodersChanged();
          },
          Qt::QueuedConnection);
    });
  }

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
        progress_ = std::min(1.0, static_cast<double>(done_ms_ + *ms) /
                                      static_cast<double>(total_));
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

Exporter::~Exporter() { cancel_encoder_probe_ = true; }

QVariantList Exporter::keyframes() const {
  QVariantList out;
  out.reserve(static_cast<qsizetype>(keyframes_.size()));
  for (const physicscut::Ms ms : keyframes_) out.append(qint64{ms});
  return out;
}

QVariantList Exporter::encoders() const {
  QVariantList out;
  for (const physicscut::Encoder& e : encoders_) {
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

qint64 Exporter::stepKeyframe(qint64 pos, int direction) const {
  return physicscut::StepKeyframe(keyframes_, pos, direction);
}

bool Exporter::start(const QUrl& source, const QUrl& output, Timeline* timeline,
                     CaptionList* captions, const QVariantMap& options) {
  if (busy() || timeline == nullptr) return false;
  error_.clear();
  stderr_tail_.clear();
  jobs_.clear();
  canceled_ = false;
  progress_ = 0;
  done_ms_ = 0;
  active_ms_ = 0;
  emit progressChanged();

  lossless_ = options.value("lossless", true).toBool();
  soft_ = options.value("soft").toBool();
  burn_ = options.value("burn").toBool();
  sidecar_srt_ = options.value("srt").toBool();
  sidecar_vtt_ = options.value("vtt").toBool();
  audio_tracks_ = options.value("audioTracks").toInt();
  audio_track_ = options.value("audioTrack", physicscut::kAudioAll).toInt();
  rotation_ = options.value("rotation", 0).toInt();
  scale_height_ = options.value("scaleHeight", 0).toInt();
  quality_ = options.value("quality", 0).toInt();
  encoder_ = options.value("encoder", "libx264").toString();
  const bool separate = options.value("separate").toBool();
  include_names_ = options.value("names").toBool();
  speaker_names_ = captions != nullptr ? captions->speakerNames()
                                       : std::vector<std::string>{};
  overwrite_ = options.value("overwrite").toBool();
  replacing_ = false;

  src_ = source.toLocalFile();
  const QString base_output = overwrite_ ? src_ : output.toLocalFile();
  if (base_output.isEmpty()) {
    Fail("Choose where to save the export.");
    return false;
  }
  if (lossless_ && burn_) {
    Fail("Burning captions in needs Re-encode.");
    return false;
  }
  if (lossless_ && scale_height_ > 0) {
    Fail("Downscaling needs Re-encode.");
    return false;
  }
  const auto clips = physicscut::MergeTouching(timeline->edit().clips());
  if (clips.empty()) {
    Fail("Nothing to export: every part is cut.");
    return false;
  }
  if (overwrite_ && separate && clips.size() > 1) {
    Fail("Cannot overwrite the original when exporting separate clips.");
    return false;
  }
  ffmpeg_ = Tool("ffmpeg");
  if (ffmpeg_.isEmpty()) {
    Fail("ffmpeg was not found on PATH.");
    return false;
  }

  if (!QueueJobs(base_output, clips, captions, separate)) return false;

  source_rotation_ = lossless_ && (rotation_ % 360) != 0
                         ? ReadSourceRotation(Tool("ffprobe"), src_)
                         : 0;
  first_output_ = overwrite_ ? src_ : jobs_.front().output;
  StartNextJob();
  return error_.isEmpty();
}

bool Exporter::QueueJobs(const QString& base_output,
                         const std::vector<physicscut::Range>& clips,
                         CaptionList* captions, bool separate) {
  const auto out_clips =
      lossless_ ? physicscut::SnapStarts(clips, keyframes_) : clips;
  total_ = 0;
  if (separate && clips.size() > 1) {
    for (std::size_t i = 0; i < clips.size(); ++i) {
      const QString path = QString::fromStdString(physicscut::ClipOutputPath(
          base_output.toStdString(), i, clips.size()));
      if (QFileInfo(path) == QFileInfo(src_)) {
        jobs_.clear();
        Fail("Pick a different file than the source.");
        return false;
      }
      const std::vector<physicscut::Range> one_clip{clips[i]};
      const std::vector<physicscut::Range> one_out{out_clips[i]};
      const physicscut::Ms dur = out_clips[i].end - out_clips[i].start;
      total_ += dur;
      jobs_.push_back({.output = path,
                       .clips = one_clip,
                       .out_clips = one_out,
                       .captions = OutputCaptions(captions, one_out),
                       .duration = dur});
    }
    return true;
  }
  if (!overwrite_ && QFileInfo(base_output) == QFileInfo(src_)) {
    Fail("Pick a different file than the source.");
    return false;
  }
  QString job_out = base_output;
  if (overwrite_) {
    const QFileInfo fi(src_);
    const QString ext = fi.suffix().isEmpty() ? "mp4" : fi.suffix();
    job_out =
        fi.absoluteDir().filePath(QString(".physicscut-tmp-%1.%2")
                                      .arg(QCoreApplication::applicationPid())
                                      .arg(ext));
  }
  for (const physicscut::Range& r : out_clips) total_ += r.end - r.start;
  jobs_.push_back({.output = job_out,
                   .clips = clips,
                   .out_clips = out_clips,
                   .captions = OutputCaptions(captions, out_clips),
                   .duration = total_});
  return true;
}

std::vector<physicscut::Caption> Exporter::PlainCaptions() const {
  return include_names_
             ? physicscut::WithSpeakerNames(captions_, speaker_names_)
             : captions_;
}

bool Exporter::PrepareSubtitles(physicscut::Subtitles& subs) {
  if (captions_.empty() || (!soft_ && !burn_)) return true;
  const auto write_temp =
      [](const char* tmpl,
         const std::string& content) -> std::unique_ptr<QTemporaryFile> {
    auto file = std::make_unique<QTemporaryFile>(QDir::temp().filePath(tmpl));
    if (!file->open()) return nullptr;
    file->write(content.data(), static_cast<qint64>(content.size()));
    file->close();
    return file;
  };
  if (soft_) {
    subs_ =
        write_temp("physicscut-XXXXXX.srt", physicscut::ToSrt(PlainCaptions()));
    if (!subs_) return false;
    subs.soft = QFileInfo(subs_->fileName()).absoluteFilePath().toStdString();
  }
  if (burn_) {
    burn_subs_ = write_temp(
        "physicscut-XXXXXX.ass",
        physicscut::ToAss(captions_, speaker_names_, include_names_));
    if (!burn_subs_) {
      subs_ = nullptr;
      return false;
    }
    const QFileInfo info(burn_subs_->fileName());
    subs.burn = info.fileName().toStdString();
    run_.setWorkingDirectory(info.absolutePath());
  }
  return true;
}

void Exporter::StartNextJob() {
  if (jobs_.empty()) return;
  Job job = std::move(jobs_.front());
  jobs_.pop_front();
  output_ = job.output;
  captions_ = std::move(job.captions);
  active_ms_ = job.duration;
  stderr_tail_.clear();

  physicscut::Subtitles subs;
  run_.setWorkingDirectory({});
  if (!PrepareSubtitles(subs)) {
    jobs_.clear();
    Fail("Could not write a temporary file.");
    return;
  }

  std::vector<std::string> args;
  if (lossless_) {
    script_ = std::make_unique<QTemporaryFile>();
    if (!script_->open()) {
      subs_ = nullptr;
      burn_subs_ = nullptr;
      jobs_.clear();
      Fail("Could not write a temporary file.");
      return;
    }
    script_->write(
        physicscut::ConcatScript(src_.toStdString(), job.out_clips).c_str());
    script_->close();
    args = physicscut::LosslessArgs(script_->fileName().toStdString(),
                                    output_.toStdString(), subs.soft,
                                    audio_track_, rotation_, source_rotation_);
  } else {
    args = physicscut::ReencodeArgs(src_.toStdString(), job.clips,
                                    audio_tracks_, encoder_.toStdString(),
                                    output_.toStdString(), subs, audio_track_,
                                    rotation_, scale_height_, quality_);
  }
  run_.start(ffmpeg_, ToQt(args));
  emit stateChanged();
}

void Exporter::cancel() {
  if (!busy()) return;
  canceled_ = true;
  jobs_.clear();
  run_.kill();
}

void Exporter::WriteSidecars() {
  if (!sidecar_srt_ && !sidecar_vtt_) return;
  const QFileInfo out(output_);
  const QString base = out.absoluteDir().filePath(out.completeBaseName());
  const auto write = [this](const QString& path, const std::string& text) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        f.write(text.c_str(), static_cast<qint64>(text.size())) < 0) {
      error_ = "Saved the video, but could not write " + path;
    }
  };
  const auto plain = PlainCaptions();
  if (sidecar_srt_) write(base + ".srt", physicscut::ToSrt(plain));
  if (sidecar_vtt_) write(base + ".vtt", physicscut::ToVtt(plain));
}

void Exporter::Fail(const QString& message) {
  error_ = message;
  emit stateChanged();
  emit finished(false, {});
}

void Exporter::OnRunFinished(int code, QProcess::ExitStatus status) {
  script_ = nullptr;
  subs_ = nullptr;
  burn_subs_ = nullptr;
  const bool ok = !canceled_ && status == QProcess::NormalExit && code == 0;
  if (ok && overwrite_) {
    replacing_ = true;
    emit aboutToOverwrite();
    FinishOverwrite(40);
    return;
  }
  if (ok && !captions_.empty()) WriteSidecars();
  if (ok && !jobs_.empty()) {
    done_ms_ += active_ms_;
    progress_ = total_ > 0 ? std::min(1.0, static_cast<double>(done_ms_) /
                                               static_cast<double>(total_))
                           : 0.0;
    emit progressChanged();
    StartNextJob();
    return;
  }
  jobs_.clear();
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
  emit finished(ok, ok ? QUrl::fromLocalFile(first_output_) : QUrl());
}

void Exporter::FinishOverwrite(int attempts_left) {
  if (QFile::exists(src_) && !QFile::remove(src_)) {
    // On Windows, QMediaPlayer releases its file handle asynchronously.
    if (attempts_left > 0) {
      QTimer::singleShot(50, this, [this, attempts_left] {
        FinishOverwrite(attempts_left - 1);
      });
      return;
    }
    replacing_ = false;
    QFile::remove(output_);
    progress_ = 0.0;
    emit progressChanged();
    Fail("Could not overwrite the source file.");
    return;
  }
  if (!QFile::rename(output_, src_)) {
    replacing_ = false;
    QFile::remove(output_);
    progress_ = 0.0;
    emit progressChanged();
    Fail("Could not move exported file over the source.");
    return;
  }
  replacing_ = false;
  output_ = src_;
  if (!captions_.empty()) WriteSidecars();
  progress_ = 1.0;
  emit progressChanged();
  emit stateChanged();
  emit finished(true, QUrl::fromLocalFile(src_));
}
