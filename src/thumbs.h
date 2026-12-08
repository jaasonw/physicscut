#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QCache>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QQuickAsyncImageProvider>
#include <QThreadPool>
#include <QUrl>
#include <atomic>

// Filmstrip frames for the timeline, decoded by ffmpeg off the UI thread and
// cached, so a frame is extracted once however the clips are later cut or
// moved. QML asks by video key and source time in ms:
//   Image { source: "image://thumbs/" + Thumbs.key(url) + "/" + ms }
class ThumbProvider : public QQuickAsyncImageProvider {
 public:
  ThumbProvider();
  ThumbProvider(const ThumbProvider&) = delete;
  ThumbProvider& operator=(const ThumbProvider&) = delete;
  ThumbProvider(ThumbProvider&&) = delete;
  ThumbProvider& operator=(ThumbProvider&&) = delete;
  ~ThumbProvider() override;

  QQuickImageResponse* requestImageResponse(
      const QString& id, const QSize& requested_size) override;

  [[nodiscard]] QImage Cached(const QString& id) const;
  void Store(const QString& id, const QImage& image);
  // Set on the way out, to kill any ffmpeg still extracting.
  [[nodiscard]] const std::atomic<bool>& stopping() const { return stopping_; }

 private:
  mutable QMutex mutex_;
  QCache<QString, QImage> cache_;
  QThreadPool pool_;
  std::atomic<bool> stopping_ = false;
};

// Hands QML a short key per video file for thumbnail urls.
class Thumbs : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

 public:
  using QObject::QObject;
  // Stable for the life of the process; -1 for a non-file url.
  // QML calls singleton methods on the instance, so this cannot be static.
  // NOLINTNEXTLINE(readability-convert-member-functions-to-static)
  Q_INVOKABLE [[nodiscard]] int key(const QUrl& url) const {
    return KeyOf(url);
  }
  [[nodiscard]] static int KeyOf(const QUrl& url);
  // Local path behind a key, empty when unknown.
  [[nodiscard]] static QString PathOf(int key);
};
