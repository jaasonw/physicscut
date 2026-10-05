#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QTemporaryFile>
#include <QUrl>
#include <QVariantList>
#include <memory>
#include <vector>

#include "edit.h"
#include "timeline.h"

// Runs ffprobe for keyframes and ffmpeg for the cut, both async.
class Exporter : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
  Q_PROPERTY(QString error READ error NOTIFY stateChanged)
  Q_PROPERTY(bool keyframesReady READ keyframesReady NOTIFY stateChanged)
  Q_PROPERTY(QVariantList encoders READ encoders CONSTANT)

 public:
  explicit Exporter(QObject* parent = nullptr);

  [[nodiscard]] bool busy() const {
    return run_.state() != QProcess::NotRunning;
  }
  [[nodiscard]] double progress() const { return progress_; }
  [[nodiscard]] QString error() const { return error_; }
  [[nodiscard]] bool keyframesReady() const { return !keyframes_.empty(); }
  [[nodiscard]] static QVariantList encoders();

  // Reads keyframe times of `source` in the background.
  Q_INVOKABLE void probe(const QUrl& source);
  // How far lossless export moves clip starts back, in ms.
  Q_INVOKABLE [[nodiscard]] qint64 maxSnap(Timeline* timeline) const;
  Q_INVOKABLE bool start(const QUrl& source, const QUrl& output,
                         Timeline* timeline, bool lossless,
                         const QString& encoder, int audioTracks);
  Q_INVOKABLE void cancel();

 signals:
  void stateChanged();
  void progressChanged();
  void finished(bool ok, const QUrl& output);

 private:
  void Fail(const QString& message);
  void OnRunFinished(int code, QProcess::ExitStatus status);

  QProcess probe_;
  QProcess run_;
  std::vector<pbsub::Ms> keyframes_;
  std::unique_ptr<QTemporaryFile> script_;
  QByteArray stderr_tail_;
  QString output_;
  QString error_;
  pbsub::Ms total_ = 0;
  double progress_ = 0;
  bool canceled_ = false;
};
