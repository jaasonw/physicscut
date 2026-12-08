#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "captions.h"

namespace physicscut {

// Folder under third_party/transcribe/ (or transcribe/ beside the exe) that
// scripts/fetch-transcribe.sh fills for this platform.
#ifdef _WIN32
inline constexpr std::string_view kTranscribePlatform = "windows-x86_64-vulkan";
inline constexpr std::string_view kTranscribeLib = "transcribe.dll";
#elif defined(__APPLE__)
inline constexpr std::string_view kTranscribePlatform = "macos-arm64-metal";
inline constexpr std::string_view kTranscribeLib = "libtranscribe.dylib";
#else
inline constexpr std::string_view kTranscribePlatform = "linux-x86_64-vulkan";
inline constexpr std::string_view kTranscribeLib = "libtranscribe.so";
#endif

// "Who spoke when" with NVIDIA Sortformer through transcribe.cpp. The library
// is loaded at runtime from its own folder so the ggml it bundles never meets
// the one whisper.cpp and llama.cpp share.
class Diarizer {
 public:
  Diarizer(const Diarizer&) = delete;
  Diarizer& operator=(const Diarizer&) = delete;
  Diarizer(Diarizer&&) = delete;
  Diarizer& operator=(Diarizer&&) = delete;
  ~Diarizer();

  // nullptr with *error set when the library or model won't load.
  [[nodiscard]] static std::unique_ptr<Diarizer> Load(
      const std::filesystem::path& lib_dir, const std::string& model,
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
