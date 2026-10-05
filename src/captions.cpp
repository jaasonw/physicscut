#include "captions.h"

#include <algorithm>
#include <cctype>
#include <format>

namespace pbsub {
namespace {

std::string_view Trim(std::string_view s) {
  const auto b = s.find_first_not_of(" \t\r\n");
  if (b == std::string_view::npos) return {};
  const auto e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}

bool EndsSentence(std::string_view text) {
  text = Trim(text);
  return !text.empty() &&
         (text.back() == '.' || text.back() == '?' || text.back() == '!');
}

// HH:MM:SS<sep>mmm
std::string Stamp(Ms ms, char sep) {
  ms = std::max<Ms>(0, ms);
  return std::format("{:02}:{:02}:{:02}{}{:03}", ms / 3'600'000,
                     ms / 60'000 % 60, ms / 1000 % 60, sep, ms % 1000);
}

}  // namespace

std::vector<Caption> GroupWords(const std::vector<Word>& words,
                                std::size_t max_chars, Ms max_gap) {
  std::vector<Caption> out;
  Caption cur{.start = 0, .end = 0, .text = {}};
  const auto flush = [&] {
    const std::string_view t = Trim(cur.text);
    if (!t.empty())
      out.push_back(
          {.start = cur.start, .end = cur.end, .text = std::string(t)});
    cur.text.clear();
  };
  for (const Word& w : words) {
    const bool starts_word = !w.text.empty() && w.text.front() == ' ';
    const bool too_long =
        starts_word && Trim(cur.text).size() + w.text.size() > max_chars;
    const bool paused = w.start - cur.end > max_gap;
    if (!cur.text.empty() &&
        (too_long || paused || (starts_word && EndsSentence(cur.text)))) {
      flush();
    }
    if (cur.text.empty()) cur.start = w.start;
    cur.text += w.text;
    cur.end = w.end;
  }
  flush();
  return out;
}

std::string ToSrt(const std::vector<Caption>& captions) {
  std::string out;
  for (std::size_t i = 0; i < captions.size(); ++i) {
    const Caption& c = captions[i];
    out += std::format("{}\n{} --> {}\n{}\n\n", i + 1, Stamp(c.start, ','),
                       Stamp(c.end, ','), c.text);
  }
  return out;
}

std::string ToVtt(const std::vector<Caption>& captions) {
  std::string out = "WEBVTT\n\n";
  for (const Caption& c : captions) {
    out += std::format("{} --> {}\n{}\n\n", Stamp(c.start, '.'),
                       Stamp(c.end, '.'), c.text);
  }
  return out;
}

std::vector<Caption> Remap(const std::vector<Caption>& captions,
                           const std::vector<Range>& clips) {
  std::vector<Caption> out;
  for (const Caption& c : captions) {
    Ms before = 0;
    Ms first = -1;
    Ms last = -1;
    for (const Range& r : clips) {
      const Ms s = std::max(c.start, r.start);
      const Ms e = std::min(c.end, r.end);
      if (s < e) {
        if (first < 0) first = before + (s - r.start);
        last = before + (e - r.start);
      }
      before += r.end - r.start;
    }
    if (first >= 0)
      out.push_back({.start = first, .end = last, .text = c.text});
  }
  return out;
}

int CaptionAt(const std::vector<Caption>& captions, Ms t) {
  // Captions are sorted by start; find the last one starting at or before t.
  const auto it = std::ranges::upper_bound(captions, t, {}, &Caption::start);
  if (it == captions.begin()) return -1;
  const auto prev = std::prev(it);
  return t < prev->end ? static_cast<int>(prev - captions.begin()) : -1;
}

Engine EngineOf(std::string_view filename) {
  std::string lower(filename);
  std::ranges::transform(lower, lower.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  if (lower.find("parakeet") != std::string::npos) return Engine::kParakeet;
  if (lower.find("silero") != std::string::npos ||
      lower.find("vad") != std::string::npos)
    return Engine::kVad;
  return Engine::kWhisper;
}

std::string ModelName(std::string_view filename) {
  if (filename.starts_with("ggml-")) filename.remove_prefix(5);
  if (filename.ends_with(".bin")) filename.remove_suffix(4);
  return std::string(filename);
}

std::vector<std::string> AudioDecodeArgs(std::string_view source, int track,
                                         int track_count) {
  std::vector<std::string> args = {"-hide_banner", "-v", "error", "-i",
                                   std::string(source)};
  if (track < 0 && track_count > 1) {
    std::string graph;
    for (int i = 0; i < track_count; ++i) graph += std::format("[0:a:{}]", i);
    graph += std::format("amix=inputs={}:normalize=0[a]", track_count);
    args.insert(args.end(), {"-filter_complex", graph, "-map", "[a]"});
  } else {
    args.insert(args.end(),
                {"-map", std::format("0:a:{}", std::max(0, track))});
  }
  args.insert(args.end(),
              {"-ac", "1", "-ar", "16000", "-f", "f32le", "pipe:1"});
  return args;
}

}  // namespace pbsub
