#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "captions.h"

namespace physicscut {

// "Who spoke when" with NVIDIA Sortformer through transcribe.cpp. Needs
// LoadBackends() to have run: transcribe.cpp shares the app's ggml.
class Diarizer {
 public:
  Diarizer(const Diarizer&) = delete;
  Diarizer& operator=(const Diarizer&) = delete;
  Diarizer(Diarizer&&) = delete;
  Diarizer& operator=(Diarizer&&) = delete;
  ~Diarizer();

  // nullptr with *error set when the library or model won't load.
  [[nodiscard]] static std::unique_ptr<Diarizer> Load(const std::string& model,
                                                      std::string* error);

  // 16 kHz mono PCM -> speaker turns sorted by start. nullopt on failure.
  [[nodiscard]] std::optional<std::vector<SpeakerTurn>> Run(
      std::span<const float> pcm, std::string* error);

 private:
  struct Impl;
  explicit Diarizer(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace physicscut
