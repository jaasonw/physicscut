#include "waveform.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QLineF>
#include <QPainter>
#include <QPen>
#include <QProcess>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <span>
#include <vector>

#include "captions.h"
#include "peaks.h"
#include "tool_path.h"

namespace {

constexpr int kSampleRate = 16'000;  // what AudioDecodeArgs produces
constexpr int kBinMs = 10;
constexpr int kRepaintMs = 150;
// Finished decodes kept for reuse once no Waveform shows them (an hour of
// peaks is ~1.4 MB).
constexpr std::size_t kKeepFinished = 16;

}  // namespace

// One ffmpeg decode into peaks, shared by every Waveform of the same file,
// track and track count.
class PeakSource : public QObject {
  Q_OBJECT

 public:
  PeakSource(const QString& ffmpeg, const QStringList& args)
      : peaks_(kSampleRate * kBinMs / 1000) {
    connect(&proc_, &QProcess::readyReadStandardOutput, this,
            &PeakSource::OnData);
    connect(&proc_, &QProcess::finished, this, [this] {
      OnData();
      peaks_.Finish();
      done_ = true;
      emit changed();
    });
    last_emit_.start();
    proc_.start(ffmpeg, args);
  }
  PeakSource(const PeakSource&) = delete;
  PeakSource& operator=(const PeakSource&) = delete;
  PeakSource(PeakSource&&) = delete;
  PeakSource& operator=(PeakSource&&) = delete;
  ~PeakSource() override {
    proc_.disconnect(this);
    proc_.kill();
    proc_.waitForFinished();
  }

  [[nodiscard]] const physicscut::PeakBuilder& peaks() const { return peaks_; }
  [[nodiscard]] bool done() const { return done_; }

 signals:
  void changed();

 private:
  void OnData() {
    carry_ += proc_.readAllStandardOutput();
    const auto n = static_cast<std::size_t>(carry_.size()) / sizeof(float);
    if (n == 0) return;
    std::vector<float> samples(n);
    std::memcpy(samples.data(), carry_.constData(), n * sizeof(float));
    carry_.remove(
        0, static_cast<qsizetype>(n) * static_cast<qsizetype>(sizeof(float)));
    peaks_.Add(samples);
    if (last_emit_.elapsed() > kRepaintMs) {
      last_emit_.restart();
      emit changed();
    }
  }

  QProcess proc_;
  QByteArray carry_;  // bytes of a float split across reads
  physicscut::PeakBuilder peaks_;
  QElapsedTimer last_emit_;
  bool done_ = false;
};

namespace {

// Main thread only, like every Waveform.
std::map<QString, std::shared_ptr<PeakSource>>& Sources() {
  static std::map<QString, std::shared_ptr<PeakSource>> sources;
  return sources;
}

std::shared_ptr<PeakSource> Acquire(const QString& key, const QString& ffmpeg,
                                    const QStringList& args) {
  auto& sources = Sources();
  auto& slot = sources[key];
  if (!slot) slot = std::make_shared<PeakSource>(ffmpeg, args);
  return slot;
}

// Drops a decode nobody shows: unfinished ones stop, finished ones stay for
// reuse until there are too many.
void Prune() {
  auto& sources = Sources();
  std::erase_if(sources, [](const auto& entry) {
    return entry.second.use_count() == 1 && !entry.second->done();
  });
  std::size_t idle = 0;
  for (const auto& entry : sources) {
    if (entry.second.use_count() == 1) ++idle;
  }
  for (auto it = sources.begin();
       it != sources.end() && idle > kKeepFinished;) {
    if (it->second.use_count() == 1) {
      it = sources.erase(it);
      --idle;
    } else {
      ++it;
    }
  }
}

}  // namespace

Waveform::Waveform(QQuickItem* parent) : QQuickPaintedItem(parent) {}

Waveform::~Waveform() {
  disconnect(peaks_changed_);
  peaks_.reset();
  Prune();
}

void Waveform::setSource(const QUrl& source) {
  if (source == source_) return;
  source_ = source;
  emit sourceChanged();
  ScheduleRestart();
}

void Waveform::setTrack(int track) {
  if (track == track_) return;
  track_ = track;
  emit trackChanged();
  ScheduleRestart();
}

