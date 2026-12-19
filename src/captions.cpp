#include "captions.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <format>
#include <utility>

namespace physicscut {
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

// H:MM:SS.cc (ASS centiseconds)
std::string AssStamp(Ms ms) {
  ms = std::max<Ms>(0, ms);
  return std::format("{}:{:02}:{:02}.{:02}", ms / 3'600'000, (ms / 60'000) % 60,
                     (ms / 1000) % 60, (ms % 1000) / 10);
}

std::string AssEscape(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    if (ch == '\r') continue;
    if (ch == '\n') {
      out += "\\N";
    } else if (ch == '{' || ch == '}') {
      out += '\\';
      out += ch;
    } else {
      out += ch;
    }
  }
  return out;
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

std::string ToAss(const std::vector<Caption>& captions,
                  const std::vector<std::string>& speaker_names,
                  bool include_names) {
  // Matches Theme.speakerInk (#65B2F1, #6FC082, #D79F4C, #ED8B8B) in ASS BGR.
  constexpr std::array<std::string_view, 4> kSpeakerBgr = {"F1B265", "82C06F",
                                                           "4C9FD7", "8B8BED"};
  std::string out =
      "[Script Info]\n"
      "ScriptType: v4.00+\n"
      "PlayResX: 1920\n"
      "PlayResY: 1080\n"
      "ScaledBorderAndShadow: yes\n"
      "\n"
      "[V4+ Styles]\n"
      "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
      "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, "
      "ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, "
      "MarginL, MarginR, MarginV, Encoding\n"
      // BorderStyle=4 (libass): one unified BackColour box padded by Shadow,
      // avoiding overlapping per-run boxes when speaker colors change inline.
      "Style: Default,Geist,43,&H00FFFFFF,&H00FFFFFF,&H00000000,&H47000000,"
      "-1,0,0,0,100,100,0,0,4,0,12,2,80,80,76,1\n"
      "\n"
      "[Events]\n"
      "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, "
      "Effect, Text\n";
  for (const Caption& c : captions) {
    std::string body = AssEscape(c.text);
    if (include_names && c.speaker > 0) {
      const auto idx = static_cast<std::size_t>(c.speaker - 1);
      if (idx < speaker_names.size() && !speaker_names.at(idx).empty()) {
        const std::string_view color = kSpeakerBgr.at(idx % kSpeakerBgr.size());
        body = std::format("{{\\c&H{}&}}{}{{\\c&HFFFFFF&}}  {}", color,
                           AssEscape(speaker_names.at(idx)), body);
      }
    }
    out += std::format("Dialogue: 0,{},{},Default,,0,0,0,,{}\n",
                       AssStamp(c.start), AssStamp(c.end), body);
  }
  return out;
}

std::vector<Caption> Remap(const std::vector<Caption>& captions,
                           const std::vector<Clip>& clips) {
  std::vector<Caption> out;
  const Caption* last = nullptr;  // caption the previous piece came from
  Ms before = 0;
  for (const Clip& r : clips) {
    for (const Caption& c : captions) {
      if (c.source != r.source) continue;
      const Ms s = std::max(c.start, r.in);
      const Ms e = std::min(c.end, r.out);
      if (s >= e) continue;
      const Ms start = before + (s - r.in);
      const Ms end = before + (e - r.in);
      // A caption spanning a cut closes up with it.
      if (last == &c && out.back().end == start) {
        out.back().end = end;
      } else {
        out.push_back(
            {.start = start, .end = end, .text = c.text, .speaker = c.speaker});
      }
      last = &c;
    }
    before += r.out - r.in;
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

namespace {

std::size_t SplitIndex(std::string_view text, int text_pos, double ratio) {
  if (text.empty()) return 0;
  std::size_t cut = 0;
  if (text_pos > 0 && static_cast<std::size_t>(text_pos) < text.size()) {
    cut = static_cast<std::size_t>(text_pos);
  } else {
    const auto target = static_cast<std::size_t>(
        std::clamp(ratio, 0.0, 1.0) * static_cast<double>(text.size()));
    std::size_t best = std::string_view::npos;
    std::size_t best_dist = text.size();
    for (std::size_t p = 0; p < text.size(); ++p) {
      if (text[p] != ' ' && text[p] != '\n') continue;
      const std::size_t dist = p > target ? p - target : target - p;
      if (dist < best_dist) {
        best_dist = dist;
        best = p;
      }
    }
    cut = best != std::string_view::npos ? best : target;
  }
  // Never slice inside a UTF-8 continuation byte.
  while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0U) == 0x80U) {
    --cut;
  }
  return cut;
}

// Where caption i may sit. Tolerates captions that already overlap.
std::pair<Ms, Ms> Room(const std::vector<Caption>& c, std::size_t i, Ms limit) {
  const Caption& cur = c.at(i);
  const Ms lo = i > 0 && c.at(i - 1).source == cur.source
                    ? std::min(c.at(i - 1).end, cur.start)
                    : 0;
  Ms hi = limit > 0 ? std::max(limit, cur.end) : INT64_MAX;
  if (i + 1 < c.size() && c.at(i + 1).source == cur.source) {
    hi = std::max(c.at(i + 1).start, cur.end);
  }
  return {lo, hi};
}

}  // namespace

bool RetimeCaption(std::vector<Caption>& captions, std::size_t i, Ms start,
                   Ms end, Ms limit) {
  if (i >= captions.size()) return false;
  const auto [lo, hi] = Room(captions, i, limit);
  if (hi - lo < kMinCaption) return false;
  start = std::clamp(start, lo, std::min(end, hi) - kMinCaption);
  end = std::clamp(end, start + kMinCaption, hi);
  Caption& c = captions.at(i);
  if (c.start == start && c.end == end) return false;
  c.start = start;
  c.end = end;
  return true;
}

bool MoveCaption(std::vector<Caption>& captions, std::size_t i, Ms start,
                 Ms limit) {
  if (i >= captions.size()) return false;
  const auto [lo, hi] = Room(captions, i, limit);
  Caption& c = captions.at(i);
  const Ms length = c.end - c.start;
  start = std::clamp(start, lo, std::max(lo, hi - length));
  if (start == c.start) return false;
  c.start = start;
  c.end = start + length;
  return true;
}

std::optional<std::size_t> InsertCaption(std::vector<Caption>& captions, Ms at,
                                         Ms limit, int source, Ms length) {
  if (at < 0 || CaptionAt(captions, at, source) >= 0) return std::nullopt;
  const auto next = std::ranges::upper_bound(
      captions, std::pair{source, at}, {},
      [](const Caption& c) { return std::pair{c.source, c.start}; });
  Ms end = at + length;
  if (next != captions.end() && next->source == source) {
    end = std::min(end, next->start);
  }
  if (limit > 0) end = std::min(end, limit);
  if (end - at < kMinCaption) return std::nullopt;
  const auto it = captions.insert(
      next, {.start = at, .end = end, .text = {}, .source = source});
  return static_cast<std::size_t>(it - captions.begin());
}

bool SplitCaption(std::vector<Caption>& captions, std::size_t i, Ms at_ms,
                  int text_pos) {
  if (i >= captions.size()) return false;
  const Caption orig = captions.at(i);
  const Ms span = orig.end - orig.start;
  if (span < 2 * kMinCaption) return false;

  const Ms lo = orig.start + kMinCaption;
  const Ms hi = orig.end - kMinCaption;
  const bool has_time = at_ms >= lo && at_ms <= hi;
  const double time_ratio = has_time ? static_cast<double>(at_ms - orig.start) /
                                           static_cast<double>(span)
                                     : 0.5;

  const std::size_t cut = SplitIndex(orig.text, text_pos, time_ratio);
  const std::string_view view = orig.text;
  std::string left(Trim(view.substr(0, cut)));
  std::string right(Trim(view.substr(cut)));

  Ms mid = at_ms;
  if (!has_time) {
    const std::size_t total = left.size() + right.size();
    const double text_ratio = total > 0 ? static_cast<double>(left.size()) /
                                              static_cast<double>(total)
                                        : 0.5;
    mid = std::clamp(
        orig.start + static_cast<Ms>(text_ratio * static_cast<double>(span)),
        lo, hi);
  }

  captions.at(i) = {.start = orig.start,
                    .end = mid,
                    .text = std::move(left),
                    .speaker = orig.speaker,
                    .source = orig.source};
  captions.insert(captions.begin() + static_cast<std::ptrdiff_t>(i + 1),
                  {.start = mid,
                   .end = orig.end,
                   .text = std::move(right),
                   .speaker = orig.speaker,
                   .source = orig.source});
  return true;
}

int CaptionAt(const std::vector<Caption>& captions, Ms t, int source) {
  // Sorted by (source, start): the last one starting at or before t.
  const auto it = std::ranges::upper_bound(
      captions, std::pair{source, t}, {},
      [](const Caption& c) { return std::pair{c.source, c.start}; });
  if (it == captions.begin()) return -1;
  const auto prev = std::prev(it);
  return prev->source == source && t < prev->end
             ? static_cast<int>(prev - captions.begin())
             : -1;
}

Engine EngineOf(std::string_view filename) {
  const std::string lower = Lower(filename);
  const auto has = [&](std::string_view part) {
    return lower.find(part) != std::string::npos;
  };
  if (lower.starts_with("mmproj")) return Engine::kProjector;
  if (has("sortformer") || has("diar")) return Engine::kDiarizer;
  // Underdog Bark is a parakeet-tdt finetune (scripts/convert-bark.py).
  if (has("parakeet") || has("bark")) return Engine::kParakeet;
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

namespace {

std::vector<std::string> AudioInputArgs(std::string_view source, int track,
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
  return args;
}

}  // namespace

std::vector<std::string> AudioDecodeArgs(std::string_view source, int track,
                                         int track_count) {
  auto args = AudioInputArgs(source, track, track_count);
  args.insert(args.end(),
              {"-ac", "1", "-ar", "16000", "-f", "f32le", "pipe:1"});
  return args;
}

std::vector<std::string> AudioWavArgs(std::string_view source, int track,
                                      int track_count) {
  auto args = AudioInputArgs(source, track, track_count);
  args.insert(args.end(), {"-ac", "1", "-ar", "16000", "-c:a", "pcm_f32le",
                           "-f", "wav", "pipe:1"});
  return args;
}

std::vector<std::string> AudioEncodeArgs(std::string_view source, int track,
                                         int track_count) {
  auto args = AudioInputArgs(source, track, track_count);
  args.insert(args.end(), {"-ac", "1", "-ar", "16000", "-c:a", "libmp3lame",
                           "-b:a", "64k", "-f", "mp3", "pipe:1"});
  return args;
}

}  // namespace physicscut
