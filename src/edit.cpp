#include "edit.h"

#include <algorithm>
#include <utility>

namespace physicscut {

Edit::Edit(Ms duration) { Reset(duration); }

void Edit::Reset(Ms duration) {
  duration_ = std::max<Ms>(0, duration);
  clips_.clear();
  if (duration_ > 0) clips_.push_back({.start = 0, .end = duration_});
  undo_.clear();
  redo_.clear();
}

Ms Edit::KeptDuration() const {
  Ms sum = 0;
  for (const Range& r : clips_) sum += r.end - r.start;
  return sum;
}

std::optional<std::size_t> Edit::ClipAt(Ms t) const {
  // Half-open so the shared point of two touching clips belongs to the right.
  const auto it = std::ranges::find_if(
      clips_, [t](const Range& r) { return t >= r.start && t < r.end; });
  if (it == clips_.end()) return std::nullopt;
  return static_cast<std::size_t>(it - clips_.begin());
}

Ms Edit::NextPlayable(Ms t) const {
  for (const Range& r : clips_) {
    if (t < r.start) return r.start;
    if (t < r.end) return t;
  }
  return duration_;
}

Ms Edit::EdgeBefore(Ms t) const {
  Ms best = 0;
  for (const Range& r : clips_) {
    for (const Ms e : {r.start, r.end}) {
      if (e < t) best = std::max(best, e);
    }
  }
  return best;
}

Ms Edit::EdgeAfter(Ms t) const {
  Ms best = duration_;
  for (const Range& r : clips_) {
    for (const Ms e : {r.start, r.end}) {
      if (e > t) best = std::min(best, e);
    }
  }
  return best;
}

std::optional<Ms> Edit::ToOutput(Ms t) const {
  Ms before = 0;
  for (const Range& r : clips_) {
    if (t < r.start) return std::nullopt;
    if (t < r.end) return before + (t - r.start);
    before += r.end - r.start;
  }
  return std::nullopt;
}

bool Edit::Split(Ms t) {
  const auto i = ClipAt(t);
  if (!i) return false;
  const Range r = clips_[*i];
  if (t - r.start < kMinClip || r.end - t < kMinClip) return false;
  auto next = clips_;
  next[*i].end = t;
  next.insert(next.begin() + static_cast<std::ptrdiff_t>(*i) + 1,
              {.start = t, .end = r.end});
  Commit(std::move(next));
  return true;
}

bool Edit::Trim(std::size_t i, Edge edge, Ms t, bool record) {
  if (i >= clips_.size()) return false;
  const Range r = clips_[i];
  Ms lo = 0;
  Ms hi = 0;
  if (edge == Edge::kStart) {
    lo = i > 0 ? clips_[i - 1].end : 0;
    hi = r.end - kMinClip;
  } else {
    lo = r.start + kMinClip;
    hi = i + 1 < clips_.size() ? clips_[i + 1].start : duration_;
  }
  if (lo > hi) return false;
  t = std::clamp(t, lo, hi);
  if ((edge == Edge::kStart ? r.start : r.end) == t) return false;
  auto next = clips_;
  (edge == Edge::kStart ? next[i].start : next[i].end) = t;
  Commit(std::move(next), record);
  return true;
}

bool Edit::Remove(std::size_t i) {
  if (i >= clips_.size()) return false;
  auto next = clips_;
  next.erase(next.begin() + static_cast<std::ptrdiff_t>(i));
  Commit(std::move(next));
  return true;
}

bool Edit::FillGap(Ms t) {
  if (t < 0 || t > duration_) return false;
  if (ClipAt(t)) {
    // On the seam of two touching clips: join them.
    const auto it = std::ranges::find_if(
        clips_, [t](const Range& r) { return r.start == t; });
    if (it == clips_.begin() || it == clips_.end() || (it - 1)->end != t) {
      return false;
    }
    auto next = clips_;
    const auto k = it - clips_.begin();
    next[static_cast<std::size_t>(k - 1)].end = it->end;
    next.erase(next.begin() + k);
    Commit(std::move(next));
    return true;
  }
  Ms lo = 0;
  Ms hi = duration_;
  for (const Range& r : clips_) {
    if (r.end <= t) lo = r.end;
    if (r.start > t) {
      hi = r.start;
      break;
    }
  }
  if (hi - lo <= 0) return false;
  std::vector<Range> next;
  next.reserve(clips_.size() + 1);
  Range gap{.start = lo, .end = hi};
  for (const Range& r : clips_) {
    if (r.end == gap.start) {
      gap.start = r.start;
    } else if (r.start == gap.end) {
      gap.end = r.end;
    } else {
      next.push_back(r);
    }
  }
  next.insert(std::ranges::upper_bound(next, gap.start, {}, &Range::start),
              gap);
  Commit(std::move(next));
  return true;
}

bool Edit::Undo() {
  if (undo_.empty()) return false;
  redo_.push_back(std::exchange(clips_, std::move(undo_.back())));
  undo_.pop_back();
  return true;
}

bool Edit::Redo() {
  if (redo_.empty()) return false;
  undo_.push_back(std::exchange(clips_, std::move(redo_.back())));
  redo_.pop_back();
  return true;
}

void Edit::Commit(std::vector<Range> next, bool record) {
  if (record) {
    if (undo_.size() == kMaxUndo) undo_.erase(undo_.begin());
    undo_.push_back(std::move(clips_));
    redo_.clear();
  }
  clips_ = std::move(next);
}

}  // namespace physicscut