void Waveform::setTrackCount(int count) {
  if (count == track_count_) return;
  track_count_ = count;
  emit trackChanged();
  ScheduleRestart();
}

void Waveform::setDuration(qreal ms) {
  if (ms == duration_) return;
  duration_ = ms;
  emit durationChanged();
  update();
}

void Waveform::setViewStart(qreal ms) {
  if (ms == view_start_) return;
  view_start_ = ms;
  emit durationChanged();
  update();
}

void Waveform::setColor(const QColor& color) {
  if (color == color_) return;
  color_ = color;
  emit colorChanged();
  update();
}

void Waveform::setPlayhead(qreal ms) {
  if (ms == playhead_) return;
  // Only repaint when the played edge crosses into another pixel column.
  const qreal px = duration_ > 0 ? width() / duration_ : 0;
  const bool moved_column = static_cast<int>((ms - view_start_) * px) !=
                            static_cast<int>((playhead_ - view_start_) * px);
  playhead_ = ms;
  emit playheadChanged();
  if (moved_column) update();
}

void Waveform::setPlayedColor(const QColor& color) {
  if (color == played_color_) return;
  played_color_ = color;
  emit colorChanged();
  update();
}

// Source and track usually change together on open; decode once for both.
void Waveform::ScheduleRestart() {
  if (restart_pending_) return;
  restart_pending_ = true;
  QTimer::singleShot(0, this, [this] {
    restart_pending_ = false;
    Restart();
  });
}

void Waveform::Restart() {
  disconnect(peaks_changed_);
  peaks_.reset();
  Prune();
  update();
  const QString ffmpeg = physicscut::FindTool("ffmpeg");
  if (!source_.isLocalFile() || ffmpeg.isEmpty() || track_count_ == 0) return;
  const int count = std::max(1, track_count_);
  const int track =
      track_ < 0 && count > 1 ? -1 : std::clamp(track_, 0, count - 1);
  const QString path = source_.toLocalFile();
  QStringList args;
  for (const std::string& a :
       physicscut::AudioDecodeArgs(path.toStdString(), track, count)) {
    args.append(QString::fromStdString(a));
  }
  peaks_ = Acquire(QString("%1|%2|%3").arg(path).arg(track).arg(count), ffmpeg,
                   args);
  peaks_changed_ =
      connect(peaks_.get(), &PeakSource::changed, this, [this] { update(); });
}

void Waveform::paint(QPainter* painter) {
  if (!peaks_ || peaks_->peaks().peaks().empty() || duration_ <= 0 ||
      width() < 1) {
    return;
  }
  const physicscut::PeakBuilder& peaks = peaks_->peaks();
  // Scale to the loudest peak so quiet tracks still read.
  const float scale = 1.0F / std::max(peaks.loudest(), 0.05F);
  const qreal mid = height() / 2;
  const qreal ms_per_px = duration_ / width();
  std::vector<QLineF> lines;
  lines.reserve(static_cast<std::size_t>(width()));
  const auto played_px = static_cast<int>(std::clamp(
      std::floor((playhead_ - view_start_) / ms_per_px), -1.0, width() + 1));
  std::size_t played_lines = 0;
  for (int x = 0; x < static_cast<int>(width()); ++x) {
    if (x == played_px) played_lines = lines.size();
    // A view can start before the audio does (a later video on the track).
    const qreal t = view_start_ + (x * ms_per_px);
    if (t < 0) continue;
    const auto from = static_cast<std::size_t>(t / kBinMs);
    const auto to =
        std::max(from + 1, static_cast<std::size_t>((t + ms_per_px) / kBinMs));
    const qreal h = std::min(1.0F, peaks.MaxIn(from, to) * scale) * mid;
    if (h >= 0.5) lines.emplace_back(x + 0.5, mid - h, x + 0.5, mid + h);
  }
  if (played_px >= static_cast<int>(width())) played_lines = lines.size();
  painter->setPen(QPen(played_color_, 1));
  painter->drawLines(lines.data(), static_cast<int>(played_lines));
  painter->setPen(QPen(color_, 1));
  const auto rest = std::span(lines).subspan(played_lines);
  painter->drawLines(rest.data(), static_cast<int>(rest.size()));
}

#include "waveform.moc"
