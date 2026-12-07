#include "timeline.h"

#include <QVariantMap>

using physicscut::Edge;

void Timeline::setDuration(qint64 ms) {
  if (ms == edit_.duration()) return;
  edit_.Reset(ms);
  emit changed();
}

QVariantList Timeline::clips() const {
  QVariantList out;
  out.reserve(static_cast<qsizetype>(edit_.clips().size()));
  for (const physicscut::Range& r : edit_.clips()) {
    // int64_t is long on Linux, which QVariant has no constructor for.
    out.append(
        QVariantMap{{"start", qlonglong{r.start}}, {"end", qlonglong{r.end}}});
  }
  return out;
}

int Timeline::clipAt(qint64 t) const {
  const auto i = edit_.ClipAt(t);
  return i ? static_cast<int>(*i) : -1;
}

qint64 Timeline::nextPlayable(qint64 t) const { return edit_.NextPlayable(t); }
qint64 Timeline::edgeBefore(qint64 t) const { return edit_.EdgeBefore(t); }
qint64 Timeline::edgeAfter(qint64 t) const { return edit_.EdgeAfter(t); }

bool Timeline::split(qint64 t) { return Notify(edit_.Split(t), true); }

bool Timeline::trim(int i, bool start, qint64 t, bool record) {
  return i >= 0 &&
         Notify(edit_.Trim(static_cast<std::size_t>(i),
                           start ? Edge::kStart : Edge::kEnd, t, record),
                record);
}

bool Timeline::remove(int i) {
  return i >= 0 && Notify(edit_.Remove(static_cast<std::size_t>(i)), true);
}

bool Timeline::fillGap(qint64 t) { return Notify(edit_.FillGap(t), true); }
bool Timeline::undo() { return Notify(edit_.Undo()); }
bool Timeline::redo() { return Notify(edit_.Redo()); }

void Timeline::DropRedo() {
  if (!edit_.CanRedo()) return;
  edit_.ClearRedo();
  emit changed();
}

bool Timeline::Notify(bool did, bool record) {
  if (!did) return false;
  emit changed();
  if (record) emit recorded();
  return true;
}
