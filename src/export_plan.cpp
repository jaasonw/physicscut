#include "export_plan.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>

namespace physicscut {
namespace {

std::vector<std::string> Head() {
  return {"-hide_banner", "-y", "-nostats", "-progress", "pipe:1"};
}

void Tail(std::vector<std::string>& args, std::string_view output) {
  const auto dot = output.rfind('.');
  std::string ext(dot == std::string_view::npos ? "" : output.substr(dot + 1));
  std::ranges::transform(ext, ext.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  if (ext != "mkv" && ext != "webm") {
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

std::vector<Range> MergeTouching(const std::vector<Range>& clips) {
  std::vector<Range> out;
  for (const Range& r : clips) {
    if (!out.empty() && out.back().end == r.start) {
      out.back().end = r.end;
    } else {
      out.push_back(r);
    }
  }
  return out;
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

std::string ConcatScript(std::string_view source,
                         const std::vector<Range>& clips) {
  // concat quoting: close the quote, escape ', reopen.
  std::string quoted;
  for (const char c : source) {
    if (c == '\'') {
      quoted += "'\\''";
    } else {
      quoted += c;
    }
  }
  std::string out = "ffconcat version 1.0\n";
  for (const Range& r : clips) {
    out += std::format("file '{}'\ninpoint {}\noutpoint {}\n", quoted,
                       Seconds(r.start), Seconds(r.end));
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

std::string QualityValue(std::string_view encoder, int quality_step) {
  const auto* enc = std::ranges::find(kEncoders, encoder, &Encoder::name);
  int base = 23;
  if (enc != kEncoders.end()) ParseNumber(enc->quality, base);
  const int step = std::clamp(quality_step, 0, 2);
  return std::to_string(base + (step * 5));
}

}  // namespace

std::vector<std::string> ReencodeArgs(
    std::string_view source, const std::vector<Range>& clips, int audio_tracks,
    std::string_view encoder, std::string_view output, const Subtitles& subs,
    int audio_track, int rotation, int scale_height, int quality_step) {
  auto args = Head();
  const std::vector<int> tracks = SelectedTracks(audio_tracks, audio_track);
  const auto out_audio = static_cast<int>(tracks.size());

  std::string graph;
  for (std::size_t i = 0; i < clips.size(); ++i) {
    const Range& r = clips[i];
    args.insert(args.end(),
                {"-ss", Seconds(r.start), "-t", Seconds(r.end - r.start), "-i",
                 std::string(source)});
    graph += std::format("[{}:v:0]", i);
    for (const int a : tracks) graph += std::format("[{}:a:{}]", i, a);
  }
  const std::string vfilter = VideoFilter(rotation, scale_height, subs.burn);
  const bool post_v = !vfilter.empty();
  graph += std::format("concat=n={}:v=1:a={}{}", clips.size(), out_audio,
                       post_v ? "[cv]" : "[v]");
  for (int a = 0; a < out_audio; ++a) graph += std::format("[a{}]", a);
  if (post_v) graph += std::format(";[cv]{}[v]", vfilter);
  if (!subs.soft.empty()) args.insert(args.end(), {"-i", subs.soft});
  args.insert(args.end(), {"-filter_complex", graph, "-map", "[v]"});
  for (int a = 0; a < out_audio; ++a) {
    args.insert(args.end(), {"-map", std::format("[a{}]", a)});
  }
  if (!subs.soft.empty()) {
    args.insert(args.end(), {"-map", std::format("{}:s", clips.size()), "-c:s",
                             SubtitleCodec(output)});
  }
  const std::string quality = QualityValue(encoder, quality_step);
  args.insert(args.end(), {"-c:v", std::string(encoder)});
  if (encoder == "libx264") {
    args.insert(args.end(), {"-preset", "veryfast", "-crf", quality});
  } else {
    args.insert(args.end(),
                {"-preset", "p5", "-rc", "vbr", "-cq", quality, "-b:v", "0"});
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
