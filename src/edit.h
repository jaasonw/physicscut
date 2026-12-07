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

// Sorted, non-overlapping keep-ranges over [0, duration]. Anything outside
// every clip is cut on export.
class Edit {
 public:
  static constexpr Ms kMinClip = 100;
  static constexpr std::size_t kMaxUndo = 200;

  explicit Edit(Ms duration = 0);
  void Reset(Ms duration);

  [[nodiscard]] Ms duration() const { return duration_; }
  [[nodiscard]] const std::vector<Range>& clips() const { return clips_; }
  [[nodiscard]] Ms KeptDuration() const;
  [[nodiscard]] std::optional<std::size_t> ClipAt(Ms t) const;
  // t itself when kept, else the start of the next clip, else duration.
  [[nodiscard]] Ms NextPlayable(Ms t) const;
  [[nodiscard]] Ms EdgeBefore(Ms t) const;
  [[nodiscard]] Ms EdgeAfter(Ms t) const;
  // Source time to time in the exported video; nullopt when t is cut.
  [[nodiscard]] std::optional<Ms> ToOutput(Ms t) const;

  // Mutators return false and change nothing when the edit is a no-op.
  [[nodiscard]] bool Split(Ms t);
  // record=false lets a drag gesture share one undo step.
  [[nodiscard]] bool Trim(std::size_t i, Edge edge, Ms t, bool record = true);
  [[nodiscard]] bool Remove(std::size_t i);
  // Keeps the gap around t, merging it with the clips it touches.
  [[nodiscard]] bool FillGap(Ms t);
  [[nodiscard]] bool Undo();
  [[nodiscard]] bool Redo();
  [[nodiscard]] bool CanUndo() const { return !undo_.empty(); }
  [[nodiscard]] bool CanRedo() const { return !redo_.empty(); }
  void ClearRedo() { redo_.clear(); }

 private:
  void Commit(std::vector<Range> next, bool record = true);

  Ms duration_ = 0;
  std::vector<Range> clips_;
  std::vector<std::vector<Range>> undo_;
  std::vector<std::vector<Range>> redo_;
};

}  // namespace physicscut
