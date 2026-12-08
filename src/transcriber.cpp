#include "transcriber.h"

#include <QCoreApplication>
#include <QDir>
#include <QNetworkRequest>
#include <QProcess>
#include <QSettings>
#include <QVariantMap>
#include <cstring>
#include <mutex>

#include "remote_stt.h"
#include "tool_path.h"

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

// transcribe.cpp's folder: PHYSICSCUT_TRANSCRIBE_DIR, else transcribe/ beside
// the exe, else third_party/transcribe/<platform>/ in a parent (dev builds).
QString FindTranscribeDir() {
  const QString lib = QString::fromUtf8(physicscut::kTranscribeLib.data(),
                                        physicscut::kTranscribeLib.size());
  QString env = qEnvironmentVariable("PHYSICSCUT_TRANSCRIBE_DIR");
  if (!env.isEmpty() && QDir(env).exists(lib)) return env;
  const QString platform =
      QString::fromUtf8(physicscut::kTranscribePlatform.data(),
                        physicscut::kTranscribePlatform.size());
  QDir d(QCoreApplication::applicationDirPath());
  if (d.exists("transcribe/" + lib)) return d.filePath("transcribe");
  for (int i = 0; i < 4; ++i) {
    const QString dev = "third_party/transcribe/" + platform;
    if (d.exists(dev + "/" + lib)) return d.filePath(dev);
    if (!d.cdUp()) break;
  }
  return {};
}

QString EngineLabel(physicscut::Engine engine) {
  switch (engine) {
    case physicscut::Engine::kParakeet:
      return "Parakeet";
    case physicscut::Engine::kQwenAsr:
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
  models_dir_ = QSettings(physicscut::ConfigPath(), QSettings::IniFormat)
                    .value(kModelsDirKey)
                    .toString();
  if (models_dir_.isEmpty() || !QDir(models_dir_).exists()) {
    models_dir_ = DefaultModelsDir();
  }
  transcribe_dir_ = FindTranscribeDir();
  refreshModels();
}

Transcriber::~Transcriber() {
  abort_ = true;
  if (reply_ != nullptr) reply_->abort();
  if (models_reply_ != nullptr) models_reply_->abort();
}

void Transcriber::setModelsDir(const QString& dir) {
  if (dir == models_dir_) return;
  models_dir_ = dir;
  QSettings(physicscut::ConfigPath(), QSettings::IniFormat)
      .setValue(kModelsDirKey, dir);
  refreshModels();
}

QUrl Transcriber::configFile() {
  return QUrl::fromLocalFile(physicscut::ConfigPath());
}

void Transcriber::refreshModels() {
  models_.clear();
  vad_model_.clear();
  diar_model_.clear();
  const QFileInfoList files =
      QDir(models_dir_)
          .entryInfoList({"*.bin", "*.gguf"}, QDir::Files, QDir::Name);
  for (const QFileInfo& f : files) {
    const std::string name = f.fileName().toStdString();
    const physicscut::Engine engine = physicscut::EngineOf(name);
    if (engine == physicscut::Engine::kVad) {
      vad_model_ = f.absoluteFilePath();  // newest version sorts last
      continue;
    }
    if (engine == physicscut::Engine::kProjector)
      continue;  // loads with its model
    if (engine == physicscut::Engine::kDiarizer) {
      diar_model_ = f.absoluteFilePath();
      continue;
    }
    models_.append(QVariantMap{
        {"path", f.absoluteFilePath()},
        {"name", QString::fromStdString(physicscut::ModelName(name))},
        {"engine", EngineLabel(engine)}});
  }
  emit modelsChanged();
}

bool Transcriber::start(const QUrl& source, const QString& modelPath, int track,
                        int trackCount, const QString& language, bool translate,
                        bool diarize) {
  if (busy_) return false;
  running_target_ = target_;
  error_.clear();
  if (modelPath.isEmpty()) {
    error_ = "Pick a model first.";
    emit stateChanged();
    return false;
  }
  if (diarize && !canDiarize()) {
    error_ =
        "Speaker detection needs a Sortformer model in the models folder "
        "and transcribe.cpp (scripts/fetch-transcribe.sh).";
    emit stateChanged();
    return false;
  }
  busy_ = true;
  abort_ = false;
  status_ = "Reading audio";
  progress_ = 0;
  emit stateChanged();
  physicscut::SttOptions options{
      .language = language.isEmpty() ? "auto" : language.toStdString(),
      .translate = translate,
      .vad_model = vad_model_.toStdString()};
  worker_ =
      std::jthread(&Transcriber::Work, this, source.toLocalFile(), modelPath,
                   track, trackCount, std::move(options), diarize);
  return true;
}

void Transcriber::cancel() {
  abort_ = true;
  if (reply_ != nullptr) reply_->abort();
}

void Transcriber::fetchRemoteModels(const QString& baseUrl,
                                    const QString& apiKey) {
  if (models_reply_ != nullptr) {
    models_reply_->abort();
    models_reply_ = nullptr;
  }
  const QUrl url = physicscut::ModelsUrl(baseUrl);
  if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
    remote_models_.clear();
    emit remoteModelsChanged();
    return;
  }
  QNetworkRequest req(url);
  const QString key = physicscut::ResolveApiKey(apiKey, url);
  if (!key.isEmpty()) {
    req.setRawHeader("Authorization", "Bearer " + key.toUtf8());
  }
  req.setRawHeader("HTTP-Referer", "https://github.com/jaasonw/physicscut");
  req.setRawHeader("X-Title", "physicscut");
  QNetworkReply* reply = net_.get(req);
  models_reply_ = reply;
  emit remoteModelsChanged();

  connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
    reply->deleteLater();
    if (models_reply_ != reply) return;
    models_reply_ = nullptr;
    QVariantList next;
    if (reply->error() == QNetworkReply::NoError) {
      for (const physicscut::RemoteModelInfo& m :
           physicscut::ParseRemoteModels(reply->readAll(), url)) {
        next.append(QVariantMap{{"id", m.id},
                                {"name", m.name},
                                {"canDiarize", m.can_diarize},
                                {"verboseJson", m.verbose_json}});
      }
    }
    remote_models_ = std::move(next);
    emit remoteModelsChanged();
  });
}

