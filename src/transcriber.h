#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <atomic>
#include <thread>

#include "caption_list.h"

// Finds models and owns the captions. Speech-to-text goes through an
// OpenAI-compatible endpoint: a cloud provider, or for local models the
// physicscut-stt server, which it starts on first use.
class Transcriber : public QObject {
  Q_OBJECT
  QML_ELEMENT
  // Video index (in the timeline) the next transcript's captions belong to.
  Q_PROPERTY(int target MEMBER target_ NOTIFY targetChanged)
  Q_PROPERTY(QVariantList models READ models NOTIFY modelsChanged)
  Q_PROPERTY(
      QString modelsDir READ modelsDir WRITE setModelsDir NOTIFY modelsChanged)
  Q_PROPERTY(
      QVariantList remoteModels READ remoteModels NOTIFY remoteModelsChanged)
  Q_PROPERTY(bool fetchingModels READ fetchingModels NOTIFY remoteModelsChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
  Q_PROPERTY(QString status READ status NOTIFY stateChanged)
  Q_PROPERTY(QString lastUsage READ lastUsage NOTIFY stateChanged)
  Q_PROPERTY(qint64 sessionTokens READ sessionTokens NOTIFY stateChanged)
  Q_PROPERTY(double sessionCost READ sessionCost NOTIFY stateChanged)
  Q_PROPERTY(double progress READ progress NOTIFY stateChanged)
  Q_PROPERTY(QString error READ error NOTIFY stateChanged)
  Q_PROPERTY(CaptionList* captions READ captions CONSTANT)
  Q_PROPERTY(QUrl configFile READ configFile CONSTANT)
  // A Sortformer model sits in the models folder.
  Q_PROPERTY(bool canDiarize READ canDiarize NOTIFY modelsChanged)

 public:
  explicit Transcriber(QObject* parent = nullptr);
  Transcriber(const Transcriber&) = delete;
  Transcriber& operator=(const Transcriber&) = delete;
  Transcriber(Transcriber&&) = delete;
  Transcriber& operator=(Transcriber&&) = delete;
  ~Transcriber() override;

  [[nodiscard]] QVariantList models() const { return models_; }
  [[nodiscard]] QString modelsDir() const { return models_dir_; }
  void setModelsDir(const QString& dir);
  [[nodiscard]] QVariantList remoteModels() const { return remote_models_; }
  [[nodiscard]] bool fetchingModels() const { return models_reply_ != nullptr; }
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] QString status() const { return status_; }
  [[nodiscard]] QString lastUsage() const { return last_usage_; }
  [[nodiscard]] qint64 sessionTokens() const { return session_tokens_; }
  [[nodiscard]] double sessionCost() const { return session_cost_; }
  [[nodiscard]] double progress() const { return progress_; }
  [[nodiscard]] QString error() const { return error_; }
  [[nodiscard]] CaptionList* captions() { return &captions_; }
  [[nodiscard]] static QUrl configFile();
  [[nodiscard]] bool canDiarize() const { return !diar_model_.isEmpty(); }

  // track < 0 mixes all tracks. language is a Whisper code or "auto".
  // diarize also labels who speaks each caption.
  Q_INVOKABLE bool start(const QUrl& source, const QString& modelPath,
                         int track, int trackCount, const QString& language,
                         bool translate, bool diarize = false);
  // Calls an OpenAI-compatible POST /audio/transcriptions endpoint (OpenAI,
  // OpenRouter, Groq, or custom). Blank apiKey falls back to env vars.
  Q_INVOKABLE bool startRemote(const QUrl& source, const QString& baseUrl,
                               const QString& apiKey, const QString& model,
                               int track, int trackCount,
                               const QString& language, qint64 durationMs,
                               bool diarize = false, bool verboseJson = true);
  // Queries GET /audio/transcriptions/models (OpenRouter) or GET /models.
  Q_INVOKABLE void fetchRemoteModels(const QString& baseUrl,
                                     const QString& apiKey);
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void refreshModels();

 signals:
  void modelsChanged();
  void remoteModelsChanged();
  void stateChanged();
  void targetChanged();

 private:
  // One upload to an OpenAI-compatible endpoint.
  struct Request {
    bool local = false;  // to physicscut-stt rather than url
    QUrl url;
    QString key;
    QString model;
    QString language;
    QByteArray audio;
    QByteArray audio_name;  // its extension tells the server the format
    physicscut::Ms duration = 0;
    bool translate = false;
    bool diarize = false;
    bool verbose = true;
    bool stream = false;
  };

  void BeginEncode(const std::vector<std::string>& args, const QString& status);
  // Worker thread: runs ffmpeg into request_.audio, then Send().
  void Encode(const QStringList& args);
  void Send();
  void StartServer();
  void StopServer(bool wait);
  void OnServerOutput();
  void OnServerExit(QProcess* proc);
  void SendRequest(bool verbose_json);
  void OnStreamData(QNetworkReply* reply);
  void OnFinished(QNetworkReply* reply, bool verbose_json);
  void Finish(std::optional<std::vector<physicscut::Caption>> result,
              QString error, int speakers = 0, const QString& usage_note = {});

  CaptionList captions_;
  int target_ = 0;
  int running_target_ = 0;  // target_ when the running job started
  QVariantList models_;
  QVariantList remote_models_;
  QString models_dir_;
  QString diar_model_;
  bool busy_ = false;
  QString status_;
  QString last_usage_;
  qint64 session_tokens_ = 0;
  double session_cost_ = 0;
  double progress_ = 0;
  QString error_;
  std::atomic<bool> abort_ = false;
  QNetworkAccessManager net_;
  QPointer<QNetworkReply> reply_;
  QPointer<QNetworkReply> models_reply_;
  // Touched by the worker only while it encodes, else on the Qt thread.
  Request request_;
  QByteArray sse_buf_;
  QByteArray final_body_;
  // physicscut-stt, serving models_dir_ as it was when started.
  QPointer<QProcess> server_;
  QTimer start_timer_;
  QUrl server_url_;
  QByteArray server_key_;
  QString server_models_dir_;
  QByteArray server_log_;
  bool waiting_for_server_ = false;
  // Last member: joins first on destruction, before what it uses goes away.
  std::jthread worker_;
};
