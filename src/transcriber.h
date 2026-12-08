#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>
#include <atomic>
#include <memory>
#include <thread>

#include "caption_list.h"
#include "diarizer.h"
#include "stt.h"

// Finds models, runs speech-to-text on a worker thread, owns the captions.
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
  // A Sortformer model sits in the models folder and transcribe.cpp is found.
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
  [[nodiscard]] bool canDiarize() const {
    return !diar_model_.isEmpty() && !transcribe_dir_.isEmpty();
  }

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
  void Work(const QString& source, const QString& model_path, int track,
            int track_count, const physicscut::SttOptions& options,
            bool diarize);
  void EncodeRemoteAudio(const QString& source, int track, int track_count);
  void SendRemoteRequest(bool verbose_json);
  void OnRemoteFinished(QNetworkReply* reply, bool verbose_json);
  void Post(const QString& status, double progress);
  void Finish(std::optional<std::vector<physicscut::Caption>> result,
              QString error, int speakers = 0, const QString& usage_note = {});
  // Decoded 16 kHz PCM; nullopt with *error empty when canceled.
  std::optional<std::vector<float>> ReadAudio(const QString& source, int track,
                                              int track_count, QString* error);
  // Labels captions with speakers; returns how many, 0 with *error on failure.
  int Diarize(const std::vector<float>& pcm,
              std::vector<physicscut::Caption>& captions, QString* error);

  CaptionList captions_;
  int target_ = 0;
  int running_target_ = 0;  // target_ when the running job started
  QVariantList models_;
  QVariantList remote_models_;
  QString models_dir_;
  QString vad_model_;
  QString diar_model_;
  QString transcribe_dir_;
  bool busy_ = false;
  QString status_;
  QString last_usage_;
  qint64 session_tokens_ = 0;
  double session_cost_ = 0;
  double progress_ = 0;
  QString error_;
  std::atomic<bool> abort_ = false;
  // Touched only by the worker while busy_.
  std::unique_ptr<physicscut::SttModel> model_;
  std::string model_path_;
  std::unique_ptr<physicscut::Diarizer> diarizer_;
  // Remote API state, touched only on the Qt thread.
  QNetworkAccessManager net_;
  QPointer<QNetworkReply> reply_;
  QPointer<QNetworkReply> models_reply_;
  QUrl remote_url_;
  QString remote_key_;
  QString remote_model_;
  QString remote_lang_;
  QByteArray remote_mp3_;
  physicscut::Ms remote_duration_ = 0;
  bool remote_diarize_ = false;
  bool remote_verbose_ = true;
  // Last member: joins first on destruction, before what it uses goes away.
  std::jthread worker_;
};