bool Transcriber::startRemote(const QUrl& source, const QString& baseUrl,
                              const QString& apiKey, const QString& model,
                              int track, int trackCount,
                              const QString& language, qint64 durationMs,
                              bool diarize, bool verboseJson) {
  if (busy_) return false;
  running_target_ = target_;
  error_.clear();
  const QUrl url = physicscut::TranscriptionsUrl(baseUrl);
  if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
    error_ = "Enter a valid http(s) API base URL.";
    emit stateChanged();
    return false;
  }
  if (model.trimmed().isEmpty()) {
    error_ = "Enter a model name.";
    emit stateChanged();
    return false;
  }
  const QString key = physicscut::ResolveApiKey(apiKey, url);
  const QString host = url.host().toLower();
  const bool local_host =
      host == "localhost" || host == "127.0.0.1" || host == "::1";
  if (key.isEmpty() && !local_host) {
    error_ =
        "Enter an API key (or set OPENROUTER_API_KEY / GROQ_API_KEY / "
        "OPENAI_API_KEY).";
    emit stateChanged();
    return false;
  }
  remote_url_ = url;
  remote_key_ = key;
  remote_model_ = model.trimmed();
  remote_lang_ = language;
  remote_duration_ = durationMs;
  remote_diarize_ = diarize;
  remote_verbose_ = verboseJson;
  remote_mp3_.clear();

  busy_ = true;
  abort_ = false;
  status_ = "Encoding audio";
  progress_ = 0;
  emit stateChanged();
  worker_ = std::jthread(&Transcriber::EncodeRemoteAudio, this,
                         source.toLocalFile(), track, trackCount);
  return true;
}

