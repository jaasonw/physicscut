// physicscut-stt: local speech-to-text behind an OpenAI-compatible HTTP API.
//
//   GET  /v1/models
//   POST /v1/audio/transcriptions   (multipart: file, model, language,
//   POST /v1/audio/translations      response_format, stream, diarize)
//
// response_format: json (default), text, srt, vtt, verbose_json,
// diarized_json. With stream=true the reply is server-sent events: progress
// events, then the response object with "type": "transcript.text.done".
// Closing the connection cancels the job.
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <limits>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

#include "captions.h"
#include "diarizer.h"
#include "stt.h"
#include "stt_api.h"
#include "tool_path.h"

namespace {

constexpr qsizetype kMaxHeader = qsizetype{64} * 1024;
constexpr qint64 kMaxBody = qint64{1} << 30;
constexpr qint64 kMaxReadBuffer = qint64{256} * 1024;
constexpr int kRequestTimeoutMs = 30'000;
constexpr std::size_t kMaxActiveJobs = 1;
constexpr double kSampleRate = 16000.0;

QByteArray Json(const QJsonObject& o) {
  return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

QJsonObject ErrorObject(const QString& message) {
  return {{"error", QJsonObject{{"message", message}}}};
}

QByteArray Reason(int code) {
  switch (code) {
    case 200:
      return "OK";
    case 400:
      return "Bad Request";
    case 401:
      return "Unauthorized";
    case 404:
      return "Not Found";
    case 408:
      return "Request Timeout";
    case 411:
      return "Length Required";
    case 413:
      return "Content Too Large";
    case 503:
      return "Service Unavailable";
    default:
      return "Internal Server Error";
  }
}

void Respond(QTcpSocket* s, int code, const QByteArray& type,
             const QByteArray& body) {
  s->write("HTTP/1.1 " + QByteArray::number(code) + ' ' + Reason(code) +
           "\r\nContent-Type: " + type +
           "\r\nContent-Length: " + QByteArray::number(body.size()) +
           "\r\nConnection: close\r\n\r\n" + body);
  s->disconnectFromHost();
}

void RespondError(QTcpSocket* s, int code, const QString& message) {
  Respond(s, code, "application/json", Json(ErrorObject(message)));
}

QByteArray SseEvent(const QJsonObject& o) {
  return "data: " + Json(o) + "\n\n";
}

// Any audio container ffmpeg reads -> 16 kHz mono float PCM.
std::optional<std::vector<float>> Decode(const QByteArray& audio,
                                         std::size_t max_bytes,
                                         const std::atomic<bool>& abort,
                                         bool* too_large, QString* error) {
  *too_large = false;
  const QString ffmpeg = physicscut::FindTool("ffmpeg");
  if (ffmpeg.isEmpty()) {
    *error = "ffmpeg was not found beside physicscut-stt or on PATH.";
    return std::nullopt;
  }
  QTemporaryFile in;
  if (!in.open() || in.write(audio) != audio.size()) {
    *error = "Could not buffer the upload.";
    return std::nullopt;
  }
  in.close();
  QProcess ff;
  ff.start(ffmpeg, {"-hide_banner", "-v", "error", "-i", in.fileName(), "-vn",
                    "-ac", "1", "-ar", "16000", "-f", "f32le", "pipe:1"});
  if (!ff.waitForStarted()) {
    *error = "Could not start ffmpeg.";
    return std::nullopt;
  }
  QByteArray raw;
  const auto limit = static_cast<qint64>(max_bytes);
  auto drain = [&] {
    while (ff.bytesAvailable() > 0) {
      const qint64 room = limit + 1 - raw.size();
      if (room <= 0) break;
      const QByteArray chunk = ff.read(room);
      if (chunk.isEmpty()) break;
      raw += chunk;
    }
    if (raw.size() > limit) {
      *too_large = true;
      ff.kill();
      ff.waitForFinished();
      return false;
    }
    return true;
  };
  while (ff.state() != QProcess::NotRunning) {
    ff.waitForReadyRead(100);
    if (!drain()) return std::nullopt;
    if (abort) {
      ff.kill();
      ff.waitForFinished();
      return std::nullopt;
    }
  }
  if (!drain()) return std::nullopt;
  ff.waitForFinished();
  if (ff.exitStatus() != QProcess::NormalExit || ff.exitCode() != 0) {
    const QString why = QString::fromUtf8(ff.readAllStandardError()).trimmed();
    *error = "Could not decode the audio." + (why.isEmpty() ? "" : "\n" + why);
    return std::nullopt;
  }
  std::vector<float> pcm(static_cast<std::size_t>(raw.size()) / sizeof(float));
  std::memcpy(pcm.data(), raw.constData(), pcm.size() * sizeof(float));
  return pcm;
}

struct Job {
  QPointer<QTcpSocket> socket;
  std::shared_ptr<std::atomic<bool>> abort =
      std::make_shared<std::atomic<bool>>(false);
  bool stream = false;
  QByteArray format;
  QByteArray audio;
  std::string model;
  std::string diarizer;  // empty: no speaker pass
  physicscut::SttOptions options;
  std::jthread thread;
};

class Server final : public QObject {
 public:
  Server(QString models_dir, QByteArray api_key,
         std::size_t max_decoded_bytes = physicscut::kMaxDecodedBytes,
         int request_timeout_ms = kRequestTimeoutMs)
      : models_dir_(std::move(models_dir)),
        api_key_(std::move(api_key)),
        max_decoded_bytes_(max_decoded_bytes),
        request_timeout_ms_(request_timeout_ms) {
    connect(&tcp_, &QTcpServer::newConnection, this, [this] {
      while (QTcpSocket* s = tcp_.nextPendingConnection()) Accept(s);
    });
  }
  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;
  Server(Server&&) = delete;
  Server& operator=(Server&&) = delete;
  ~Server() override {
    for (const auto& job : jobs_) *job->abort = true;
    jobs_.clear();  // joins the workers
  }

  bool Listen(const QHostAddress& host, quint16 port) {
    return tcp_.listen(host, port);
  }
  [[nodiscard]] quint16 Port() const { return tcp_.serverPort(); }

 private:
  struct Conn {
    QByteArray buf;
    QHash<QByteArray, QByteArray> headers;
    qint64 length = 0;
    bool translate = false;
    bool headers_parsed = false;
    bool dispatched = false;
    QTimer* timer = nullptr;
  };

  void Reject(QTcpSocket* s, int code, const QString& message) {
    auto it = conns_.find(s);
    if (it != conns_.end()) {
      if (it->second.timer != nullptr) it->second.timer->stop();
      it->second.dispatched = true;
      it->second.buf.clear();
    }
    RespondError(s, code, message);
    s->flush();
  }

  void Accept(QTcpSocket* s) {
    s->setReadBufferSize(kMaxReadBuffer);
    auto* timer = new QTimer(s);
    timer->setSingleShot(true);
    timer->start(request_timeout_ms_);
    Conn conn;
    conn.timer = timer;
    conns_.emplace(s, std::move(conn));
    connect(timer, &QTimer::timeout, this, [this, s] {
      auto it = conns_.find(s);
      if (it == conns_.end() || it->second.dispatched) return;
      Reject(s, 408, "Request timed out.");
    });
    connect(s, &QTcpSocket::readyRead, this, [this, s] { OnData(s); });
    connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
    connect(s, &QObject::destroyed, this, [this, s] { conns_.erase(s); });
  }

  bool ReadHeaders(QTcpSocket* s, Conn& c) {
    const qint64 limit = kMaxHeader + 4 - c.buf.size();
    const QByteArray chunk = limit > 0 ? s->read(limit) : QByteArray{};
    if (chunk.isEmpty()) return false;
    c.buf += chunk;
    c.timer->start(request_timeout_ms_);
    const qsizetype head_end = c.buf.indexOf("\r\n\r\n");
    if (head_end > kMaxHeader ||
        (head_end < 0 && c.buf.size() >= kMaxHeader + 4)) {
      Reject(s, 400, "Request headers are too large.");
      return false;
    }
    if (head_end < 0) return false;
    return ValidateHeaders(s, c, head_end);
  }

  bool ValidateHeaders(QTcpSocket* s, Conn& c, qsizetype head_end) {
    const QList<QByteArray> lines = c.buf.first(head_end).split('\n');
    const QList<QByteArray> request = lines.front().trimmed().split(' ');
    if (request.size() < 2) {
      Reject(s, 400, "Malformed request line.");
      return false;
    }
    for (const QByteArray& line : lines.sliced(1)) {
      const qsizetype colon = line.indexOf(':');
      if (colon > 0) {
        c.headers.insert(line.first(colon).trimmed().toLower(),
                         line.sliced(colon + 1).trimmed());
      }
    }
    if (!api_key_.isEmpty() &&
        c.headers.value("authorization") != "Bearer " + api_key_) {
      Reject(s, 401, "Missing or wrong API key.");
      return false;
    }
    return RouteHeaders(s, c, request.at(0), request.at(1), head_end);
  }

  bool RouteHeaders(QTcpSocket* s, Conn& c, const QByteArray& method,
                    QByteArray path, qsizetype head_end) {
    if (const qsizetype q = path.indexOf('?'); q >= 0) path.truncate(q);
    if (path.startsWith("/v1/")) path.remove(0, 3);
    if (method == "GET" && path == "/models") {
      c.timer->stop();
      c.dispatched = true;
      c.buf.clear();
      QJsonArray data;
      for (const QFileInfo& f : physicscut::ScanModels(models_dir_).speech) {
        data.append(QJsonObject{
            {"id", f.fileName()}, {"object", "model"}, {"owned_by", "local"}});
      }
      Respond(s, 200, "application/json",
              Json({{"object", "list"}, {"data", data}}));
      return false;
    }
    if (method != "POST" ||
        (path != "/audio/transcriptions" && path != "/audio/translations")) {
      Reject(s, 404, "No such endpoint.");
      return false;
    }
    if (jobs_.size() >= kMaxActiveJobs) {
      Reject(s, 503, "Server is busy with another transcription.");
      return false;
    }
    bool ok = false;
    c.length = c.headers.value("content-length").toLongLong(&ok);
    if (!ok || c.length < 0) {
      Reject(s, 411, "Content-Length is required.");
      return false;
    }
    if (c.length > kMaxBody) {
      Reject(s, 413, "The upload is larger than 1 GiB.");
      return false;
    }
    c.translate = path == "/audio/translations";
    c.buf.remove(0, head_end + 4);
    if (c.buf.size() > c.length) c.buf.truncate(c.length);
    c.headers_parsed = true;
    return true;
  }

  void OnData(QTcpSocket* s) {
    Conn& c = conns_[s];
    if (c.dispatched) return;
    if (!c.headers_parsed && !ReadHeaders(s, c)) return;
    const qint64 need = c.length - c.buf.size();
    if (need > 0 && s->bytesAvailable() > 0) {
      const QByteArray chunk = s->read(need);
      if (!chunk.isEmpty()) {
        c.buf += chunk;
        c.timer->start(request_timeout_ms_);
      }
    }
    if (c.buf.size() < c.length) return;  // body still arriving
    c.timer->stop();
    c.dispatched = true;
    const QByteArray body = std::move(c.buf);
    c.buf.clear();
    Start(s, c.headers.value("content-type"), body, c.translate);
  }

  void Start(QTcpSocket* s, const QByteArray& content_type,
             const QByteArray& body, bool translate) {
    if (jobs_.size() >= kMaxActiveJobs) {
      RespondError(s, 503, "Server is busy with another transcription.");
      return;
    }
    const auto parts = physicscut::ParseMultipart(body, content_type);
    if (!parts) {
      RespondError(s, 400, "Expected a multipart/form-data upload.");
      return;
    }
    auto job = std::make_unique<Job>();
    job->socket = s;
    job->format = "json";
    job->options.translate = translate;
    QByteArray model;
    bool diarize = false;
    bool has_file = false;
    for (const physicscut::FormPart& p : *parts) {
      if (p.name == "file") {
        job->audio = p.body;
        has_file = true;
      } else if (p.name == "model") {
        model = p.body.trimmed();
      } else if (p.name == "language") {
        if (!p.body.trimmed().isEmpty()) {
          job->options.language = p.body.trimmed().toStdString();
        }
      } else if (p.name == "response_format") {
        job->format = p.body.trimmed();
      } else if (p.name == "stream") {
        job->stream = p.body.trimmed() == "true";
      } else if (p.name == "diarize") {
        diarize = p.body.trimmed() == "true";
      }
    }
    if (!has_file) {
      RespondError(s, 400, "The upload has no file field.");
      return;
    }
    static constexpr std::array kFormats{
        "json", "text", "srt", "vtt", "verbose_json", "diarized_json"};
    if (std::ranges::none_of(kFormats,
                             [&](const char* f) { return job->format == f; })) {
      RespondError(s, 400, "Unsupported response_format.");
      return;
    }
    const physicscut::ModelFiles files = physicscut::ScanModels(models_dir_);
    for (const QFileInfo& f : files.speech) {
      if (f.fileName().toUtf8() == model ||
          physicscut::ModelName(f.fileName().toStdString()) ==
              model.toStdString()) {
        job->model = f.absoluteFilePath().toStdString();
      }
    }
    if (job->model.empty()) {
      RespondError(s, 400,
                   "Unknown model \"" + QString::fromUtf8(model) +
                       "\". GET /v1/models lists the models in " + models_dir_ +
                       ".");
      return;
    }
    if (diarize || job->format == "diarized_json") {
      if (files.diarizer.isEmpty()) {
        RespondError(s, 400,
                     "Speaker detection needs a Sortformer model in " +
                         models_dir_ + ".");
        return;
      }
      job->diarizer = files.diarizer.toStdString();
    }
    job->options.vad_model = files.vad.toStdString();
    if (job->stream) {
      s->write(
          "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
          "Cache-Control: no-cache\r\nConnection: close\r\n\r\n");
    }
    connect(s, &QTcpSocket::disconnected, this,
            [abort = job->abort] { *abort = true; });
    Job* raw = job.get();
    jobs_.push_back(std::move(job));
    raw->thread = std::jthread([this, raw] { Run(raw); });
  }

  void Progress(Job* job, const char* status, double p) {
    if (job->stream) {
      Post(job,
           SseEvent(
               {{"type", "progress"}, {"status", status}, {"progress", p}}));
    }
  }

  // Worker thread. Talks to the socket only through Post() and Done().
  void Run(Job* job) {
    const std::atomic<bool>& abort = *job->abort;
    Progress(job, "Reading audio", 0);
    QString error;
    bool too_large = false;
    auto pcm =
        physicscut::ParseWav16kMono(job->audio, max_decoded_bytes_, &too_large);
    if (!pcm && !too_large && !abort) {
      pcm = Decode(job->audio, max_decoded_bytes_, abort, &too_large, &error);
    }
    job->audio = {};
    if (abort) {
      Done(job, 0, {});
    } else if (too_large) {
      Done(job, 413, ErrorObject("Decoded audio is too large."));
    } else if (!pcm) {
      Done(job, 400, ErrorObject(error));
    } else if (pcm->empty()) {
      Done(job, 400, ErrorObject("The upload has no audio."));
    } else {
      auto [code, body] = Transcribe(job, *pcm);
      Done(job, abort ? 0 : code, std::move(body));
    }
  }

  std::pair<int, QJsonObject> Transcribe(Job* job,
                                         const std::vector<float>& pcm) {
    std::unique_lock lock(engine_mu_, std::try_to_lock);
    if (!lock) {
      Progress(job, "Waiting for another job", 0);
      lock.lock();
    }
    if (*job->abort) return {0, {}};
    static std::once_flag backends;
    std::call_once(backends, physicscut::LoadBackends);
    if (model_ == nullptr || model_path_ != job->model) {
      Progress(job, "Loading model", 0);
      model_ = nullptr;  // free the old one before loading the next
      model_path_.clear();
      model_ = physicscut::SttModel::Load(job->model);
      if (model_ == nullptr) {
        return {500, ErrorObject("Could not load " +
                                 QString::fromStdString(job->model))};
      }
      model_path_ = job->model;
    }
    Progress(job, "Transcribing", 0);
    auto captions = model_->Run(
        pcm, job->options,
        [this, job](int percent) {
          Progress(job, "Transcribing", percent / 100.0);
        },
        *job->abort);
    if (!captions) return {500, ErrorObject("Transcription failed.")};
    QString warning;
    if (!job->diarizer.empty()) {
      Progress(job, "Finding speakers", 0);
      warning = FindSpeakers(job->diarizer, pcm, *captions);
    }
    QJsonObject out = Format(job->format, *captions,
                             static_cast<double>(pcm.size()) / kSampleRate);
    if (!warning.isEmpty()) out.insert("warning", warning);
    return {200, out};
  }

  // Returns why speakers could not be found; the transcript stays either way.
  QString FindSpeakers(const std::string& path, const std::vector<float>& pcm,
                       std::vector<physicscut::Caption>& captions) {
    std::string why;
    if (diarizer_ == nullptr || diarizer_path_ != path) {
      diarizer_ = physicscut::Diarizer::Load(path, &why);
      diarizer_path_ = diarizer_ == nullptr ? "" : path;
    }
    const auto turns =
        diarizer_ == nullptr ? std::nullopt : diarizer_->Run(pcm, &why);
    if (!turns) return QString::fromStdString(why);
    physicscut::AssignSpeakers(captions, *turns);
    return {};
  }

  static QJsonObject Format(const QByteArray& format,
                            const std::vector<physicscut::Caption>& captions,
                            double duration_s) {
    if (format == "verbose_json" || format == "diarized_json") {
      return QJsonDocument::fromJson(
                 physicscut::TranscriptJson(captions, duration_s))
          .object();
    }
    if (format == "srt") {
      return {{"text", QString::fromStdString(physicscut::ToSrt(captions))}};
    }
    if (format == "vtt") {
      return {{"text", QString::fromStdString(physicscut::ToVtt(captions))}};
    }
    QStringList text;
    for (const physicscut::Caption& c : captions) {
      text.append(QString::fromStdString(c.text));
    }
    return {{"text", text.join(' ')}};
  }

  void Post(Job* job, QByteArray bytes) {
    QMetaObject::invokeMethod(
        this,
        [job, bytes = std::move(bytes)] {
          if (job->socket != nullptr) job->socket->write(bytes);
        },
        Qt::QueuedConnection);
  }

  // code 0: canceled, nothing to send. Last thing the worker does.
  void Done(Job* job, int code, QJsonObject body) {
    QMetaObject::invokeMethod(
        this,
        [this, job, code, body = std::move(body)]() mutable {
          if (QTcpSocket* s = job->socket; s != nullptr && code != 0) {
            const bool text_body =
                code == 200 && !job->stream &&
                (job->format == "text" || job->format == "srt" ||
                 job->format == "vtt");
            if (job->stream) {
              body.insert("type",
                          code == 200 ? "transcript.text.done" : "error");
              s->write(SseEvent(body));
              s->disconnectFromHost();
            } else if (text_body) {
              Respond(s, code, "text/plain; charset=utf-8",
                      body.value("text").toString().toUtf8());
            } else {
              Respond(s, code, "application/json", Json(body));
            }
          }
          jobs_.remove_if([job](const auto& j) { return j.get() == job; });
        },
        Qt::QueuedConnection);
  }

  QTcpServer tcp_;
  QString models_dir_;
  QByteArray api_key_;
  std::size_t max_decoded_bytes_;
  int request_timeout_ms_;
  std::unordered_map<QTcpSocket*, Conn> conns_;
  std::list<std::unique_ptr<Job>> jobs_;
  // One job at a time owns the GPU and the loaded models.
  std::mutex engine_mu_;
  std::unique_ptr<physicscut::SttModel> model_;
  std::string model_path_;
  std::unique_ptr<physicscut::Diarizer> diarizer_;
  std::string diarizer_path_;
};

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  QCoreApplication::setApplicationName("physicscut-stt");
  QCommandLineParser cli;
  cli.setApplicationDescription(
      "Local speech-to-text with an OpenAI-compatible API.");
  cli.addHelpOption();
  const QCommandLineOption models_opt(
      "models-dir", "Folder with the models (default: models/ beside the exe).",
      "dir");
  const QCommandLineOption host_opt("host", "Address to bind.", "addr",
                                    "127.0.0.1");
  const QCommandLineOption port_opt("port", "Port; 0 picks a free one.", "port",
                                    "0");
  const QCommandLineOption key_opt(
      "api-key",
      "Require \"Authorization: Bearer <key>\". Also read from "
      "PHYSICSCUT_STT_API_KEY.",
      "key");
  const QCommandLineOption stdin_opt(
      "exit-with-stdin", "Quit when stdin closes (the parent went away).");
  const QCommandLineOption max_decoded_opt(
      "max-decoded-bytes",
      "Maximum decoded 16 kHz mono float32 PCM bytes per job.", "bytes",
      QString::number(physicscut::kMaxDecodedBytes));
  const QCommandLineOption timeout_opt(
      "request-timeout-ms", "Idle timeout for incomplete HTTP requests.", "ms",
      QString::number(kRequestTimeoutMs));
  cli.addOptions({models_opt, host_opt, port_opt, key_opt, stdin_opt,
                  max_decoded_opt, timeout_opt});
  cli.process(app);

  const QString models = cli.isSet(models_opt) ? cli.value(models_opt)
                                               : physicscut::DefaultModelsDir();
  QByteArray key = cli.value(key_opt).toUtf8();
  if (key.isEmpty()) key = qgetenv("PHYSICSCUT_STT_API_KEY");
  bool port_ok = false;
  const uint port = cli.value(port_opt).toUInt(&port_ok);
  bool max_ok = false;
  const qulonglong max_decoded =
      cli.value(max_decoded_opt).toULongLong(&max_ok);
  bool timeout_ok = false;
  const int timeout_ms = cli.value(timeout_opt).toInt(&timeout_ok);
  const QHostAddress host(cli.value(host_opt));
  const auto max_limit =
      static_cast<qulonglong>(std::numeric_limits<qsizetype>::max() - 1);
  if (!port_ok || port > 65535 || host.isNull() || !max_ok ||
      max_decoded == 0 || max_decoded > max_limit || !timeout_ok ||
      timeout_ms <= 0) {
    std::fputs(
        "physicscut-stt: bad --host, --port, --max-decoded-bytes or "
        "--request-timeout-ms\n",
        stderr);
    return 2;
  }

  Server server(models, key, static_cast<std::size_t>(max_decoded), timeout_ms);
  if (!server.Listen(host, static_cast<quint16>(port))) {
    std::fputs("physicscut-stt: could not listen\n", stderr);
    return 1;
  }
  QUrl url;
  url.setScheme("http");
  url.setHost(host.toString());
  url.setPort(server.Port());
  url.setPath("/v1");
  // The app reads this line to learn the port.
  const QByteArray line = "listening " + url.toEncoded() + '\n';
  std::fwrite(line.constData(), 1, static_cast<std::size_t>(line.size()),
              stdout);
  std::fflush(stdout);

  if (cli.isSet(stdin_opt)) {
    // A blocking read can't be interrupted, so the thread is left to die with
    // the process.
    std::thread([] {
      while (std::fgetc(stdin) != EOF) {
      }
      QMetaObject::invokeMethod(qApp, &QCoreApplication::quit,
                                Qt::QueuedConnection);
    }).detach();
  }
  return QCoreApplication::exec();
}
