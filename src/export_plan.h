#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "edit.h"

// Pure helpers that turn an edit into ffmpeg/ffprobe arguments and parse
// their output. No process handling here, so all of it is testable.
namespace physicscut {

// Seconds with millisecond precision, as ffmpeg expects.
std::string Seconds(Ms ms);

// Touching clips export as one; splitting them gains nothing.
std::vector<Range> MergeTouching(const std::vector<Range>& clips);

// `ffprobe -show_entries packet=pts_time,flags -of csv=p=0` lines -> sorted
// keyframe times.
std::vector<Ms> ParseKeyframes(std::string_view csv);

// Moves each start back to the keyframe at or before it, since stream copy
// can only begin on one. keyframes must be sorted; empty leaves clips as-is.
std::vector<Range> SnapStarts(const std::vector<Range>& clips,
                              const std::vector<Ms>& keyframes);

// Largest start shift SnapStarts introduces, to show the user.
Ms MaxSnap(const std::vector<Range>& clips, const std::vector<Ms>& keyframes);

// Previous (direction < 0) or next (direction > 0) keyframe from `pos`.
Ms StepKeyframe(const std::vector<Ms>& keyframes, Ms pos, int direction);

// Output path for clip `index` of `count` in separate-clips export mode.
std::string ClipOutputPath(std::string_view output, std::size_t index,
                           std::size_t count);

// concat demuxer script cutting `source` to `clips` in one pass.
std::string ConcatScript(std::string_view source,
                         const std::vector<Range>& clips);

// Subtitle codec the output container accepts: mov_text, srt or webvtt.
std::string SubtitleCodec(std::string_view output);

// Audio selection: -2 removes audio, -1 keeps all tracks, >= 0 keeps one track.
inline constexpr int kAudioNone = -2;
inline constexpr int kAudioAll = -1;

// soft_srt, when set, is muxed in as a toggleable subtitle track.
// rotation is clockwise degrees (0, 90, 180, 270); source_rotation is the
// input file's existing display rotation (CCW degrees as ffprobe reports).
std::vector<std::string> LosslessArgs(std::string_view concat_script_path,
                                      std::string_view output,
                                      std::string_view soft_srt = {},
                                      int audio_track = kAudioAll,
                                      int rotation = 0,
                                      int source_rotation = 0);

// SRT files already on the output timeline; empty = off.
struct Subtitles {
  std::string soft;  // muxed as a toggleable track
  // Rendered into the picture. A bare file name in ffmpeg's working dir:
  // filter option escaping can't reliably carry drive colons and quotes.
  std::string burn;
};

struct Encoder {
  std::string_view name;
  std::string_view label;
  // x264 CRF or NVENC CQ, tuned on 1080p60 game footage to stay visually
  // lossless (SSIM >= 0.99) near the source bitrate.
  std::string_view quality;
};
inline constexpr std::array kEncoders{
    Encoder{.name = "libx264", .label = "H.264 (CPU)", .quality = "18"},
    Encoder{.name = "h264_nvenc", .label = "H.264 (NVIDIA)", .quality = "23"},
    Encoder{.name = "hevc_nvenc", .label = "HEVC (NVIDIA)", .quality = "26"},
    Encoder{.name = "av1_nvenc", .label = "AV1 (NVIDIA)", .quality = "30"},
};

// Frame-exact cut: one seeked input per clip, joined by the concat filter.
// scale_height caps the shorter side (0 = original). quality_step: 0 high,
// 1 medium (+5 CRF/CQ), 2 small (+10 CRF/CQ).
std::vector<std::string> ReencodeArgs(
    std::string_view source, const std::vector<Range>& clips, int audio_tracks,
    std::string_view encoder, std::string_view output,
    const Subtitles& subs = {}, int audio_track = kAudioAll, int rotation = 0,
    int scale_height = 0, int quality_step = 0);

// `-progress pipe:1` line -> output time reached, if the line carries one.
std::optional<Ms> ParseProgress(std::string_view line);

}  // namespace physicscut
