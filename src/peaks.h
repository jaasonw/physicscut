#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace physicscut {

// Loudest |sample| per bin of `bin` samples, fed in chunks of any size, so a
// waveform never holds the decoded audio itself.
class PeakBuilder {
 public:
  explicit PeakBuilder(std::size_t bin) : bin_(bin == 0 ? 1 : bin) {}

  void Add(std::span<const float> samples);
  // Flushes a partly filled last bin.
  void Finish();
  void Clear();

  [[nodiscard]] const std::vector<float>& peaks() const { return peaks_; }
  [[nodiscard]] float loudest() const { return loudest_; }
  // Largest peak over bins [from, to), clamped to what exists; 0 if none.
  [[nodiscard]] float MaxIn(std::size_t from, std::size_t to) const;

 private:
  std::size_t bin_;
  std::size_t count_ = 0;
  float current_ = 0;
  float loudest_ = 0;
  std::vector<float> peaks_;
};

}  // namespace physicscut
