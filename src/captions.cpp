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

std::string Lower(std::string_view s) {
  std::string out(s);
  std::ranges::transform(out, out.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return out;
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
    if (first >= 0) {
      out.push_back(
          {.start = first, .end = last, .text = c.text, .speaker = c.speaker});
    }
  }
  return out;
}

int AssignSpeakers(std::vector<Caption>& captions,
                   const std::vector<SpeakerTurn>& turns) {
  std::vector<int> renumber;  // diarizer id -> order of first appearance
  for (Caption& c : captions) {
    int best = 0;
    Ms best_overlap = 0;
    for (const SpeakerTurn& t : turns) {
      const Ms overlap = std::min(c.end, t.end) - std::max(c.start, t.start);
      if (overlap > best_overlap && t.speaker > 0) {
        best_overlap = overlap;
        best = t.speaker;
      }
    }
    if (best == 0) {
      c.speaker = 0;
      continue;
    }
    const auto at = static_cast<std::size_t>(best);
    if (renumber.size() <= at) renumber.resize(at + 1, 0);
    int& id = renumber.at(at);
    if (id == 0)
      id = static_cast<int>(
               std::ranges::count_if(renumber, [](int n) { return n != 0; })) +
           1;
    c.speaker = id;
  }
  return static_cast<int>(
      std::ranges::count_if(renumber, [](int n) { return n != 0; }));
}

std::vector<Caption> WithSpeakerNames(const std::vector<Caption>& captions,
                                      const std::vector<std::string>& names) {
  std::vector<Caption> out = captions;
  for (Caption& c : out) {
    const auto i = static_cast<std::size_t>(c.speaker - 1);
    if (c.speaker > 0 && i < names.size() && !names.at(i).empty()) {
      c.text = names.at(i) + ": " + c.text;
    }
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
  const std::string lower = Lower(filename);
  const auto has = [&](std::string_view part) {
    return lower.find(part) != std::string::npos;
  };
  if (lower.starts_with("mmproj")) return Engine::kProjector;
  if (has("sortformer") || has("diar")) return Engine::kDiarizer;
  if (has("parakeet")) return Engine::kParakeet;
  if (has("qwen") && has("asr")) return Engine::kQwenAsr;
  if (has("silero") || has("vad")) return Engine::kVad;
  return Engine::kWhisper;
}

std::string FindProjector(std::string_view model,
                          const std::vector<std::string>& files) {
  constexpr std::string_view kPrefix = "mmproj-";
  const std::string want = Lower(model);
  std::string best;
  std::size_t best_len = 0;
  for (const std::string& f : files) {
    const std::string lower = Lower(f);
    if (!lower.starts_with(kPrefix)) continue;
    const std::string_view rest =
        std::string_view(lower).substr(kPrefix.size());
    if (rest == want) return f;
    const auto mismatch = std::ranges::mismatch(rest, want);
    const auto len = static_cast<std::size_t>(mismatch.in1 - rest.begin());
    if (len > best_len) {
      best_len = len;
      best = f;
    }
  }
  return best;
}

std::string ParseQwenAsr(std::string_view output) {
  constexpr std::string_view kTag = "<asr_text>";
  const auto tag = output.find(kTag);
  if (tag != std::string_view::npos) output.remove_prefix(tag + kTag.size());
  return std::string(Trim(output));
}

std::vector<Word> SpreadWords(std::string_view text, Ms start, Ms end) {
  std::vector<std::string_view> parts;
  std::size_t chars = 0;
  for (std::size_t i = 0; i < text.size();) {
    const auto b = text.find_first_not_of(' ', i);
    if (b == std::string_view::npos) break;
    const auto e = std::min(text.find(' ', b), text.size());
    parts.push_back(text.substr(b, e - b));
    chars += e - b + 1;  // count the space too
    i = e;
  }
  std::vector<Word> out;
  const Ms span = std::max<Ms>(0, end - start);
  const auto time_at = [&](std::size_t c) {
    return start + (static_cast<Ms>(c) * span / static_cast<Ms>(chars));
  };
  std::size_t done = 0;
  for (const std::string_view w : parts) {
    const Ms a = time_at(done);
    done += w.size() + 1;
    out.push_back(
        {.start = a, .end = time_at(done), .text = " " + std::string(w)});
  }
  return out;
}

std::string ModelName(std::string_view filename) {
  if (filename.starts_with("ggml-")) filename.remove_prefix(5);
  for (const std::string_view ext : {".bin", ".gguf"}) {
    if (filename.ends_with(ext)) filename.remove_suffix(ext.size());
  }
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