void Transcriber::EncodeRemoteAudio(const QString& source, int track,
                                    int track_count) {
  const QString ffmpeg = physicscut::FindTool("ffmpeg");
  if (ffmpeg.isEmpty()) {
    Finish(std::nullopt, "ffmpeg was not found on PATH.");
    return;
  }
  QProcess ff;
  ff.start(ffmpeg, ToQt(physicscut::AudioEncodeArgs(source.toStdString(), track,
                                                    track_count)));
  QByteArray mp3;
  while (!ff.waitForFinished(100)) {
    if (ff.state() == QProcess::NotRunning) break;
    mp3 += ff.readAllStandardOutput();
    if (abort_) {
      ff.kill();
      ff.waitForFinished();
      Finish(std::nullopt, {});
      return;
    }
  }
  mp3 += ff.readAllStandardOutput();
  if (ff.exitStatus() != QProcess::NormalExit || ff.exitCode() != 0) {
    const QString why = QString::fromUtf8(ff.readAllStandardError()).trimmed();
    Finish(std::nullopt,
           "Could not encode audio." + (why.isEmpty() ? "" : "\n" + why));
    return;
  }
  if (mp3.isEmpty()) {
    Finish(std::nullopt, "That track has no audio.");
    return;
  }
  QMetaObject::invokeMethod(
      this,
      [this, mp3 = std::move(mp3)]() mutable {
        if (abort_) {
          Finish(std::nullopt, {});
          return;
        }
        remote_mp3_ = std::move(mp3);
        SendRemoteRequest(remote_verbose_);
      },
      Qt::QueuedConnection);
}

void Transcriber::SendRemoteRequest(bool verbose_json) {
  status_ = "Uploading audio";
  progress_ = 0;
  emit stateChanged();

  QNetworkRequest req(remote_url_);
  if (!remote_key_.isEmpty()) {
    req.setRawHeader("Authorization", "Bearer " + remote_key_.toUtf8());
  }
  req.setRawHeader("HTTP-Referer", "https://github.com/jaasonw/physicscut");
  req.setRawHeader("X-Title", "physicscut");

  QHttpMultiPart* mp = physicscut::BuildTranscriptionMultipart(
      remote_mp3_, remote_model_, remote_lang_, verbose_json, remote_diarize_,
      nullptr);
  QNetworkReply* reply = net_.post(req, mp);
  mp->setParent(reply);
  reply_ = reply;

  connect(reply, &QNetworkReply::uploadProgress, this,
          [this](qint64 sent, qint64 total) {
            if (total <= 0) return;
            progress_ = static_cast<double>(sent) / static_cast<double>(total);
            status_ = sent >= total ? "Transcribing" : "Uploading audio";
            emit stateChanged();
          });
  connect(reply, &QNetworkReply::finished, this, [this, reply, verbose_json] {
    OnRemoteFinished(reply, verbose_json);
  });
}

void Transcriber::OnRemoteFinished(QNetworkReply* reply, bool verbose_json) {
  reply->deleteLater();
  if (reply_ == reply) reply_ = nullptr;
  if (abort_) {
    remote_mp3_.clear();
    Finish(std::nullopt, {});
    return;
  }
  const int http =
      reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const QByteArray body = reply->readAll();
  // Some models (e.g. gpt-4o-transcribe) reject verbose_json with HTTP 400.
  if (http == 400 && verbose_json && !remote_mp3_.isEmpty()) {
    SendRemoteRequest(false);
    return;
  }
  remote_mp3_.clear();
  QString parse_err;
  if (auto parsed =
          physicscut::ParseOpenAiTranscript(body, remote_duration_, &parse_err);
      parsed && reply->error() == QNetworkReply::NoError) {
    last_usage_ = physicscut::FormatUsage(parsed->usage);
    if (parsed->usage.total_tokens > 0) {
      session_tokens_ += parsed->usage.total_tokens;
    }
    if (parsed->usage.cost_usd >= 0) session_cost_ += parsed->usage.cost_usd;
    Finish(std::move(parsed->captions), {}, parsed->speakers, last_usage_);
    return;
  }
  QString msg = parse_err;
  if (msg.isEmpty() || msg == "Invalid JSON response from server.") {
    msg = http > 0 ? QString("HTTP %1: %2").arg(http).arg(reply->errorString())
                   : reply->errorString();
  }
  Finish(std::nullopt, msg);
}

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

