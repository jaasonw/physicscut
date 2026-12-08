#include "timeline.h"

#include <QVariantMap>
#include <algorithm>

using physicscut::Edge;

void Timeline::setDuration(qint64 ms) {
  if (ms == edit_.duration() && edit_.sources().size() <= 1) return;
  open({}, ms, -1);
}

void Timeline::open(const QUrl& url, qint64 duration, int audioTracks) {
  edit_.Reset(duration);
  sources_.clear();
  if (duration > 0)
    sources_.push_back({.url = url, .audio_tracks = audioTracks});
  emit changed();
}

int Timeline::addSource(const QUrl& url, qint64 duration, int audioTracks,
                        qint64 t) {
  const auto source = edit_.AddSource(duration, t);
  if (!source) return -1;
  sources_.push_back({.url = url, .audio_tracks = audioTracks});
  Notify(true, true);
  return *source;
}

QUrl Timeline::SourceUrl(int source) const {
  return source >= 0 && static_cast<std::size_t>(source) < sources_.size()
             ? sources_[static_cast<std::size_t>(source)].url
             : QUrl();
}

int Timeline::SourceTracks(int source) const {
  return source >= 0 && static_cast<std::size_t>(source) < sources_.size()
             ? sources_[static_cast<std::size_t>(source)].audio_tracks
             : -1;
}

QVariantList Timeline::clips() const {
  QVariantList out;
  const auto& clips = edit_.clips();
  const auto& placed = edit_.placed();
  out.reserve(static_cast<qsizetype>(clips.size()));
  for (std::size_t i = 0; i < clips.size(); ++i) {
    // int64_t is long on Linux, which QVariant has no constructor for.
    out.append(QVariantMap{{"start", qlonglong{placed[i].start}},
                           {"end", qlonglong{placed[i].end}},
                           {"origin", qlonglong{placed[i].origin}},
                           {"source", clips[i].source},
                           {"in", qlonglong{clips[i].in}},
                           {"out", qlonglong{clips[i].out}}});
  }
  return out;
}

QVariantList Timeline::runs() const {
  QVariantList out;
  const auto& placed = edit_.placed();
  for (std::size_t i = 0; i < placed.size(); ++i) {
    if (i > 0 && edit_.Continues(i - 1)) continue;
    std::size_t last = i;
    while (edit_.Continues(last)) ++last;
    const auto source = static_cast<std::size_t>(placed[i].source);
    out.append(QVariantMap{
        {"source", placed[i].source},
        {"origin", qlonglong{placed[i].origin}},
        {"end", qlonglong{placed[i].origin + edit_.sources()[source]}},
        {"first", static_cast<int>(i)},
        {"last", static_cast<int>(last)}});
  }
  return out;
}

QVariantList Timeline::sources() const {
  QVariantList out;
  for (std::size_t i = 0; i < sources_.size(); ++i) {
    out.append(QVariantMap{{"url", sources_[i].url},
                           {"duration", qlonglong{edit_.sources()[i]}},
                           {"audioTracks", sources_[i].audio_tracks}});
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

QVariant Timeline::locate(qint64 t) const {
  const auto r = edit_.RunAt(t);
  if (!r) return {};
  const physicscut::Placed& p = edit_.placed()[*r];
  const physicscut::Ms length =
      edit_.sources()[static_cast<std::size_t>(p.source)];
  return QVariantMap{
      {"source", p.source},
      {"ms", qlonglong{std::clamp<physicscut::Ms>(t - p.origin, 0, length)}},
      {"origin", qlonglong{p.origin}}};
}

qint64 Timeline::trackOf(int source, qint64 ms) const {
  return edit_.TrackOf(source, ms).value_or(-1);
}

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

bool Timeline::move(int from, int to) {
  return from >= 0 && to >= 0 &&
         Notify(edit_.Move(static_cast<std::size_t>(from),
                           static_cast<std::size_t>(to)),
                true);
}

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
