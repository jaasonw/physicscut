#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "captions.h"

namespace physicscut {

struct SttOptions {
  std::string language = "auto";  // Whisper only
  bool translate = false;         // Whisper only: into English
  std::string vad_model;          // Whisper only: empty disables VAD
};

using SttProgress = std::function<void(int percent)>;

// Registers ggml's compute backends (CPU, Vulkan, ...). Call once before
// SttModel::Load.
void LoadBackends();

// A loaded speech-to-text model. Loading takes seconds, so keep one around.
class SttModel {
 public:
  SttModel() = default;
  SttModel(const SttModel&) = delete;
  SttModel& operator=(const SttModel&) = delete;
  SttModel(SttModel&&) = delete;
  SttModel& operator=(SttModel&&) = delete;
  virtual ~SttModel() = default;

  // Engine chosen by filename (see EngineOf). nullptr when loading fails.
  [[nodiscard]] static std::unique_ptr<SttModel> Load(const std::string& path);

  // 16 kHz mono PCM -> captions in source time. nullopt on failure or abort.
  [[nodiscard]] virtual std::optional<std::vector<Caption>> Run(
      std::span<const float> pcm, const SttOptions& options,
      const SttProgress& progress, const std::atomic<bool>& abort) = 0;
};

}  // namespace physicscut
