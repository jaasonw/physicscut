#include "thumbs.h"

#include <QElapsedTimer>
#include <QMutexLocker>
#include <QProcess>
#include <QQuickTextureFactory>
#include <QRunnable>
#include <QStringList>
#include <algorithm>
#include <utility>

#include "tool_path.h"

namespace {

constexpr int kDefaultHeight = 90;
// Decoded pixels in KB: a 90 px tall 16:9 frame is ~60 KB, so ~800 frames.
constexpr int kCacheKb = 48 * 1024;
constexpr int kPollMs = 50;
// A stalled file must not hold a worker forever.
constexpr int kTimeoutMs = 20'000;

QMutex& RegistryMutex() {
  static QMutex m;
  return m;
}
QStringList& Registry() {
  static QStringList paths;
  return paths;
}

// One frame at ms, scaled to height, or a null image.
QImage FrameAt(const QString& path, qint64 ms, int height,
               const std::atomic<bool>& cancel,
               const std::atomic<bool>& stopping) {
  const QString ffmpeg = physicscut::FindTool("ffmpeg");
  if (ffmpeg.isEmpty()) return {};
  QProcess proc;
  proc.start(ffmpeg, {"-v", "error", "-ss",
                      QString::number(static_cast<double>(ms) / 1000.0, 'f', 3),
                      "-i", path, "-an", "-sn", "-frames:v", "1", "-vf",
                      QString("scale=-2:%1").arg(height), "-f", "image2pipe",
                      // BMP: QtGui reads it without an image plugin, and the
                      // static build ships none.
                      "-c:v", "bmp", "pipe:1"});
  QElapsedTimer timer;
  timer.start();
  // Polls so a cancel kills ffmpeg instead of waiting it out.
  while (!proc.waitForFinished(kPollMs)) {
    if (proc.state() == QProcess::NotRunning) break;
    if (cancel || stopping || timer.elapsed() > kTimeoutMs) {
      proc.kill();
      proc.waitForFinished();
      return {};
    }
  }
  if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
    return {};
  }
  QImage img;
  img.loadFromData(proc.readAllStandardOutput(), "BMP");
  return img;
}

class ThumbResponse : public QQuickImageResponse, public QRunnable {
 public:
  ThumbResponse(ThumbProvider* provider, QString cache_id, QString path,
                qint64 ms, int height)
      : provider_(provider),
        cache_id_(std::move(cache_id)),
        path_(std::move(path)),
        ms_(ms),
        height_(height) {
    setAutoDelete(false);
  }

  [[nodiscard]] QQuickTextureFactory* textureFactory() const override {
    return QQuickTextureFactory::textureFactoryForImage(image_);
  }
  // The engine still waits for finished() before deleting it.
  void cancel() override { cancel_ = true; }

  void run() override {
    if (!cancel_ && !path_.isEmpty()) {
      image_ = FrameAt(path_, ms_, height_, cancel_, provider_->stopping());
      // Past the last frame ffmpeg gives nothing: show the one before.
      if (image_.isNull() && ms_ > 0 && !cancel_) {
        image_ = FrameAt(path_, std::max<qint64>(0, ms_ - 1000), height_,
                         cancel_, provider_->stopping());
      }
      if (!image_.isNull() && !cancel_) provider_->Store(cache_id_, image_);
    }
    emit finished();
  }

 private:
  ThumbProvider* provider_;
  QString cache_id_;
  QString path_;
  qint64 ms_;
  int height_;
  QImage image_;
  std::atomic<bool> cancel_ = false;
};

// A cache hit answers at once, without touching the pool.
class ReadyResponse : public QQuickImageResponse {
 public:
  explicit ReadyResponse(QImage image) : image_(std::move(image)) {
    QMetaObject::invokeMethod(this, &QQuickImageResponse::finished,
                              Qt::QueuedConnection);
  }
  [[nodiscard]] QQuickTextureFactory* textureFactory() const override {
    return QQuickTextureFactory::textureFactoryForImage(image_);
  }

 private:
  QImage image_;
};

}  // namespace

ThumbProvider::ThumbProvider() : cache_(kCacheKb) {
  // Each job is an ffmpeg process; a few at a time keeps the machine usable.
  pool_.setMaxThreadCount(3);
}

ThumbProvider::~ThumbProvider() {
  stopping_ = true;
  pool_.clear();
  pool_.waitForDone();
}

QImage ThumbProvider::Cached(const QString& id) const {
  const QMutexLocker lock(&mutex_);
  const QImage* image = cache_.object(id);
  return image != nullptr ? *image : QImage();
}

void ThumbProvider::Store(const QString& id, const QImage& image) {
  const QMutexLocker lock(&mutex_);
  cache_.insert(id, new QImage(image),
                std::max<qsizetype>(1, image.sizeInBytes() / 1024));
}

QQuickImageResponse* ThumbProvider::requestImageResponse(
    const QString& id, const QSize& requested_size) {
  // id is "<video key>/<ms>".
  const int key = id.section('/', 0, 0).toInt();
  const qint64 ms = id.section('/', 1, 1).toLongLong();
  const int height =
      requested_size.height() > 0 ? requested_size.height() : kDefaultHeight;
  const QString cache_id = id + '@' + QString::number(height);
  if (QImage hit = Cached(cache_id); !hit.isNull()) {
    return new ReadyResponse(std::move(hit));
  }
  auto* response =
      new ThumbResponse(this, cache_id, Thumbs::PathOf(key), ms, height);
  pool_.start(response);
  return response;
}

int Thumbs::KeyOf(const QUrl& url) {
  if (!url.isLocalFile()) return -1;
  const QString path = url.toLocalFile();
  const QMutexLocker lock(&RegistryMutex());
  QStringList& paths = Registry();
  auto i = paths.indexOf(path);
  if (i < 0) {
    i = paths.size();
    paths.append(path);
  }
  return static_cast<int>(i);
}

QString Thumbs::PathOf(int key) {
  const QMutexLocker lock(&RegistryMutex());
  const QStringList& paths = Registry();
  return key >= 0 && key < paths.size() ? paths.at(key) : QString();
}
