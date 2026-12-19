#include "edit.h"

#include <algorithm>
#include <utility>

namespace physicscut {

Edit::Edit(Ms duration) { Reset(duration); }

void Edit::Reset(Ms duration) {
  sources_.clear();
  clips_.clear();
  if (duration > 0) {
    sources_.push_back(duration);
    clips_.push_back({.source = 0, .in = 0, .out = duration});
  }
  undo_.clear();
  redo_.clear();
  Layout();
}

void Edit::Layout() {
  placed_.clear();
  placed_.reserve(clips_.size());
  Ms origin = 0;
  for (std::size_t i = 0; i < clips_.size(); ++i) {
    const Clip& c = clips_[i];
    if (i > 0 && !physicscut::Continues(clips_[i - 1], c)) {
      origin = placed_[i - 1].origin +
               sources_[static_cast<std::size_t>(clips_[i - 1].source)];
    }
    placed_.push_back({.start = origin + c.in,
                       .end = origin + c.out,
                       .origin = origin,
                       .source = c.source});
  }
}

std::vector<Range> Edit::Spans() const {
  std::vector<Range> out;
  out.reserve(placed_.size());
  for (const Placed& p : placed_)
    out.push_back({.start = p.start, .end = p.end});
  return out;
}

Ms Edit::duration() const {
  if (placed_.empty()) return 0;
  return placed_.back().origin +
         sources_[static_cast<std::size_t>(placed_.back().source)];
}

Ms Edit::KeptDuration() const {
  Ms sum = 0;
  for (const Clip& c : clips_) sum += c.out - c.in;
  return sum;
}

bool Edit::Continues(std::size_t i) const {
  return i + 1 < clips_.size() &&
         physicscut::Continues(clips_[i], clips_[i + 1]);
}

std::optional<std::size_t> Edit::ClipAt(Ms t) const {
  // Half-open so the shared point of two touching clips belongs to the right.
  const auto it = std::ranges::find_if(
      placed_, [t](const Placed& p) { return t >= p.start && t < p.end; });
  if (it == placed_.end()) return std::nullopt;
  return static_cast<std::size_t>(it - placed_.begin());
}

Ms Edit::NextPlayable(Ms t) const {
  for (const Placed& p : placed_) {
    if (t < p.start) return p.start;
    if (t < p.end) return t;
  }
  return duration();
}

Ms Edit::EdgeBefore(Ms t) const {
  Ms best = 0;
  for (const Placed& p : placed_) {
    for (const Ms e : {p.start, p.end}) {
      if (e < t) best = std::max(best, e);
    }
  }
  return best;
}

Ms Edit::EdgeAfter(Ms t) const {
  Ms best = duration();
  for (const Placed& p : placed_) {
    for (const Ms e : {p.start, p.end}) {
      if (e > t) best = std::min(best, e);
    }
  }
  return best;
}

std::optional<Ms> Edit::ToOutput(Ms t) const {
  Ms before = 0;
  for (const Placed& p : placed_) {
    if (t < p.start) return std::nullopt;
    if (t < p.end) return before + (t - p.start);
    before += p.end - p.start;
  }
  return std::nullopt;
}

std::optional<std::size_t> Edit::RunAt(Ms t) const {
  // Origins only grow along the track: the last run starting at or before t.
  std::optional<std::size_t> run;
  for (std::size_t i = 0; i < placed_.size(); ++i) {
    if (i > 0 && Continues(i - 1)) continue;
    if (!run || placed_[i].origin <= t) run = i;
  }
  return run;
}

std::optional<Ms> Edit::TrackOf(int source, Ms ms) const {
  for (std::size_t i = 0; i < clips_.size(); ++i) {
    if (clips_[i].source == source && ms >= clips_[i].in &&
        ms < clips_[i].out) {
      return placed_[i].origin + ms;
    }
  }
  for (std::size_t i = 0; i < clips_.size(); ++i) {
    if (clips_[i].source == source) {
      return placed_[i].origin +
             std::clamp<Ms>(ms, 0, sources_[static_cast<std::size_t>(source)]);
    }
  }
  return std::nullopt;
}

bool Edit::Split(Ms t) {
  const auto i = ClipAt(t);
  if (!i) return false;
  const Clip c = clips_[*i];
  const Ms s = t - placed_[*i].origin;
  if (s - c.in < kMinClip || c.out - s < kMinClip) return false;
  auto next = clips_;
  next[*i].out = s;
  next.insert(next.begin() + static_cast<std::ptrdiff_t>(*i) + 1,
              {.source = c.source, .in = s, .out = c.out});
  Commit(std::move(next));
  return true;
}

bool Edit::Trim(std::size_t i, Edge edge, Ms t, bool record) {
  if (i >= clips_.size()) return false;
  const Clip c = clips_[i];
  const Ms s = t - placed_[i].origin;
  Ms lo = 0;
  Ms hi = 0;
  // A trim stays inside its run and never joins or splits runs, so no other
  // clip moves on the track.
  if (edge == Edge::kStart) {
    lo = i > 0 && Continues(i - 1) ? clips_[i - 1].out : 0;
    hi = c.out - kMinClip;
    if (i > 0 && !Continues(i - 1) && clips_[i - 1].source == c.source) {
      hi = std::min(hi, clips_[i - 1].out - 1);
    }
  } else {
    lo = c.in + kMinClip;
    hi = Continues(i) ? clips_[i + 1].in
                      : sources_[static_cast<std::size_t>(c.source)];
    if (i + 1 < clips_.size() && !Continues(i) &&
        clips_[i + 1].source == c.source) {
      lo = std::max(lo, clips_[i + 1].in + 1);
    }
  }
  if (lo > hi) return false;
  const Ms v = std::clamp(s, lo, hi);
  if ((edge == Edge::kStart ? c.in : c.out) == v) return false;
  auto next = clips_;
  (edge == Edge::kStart ? next[i].in : next[i].out) = v;
  Commit(std::move(next), record);
  return true;
}

bool Edit::Remove(std::size_t i) {
  if (i >= clips_.size() || clips_.size() == 1) return false;
  auto next = clips_;
  next.erase(next.begin() + static_cast<std::ptrdiff_t>(i));
  Commit(std::move(next));
  return true;
}

bool Edit::FillGap(Ms t) {
  if (const auto k = ClipAt(t)) {
    // On the seam of two touching clips: join them.
    if (*k == 0 || placed_[*k].start != t || !Continues(*k - 1) ||
        clips_[*k - 1].out != clips_[*k].in) {
      return false;
    }
    auto next = clips_;
    next[*k - 1].out = next[*k].out;
    next.erase(next.begin() + static_cast<std::ptrdiff_t>(*k));
    Commit(std::move(next));
    return true;
  }
  const auto r = RunAt(t);
  if (!r) return false;
  const Placed& head = placed_[*r];
  const Ms end = head.origin + sources_[static_cast<std::size_t>(head.source)];
  if (t < head.origin || t >= end) return false;
  std::size_t last = *r;  // last clip of the run
  while (Continues(last)) ++last;
  // First clip of the run after t; the gap sits right before it.
  std::size_t pos = *r;
  while (pos <= last && placed_[pos].start <= t) ++pos;
  const bool merge_prev = pos > *r;
  const bool merge_next = pos <= last;
  const Clip gap{
      .source = head.source,
      .in = merge_prev ? clips_[pos - 1].in : 0,
      .out = merge_next ? clips_[pos].out : end - head.origin,
  };
  std::vector<Clip> next;
  next.reserve(clips_.size() + 1);
  const auto at = [&](std::size_t j) {
    return clips_.begin() + static_cast<std::ptrdiff_t>(j);
  };
  next.insert(next.end(), clips_.begin(), at(merge_prev ? pos - 1 : pos));
  next.push_back(gap);
  next.insert(next.end(), at(merge_next ? pos + 1 : pos), clips_.end());
  Commit(std::move(next));
  return true;
}

bool Edit::Move(std::size_t from, std::size_t to) {
  if (from >= clips_.size() || to >= clips_.size() || from == to) return false;
  auto next = clips_;
  const auto f = next.begin() + static_cast<std::ptrdiff_t>(from);
  const auto t = next.begin() + static_cast<std::ptrdiff_t>(to);
  if (from < to) {
    std::rotate(f, f + 1, t + 1);
  } else {
    std::rotate(t, f, f + 1);
  }
  Commit(std::move(next));
  return true;
}

std::optional<int> Edit::AddSource(Ms duration, Ms t) {
  if (duration <= 0) return std::nullopt;
  const auto source = static_cast<int>(sources_.size());
  sources_.push_back(duration);
  const auto pos = std::ranges::count_if(
      placed_, [t](const Placed& p) { return p.start <= t; });
  auto next = clips_;
  next.insert(next.begin() + pos, {.source = source, .in = 0, .out = duration});
  Commit(std::move(next));
  return source;
}

bool Edit::Undo() {
  if (undo_.empty()) return false;
  redo_.push_back(std::exchange(clips_, std::move(undo_.back())));
  undo_.pop_back();
  Layout();
  return true;
}

bool Edit::Redo() {
  if (redo_.empty()) return false;
  undo_.push_back(std::exchange(clips_, std::move(redo_.back())));
  redo_.pop_back();
  Layout();
  return true;
}

void Edit::Commit(std::vector<Clip> next, bool record) {
  if (record) {
    if (undo_.size() == kMaxUndo) undo_.erase(undo_.begin());
    undo_.push_back(std::move(clips_));
    redo_.clear();
  }
  clips_ = std::move(next);
  Layout();
}

std::vector<Clip> MergeTouching(const std::vector<Clip>& clips) {
  std::vector<Clip> out;
  for (const Clip& c : clips) {
    if (!out.empty() && out.back().source == c.source &&
        out.back().out == c.in) {
      out.back().out = c.out;
    } else {
      out.push_back(c);
    }
  }
  return out;
}

}  // namespace physicscut
