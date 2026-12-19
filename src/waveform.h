#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QByteArray>
#include <QColor>
#include <QElapsedTimer>
#include <QProcess>
#include <QQuickPaintedItem>
#include <QUrl>

#include "peaks.h"

// Peak waveform of one audio track: `duration` ms from `viewStart` fill the
// width, so a zoomed timeline only paints what it shows.
// Decodes in the background with ffmpeg and keeps only 10 ms peaks.
class Waveform : public QQuickPaintedItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
  // track < 0 mixes all trackCount tracks; a track past the last shows the
  // last. trackCount 0 means the video has no sound.
  Q_PROPERTY(int track READ track WRITE setTrack NOTIFY trackChanged)
  Q_PROPERTY(
      int trackCount READ trackCount WRITE setTrackCount NOTIFY trackChanged)
  Q_PROPERTY(
      qreal duration READ duration WRITE setDuration NOTIFY durationChanged)
  Q_PROPERTY(
      qreal viewStart READ viewStart WRITE setViewStart NOTIFY durationChanged)
  Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
  // Columns left of `playhead` (ms) draw in playedColor.
  Q_PROPERTY(
      qreal playhead READ playhead WRITE setPlayhead NOTIFY playheadChanged)
  Q_PROPERTY(QColor playedColor READ playedColor WRITE setPlayedColor NOTIFY
                 colorChanged)
  Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)

 public:
  explicit Waveform(QQuickItem* parent = nullptr);
  Waveform(const Waveform&) = delete;
  Waveform& operator=(const Waveform&) = delete;
  Waveform(Waveform&&) = delete;
  Waveform& operator=(Waveform&&) = delete;
  ~Waveform() override;

  [[nodiscard]] QUrl source() const { return source_; }
  void setSource(const QUrl& source);
  [[nodiscard]] int track() const { return track_; }
  void setTrack(int track);
  [[nodiscard]] int trackCount() const { return track_count_; }
  void setTrackCount(int count);
  [[nodiscard]] qreal duration() const { return duration_; }
  void setDuration(qreal ms);
  [[nodiscard]] qreal viewStart() const { return view_start_; }
  void setViewStart(qreal ms);
  [[nodiscard]] QColor color() const { return color_; }
  void setColor(const QColor& color);
  [[nodiscard]] qreal playhead() const { return playhead_; }
  void setPlayhead(qreal ms);
  [[nodiscard]] QColor playedColor() const { return played_color_; }
  void setPlayedColor(const QColor& color);
  [[nodiscard]] bool loading() const {
    return proc_.state() != QProcess::NotRunning;
  }

  void paint(QPainter* painter) override;

 signals:
  void sourceChanged();
  void trackChanged();
  void durationChanged();
  void colorChanged();
  void playheadChanged();
  void loadingChanged();

 private:
  void ScheduleRestart();
  void Restart();
  void OnData();

  QUrl source_;
  int track_ = 0;
  int track_count_ = 1;
  qreal duration_ = 0;
  qreal view_start_ = 0;
  QColor color_ = Qt::gray;
  QColor played_color_ = Qt::gray;
  qreal playhead_ = 0;
  QProcess proc_;
  QByteArray carry_;  // bytes of a float split across reads
  physicscut::PeakBuilder peaks_;
  QElapsedTimer last_paint_;
  bool restart_pending_ = false;
};
