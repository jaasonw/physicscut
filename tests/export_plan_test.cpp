#include "export_plan.h"

#include <algorithm>
#include <string>
#include <vector>

#include "check.h"

using pbsub::Range;
using Clips = std::vector<Range>;
using Args = std::vector<std::string>;

namespace {

void Basics() {
  CHECK(pbsub::Seconds(0) == "0.000");
  CHECK(pbsub::Seconds(61'005) == "61.005");
  CHECK(pbsub::MergeTouching({{0, 1'000}, {1'000, 2'000}, {3'000, 4'000}}) ==
        (Clips{{0, 2'000}, {3'000, 4'000}}));
}

void Keyframes() {
  const auto k = pbsub::ParseKeyframes(
      "0.800000,K__\n0.000000,K__\n0.016667,___\nN/A,K__\n0.400000,K_\n");
  CHECK(k == (std::vector<pbsub::Ms>{0, 400, 800}));
  CHECK(pbsub::ParseKeyframes("").empty());

  const Clips clips{{500, 1'000}, {800, 900}, {1'700, 2'000}};
  CHECK(pbsub::SnapStarts(clips, k) ==
        (Clips{{400, 1'000}, {800, 900}, {800, 2'000}}));
  CHECK(pbsub::MaxSnap(clips, k) == 900);
  CHECK(pbsub::SnapStarts(clips, {}) == clips);
}

void Concat() {
  const auto s = pbsub::ConcatScript("X:/it's.mp4", {{400, 1'500}});
  CHECK(s ==
        "ffconcat version 1.0\n"
        "file 'X:/it'\\''s.mp4'\n"
        "inpoint 0.400\n"
        "outpoint 1.500\n");
  const Args a = pbsub::LosslessArgs("list.txt", "out.mp4");
  CHECK(a.back() == "out.mp4");
  CHECK(std::ranges::find(a, "copy") != a.end());
}

void Reencode() {
  const Args a = pbsub::ReencodeArgs("in.mp4", {{1'000, 2'500}, {4'000, 5'000}},
                                     2, "hevc_nvenc", "out.mp4");
  const auto at = [&](std::string_view v) { return std::ranges::find(a, v); };
  CHECK(at("-filter_complex") != a.end());
  CHECK(*(at("-filter_complex") + 1) ==
        "[0:v:0][0:a:0][0:a:1][1:v:0][1:a:0][1:a:1]"
        "concat=n=2:v=1:a=2[v][a0][a1]");
  CHECK(*(at("-ss") + 1) == "1.000");
  CHECK(*(at("-t") + 1) == "1.500");
  CHECK(at("[a1]") != a.end());
  CHECK(*(at("-c:v") + 1) == "hevc_nvenc");
  CHECK(*(at("-cq") + 1) == "26");

  const Args silent =
      pbsub::ReencodeArgs("in.mp4", {{0, 1'000}}, 0, "libx264", "o.mp4");
  CHECK(std::ranges::find(silent, "[0:v:0]concat=n=1:v=1:a=0[v]") !=
        silent.end());
  CHECK(*(std::ranges::find(silent, "-crf") + 1) == "18");
}

void Subtitles() {
  CHECK(pbsub::SubtitleCodec("out.mp4") == "mov_text");
  CHECK(pbsub::SubtitleCodec("X:/a.b/OUT.MKV") == "srt");
  CHECK(pbsub::SubtitleCodec("out.webm") == "webvtt");

  const Args ll = pbsub::LosslessArgs("list.txt", "out.mkv", "subs.srt");
  const auto at = [&](const Args& a, std::string_view v) {
    return std::ranges::find(a, v);
  };
  CHECK(*(at(ll, "-map") + 1) == "0");
  CHECK(at(ll, "1:s") != ll.end());
  CHECK(*(at(ll, "-c:s") + 1) == "srt");

  const Args re =
      pbsub::ReencodeArgs("in.mp4", {{0, 1'000}, {2'000, 3'000}}, 1, "libx264",
                          "out.mp4", {.soft = "C:/t/s.srt", .burn = "s.srt"});
  CHECK(*(at(re, "-filter_complex") + 1) ==
        "[0:v:0][0:a:0][1:v:0][1:a:0]concat=n=2:v=1:a=1[cv][a0];"
        "[cv]subtitles=filename='s.srt'[v]");
  CHECK(at(re, "2:s") != re.end());  // after the two clip inputs
  CHECK(*(at(re, "-c:s") + 1) == "mov_text");
}

void Progress() {
  CHECK(pbsub::ParseProgress("out_time_us=1234567") == 1'234);
  CHECK(!pbsub::ParseProgress("out_time_us=N/A"));
  CHECK(!pbsub::ParseProgress("frame=12"));
}

}  // namespace

int main() {
  Basics();
  Keyframes();
  Concat();
  Reencode();
  Subtitles();
  Progress();
  return check::Finish("export_plan_test");
}
