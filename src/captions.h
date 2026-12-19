#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "edit.h"

namespace physicscut {

struct Caption {
  Ms start;
  Ms end;
  std::string text;
  int speaker = 0;  // 1-based; 0 = not known
  int source = 0;   // which loaded video; times are in it
  bool operator==(const Caption&) const = default;
};

// Who spoke when, from a diarizer. speaker is 1-based.
struct SpeakerTurn {
  Ms start;
  Ms end;
  int speaker;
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
// Styled ASS matching the preview overlay (translucent dark box + colored
// speaker names) for ffmpeg burn-in.
std::string ToAss(const std::vector<Caption>& captions,
                  const std::vector<std::string>& speaker_names = {},
                  bool include_names = true);

// Moves source-time captions onto the output timeline of `clips`, played in
// order. Captions entirely inside cuts are dropped; ones spanning a cut close
// up with it. Results carry source 0.
std::vector<Caption> Remap(const std::vector<Caption>& captions,
                           const std::vector<Clip>& clips);

// Gives each caption the speaker it overlaps most (0 when none), numbering
// speakers by first appearance so "Speaker 1" talks first. Returns how many
// speakers the captions use.
int AssignSpeakers(std::vector<Caption>& captions,
                   const std::vector<SpeakerTurn>& turns);

// Prefixes "Name: " from names[speaker - 1]; captions without one stay as-is.
std::vector<Caption> WithSpeakerNames(const std::vector<Caption>& captions,
                                      const std::vector<std::string>& names);

// Shortest caption a drag or insert can leave.
inline constexpr Ms kMinCaption = 200;

// Captions are kept sorted by (source, start); the edits below only clamp
// against neighbours in the same video.
//
// Sets caption i to [start, end), clamped between its neighbours (and to
// [0, limit] when limit > 0) and at least kMinCaption long. Passing the
// current value for one edge keeps that edge still. False when unchanged.
bool RetimeCaption(std::vector<Caption>& captions, std::size_t i, Ms start,
                   Ms end, Ms limit);

// Shifts caption i to begin at `start`, keeping its length, within the same
// bounds as RetimeCaption. False when unchanged.
bool MoveCaption(std::vector<Caption>& captions, std::size_t i, Ms start,
                 Ms limit);

// Adds an empty caption at `at` in video `source`, up to `length` long or until
// the next one starts. Returns its index; nullopt when `at` is taken or there's
// no room.
std::optional<std::size_t> InsertCaption(std::vector<Caption>& captions, Ms at,
                                         Ms limit, int source = 0,
                                         Ms length = 2000);

// Splits caption i into two touching captions with the same speaker.
// text_pos in (0, text.size()) splits text there; otherwise at the nearest word
// boundary. at_ms inside [start + kMinCaption, end - kMinCaption] splits time
// there; otherwise proportionally to text length. False if too short.
bool SplitCaption(std::vector<Caption>& captions, std::size_t i, Ms at_ms = -1,
                  int text_pos = -1);

// Index of the caption showing at t in video `source`, or -1.
int CaptionAt(const std::vector<Caption>& captions, Ms t, int source = 0);

// kVad, kProjector and kDiarizer are helper files, not speech models.
enum class Engine : std::uint8_t {
  kWhisper,
  kParakeet,
  kQwenAsr,
  kVad,
  kProjector,
  kDiarizer,
};

// Engine by model filename; whisper.cpp is the fallback since most GGML
// speech models are Whisper variants.
Engine EngineOf(std::string_view filename);

// The audio projector ("mmproj-...") that goes with a llama.cpp model:
// "mmproj-<model file>" when present, else the one sharing the longest name
// prefix with it. Empty when there is none.
std::string FindProjector(std::string_view model,
                          const std::vector<std::string>& files);

// Qwen3-ASR answers "language English<asr_text>the words"; keeps the words.
std::string ParseQwenAsr(std::string_view output);

// Words of `text` spread over [start, end) by character count, for engines
// that time whole segments only.
std::vector<Word> SpreadWords(std::string_view text, Ms start, Ms end);

// "ggml-large-v3-turbo-q5_0.bin" -> "large-v3-turbo-q5_0".
std::string ModelName(std::string_view filename);

// ffmpeg args decoding one audio track (or all mixed when track < 0) to
// 16 kHz mono float PCM on stdout.
std::vector<std::string> AudioDecodeArgs(std::string_view source, int track,
                                         int track_count);

// ffmpeg args writing one audio track (or all mixed when track < 0) as
// 16 kHz mono float WAV on stdout for the local speech server (lossless:
// the same samples the models read).
std::vector<std::string> AudioWavArgs(std::string_view source, int track,
                                      int track_count);

// ffmpeg args encoding one audio track (or all mixed when track < 0) to
// 16 kHz mono 64 kbps MP3 on stdout for cloud transcription uploads.
std::vector<std::string> AudioEncodeArgs(std::string_view source, int track,
                                         int track_count);

}  // namespace physicscut
