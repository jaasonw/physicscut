#include "transcriber.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QSettings>
#include <QVariantMap>
#include <array>

#include "remote_stt.h"
#include "stt_api.h"
#include "tool_path.h"

namespace {

constexpr auto kModelsDirKey = "modelsDir";
// Enough of the server's stderr to explain a crash.
constexpr qsizetype kServerLogKeep = 4096;
constexpr int kServerStartTimeoutMs = 15'000;
constexpr int kServerStopTimeoutMs = 3'000;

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
    models_dir_ = physicscut::DefaultModelsDir();
  }
  start_timer_.setSingleShot(true);
  connect(&start_timer_, &QTimer::timeout, this, [this] {
    if (!waiting_for_server_) return;
    const QString log = QString::fromUtf8(server_log_).trimmed();
    request_.audio.clear();
    StopServer(false);
    Finish(std::nullopt, "The speech server timed out while starting." +
                             (log.isEmpty() ? "" : "\n" + log));
  });
  refreshModels();
}

Transcriber::~Transcriber() {
  abort_ = true;
  if (reply_ != nullptr) reply_->abort();
  if (models_reply_ != nullptr) models_reply_->abort();
  StopServer(true);
  // Wait for any server already retired asynchronously during a restart.
  for (QProcess* p : findChildren<QProcess*>()) {
    p->disconnect(this);
    if (p->state() != QProcess::NotRunning &&
        !p->waitForFinished(kServerStopTimeoutMs)) {
      p->kill();
      p->waitForFinished();
    }
  }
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
  const physicscut::ModelFiles files = physicscut::ScanModels(models_dir_);
  diar_model_ = files.diarizer;
  for (const QFileInfo& f : files.speech) {
    const std::string name = f.fileName().toStdString();
    models_.append(QVariantMap{
        {"path", f.absoluteFilePath()},
        {"name", QString::fromStdString(physicscut::ModelName(name))},
        {"engine", EngineLabel(physicscut::EngineOf(name))}});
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
    error_ = "Speaker detection needs a Sortformer model in the models folder.";
    emit stateChanged();
    return false;
  }
  request_ = Request{};
  request_.local = true;
  request_.model = QFileInfo(modelPath).fileName();
  request_.language = language;
  request_.audio_name = "audio.wav";
  request_.translate = translate;
  request_.diarize = diarize;
  request_.stream = true;
  BeginEncode(physicscut::AudioWavArgs(source.toLocalFile().toStdString(),
                                       track, trackCount),
              "Reading audio");
  return true;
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
  request_ = Request{};
  request_.url = url;
  request_.key = key;
  request_.model = model.trimmed();
  request_.language = language;
  request_.audio_name = "audio.mp3";
  request_.duration = durationMs;
  request_.diarize = diarize;
  request_.verbose = verboseJson;
  BeginEncode(physicscut::AudioEncodeArgs(source.toLocalFile().toStdString(),
                                          track, trackCount),
              "Encoding audio");
  return true;
}

