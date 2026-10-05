#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "edit.h"

namespace pbsub {

struct Caption {
  Ms start;
  Ms end;
  std::string text;
  bool operator==(const Caption&) const = default;
};

// A timed word; text keeps its leading space when it starts a new word.
struct Word {
  Ms start;
  Ms end;
  std::string text;
};

// Packs words into caption lines: breaks before max_chars, on pauses longer
// than max_gap, and after sentence-ending punctuation.
std::vector<Caption> GroupWords(const std::vector<Word>& words,
                                std::size_t max_chars = 42, Ms max_gap = 800);

std::string ToSrt(const std::vector<Caption>& captions);
std::string ToVtt(const std::vector<Caption>& captions);

// Moves source-time captions onto the output timeline of `clips` (sorted
// keep-ranges). Captions entirely inside cuts are dropped; ones spanning a
// cut close up with it.
std::vector<Caption> Remap(const std::vector<Caption>& captions,
                           const std::vector<Range>& clips);

// Index of the caption showing at t, or -1.
int CaptionAt(const std::vector<Caption>& captions, Ms t);

enum class Engine : std::uint8_t { kWhisper, kParakeet, kVad };

// Engine by model filename; whisper.cpp is the fallback since most GGML
// speech models are Whisper variants.
Engine EngineOf(std::string_view filename);

// "ggml-large-v3-turbo-q5_0.bin" -> "large-v3-turbo-q5_0".
std::string ModelName(std::string_view filename);

// ffmpeg args decoding one audio track (or all mixed when track < 0) to
// 16 kHz mono float PCM on stdout.
std::vector<std::string> AudioDecodeArgs(std::string_view source, int track,
                                         int track_count);

}  // namespace pbsub
