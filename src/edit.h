#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace physicscut {

using Ms = std::int64_t;

struct Range {
  Ms start;
  Ms end;
  bool operator==(const Range&) const = default;
};

enum class Edge : std::uint8_t { kStart, kEnd };

// A stretch [in, out) of one loaded video.
struct Clip {
  int source = 0;
  Ms in = 0;
  Ms out = 0;
  bool operator==(const Clip&) const = default;
};

// Where a clip sits on the track: [start, end), with its video's start at
// origin.
struct Placed {
  Ms start;
  Ms end;
  Ms origin;
  int source;
};

// What gets exported: clips from one or more videos, played in order.
//
// The track is a map of the footage, as in omacut: each video laid out whole,
// and each clip over its own footage in it. A clip that picks up later in the
// video of the one before shares its stretch of track (a "run"); any other
// clip starts its video over after the run before. So a cut leaves its footage
// on the track between clips, and a trim moves no other clip. With one video
// and no reordering, track time is source time.
//
// Track times are what the timeline, playhead and every "t" below use.
class Edit {
 public:
  static constexpr Ms kMinClip = 100;
  static constexpr std::size_t kMaxUndo = 200;

  explicit Edit(Ms duration = 0);
  // One video of `duration`, kept whole, no history.
  void Reset(Ms duration);

  [[nodiscard]] const std::vector<Ms>& sources() const { return sources_; }
  [[nodiscard]] const std::vector<Clip>& clips() const { return clips_; }
  [[nodiscard]] const std::vector<Placed>& placed() const { return placed_; }
  // Track spans of the clips, in play order.
  [[nodiscard]] std::vector<Range> Spans() const;
  // Track length: the end of the last run's video.
  [[nodiscard]] Ms duration() const;
  [[nodiscard]] Ms KeptDuration() const;
  [[nodiscard]] std::optional<std::size_t> ClipAt(Ms t) const;
  // t itself when kept, else the start of the next clip, else duration.
  [[nodiscard]] Ms NextPlayable(Ms t) const;
  [[nodiscard]] Ms EdgeBefore(Ms t) const;
  [[nodiscard]] Ms EdgeAfter(Ms t) const;
  // Track time to time in the exported video; nullopt when t is cut.
  [[nodiscard]] std::optional<Ms> ToOutput(Ms t) const;
  // Index into placed() of the first clip of the run showing t, if any.
  [[nodiscard]] std::optional<std::size_t> RunAt(Ms t) const;
  // Track time of source time `ms` in video `source`: in the first run of it
  // that keeps ms, else the first run of it. nullopt when no clip uses it.
  [[nodiscard]] std::optional<Ms> TrackOf(int source, Ms ms) const;
  // Whether clip i + 1 picks up where clip i leaves off (same run).
  [[nodiscard]] bool Continues(std::size_t i) const;

  // Mutators return false and change nothing when the edit is a no-op.
  [[nodiscard]] bool Split(Ms t);
  // record=false lets a drag gesture share one undo step.
  [[nodiscard]] bool Trim(std::size_t i, Edge edge, Ms t, bool record = true);
  // Refuses to remove the last clip: the edit would have no footage left.
  [[nodiscard]] bool Remove(std::size_t i);
  // Keeps the cut footage around t, merging it with the clips it touches,
  // or joins two touching clips at a seam.
  [[nodiscard]] bool FillGap(Ms t);
  // Moves clip `from` to play position `to`.
  [[nodiscard]] bool Move(std::size_t from, std::size_t to);
  // Adds a video of `duration` as a whole clip after the clip under t (at
  // the end past the last). Returns its source index.
  [[nodiscard]] std::optional<int> AddSource(Ms duration, Ms t);
  [[nodiscard]] bool Undo();
  [[nodiscard]] bool Redo();
  [[nodiscard]] bool CanUndo() const { return !undo_.empty(); }
  [[nodiscard]] bool CanRedo() const { return !redo_.empty(); }
  void ClearRedo() { redo_.clear(); }

 private:
  void Commit(std::vector<Clip> next, bool record = true);
  void Layout();

  std::vector<Ms> sources_;
  std::vector<Clip> clips_;
  std::vector<Placed> placed_;
  std::vector<std::vector<Clip>> undo_;
  std::vector<std::vector<Clip>> redo_;
};

// Whether b carries on from a in the same video (shares its run).
[[nodiscard]] inline bool Continues(const Clip& a, const Clip& b) {
  return a.source == b.source && b.in >= a.out;
}

// Neighbours that touch in the same video, merged: what an export cuts.
[[nodiscard]] std::vector<Clip> MergeTouching(const std::vector<Clip>& clips);

}  // namespace physicscut