void Transcriber::cancel() {
  abort_ = true;
  if (reply_ != nullptr) reply_->abort();
  if (waiting_for_server_) {
    request_.audio.clear();
    StopServer(false);
    Finish(std::nullopt, {});
  }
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

void Transcriber::BeginEncode(const std::vector<std::string>& args,
                              const QString& status) {
  busy_ = true;
  abort_ = false;
  status_ = status;
  progress_ = 0;
  emit stateChanged();
  worker_ = std::jthread(&Transcriber::Encode, this, ToQt(args));
}

void Transcriber::Encode(const QStringList& args) {
  const QString ffmpeg = physicscut::FindTool("ffmpeg");
  if (ffmpeg.isEmpty()) {
    Finish(std::nullopt, "ffmpeg was not found on PATH.");
    return;
  }
  QProcess ff;
  ff.start(ffmpeg, args);
  QByteArray audio;
  while (!ff.waitForFinished(100)) {
    if (ff.state() == QProcess::NotRunning) break;
    audio += ff.readAllStandardOutput();
    if (abort_) {
      ff.kill();
      ff.waitForFinished();
      Finish(std::nullopt, {});
      return;
    }
  }
  audio += ff.readAllStandardOutput();
  if (ff.exitStatus() != QProcess::NormalExit || ff.exitCode() != 0) {
    const QString why = QString::fromUtf8(ff.readAllStandardError()).trimmed();
    Finish(std::nullopt,
           "Could not read the audio." + (why.isEmpty() ? "" : "\n" + why));
    return;
  }
  // A WAV header alone is 44 bytes.
  if (audio.size() <= 44) {
    Finish(std::nullopt, "That track has no audio.");
    return;
  }
  QMetaObject::invokeMethod(
      this,
      [this, audio = std::move(audio)]() mutable {
        if (abort_) {
          Finish(std::nullopt, {});
          return;
        }
        request_.audio = std::move(audio);
        Send();
      },
      Qt::QueuedConnection);
}

void Transcriber::Send() {
  if (!request_.local) {
    SendRequest(request_.verbose);
    return;
  }
  if (server_ != nullptr && server_->state() == QProcess::Running &&
      server_url_.isValid() && server_models_dir_ == models_dir_) {
    SendRequest(true);
    return;
  }
  StartServer();
}

void Transcriber::StartServer() {
  StopServer(false);
  const QString exe = physicscut::FindTool("physicscut-stt");
  if (exe.isEmpty()) {
    Finish(std::nullopt, "physicscut-stt was not found beside physicscut.");
    return;
  }
  std::array<quint32, 8> bits{};
  QRandomGenerator::system()->fillRange(bits.data(), bits.size());
  server_key_ =
      QByteArray(reinterpret_cast<const char*>(bits.data()),  // NOLINT
                 static_cast<qsizetype>(sizeof(bits)))
          .toHex();
  auto* proc = new QProcess(this);
  server_ = proc;
  connect(proc, &QProcess::readyReadStandardOutput, this,
          &Transcriber::OnServerOutput);
  connect(proc, &QProcess::readyReadStandardError, this, [this, proc] {
    if (server_ != proc) return;
    server_log_ += proc->readAllStandardError();
    if (server_log_.size() > kServerLogKeep) {
      server_log_ = server_log_.last(kServerLogKeep);
    }
  });
  connect(proc, &QProcess::finished, this,
          [this, proc] { OnServerExit(proc); });
  connect(proc, &QProcess::errorOccurred, this,
          [this, proc](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) OnServerExit(proc);
          });
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  // Through the environment, not argv, so other processes can't read it.
  env.insert("PHYSICSCUT_STT_API_KEY", QString::fromLatin1(server_key_));
  proc->setProcessEnvironment(env);
  server_models_dir_ = models_dir_;
  server_log_.clear();
  server_url_.clear();
  waiting_for_server_ = true;
  status_ = "Starting speech server";
  emit stateChanged();
  start_timer_.start(kServerStartTimeoutMs);
  proc->start(exe, {"--models-dir", models_dir_, "--exit-with-stdin"});
}

void Transcriber::StopServer(bool wait) {
  start_timer_.stop();
  waiting_for_server_ = false;
  server_url_.clear();
  if (server_ == nullptr) return;
  QProcess* old = server_.data();
  server_.clear();
  old->disconnect(this);
  if (old->state() == QProcess::NotRunning) {
    old->deleteLater();
    return;
  }
  // stdin closing tells it to quit; kill if a job won't let go.
  old->closeWriteChannel();
  if (wait) {
    if (!old->waitForFinished(kServerStopTimeoutMs)) {
      old->kill();
      old->waitForFinished();
    }
    delete old;
    return;
  }
  auto* kill_timer = new QTimer(old);
  kill_timer->setSingleShot(true);
  connect(kill_timer, &QTimer::timeout, old, &QProcess::kill);
  connect(old, &QProcess::started, old, &QProcess::closeWriteChannel);
  connect(old, &QProcess::errorOccurred, old, [old](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) old->deleteLater();
  });
  connect(old, &QProcess::finished, old, &QObject::deleteLater);
  kill_timer->start(kServerStopTimeoutMs);
}

void Transcriber::OnServerOutput() {
  if (server_ == nullptr) return;
  while (server_->canReadLine()) {
    const QByteArray line = server_->readLine().trimmed();
    if (line.startsWith("listening ")) {
      const QUrl url(QString::fromUtf8(line.sliced(10)));
      if (!url.isValid()) continue;
      server_url_ = url;
      if (waiting_for_server_) {
        start_timer_.stop();
        waiting_for_server_ = false;
        SendRequest(true);
      }
    }
  }
}

void Transcriber::OnServerExit(QProcess* proc) {
  if (server_ != proc) return;
  start_timer_.stop();
  server_url_.clear();
  if (!waiting_for_server_) return;  // a running request fails on its own
  waiting_for_server_ = false;
  const QString log = QString::fromUtf8(server_log_).trimmed();
  Finish(std::nullopt, "The speech server did not start." +
                           (log.isEmpty() ? "" : "\n" + log));
}

