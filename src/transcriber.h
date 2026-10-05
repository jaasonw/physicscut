#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <atomic>
#include <memory>
#include <thread>

#include "caption_list.h"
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

  // track < 0 mixes all tracks. language is a Whisper code or "auto".
  Q_INVOKABLE bool start(const QUrl& source, const QString& modelPath,
                         int track, int trackCount, const QString& language,
                         bool translate);
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void refreshModels();

 signals:
  void modelsChanged();
  void stateChanged();

 private:
  void Work(const QString& source, const QString& model_path, int track,
            int track_count, const pbsub::SttOptions& options);
  void Post(const QString& status, double progress);

  CaptionList captions_;
  QVariantList models_;
  QString models_dir_;
  QString vad_model_;
  bool busy_ = false;
  QString status_;
  double progress_ = 0;
  QString error_;
  std::atomic<bool> abort_ = false;
  // Touched only by the worker while busy_.
  std::unique_ptr<pbsub::SttModel> model_;
  std::string model_path_;
  // Last member: joins first on destruction, before what it uses goes away.
  std::jthread worker_;
};
