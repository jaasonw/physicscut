#include "export_plan.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <unordered_set>

namespace physicscut {
namespace {

std::vector<std::string> Head() {
  return {"-hide_banner", "-y", "-nostats", "-progress", "pipe:1"};
}

std::string LowerExt(std::string_view output) {
  const auto dot = output.rfind('.');
  std::string ext(dot == std::string_view::npos ? "" : output.substr(dot + 1));
  std::ranges::transform(ext, ext.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return ext;
}

bool IsMp4Family(std::string_view output) {
  const std::string ext = LowerExt(output);
  return ext != "mkv" && ext != "webm";
}

void Tail(std::vector<std::string>& args, std::string_view output) {
  if (IsMp4Family(output)) {
    args.insert(args.end(), {"-movflags", "+faststart"});
  }
  args.emplace_back(output);
}

// Whole of `s` must parse; from_chars only takes a pointer pair.
template <typename T>
bool ParseNumber(std::string_view s, T& out) {
  // NOLINTBEGIN(bugprone-suspicious-stringview-data-usage,cppcoreguidelines-pro-bounds-pointer-arithmetic)
  const char* end = s.data() + s.size();
  const auto [ptr, ec] = std::from_chars(s.data(), end, out);
  // NOLINTEND(bugprone-suspicious-stringview-data-usage,cppcoreguidelines-pro-bounds-pointer-arithmetic)
  return ec == std::errc{} && ptr == end;
}

}  // namespace

std::string Seconds(Ms ms) {
  return std::format("{}.{:03}", ms / 1000, ms % 1000);
}

std::vector<Ms> ParseKeyframes(std::string_view csv) {
  std::vector<Ms> out;
  while (!csv.empty()) {
    const auto nl = csv.find('\n');
    std::string_view line = csv.substr(0, nl);
    csv =
        nl == std::string_view::npos ? std::string_view{} : csv.substr(nl + 1);
    const auto comma = line.find(',');
    if (comma == std::string_view::npos || comma + 1 >= line.size() ||
        line[comma + 1] != 'K') {
      continue;
    }
    double sec = 0;
    if (!ParseNumber(line.substr(0, comma), sec)) continue;  // "N/A"
    out.push_back(std::llround(sec * 1000));
  }
  std::ranges::sort(out);
  return out;
}

std::vector<Range> SnapStarts(const std::vector<Range>& clips,
                              const std::vector<Ms>& keyframes) {
  std::vector<Range> out = clips;
  if (keyframes.empty()) return out;
  for (Range& r : out) {
    const auto it = std::ranges::upper_bound(keyframes, r.start);
    // ponytail: a snap can reach back into the previous clip's tail when the
    // gap is shorter than the keyframe interval, repeating those frames.
    r.start = it == keyframes.begin() ? 0 : *std::prev(it);
  }
  return out;
}

Ms MaxSnap(const std::vector<Range>& clips, const std::vector<Ms>& keyframes) {
  const auto snapped = SnapStarts(clips, keyframes);
  Ms most = 0;
  for (std::size_t i = 0; i < clips.size(); ++i) {
    most = std::max(most, clips[i].start - snapped[i].start);
  }
  return most;
}

Ms StepKeyframe(const std::vector<Ms>& keyframes, Ms pos, int direction) {
  constexpr Ms kTol = 20;
  if (keyframes.empty() || direction == 0) return pos;
  if (direction < 0) {
    const auto it = std::ranges::lower_bound(keyframes, pos - kTol);
    return it == keyframes.begin() ? 0 : *std::prev(it);
  }
  const auto it = std::ranges::upper_bound(keyframes, pos + kTol);
  return it == keyframes.end() ? pos : *it;
}

std::string ClipOutputPath(std::string_view output, std::size_t index,
                           std::size_t count) {
  const auto slash = output.find_last_of("/\\");
  const auto dot = output.rfind('.');
  const bool has_ext = dot != std::string_view::npos &&
                       (slash == std::string_view::npos || dot > slash);
  const std::string_view stem = has_ext ? output.substr(0, dot) : output;
  const std::string_view ext = has_ext ? output.substr(dot) : "";
  const int width = count >= 100 ? 3 : 2;
  return std::format("{}-clip-{:0{}}{}", stem, index + 1, width, ext);
}

std::string ConcatScript(const std::vector<Segment>& segments) {
  std::string out = "ffconcat version 1.0\n";
  for (const Segment& seg : segments) {
    // concat quoting: close the quote, escape ', reopen.
    std::string quoted;
    for (const char c : seg.file) {
      if (c == '\'') {
        quoted += "'\\''";
      } else {
        quoted += c;
      }
    }
    out += std::format("file '{}'\ninpoint {}\noutpoint {}\n", quoted,
                       Seconds(seg.range.start), Seconds(seg.range.end));
  }
  return out;
}

std::string SubtitleCodec(std::string_view output) {
  const auto dot = output.rfind('.');
  std::string ext(dot == std::string_view::npos ? "" : output.substr(dot + 1));
  std::ranges::transform(ext, ext.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  if (ext == "mkv") return "srt";
  if (ext == "webm") return "webvtt";
  return "mov_text";  // mp4, mov, m4v
}

std::vector<std::string> LosslessArgs(std::string_view concat_script_path,
                                      std::string_view output,
                                      std::string_view soft_srt,
                                      int audio_track, int rotation,
                                      int source_rotation) {
  auto args = Head();
  const int rot = ((rotation % 360) + 360) % 360;
  if (rot != 0) {
    int ccw = (((source_rotation - rot) % 360) + 360) % 360;
    if (ccw > 180) ccw -= 360;
    args.insert(args.end(), {"-display_rotation", std::to_string(ccw)});
  }
  args.insert(args.end(), {"-f", "concat", "-safe", "0", "-i",
                           std::string(concat_script_path)});
  if (!soft_srt.empty()) args.insert(args.end(), {"-i", std::string(soft_srt)});
  if (audio_track == kAudioAll) {
    args.insert(args.end(), {"-map", "0"});
  } else {
    args.insert(args.end(), {"-map", "0:v:0"});
    if (audio_track >= 0) {
      args.insert(args.end(), {"-map", std::format("0:a:{}", audio_track)});
    } else {
      args.emplace_back("-an");
    }
  }
  if (!soft_srt.empty()) args.insert(args.end(), {"-map", "1:s"});
  args.insert(args.end(), {"-c", "copy"});
  if (!soft_srt.empty()) {
    args.insert(args.end(), {"-c:s", SubtitleCodec(output)});
  }
  Tail(args, output);
  return args;
}

namespace {

std::vector<int> SelectedTracks(int audio_tracks, int audio_track) {
  std::vector<int> out;
  if (audio_tracks <= 0 || audio_track == kAudioNone) return out;
  if (audio_track >= 0 && audio_track < audio_tracks) {
    out.push_back(audio_track);
  } else if (audio_track == kAudioAll) {
    for (int a = 0; a < audio_tracks; ++a) out.push_back(a);
  }
  return out;
}

std::string VideoFilter(int rotation, int scale_height, std::string_view burn) {
  std::string f;
  const auto append = [&f](std::string_view part) {
    if (!f.empty()) f += ',';
    f += part;
  };
  if (scale_height > 0) {
    append(std::format("scale='if(gt(iw,ih),-2,{0})':'if(gt(iw,ih),{0},-2)'",
                       scale_height));
  }
  const int rot = ((rotation % 360) + 360) % 360;
  if (rot == 90) {
    append("transpose=1");
  } else if (rot == 180) {
    append("transpose=1,transpose=1");
  } else if (rot == 270) {
    append("transpose=2");
  }
  if (!burn.empty()) append(std::format("subtitles=filename='{}'", burn));
  return f;
}

void AppendEncoderArgs(std::vector<std::string>& args, std::string_view encoder,
                       int quality_step) {
  const auto* enc = std::ranges::find(kEncoders, encoder, &Encoder::name);
  const EncoderKind kind =
      enc != kEncoders.end() ? enc->kind : EncoderKind::kNvenc;
  const int base = enc != kEncoders.end() ? enc->quality : 23;
  const int delta = enc != kEncoders.end() ? enc->step : 5;
  const std::string quality =
      std::to_string(base + (std::clamp(quality_step, 0, 2) * delta));

  args.insert(args.end(), {"-c:v", std::string(encoder)});
  switch (kind) {
    case EncoderKind::kCpu:
      args.insert(args.end(), {"-preset", "veryfast", "-crf", quality});
      break;
    case EncoderKind::kVideoToolbox:
      args.insert(args.end(), {"-q:v", quality});
      break;
    case EncoderKind::kNvenc:
      args.insert(args.end(),
                  {"-preset", "p5", "-rc", "vbr", "-cq", quality, "-b:v", "0"});
      break;
  }
}

}  // namespace

std::vector<Encoder> ParseEncoders(std::string_view ffmpeg_output) {
  std::unordered_set<std::string_view> video;
  while (!ffmpeg_output.empty()) {
    const auto nl = ffmpeg_output.find('\n');
    std::string_view line = ffmpeg_output.substr(0, nl);
    ffmpeg_output = nl == std::string_view::npos ? std::string_view{}
                                                 : ffmpeg_output.substr(nl + 1);
    const auto first = line.find_first_not_of(' ');
    if (first == std::string_view::npos || line[first] != 'V') continue;
    const auto after_flags = line.find(' ', first);
    // FFmpeg encoder flag columns are 6 chars (e.g. "V....D").
    if (after_flags == std::string_view::npos || after_flags - first != 6) {
      continue;
    }
    const auto name_start = line.find_first_not_of(' ', after_flags);
    if (name_start == std::string_view::npos) continue;
    const auto name_end = line.find_first_of(" \t\r", name_start);
    video.insert(line.substr(name_start, name_end - name_start));
  }
  std::vector<Encoder> out;
  for (const Encoder& e : kEncoders) {
    if (video.contains(e.name)) out.push_back(e);
  }
  return out;
}

std::vector<std::string> EncoderProbeArgs(std::string_view encoder) {
  std::vector<std::string> args = {
      "-hide_banner",
      "-v",
      "error",
      "-f",
      "lavfi",
      "-i",
      "color=c=black:s=256x256:r=1",
      "-frames:v",
      "1",
  };
  AppendEncoderArgs(args, encoder, 0);
  args.insert(args.end(), {"-pix_fmt", "yuv420p", "-f", "null", "-"});
  return args;
}

std::vector<std::string> ReencodeArgs(const std::vector<Segment>& segments,
                                      std::string_view encoder,
                                      std::string_view output,
                                      const Subtitles& subs, int audio_track,
                                      int rotation, int scale_height,
                                      int quality_step, Frame fit) {
  auto args = Head();
  int most_tracks = 0;
  for (const Segment& seg : segments) {
    most_tracks = std::max(most_tracks, seg.audio_tracks);
  }
  const std::vector<int> tracks = SelectedTracks(most_tracks, audio_track);
  const auto out_audio = static_cast<int>(tracks.size());
  const bool letterbox = fit.width > 0 && fit.height > 0;

  std::string fits;   // per-clip letterboxing, ahead of the concat
  std::string graph;  // concat inputs
  std::vector<std::string> silence;
  auto next_input = segments.size();
  for (std::size_t i = 0; i < segments.size(); ++i) {
    const Range& r = segments[i].range;
    const std::string length = Seconds(r.end - r.start);
    args.insert(args.end(), {"-ss", Seconds(r.start), "-t", length, "-i",
                             segments[i].file});
    if (letterbox) {
      fits += std::format(
          "[{0}:v:0]scale={1}:{2}:force_original_aspect_ratio=decrease,"
          "pad={1}:{2}:-1:-1,setsar=1[f{0}];",
          i, fit.width, fit.height);
      graph += std::format("[f{}]", i);
    } else {
      graph += std::format("[{}:v:0]", i);
    }
    for (const int a : tracks) {
      if (a < segments[i].audio_tracks) {
        graph += std::format("[{}:a:{}]", i, a);
      } else {
        silence.insert(silence.end(), {"-f", "lavfi", "-t", length, "-i",
                                       "anullsrc=r=48000:cl=stereo"});
        graph += std::format("[{}:a]", next_input++);
      }
    }
  }
  args.insert(args.end(), silence.begin(), silence.end());
  const std::string vfilter = VideoFilter(rotation, scale_height, subs.burn);
  const bool post_v = !vfilter.empty();
  graph = fits + graph +
          std::format("concat=n={}:v=1:a={}{}", segments.size(), out_audio,
                      post_v ? "[cv]" : "[v]");
  for (int a = 0; a < out_audio; ++a) graph += std::format("[a{}]", a);
  if (post_v) graph += std::format(";[cv]{}[v]", vfilter);
  if (!subs.soft.empty()) args.insert(args.end(), {"-i", subs.soft});
  args.insert(args.end(), {"-filter_complex", graph, "-map", "[v]"});
  for (int a = 0; a < out_audio; ++a) {
    args.insert(args.end(), {"-map", std::format("[a{}]", a)});
  }
  if (!subs.soft.empty()) {
    args.insert(args.end(), {"-map", std::format("{}:s", next_input), "-c:s",
                             SubtitleCodec(output)});
  }
  AppendEncoderArgs(args, encoder, quality_step);
  if (encoder.starts_with("hevc_") && IsMp4Family(output)) {
    // QuickTime and Apple players require the hvc1 tag for HEVC in MP4/MOV.
    args.insert(args.end(), {"-tag:v", "hvc1"});
  }
  args.insert(args.end(), {"-pix_fmt", "yuv420p"});
  if (out_audio > 0) {
    args.insert(args.end(), {"-c:a", "aac", "-b:a", "192k"});
  } else {
    args.emplace_back("-an");
  }
  Tail(args, output);
  return args;
}

std::optional<Ms> ParseProgress(std::string_view line) {
  constexpr std::string_view kKey = "out_time_us=";
  if (!line.starts_with(kKey)) return std::nullopt;
  line.remove_prefix(kKey.size());
  long long us = 0;
  if (!ParseNumber(line, us) || us < 0) return std::nullopt;
  return us / 1000;
}

}  // namespace physicscut
