#pragma once

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace physicscut {

// Snapshot undo/redo for a value type. Record before changing the value;
// Undo/Redo take the current value and hand back the one to restore.
template <typename T>
class UndoStack {
 public:
  static constexpr std::size_t kMax = 200;

  void Record(T before) {
    if (undo_.size() == kMax) undo_.erase(undo_.begin());
    undo_.push_back(std::move(before));
    redo_.clear();
  }

  [[nodiscard]] std::optional<T> Undo(T current) {
    return Swap(undo_, redo_, std::move(current));
  }
  [[nodiscard]] std::optional<T> Redo(T current) {
    return Swap(redo_, undo_, std::move(current));
  }

  void ClearRedo() { redo_.clear(); }
  void Clear() {
    undo_.clear();
    redo_.clear();
  }
  [[nodiscard]] bool CanUndo() const { return !undo_.empty(); }
  [[nodiscard]] bool CanRedo() const { return !redo_.empty(); }

 private:
  static std::optional<T> Swap(std::vector<T>& from, std::vector<T>& to,
                               T current) {
    if (from.empty()) return std::nullopt;
    T restored = std::move(from.back());
    from.pop_back();
    to.push_back(std::move(current));
    return restored;
  }

  std::vector<T> undo_;
  std::vector<T> redo_;
};

}  // namespace physicscut
