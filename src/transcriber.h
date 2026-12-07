#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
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
  Q_PROPERTY(QVariantList models READ models NOTIFY modelsChanged)
  Q_PROPERTY(
      QString modelsDir READ modelsDir WRITE setModelsDir NOTIFY modelsChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
  Q_PROPERTY(QString status READ status NOTIFY stateChanged)
  Q_PROPERTY(double progress READ progress NOTIFY stateChanged)
  Q_PROPERTY(QString error READ error NOTIFY stateChanged)
  Q_PROPERTY(CaptionList* captions READ captions CONSTANT)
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
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] QString status() const { return status_; }
  [[nodiscard]] double progress() const { return progress_; }
  [[nodiscard]] QString error() const { return error_; }
  [[nodiscard]] CaptionList* captions() { return &captions_; }
  [[nodiscard]] bool canDiarize() const {
    return !diar_model_.isEmpty() && !transcribe_dir_.isEmpty();
  }

  // track < 0 mixes all tracks. language is a Whisper code or "auto".
  // diarize also labels who speaks each caption.
  Q_INVOKABLE bool start(const QUrl& source, const QString& modelPath,
                         int track, int trackCount, const QString& language,
                         bool translate, bool diarize = false);
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void refreshModels();

 signals:
  void modelsChanged();
  void stateChanged();

 private:
  void Work(const QString& source, const QString& model_path, int track,
            int track_count, const physicscut::SttOptions& options,
            bool diarize);
  void Post(const QString& status, double progress);
  void Finish(std::optional<std::vector<physicscut::Caption>> result,
              QString error, int speakers = 0);
  // Decoded 16 kHz PCM; nullopt with *error empty when canceled.
  std::optional<std::vector<float>> ReadAudio(const QString& source, int track,
                                              int track_count, QString* error);
  // Labels captions with speakers; returns how many, 0 with *error on failure.
  int Diarize(const std::vector<float>& pcm,
              std::vector<physicscut::Caption>& captions, QString* error);

  CaptionList captions_;
  QVariantList models_;
  QString models_dir_;
  QString vad_model_;
  QString diar_model_;
  QString transcribe_dir_;
  bool busy_ = false;
  QString status_;
  double progress_ = 0;
  QString error_;
  std::atomic<bool> abort_ = false;
  // Touched only by the worker while busy_.
  std::unique_ptr<physicscut::SttModel> model_;
  std::string model_path_;
  std::unique_ptr<physicscut::Diarizer> diarizer_;
  // Last member: joins first on destruction, before what it uses goes away.
  std::jthread worker_;
};
