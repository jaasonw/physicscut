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
  args.insert(args.end(), {"-movflags", "+faststart", std::string(output)});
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
                                      std::string_view soft_srt) {
  auto args = Head();
  args.insert(args.end(), {"-f", "concat", "-safe", "0", "-i",
                           std::string(concat_script_path)});
  if (!soft_srt.empty()) args.insert(args.end(), {"-i", std::string(soft_srt)});
  args.insert(args.end(), {"-map", "0"});
  if (!soft_srt.empty()) args.insert(args.end(), {"-map", "1:s"});
  args.insert(args.end(), {"-c", "copy"});
  if (!soft_srt.empty()) {
    args.insert(args.end(), {"-c:s", SubtitleCodec(output)});
  }
  Tail(args, output);
  return args;
}

std::vector<std::string> ReencodeArgs(
    std::string_view source, const std::vector<Range>& clips, int audio_tracks,
    std::string_view encoder, std::string_view output, const Subtitles& subs) {
  auto args = Head();
  std::string graph;
  for (std::size_t i = 0; i < clips.size(); ++i) {
    const Range& r = clips[i];
    args.insert(args.end(),
                {"-ss", Seconds(r.start), "-t", Seconds(r.end - r.start), "-i",
                 std::string(source)});
    graph += std::format("[{}:v:0]", i);
    for (int a = 0; a < audio_tracks; ++a) {
      graph += std::format("[{}:a:{}]", i, a);
    }
  }
  const bool burn = !subs.burn.empty();
  graph += std::format("concat=n={}:v=1:a={}{}", clips.size(), audio_tracks,
                       burn ? "[cv]" : "[v]");
  for (int a = 0; a < audio_tracks; ++a) graph += std::format("[a{}]", a);
  if (burn) {
    graph += std::format(";[cv]subtitles=filename='{}'[v]", subs.burn);
  }
  if (!subs.soft.empty()) args.insert(args.end(), {"-i", subs.soft});
  args.insert(args.end(), {"-filter_complex", graph, "-map", "[v]"});
  for (int a = 0; a < audio_tracks; ++a) {
    args.insert(args.end(), {"-map", std::format("[a{}]", a)});
  }
  if (!subs.soft.empty()) {
    args.insert(args.end(), {"-map", std::format("{}:s", clips.size()), "-c:s",
                             SubtitleCodec(output)});
  }
  const auto* enc = std::ranges::find(kEncoders, encoder, &Encoder::name);
  const std::string quality(enc == kEncoders.end() ? "23" : enc->quality);
  args.insert(args.end(), {"-c:v", std::string(encoder)});
  if (encoder == "libx264") {
    args.insert(args.end(), {"-preset", "veryfast", "-crf", quality});
  } else {
    args.insert(args.end(),
                {"-preset", "p5", "-rc", "vbr", "-cq", quality, "-b:v", "0"});
  }
  args.insert(args.end(),
              {"-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "192k"});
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
