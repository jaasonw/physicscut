#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QPointer>
#include <cstdint>
#include <vector>

#include "caption_list.h"
#include "timeline.h"

// One undo/redo order across cuts and caption edits: each model keeps its own
// snapshots, this remembers which one moved last.
class History : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(Timeline* timeline READ timeline WRITE setTimeline NOTIFY changed)
  Q_PROPERTY(
      CaptionList* captions READ captions WRITE setCaptions NOTIFY changed)
  Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
  Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)

 public:
  using QObject::QObject;

  [[nodiscard]] Timeline* timeline() const { return timeline_; }
  void setTimeline(Timeline* timeline);
  [[nodiscard]] CaptionList* captions() const { return captions_; }
  void setCaptions(CaptionList* captions);
  [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
  [[nodiscard]] bool canRedo() const { return !redo_.empty(); }

  Q_INVOKABLE bool undo();
  Q_INVOKABLE bool redo();
  // Forgets the order (a new file); the models clear their own snapshots.
  Q_INVOKABLE void clear();

 signals:
  void changed();

 private:
  enum class Kind : std::uint8_t { kTimeline, kCaptions };

  void OnRecorded(Kind kind);
  bool Step(Kind kind, bool undo);

  QPointer<Timeline> timeline_;
  QPointer<CaptionList> captions_;
  std::vector<Kind> undo_;
  std::vector<Kind> redo_;
};
