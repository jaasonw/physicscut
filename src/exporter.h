#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QTemporaryFile>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <deque>
#include <memory>
#include <thread>
#include <vector>

#include "caption_list.h"
#include "edit.h"
#include "export_plan.h"
#include "timeline.h"

// Runs ffprobe for keyframes and ffmpeg for the cut, both async.
class Exporter : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
  Q_PROPERTY(QString error READ error NOTIFY stateChanged)
  Q_PROPERTY(bool keyframesReady READ keyframesReady NOTIFY stateChanged)
  Q_PROPERTY(QVariantList keyframes READ keyframes NOTIFY stateChanged)
  Q_PROPERTY(QVariantList encoders READ encoders NOTIFY encodersChanged)
  Q_PROPERTY(bool encodersReady READ encodersReady NOTIFY encodersChanged)

 public:
  explicit Exporter(QObject* parent = nullptr);
  Exporter(const Exporter&) = delete;
  Exporter& operator=(const Exporter&) = delete;
  Exporter(Exporter&&) = delete;
  Exporter& operator=(Exporter&&) = delete;
  ~Exporter() override;

  [[nodiscard]] bool busy() const {
    return run_.state() != QProcess::NotRunning || !jobs_.empty() || replacing_;
  }
  [[nodiscard]] double progress() const { return progress_; }
  [[nodiscard]] QString error() const { return error_; }
  [[nodiscard]] bool keyframesReady() const { return probed_; }
  [[nodiscard]] QVariantList keyframes() const;
  [[nodiscard]] QVariantList encoders() const;
  [[nodiscard]] bool encodersReady() const { return encoders_ready_; }

  // Reads keyframe times of `source` in the background.
  Q_INVOKABLE void probe(const QUrl& source);
  // How far lossless export moves clip starts back, in ms.
  Q_INVOKABLE [[nodiscard]] qint64 maxSnap(Timeline* timeline) const;
  // Previous (direction < 0) or next (direction > 0) keyframe from `pos` (ms).
  Q_INVOKABLE [[nodiscard]] qint64 stepKeyframe(qint64 pos,
                                                int direction) const;
  // options: lossless, encoder, audioTracks, audioTrack (-2 none, -1 all,
  // >= 0 single), rotation (0/90/180/270), scaleHeight (0 original),
  // quality (0 high, 1 medium, 2 low), separate (one file per clip),
  // overwrite (replace source safely), and caption outputs soft, burn,
  // srt, vtt, names.
  Q_INVOKABLE bool start(const QUrl& source, const QUrl& output,
                         Timeline* timeline, CaptionList* captions,
                         const QVariantMap& options);
  Q_INVOKABLE void cancel();

 signals:
  void stateChanged();
  void progressChanged();
  void encodersChanged();
  void aboutToOverwrite();
  void finished(bool ok, const QUrl& output);

 private:
  struct Job {
    QString output;
    std::vector<physicscut::Range> clips;
    std::vector<physicscut::Range> out_clips;
    std::vector<physicscut::Caption> captions;
    physicscut::Ms duration = 0;
  };

  bool QueueJobs(const QString& base_output,
                 const std::vector<physicscut::Range>& clips,
                 CaptionList* captions, bool separate);
  bool PrepareSubtitles(physicscut::Subtitles& subs);
  [[nodiscard]] std::vector<physicscut::Caption> PlainCaptions() const;
  void StartNextJob();
  void FinishOverwrite(int attempts_left);
  void Fail(const QString& message);
  void OnRunFinished(int code, QProcess::ExitStatus status);
  void WriteSidecars();

  QProcess probe_;
  QProcess run_;
  std::vector<physicscut::Ms> keyframes_;
  std::unique_ptr<QTemporaryFile> script_;
  std::unique_ptr<QTemporaryFile> subs_;
  std::unique_ptr<QTemporaryFile> burn_subs_;
  std::deque<Job> jobs_;
  QString ffmpeg_;
  QString src_;
  QString first_output_;
  QString encoder_;
  bool lossless_ = true;
  bool soft_ = false;
  bool burn_ = false;
  bool overwrite_ = false;
  bool replacing_ = false;
  int audio_tracks_ = 0;
  int audio_track_ = -1;
  int rotation_ = 0;
  int source_rotation_ = 0;
  int scale_height_ = 0;
  int quality_ = 0;
  std::vector<physicscut::Caption> captions_;  // active job's output timeline
  std::vector<std::string> speaker_names_;
  bool include_names_ = false;
  bool sidecar_srt_ = false;
  bool sidecar_vtt_ = false;
  QByteArray stderr_tail_;
  QString output_;
  QString error_;
  physicscut::Ms total_ = 0;
  physicscut::Ms done_ms_ = 0;
  physicscut::Ms active_ms_ = 0;
  double progress_ = 0;
  bool canceled_ = false;
  bool probed_ = false;
  std::vector<physicscut::Encoder> encoders_;
  bool encoders_ready_ = false;
  std::atomic<bool> cancel_encoder_probe_ = false;
  // Last member: joins before this object's state is destroyed.
  std::jthread encoder_probe_;
};
