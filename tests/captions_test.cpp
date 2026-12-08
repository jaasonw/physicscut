#include "captions.h"

#include <algorithm>
#include <string>
#include <vector>

#include "check.h"
#include "peaks.h"

using physicscut::Caption;
using physicscut::Engine;
using physicscut::Word;
using Caps = std::vector<Caption>;

namespace {

void Grouping() {
  const std::vector<Word> words{
      {0, 300, " Do"},       {300, 500, " not"},     {500, 800, " sho"},
      {800, 900, "ot"},      {900, 1'000, " that,"}, {1'100, 1'300, " fake."},
      {1'400, 1'600, " Go"}, {3'000, 3'200, " now"},
  };
  CHECK(physicscut::GroupWords(words) ==
        (Caps{
            {0, 1'300, "Do not shoot that, fake."},
            {1'400, 1'600, "Go"},   // after "."
            {3'000, 3'200, "now"},  // after pause
        }));
  // Width limit breaks before the word that would overflow.
  const auto narrow = physicscut::GroupWords(words, 12);
  CHECK(narrow.size() > 3);
  CHECK(narrow[0].text == "Do not shoot");
  CHECK(physicscut::GroupWords({}).empty());
}

void Formats() {
  const Caps c{{1'500, 3'250, "Hello"}, {3'723'004, 3'724'000, "Bye"}};
  CHECK(physicscut::ToSrt(c) ==
        "1\n00:00:01,500 --> 00:00:03,250\nHello\n\n"
        "2\n01:02:03,004 --> 01:02:04,000\nBye\n\n");
  CHECK(physicscut::ToVtt(c).starts_with(
      "WEBVTT\n\n00:00:01.500 --> 00:00:03.250\n"));

  const Caps styled{
      {1'500, 3'250, "Hello {world}\nline 2", 1},
      {4'000, 5'000, "No speaker", 0},
  };
  const std::string ass = physicscut::ToAss(styled, {"Jay"}, true);
  CHECK(ass.find("PlayResX: 1920") != std::string::npos);
  CHECK(ass.find("&H47000000,-1,0,0,0,100,100,0,0,4,0,12,") !=
        std::string::npos);
  CHECK(
      ass.find("Dialogue: 0,0:00:01.50,0:00:03.25,Default,,0,0,0,,"
               "{\\c&HF1B265&}Jay{\\c&HFFFFFF&}  Hello \\{world\\}\\Nline 2") !=
      std::string::npos);
  CHECK(ass.find("Dialogue: 0,0:00:04.00,0:00:05.00,Default,,0,0,0,,"
                 "No speaker") != std::string::npos);
  const std::string ass_no_names = physicscut::ToAss(styled, {"Jay"}, false);
  CHECK(ass_no_names.find("Jay") == std::string::npos);
}

void Remapping() {
  // Keep [0,2000) and [5000,9000).
  const std::vector<physicscut::Clip> clips{{0, 0, 2'000}, {0, 5'000, 9'000}};
  const Caps src{
      {500, 1'500, "kept"},
      {1'500, 6'000, "spans the cut"},
      {2'500, 4'000, "inside the cut"},
      {8'000, 9'500, "runs past the end"},
  };
  CHECK(physicscut::Remap(src, clips) ==
        (Caps{
            {500, 1'500, "kept"},
            {1'500, 3'000, "spans the cut"},
            {5'000, 6'000, "runs past the end"},
        }));

  // Two videos, the second played first and the first cut in two.
  Caps two{{0, 1'000, "a0"}, {3'000, 5'000, "a1"}};
  two.push_back({.start = 500, .end = 1'500, .text = "b", .source = 1});
  CHECK(physicscut::Remap(two,
                          {{1, 0, 2'000}, {0, 4'000, 6'000}, {0, 0, 4'000}}) ==
        (Caps{{500, 1'500, "b"},
              {2'000, 3'000, "a1"},
              {4'000, 5'000, "a0"},
              {7'000, 8'000, "a1"}}));
  CHECK(physicscut::CaptionAt(two, 600, 1) == 2);
  CHECK(physicscut::CaptionAt(two, 1'200) == -1);
  CHECK(physicscut::InsertCaption(two, 1'600, 9'000, 1) == 3U);
  CHECK(two[3].source == 1);
  CHECK(two[3].end == 3'600);  // b's neighbours in video 0 don't limit it
}

void Lookup() {
  const Caps c{{1'000, 2'000, "a"}, {3'000, 4'000, "b"}};
  CHECK(physicscut::CaptionAt(c, 999) == -1);
  CHECK(physicscut::CaptionAt(c, 1'000) == 0);
  CHECK(physicscut::CaptionAt(c, 2'500) == -1);
  CHECK(physicscut::CaptionAt(c, 3'999) == 1);
  CHECK(physicscut::CaptionAt({}, 0) == -1);
}

void Models() {
  CHECK(physicscut::EngineOf("ggml-parakeet-tdt-0.6b-v3-q8_0.bin") ==
        Engine::kParakeet);
  CHECK(physicscut::EngineOf("ggml-bark-3.0-q8_0.bin") == Engine::kParakeet);
  CHECK(physicscut::EngineOf("ggml-silero-v6.2.0.bin") == Engine::kVad);
  CHECK(physicscut::EngineOf("ggml-large-v3-turbo-q5_0.bin") ==
        Engine::kWhisper);
  CHECK(physicscut::ModelName("ggml-distil-large-v3.5.bin") ==
        "distil-large-v3.5");
  CHECK(physicscut::ModelName("Qwen3-ASR-1.7B-Q8_0.gguf") ==
        "Qwen3-ASR-1.7B-Q8_0");
}

void Qwen() {
  CHECK(physicscut::EngineOf("Qwen3-ASR-1.7B-Q8_0.gguf") == Engine::kQwenAsr);
  CHECK(physicscut::EngineOf("mmproj-Qwen3-ASR-1.7B-Q8_0.gguf") ==
        Engine::kProjector);
  const std::vector<std::string> files{
      "mmproj-Qwen3-ASR-0.6B-Q8_0.gguf", "mmproj-Qwen3-ASR-1.7B-bf16.gguf",
      "mmproj-Qwen3-ASR-1.7B-Q8_0.gguf", "Qwen3-ASR-1.7B-Q8_0.gguf"};
  CHECK(physicscut::FindProjector("Qwen3-ASR-1.7B-Q8_0.gguf", files) ==
        "mmproj-Qwen3-ASR-1.7B-Q8_0.gguf");
  // No exact match: the closest name wins over another model size.
  CHECK(physicscut::FindProjector("qwen3-asr-1.7b-q4_k.gguf", files)
            .starts_with("mmproj-Qwen3-ASR-1.7B"));
  CHECK(physicscut::FindProjector("x.gguf", {"x.gguf"}).empty());

  CHECK(physicscut::ParseQwenAsr("language English<asr_text>Fake. \n") ==
        "Fake.");
  CHECK(physicscut::ParseQwenAsr("no tag") == "no tag");

  const auto w = physicscut::SpreadWords("ab cd  efgh", 1'000, 2'100);
  CHECK(w.size() == 3);
  CHECK(w.front().start == 1'000);
  CHECK(w.front().text == " ab");
  CHECK(w[1].start == w[0].end);
  CHECK(w.back().end == 2'100);
  CHECK(physicscut::SpreadWords("  ", 0, 100).empty());
}

void Speakers() {
  Caps caps{{0, 1'000, "a"},
            {1'000, 2'000, "b"},
            {2'000, 3'000, "c"},
            {5'000, 6'000, "silence"}};
  // The diarizer calls the first voice 2; captions should still start at 1.
  const std::vector<physicscut::SpeakerTurn> turns{
      {0, 1'100, 2}, {1'100, 2'600, 1}, {2'600, 3'000, 2}};
  CHECK(physicscut::AssignSpeakers(caps, turns) == 2);
  CHECK(caps[0].speaker == 1);
  CHECK(caps[1].speaker == 2);  // overlaps voice 1 most
  CHECK(caps[2].speaker == 2);  // 600 ms of voice 1 beats 400 ms of voice 2
  CHECK(caps[3].speaker == 0);

  const auto named = physicscut::WithSpeakerNames(caps, {"Jay", ""});
  CHECK(named[0].text == "Jay: a");
  CHECK(named[1].text == "b");  // empty name: no prefix
  CHECK(named[3].text == "silence");

  // Remap carries the speaker through.
  CHECK(physicscut::Remap(caps, {{0, 0, 3'000}})[1].speaker == 2);
  CHECK(physicscut::EngineOf("diar_streaming_sortformer_4spk-v2.1-Q8_0.gguf") ==
        Engine::kDiarizer);
}

void Editing() {
  Caps c{{1'000, 2'000, "a"}, {3'000, 4'000, "b"}};
  // Drag a's end into b: stops at b's start.
  CHECK(physicscut::RetimeCaption(c, 0, 1'000, 3'500, 10'000));
  CHECK(c[0].end == 3'000);
  // Drag a's start past its end: keeps the minimum length, end stays.
  CHECK(physicscut::RetimeCaption(c, 0, 2'990, 3'000, 10'000));
  CHECK(c[0].start == 3'000 - physicscut::kMinCaption);
  CHECK(c[0].end == 3'000);
  CHECK(!physicscut::RetimeCaption(c, 0, c[0].start, c[0].end, 10'000));
  // The last caption can't run past the media.
  CHECK(physicscut::RetimeCaption(c, 1, 3'000, 20'000, 10'000));
  CHECK(c[1].end == 10'000);

  Caps m{{1'000, 2'000, "a"}, {5'000, 6'000, "b"}};
  CHECK(
      physicscut::MoveCaption(m, 0, 4'500, 0));  // stops against b, same length
  CHECK(m[0].start == 4'000);
  CHECK(m[0].end == 5'000);
  CHECK(physicscut::MoveCaption(m, 0, -500, 0));
  CHECK(m[0].start == 0);
  CHECK(!physicscut::MoveCaption(m, 9, 0, 0));

  Caps ins{{1'000, 2'000, "a"}, {3'000, 4'000, "b"}};
  CHECK(physicscut::InsertCaption(ins, 2'000, 10'000) == 1U);  // fills the gap
  CHECK(ins[1].start == 2'000);
  CHECK(ins[1].end == 3'000);
  CHECK(ins[1].text.empty());
  CHECK(!physicscut::InsertCaption(ins, 1'500, 10'000));  // inside a caption
  CHECK(physicscut::InsertCaption(ins, 9'000, 10'000) == 3U);
  CHECK(ins.back().end == 10'000);  // capped by the media length
  CHECK(!physicscut::InsertCaption(ins, 9'950, 10'000));  // too little room

  // Midpoint word-boundary split preserves speaker and splits proportionally.
  Caps sp{{1'000, 3'000, "First half second half", 2}};
  CHECK(physicscut::SplitCaption(sp, 0));
  CHECK(sp.size() == 2);
  CHECK(sp[0].start == 1'000);
  CHECK(sp[0].end == sp[1].start);
  CHECK(sp[1].end == 3'000);
  CHECK(sp[0].text == "First half");
  CHECK(sp[1].text == "second half");
  CHECK(sp[0].speaker == 2 && sp[1].speaker == 2);

  // Explicit playhead time and cursor split.
  Caps sp_time{{1'000, 5'000, "One two three four", 1}};
  CHECK(physicscut::SplitCaption(sp_time, 0, 2'000, 3));
  CHECK(sp_time.size() == 2);
  CHECK(sp_time[0].end == 2'000 && sp_time[1].start == 2'000);
  CHECK(sp_time[0].text == "One");
  CHECK(sp_time[1].text == "two three four");

  // Too short to leave two kMinCaption pieces.
  Caps tiny{{0, 399, "short", 0}};
  CHECK(!physicscut::SplitCaption(tiny, 0));
  CHECK(!physicscut::SplitCaption(tiny, 5));
}

void Peaks() {
  physicscut::PeakBuilder b(3);
  b.Add(std::vector<float>{0.1F, -0.5F});  // bin spans two chunks
  b.Add(std::vector<float>{0.2F, 0.3F, -0.9F, 0.0F, 0.4F});
  CHECK(b.peaks() == (std::vector<float>{0.5F, 0.9F}));
  b.Finish();  // partial last bin
  CHECK(b.peaks().size() == 3);
  CHECK(b.peaks().back() == 0.4F);
  CHECK(b.loudest() == 0.9F);
  CHECK(b.MaxIn(1, 99) == 0.9F);
  CHECK(b.MaxIn(2, 3) == 0.4F);
  CHECK(b.MaxIn(5, 9) == 0.0F);
  b.Clear();
  CHECK(b.peaks().empty());
}

void Decode() {
  const auto one = physicscut::AudioDecodeArgs("in.mp4", 2, 3);
  CHECK(std::ranges::find(one, "0:a:2") != one.end());
  CHECK(one.back() == "pipe:1");
  const auto mix = physicscut::AudioDecodeArgs("in.mp4", -1, 3);
  CHECK(std::ranges::find(
            mix, "[0:a:0][0:a:1][0:a:2]amix=inputs=3:normalize=0[a]") !=
        mix.end());
  const auto single = physicscut::AudioDecodeArgs("in.mp4", -1, 1);
  CHECK(std::ranges::find(single, "0:a:0") != single.end());

  const auto mp3 = physicscut::AudioEncodeArgs("in.mp4", 1, 2);
  CHECK(std::ranges::find(mp3, "0:a:1") != mp3.end());
  CHECK(std::ranges::find(mp3, "libmp3lame") != mp3.end());
}

}  // namespace

int main() {
  Grouping();
  Formats();
  Remapping();
  Lookup();
  Models();
  Qwen();
  Speakers();
  Editing();
  Peaks();
  Decode();
  return check::Finish("captions_test");
}
