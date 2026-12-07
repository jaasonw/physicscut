#include "peaks.h"

#include <algorithm>
#include <cmath>

namespace physicscut {

void PeakBuilder::Add(std::span<const float> samples) {
  for (const float s : samples) {
    current_ = std::max(current_, std::abs(s));
    if (++count_ == bin_) Finish();
  }
}

void PeakBuilder::Finish() {
  if (count_ == 0) return;
  peaks_.push_back(current_);
  loudest_ = std::max(loudest_, current_);
  current_ = 0;
  count_ = 0;
}

void PeakBuilder::Clear() {
  peaks_.clear();
  count_ = 0;
  current_ = 0;
  loudest_ = 0;
}

float PeakBuilder::MaxIn(std::size_t from, std::size_t to) const {
  to = std::min(to, peaks_.size());
  if (from >= to) return 0;
  const auto first = peaks_.begin() + static_cast<std::ptrdiff_t>(from);
  return *std::max_element(first,
                           peaks_.begin() + static_cast<std::ptrdiff_t>(to));
}

}  // namespace physicscut
