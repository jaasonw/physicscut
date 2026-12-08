#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <vector>

#include "edit.h"

// QML face of Edit: the loaded videos and the clips cut from them. Times are
// track milliseconds (see Edit) unless named otherwise.
class Timeline : public QObject {
  Q_OBJECT
  QML_ELEMENT
  // Writing it loads one unnamed video of that length (tests).
  Q_PROPERTY(qint64 duration READ duration WRITE setDuration NOTIFY changed)
  // Each clip as {start, end, origin, source, in, out}, in play order.
  Q_PROPERTY(QVariantList clips READ clips NOTIFY changed)
  // Each run of footage as {source, origin, end, first, last}: one video laid
  // out whole under clips first..last.
  Q_PROPERTY(QVariantList runs READ runs NOTIFY changed)
  // Each loaded video as {url, duration, audioTracks}, by source index.
  Q_PROPERTY(QVariantList sources READ sources NOTIFY changed)
  Q_PROPERTY(qint64 keptDuration READ keptDuration NOTIFY changed)
  Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
  Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)

 public:
  using QObject::QObject;

  [[nodiscard]] qint64 duration() const { return edit_.duration(); }
  void setDuration(qint64 ms);
  [[nodiscard]] QVariantList clips() const;
  [[nodiscard]] QVariantList runs() const;
  [[nodiscard]] QVariantList sources() const;
  [[nodiscard]] qint64 keptDuration() const { return edit_.KeptDuration(); }
  [[nodiscard]] bool canUndo() const { return edit_.CanUndo(); }
  [[nodiscard]] bool canRedo() const { return edit_.CanRedo(); }
  [[nodiscard]] const physicscut::Edit& edit() const { return edit_; }
  [[nodiscard]] QUrl SourceUrl(int source) const;
  // Audio track count of a video, -1 when not known.
  [[nodiscard]] int SourceTracks(int source) const;

  // A freshly opened video: one clip spanning all of it, and no history.
  Q_INVOKABLE void open(const QUrl& url, qint64 duration, int audioTracks);
  // Adds a video after the clip under t, as an undoable edit. Its index.
  Q_INVOKABLE int addSource(const QUrl& url, qint64 duration, int audioTracks,
                            qint64 t);

  // -1 when t falls in a cut.
  Q_INVOKABLE [[nodiscard]] int clipAt(qint64 t) const;
  Q_INVOKABLE [[nodiscard]] qint64 nextPlayable(qint64 t) const;
  Q_INVOKABLE [[nodiscard]] qint64 edgeBefore(qint64 t) const;
  Q_INVOKABLE [[nodiscard]] qint64 edgeAfter(qint64 t) const;
  // {source, ms, origin}: which video shows at t and where in it; null when
  // nothing is loaded.
  Q_INVOKABLE [[nodiscard]] QVariant locate(qint64 t) const;
  // Track time of ms in video source, -1 when no clip uses that video.
  Q_INVOKABLE [[nodiscard]] qint64 trackOf(int source, qint64 ms) const;

  Q_INVOKABLE bool split(qint64 t);
  Q_INVOKABLE bool trim(int i, bool start, qint64 t, bool record);
  Q_INVOKABLE bool remove(int i);
  Q_INVOKABLE bool fillGap(qint64 t);
  Q_INVOKABLE bool move(int from, int to);
  Q_INVOKABLE bool undo();
  Q_INVOKABLE bool redo();
  void DropRedo();

 signals:
  void changed();
  // An edit left an undo step (see History).
  void recorded();

 private:
  struct Source {
    QUrl url;
    int audio_tracks = -1;
  };

  bool Notify(bool did, bool record = false);

  physicscut::Edit edit_;
  std::vector<Source> sources_;
};
