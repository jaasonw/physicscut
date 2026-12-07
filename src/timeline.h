#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QVariantList>

#include "edit.h"

// QML face of Edit. Times are milliseconds, matching MediaPlayer.
class Timeline : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(qint64 duration READ duration WRITE setDuration NOTIFY changed)
  Q_PROPERTY(QVariantList clips READ clips NOTIFY changed)
  Q_PROPERTY(qint64 keptDuration READ keptDuration NOTIFY changed)
  Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
  Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)

 public:
  using QObject::QObject;

  [[nodiscard]] qint64 duration() const { return edit_.duration(); }
  void setDuration(qint64 ms);
  [[nodiscard]] QVariantList clips() const;
  [[nodiscard]] qint64 keptDuration() const { return edit_.KeptDuration(); }
  [[nodiscard]] bool canUndo() const { return edit_.CanUndo(); }
  [[nodiscard]] bool canRedo() const { return edit_.CanRedo(); }
  [[nodiscard]] const physicscut::Edit& edit() const { return edit_; }

  // -1 when t falls in a cut.
  Q_INVOKABLE [[nodiscard]] int clipAt(qint64 t) const;
  Q_INVOKABLE [[nodiscard]] qint64 nextPlayable(qint64 t) const;
  Q_INVOKABLE [[nodiscard]] qint64 edgeBefore(qint64 t) const;
  Q_INVOKABLE [[nodiscard]] qint64 edgeAfter(qint64 t) const;

  Q_INVOKABLE bool split(qint64 t);
  Q_INVOKABLE bool trim(int i, bool start, qint64 t, bool record);
  Q_INVOKABLE bool remove(int i);
  Q_INVOKABLE bool fillGap(qint64 t);
  Q_INVOKABLE bool undo();
  Q_INVOKABLE bool redo();
  void DropRedo();

 signals:
  void changed();
  // An edit left an undo step (see History).
  void recorded();

 private:
  bool Notify(bool did, bool record = false);

  physicscut::Edit edit_;
};