void Transcriber::SendRequest(bool verbose_json) {
  status_ = "Uploading audio";
  progress_ = 0;
  emit stateChanged();

  QUrl url = request_.url;
  QString key = request_.key;
  if (request_.local) {
    url = QUrl(server_url_.toString() + (request_.translate
                                             ? "/audio/translations"
                                             : "/audio/transcriptions"));
    key = QString::fromLatin1(server_key_);
  }
  QNetworkRequest req(url);
  if (!key.isEmpty()) {
    req.setRawHeader("Authorization", "Bearer " + key.toUtf8());
  }
  req.setRawHeader("HTTP-Referer", "https://github.com/jaasonw/physicscut");
  req.setRawHeader("X-Title", "physicscut");

  QHttpMultiPart* mp = physicscut::BuildTranscriptionMultipart(
      request_.audio, request_.audio_name, request_.model, request_.language,
      verbose_json, request_.diarize, request_.stream, nullptr);
  QNetworkReply* reply = net_.post(req, mp);
  mp->setParent(reply);
  reply_ = reply;
  sse_buf_.clear();
  final_body_.clear();

  connect(reply, &QNetworkReply::uploadProgress, this,
          [this](qint64 sent, qint64 total) {
            if (total <= 0) return;
            if (sent < total) {
              status_ = "Uploading audio";
              progress_ =
                  static_cast<double>(sent) / static_cast<double>(total);
            } else if (!request_.stream) {  // a stream reports its own stages
              status_ = "Transcribing";
              progress_ = 0;
            }
            emit stateChanged();
          });
  if (request_.stream) {
    connect(reply, &QNetworkReply::readyRead, this,
            [this, reply] { OnStreamData(reply); });
  }
  connect(reply, &QNetworkReply::finished, this,
          [this, reply, verbose_json] { OnFinished(reply, verbose_json); });
}

void Transcriber::OnStreamData(QNetworkReply* reply) {
  sse_buf_ += reply->readAll();
  for (const QByteArray& event : physicscut::TakeSseEvents(sse_buf_)) {
    const QJsonObject o = QJsonDocument::fromJson(event).object();
    if (o.value("type").toString() == "progress") {
      status_ = o.value("status").toString();
      progress_ = o.value("progress").toDouble();
      emit stateChanged();
    } else {
      final_body_ = event;  // transcript.text.done or error
    }
  }
}

void Transcriber::OnFinished(QNetworkReply* reply, bool verbose_json) {
  reply->deleteLater();
  if (reply_ == reply) reply_ = nullptr;
  if (abort_) {
    request_.audio.clear();
    Finish(std::nullopt, {});
    return;
  }
  const int http =
      reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  QByteArray body;
  if (request_.stream) {
    OnStreamData(reply);
    body = final_body_.isEmpty() ? reply->readAll() : final_body_;
  } else {
    body = reply->readAll();
  }
  // Some models (e.g. gpt-4o-transcribe) reject verbose_json with HTTP 400.
  if (http == 400 && verbose_json && !request_.local &&
      !request_.audio.isEmpty()) {
    SendRequest(false);
    return;
  }
  request_.audio.clear();
  QString parse_err;
  if (auto parsed = physicscut::ParseOpenAiTranscript(body, request_.duration,
                                                      &parse_err);
      parsed &&
      (reply->error() == QNetworkReply::NoError || !final_body_.isEmpty())) {
    last_usage_ = physicscut::FormatUsage(parsed->usage);
    if (parsed->usage.total_tokens > 0) {
      session_tokens_ += parsed->usage.total_tokens;
    }
    if (parsed->usage.cost_usd >= 0) session_cost_ += parsed->usage.cost_usd;
    // The local server keeps the transcript when only speakers failed.
    const QString warning =
        QJsonDocument::fromJson(body).object().value("warning").toString();
    Finish(std::move(parsed->captions), warning, parsed->speakers, last_usage_);
    return;
  }
  QString msg = parse_err;
  if (msg.isEmpty() || msg == "Invalid JSON response from server.") {
    msg = http > 0 ? QString("HTTP %1: %2").arg(http).arg(reply->errorString())
                   : reply->errorString();
  }
  if (request_.local &&
      (server_ == nullptr || server_->state() == QProcess::NotRunning)) {
    const QString log = QString::fromUtf8(server_log_).trimmed();
    msg = "The speech server stopped unexpectedly." +
          (log.isEmpty() ? "" : "\n" + log);
  }
  Finish(std::nullopt, msg);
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