void Transcriber::Finish(std::optional<std::vector<physicscut::Caption>> result,
                         QString error, int speakers,
                         const QString& usage_note) {
  QMetaObject::invokeMethod(
      this,
      [this, result = std::move(result), error = std::move(error), speakers,
       usage_note]() mutable {
        busy_ = false;
        progress_ = 0;
        error_ = error;
        status_.clear();
        if (result) {
          status_ = QString("%1 captions").arg(result->size());
          if (speakers > 0) status_ += QString(", %1 speakers").arg(speakers);
          if (!usage_note.isEmpty()) status_ += " · " + usage_note;
          captions_.Reset(std::move(*result), speakers, running_target_);
        }
        emit stateChanged();
      },
      Qt::QueuedConnection);
}

std::optional<std::vector<float>> Transcriber::ReadAudio(const QString& source,
                                                         int track,
                                                         int track_count,
                                                         QString* error) {
  const QString ffmpeg = physicscut::FindTool("ffmpeg");
  if (ffmpeg.isEmpty()) {
    *error = "ffmpeg was not found on PATH.";
    return std::nullopt;
  }
  QProcess ff;
  ff.start(ffmpeg, ToQt(physicscut::AudioDecodeArgs(source.toStdString(), track,
                                                    track_count)));
  QByteArray raw;
  while (!ff.waitForFinished(100)) {
    if (ff.state() == QProcess::NotRunning) break;
    raw += ff.readAllStandardOutput();
    if (abort_) {
      ff.kill();
      ff.waitForFinished();
      return std::nullopt;  // canceled: no error
    }
  }
  raw += ff.readAllStandardOutput();
  if (ff.exitStatus() != QProcess::NormalExit || ff.exitCode() != 0) {
    const QString why = QString::fromUtf8(ff.readAllStandardError()).trimmed();
    *error = "Could not read the audio." + (why.isEmpty() ? "" : "\n" + why);
    return std::nullopt;
  }
  std::vector<float> pcm(static_cast<std::size_t>(raw.size()) / sizeof(float));
  std::memcpy(pcm.data(), raw.constData(), pcm.size() * sizeof(float));
  if (pcm.empty()) *error = "That track has no audio.";
  return pcm;
}

int Transcriber::Diarize(const std::vector<float>& pcm,
                         std::vector<physicscut::Caption>& captions,
                         QString* error) {
  Post("Finding speakers", 0);
  std::string why;
  if (diarizer_ == nullptr) {
    diarizer_ = physicscut::Diarizer::Load(transcribe_dir_.toStdString(),
                                           diar_model_.toStdString(), &why);
  }
  const auto turns =
      diarizer_ == nullptr ? std::nullopt : diarizer_->Run(pcm, &why);
  if (!turns) {
    *error = QString::fromStdString(why);
    return 0;
  }
  return physicscut::AssignSpeakers(captions, *turns);
}

void Transcriber::Work(const QString& source, const QString& model_path,
                       int track, int track_count,
                       const physicscut::SttOptions& options, bool diarize) {
  QString error;
  const auto pcm = ReadAudio(source, track, track_count, &error);
  if (!pcm || pcm->empty() || abort_) {
    Finish(std::nullopt, abort_ ? QString() : error);
    return;
  }
  const std::string path = model_path.toStdString();
  if (model_ == nullptr || model_path_ != path) {
    Post("Loading model", 0);
    static std::once_flag backends;
    std::call_once(backends, physicscut::LoadBackends);
    model_ = nullptr;  // free the old one before loading the next
    model_path_.clear();
    model_ = physicscut::SttModel::Load(path);
    if (model_ == nullptr) {
      Finish(std::nullopt, "Could not load " + model_path);
      return;
    }
    model_path_ = path;
  }

  Post("Transcribing", 0);
  auto result = model_->Run(
      *pcm, options,
      [this](int percent) { Post("Transcribing", percent / 100.0); }, abort_);
  if (!result) {
    Finish(std::nullopt, abort_ ? QString() : "Transcription failed.");
    return;
  }
  // A failed speaker pass keeps the transcript and reports why.
  const int speakers = diarize ? Diarize(*pcm, *result, &error) : 0;
  Finish(std::move(result), error, speakers);
}
