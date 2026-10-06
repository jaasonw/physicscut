#include "transcriber.h"

#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QVariantMap>
#include <cstring>
#include <mutex>

namespace {

constexpr auto kModelsDirKey = "modelsDir";

// A "models" folder beside the exe or in a parent (dev builds sit in
// build/<preset>).
QString DefaultModelsDir() {
  QDir d(QCoreApplication::applicationDirPath());
  for (int i = 0; i < 4; ++i) {
    if (d.exists("models")) return d.filePath("models");
    if (!d.cdUp()) break;
  }
  return QDir(QCoreApplication::applicationDirPath()).filePath("models");
}

QString EngineLabel(pbsub::Engine engine) {
  switch (engine) {
    case pbsub::Engine::kParakeet:
      return "Parakeet";
    case pbsub::Engine::kQwenAsr:
      return "Qwen3-ASR";
    default:
      return "Whisper";
  }
}

QStringList ToQt(const std::vector<std::string>& args) {
  QStringList out;
  for (const std::string& a : args) out.append(QString::fromStdString(a));
  return out;
}

}  // namespace

Transcriber::Transcriber(QObject* parent) : QObject(parent) {
  models_dir_ = QSettings().value(kModelsDirKey).toString();
  if (models_dir_.isEmpty() || !QDir(models_dir_).exists()) {
    models_dir_ = DefaultModelsDir();
  }
  refreshModels();
}

Transcriber::~Transcriber() { abort_ = true; }

void Transcriber::setModelsDir(const QString& dir) {
  if (dir == models_dir_) return;
  models_dir_ = dir;
  QSettings().setValue(kModelsDirKey, dir);
  refreshModels();
}

void Transcriber::refreshModels() {
  models_.clear();
  vad_model_.clear();
  const QFileInfoList files =
      QDir(models_dir_)
          .entryInfoList({"*.bin", "*.gguf"}, QDir::Files, QDir::Name);
  for (const QFileInfo& f : files) {
    const std::string name = f.fileName().toStdString();
    const pbsub::Engine engine = pbsub::EngineOf(name);
    if (engine == pbsub::Engine::kVad) {
      vad_model_ = f.absoluteFilePath();  // newest version sorts last
      continue;
    }
    if (engine == pbsub::Engine::kProjector) continue;  // loads with its model
    models_.append(
        QVariantMap{{"path", f.absoluteFilePath()},
                    {"name", QString::fromStdString(pbsub::ModelName(name))},
                    {"engine", EngineLabel(engine)}});
  }
  emit modelsChanged();
}

bool Transcriber::start(const QUrl& source, const QString& modelPath, int track,
                        int trackCount, const QString& language,
                        bool translate) {
  if (busy_) return false;
  error_.clear();
  if (modelPath.isEmpty()) {
    error_ = "Pick a model first.";
    emit stateChanged();
    return false;
  }
  busy_ = true;
  abort_ = false;
  status_ = "Reading audio";
  progress_ = 0;
  emit stateChanged();
  pbsub::SttOptions options{
      .language = language.isEmpty() ? "auto" : language.toStdString(),
      .translate = translate,
      .vad_model = vad_model_.toStdString()};
  worker_ = std::jthread(&Transcriber::Work, this, source.toLocalFile(),
                         modelPath, track, trackCount, std::move(options));
  return true;
}

void Transcriber::cancel() { abort_ = true; }

void Transcriber::Post(const QString& status, double progress) {
  QMetaObject::invokeMethod(
      this,
      [this, status, progress] {
        status_ = status;
        progress_ = progress;
        emit stateChanged();
      },
      Qt::QueuedConnection);
}

void Transcriber::Work(const QString& source, const QString& model_path,
                       int track, int track_count,
                       const pbsub::SttOptions& options) {
  const auto finish = [this](std::optional<std::vector<pbsub::Caption>> result,
                             QString error) {
    QMetaObject::invokeMethod(
        this,
        [this, result = std::move(result), error = std::move(error)]() mutable {
          busy_ = false;
          progress_ = 0;
          error_ = error;
          if (result) {
            status_ = QString("%1 captions").arg(result->size());
            captions_.Reset(std::move(*result));
          } else {
            status_.clear();
          }
          emit stateChanged();
        },
        Qt::QueuedConnection);
  };

  const QString ffmpeg = QStandardPaths::findExecutable("ffmpeg");
  if (ffmpeg.isEmpty()) {
    finish(std::nullopt, "ffmpeg was not found on PATH.");
    return;
  }
  QProcess ff;
  ff.start(ffmpeg, ToQt(pbsub::AudioDecodeArgs(source.toStdString(), track,
                                               track_count)));
  QByteArray raw;
  while (!ff.waitForFinished(100)) {
    if (ff.state() == QProcess::NotRunning) break;
    raw += ff.readAllStandardOutput();
    if (abort_) {
      ff.kill();
      ff.waitForFinished();
      finish(std::nullopt, {});
      return;
    }
  }
  raw += ff.readAllStandardOutput();
  if (ff.exitStatus() != QProcess::NormalExit || ff.exitCode() != 0) {
    const QString why = QString::fromUtf8(ff.readAllStandardError()).trimmed();
    finish(std::nullopt,
           "Could not read the audio." + (why.isEmpty() ? "" : "\n" + why));
    return;
  }
  std::vector<float> pcm(static_cast<std::size_t>(raw.size()) / sizeof(float));
  std::memcpy(pcm.data(), raw.constData(), pcm.size() * sizeof(float));
  raw.clear();
  if (pcm.empty()) {
    finish(std::nullopt, "That track has no audio.");
    return;
  }

  if (abort_) {
    finish(std::nullopt, {});
    return;
  }
  const std::string path = model_path.toStdString();
  if (model_ == nullptr || model_path_ != path) {
    Post("Loading model", 0);
    static std::once_flag backends;
    std::call_once(backends, pbsub::LoadBackends);
    model_ = nullptr;  // free the old one before loading the next
    model_path_.clear();
    model_ = pbsub::SttModel::Load(path);
    if (model_ == nullptr) {
      finish(std::nullopt, "Could not load " + model_path);
      return;
    }
    model_path_ = path;
  }

  Post("Transcribing", 0);
  auto result = model_->Run(
      pcm, options,
      [this](int percent) { Post("Transcribing", percent / 100.0); }, abort_);
  if (!result && !abort_) {
    finish(std::nullopt, "Transcription failed.");
    return;
  }
  finish(std::move(result), {});
}
