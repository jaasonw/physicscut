#include "export_plan.h"

#include <algorithm>
#include <string>
#include <vector>

#include "check.h"

using physicscut::Range;
using Clips = std::vector<Range>;
using Args = std::vector<std::string>;

namespace {

std::vector<physicscut::Segment> Segs(const char* file, const Clips& clips,
                                      int tracks) {
  std::vector<physicscut::Segment> out;
  for (const Range& r : clips) {
    out.push_back({.file = file, .range = r, .audio_tracks = tracks});
  }
  return out;
}

void Basics() {
  CHECK(physicscut::Seconds(0) == "0.000");
  CHECK(physicscut::Seconds(61'005) == "61.005");
}

void Keyframes() {
  const auto k = physicscut::ParseKeyframes(
      "0.800000,K__\n0.000000,K__\n0.016667,___\nN/A,K__\n0.400000,K_\n");
  CHECK(k == (std::vector<physicscut::Ms>{0, 400, 800}));
  CHECK(physicscut::ParseKeyframes("").empty());

  const Clips clips{{500, 1'000}, {800, 900}, {1'700, 2'000}};
  CHECK(physicscut::SnapStarts(clips, k) ==
        (Clips{{400, 1'000}, {800, 900}, {800, 2'000}}));
  CHECK(physicscut::MaxSnap(clips, k) == 900);
  CHECK(physicscut::SnapStarts(clips, {}) == clips);

  CHECK(physicscut::StepKeyframe(k, 0, 1) == 400);
  CHECK(physicscut::StepKeyframe(k, 400, 1) == 800);
  CHECK(physicscut::StepKeyframe(k, 800, 1) == 800);
  CHECK(physicscut::StepKeyframe(k, 800, -1) == 400);
  CHECK(physicscut::StepKeyframe(k, 410, -1) == 0);
  CHECK(physicscut::StepKeyframe({}, 500, 1) == 500);

  CHECK(physicscut::ClipOutputPath("X:/out.mp4", 0, 2) == "X:/out-clip-01.mp4");
  CHECK(physicscut::ClipOutputPath("X:/out.mp4", 9, 100) ==
        "X:/out-clip-010.mp4");
}

void Concat() {
  const auto s =
      physicscut::ConcatScript(Segs("X:/it's.mp4", {{400, 1'500}}, 0));
  CHECK(s ==
        "ffconcat version 1.0\n"
        "file 'X:/it'\\''s.mp4'\n"
        "inpoint 0.400\n"
        "outpoint 1.500\n");
  const Args a = physicscut::LosslessArgs("list.txt", "out.mp4");
  CHECK(a.back() == "out.mp4");
  CHECK(std::ranges::find(a, "copy") != a.end());

  const Args one_track =
      physicscut::LosslessArgs("list.txt", "out.mp4", {}, 1, 90, 0);
  CHECK(std::ranges::find(one_track, "0:a:1") != one_track.end());
  const auto rot = std::ranges::find(one_track, "-display_rotation");
  CHECK(rot != one_track.end() && *(rot + 1) == "-90");

  const Args muted = physicscut::LosslessArgs("list.txt", "out.mp4", {},
                                              physicscut::kAudioNone, 90, -90);
  CHECK(std::ranges::find(muted, "-an") != muted.end());
  const auto rot2 = std::ranges::find(muted, "-display_rotation");
  CHECK(rot2 != muted.end() && *(rot2 + 1) == "180");
}

void Reencode() {
  const Args a = physicscut::ReencodeArgs(
      Segs("in.mp4", {{1'000, 2'500}, {4'000, 5'000}}, 2), "hevc_nvenc",
      "out.mp4");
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
  CHECK(at("-tag:v") != a.end() && *(at("-tag:v") + 1) == "hvc1");

  const Args vt =
      physicscut::ReencodeArgs(Segs("in.mp4", {{0, 1'000}}, 0),
                               "hevc_videotoolbox", "o.mp4", {}, -1, 0, 0, 1);
  const auto vt_at = [&](std::string_view v) {
    return std::ranges::find(vt, v);
  };
  CHECK(*(vt_at("-c:v") + 1) == "hevc_videotoolbox");
  CHECK(*(vt_at("-q:v") + 1) == "60");
  CHECK(vt_at("-tag:v") != vt.end() && *(vt_at("-tag:v") + 1) == "hvc1");

  const Args vt_mkv = physicscut::ReencodeArgs(Segs("in.mp4", {{0, 1'000}}, 0),
                                               "hevc_videotoolbox", "o.mkv");
  CHECK(std::ranges::find(vt_mkv, "-tag:v") == vt_mkv.end());

  const Args silent = physicscut::ReencodeArgs(Segs("in.mp4", {{0, 1'000}}, 0),
                                               "libx264", "o.mp4");
  CHECK(std::ranges::find(silent, "[0:v:0]concat=n=1:v=1:a=0[v]") !=
        silent.end());
  CHECK(*(std::ranges::find(silent, "-crf") + 1) == "18");

  const Args rotated =
      physicscut::ReencodeArgs(Segs("in.mp4", {{0, 1'000}}, 2), "libx264",
                               "o.mp4", {.soft = {}, .burn = "s.srt"}, 1, 90);
  const auto fc = std::ranges::find(rotated, "-filter_complex");
  CHECK(fc != rotated.end() &&
        *(fc + 1) ==
            "[0:v:0][0:a:1]concat=n=1:v=1:a=1[cv][a0];"
            "[cv]transpose=1,subtitles=filename='s.srt'[v]");

  const Args stripped =
      physicscut::ReencodeArgs(Segs("in.mp4", {{0, 1'000}}, 2), "libx264",
                               "o.mp4", {}, physicscut::kAudioNone, 270);
  CHECK(std::ranges::find(stripped, "-an") != stripped.end());
  const auto sfc = std::ranges::find(stripped, "-filter_complex");
  CHECK(sfc != stripped.end() &&
        *(sfc + 1) == "[0:v:0]concat=n=1:v=1:a=0[cv];[cv]transpose=2[v]");

  const Args scaled =
      physicscut::ReencodeArgs(Segs("in.mp4", {{0, 1'000}}, 0), "libx264",
                               "o.mkv", {}, physicscut::kAudioNone, 0, 720, 2);
  CHECK(*(std::ranges::find(scaled, "-crf") + 1) == "28");
  CHECK(std::ranges::find(scaled, "-movflags") == scaled.end());
  const auto scfc = std::ranges::find(scaled, "-filter_complex");
  CHECK(scfc != scaled.end() &&
        *(scfc + 1) ==
            "[0:v:0]concat=n=1:v=1:a=0[cv];"
            "[cv]scale='if(gt(iw,ih),-2,720)':'if(gt(iw,ih),720,-2)'[v]");
}

void MixedVideos() {
  // b.mp4 has no audio and another shape: silence and letterboxing.
  std::vector<physicscut::Segment> segs = Segs("a.mp4", {{0, 1'000}}, 1);
  segs.push_back({.file = "b.mp4", .range = {500, 2'500}, .audio_tracks = 0});
  const Args a =
      physicscut::ReencodeArgs(segs, "libx264", "o.mp4", {}, -1, 0, 0, 0,
                               {.width = 1920, .height = 1080});
  const auto at = [&](std::string_view v) { return std::ranges::find(a, v); };
  CHECK(*(at("-filter_complex") + 1) ==
        "[0:v:0]scale=1920:1080:force_original_aspect_ratio=decrease,"
        "pad=1920:1080:-1:-1,setsar=1[f0];"
        "[1:v:0]scale=1920:1080:force_original_aspect_ratio=decrease,"
        "pad=1920:1080:-1:-1,setsar=1[f1];"
        "[f0][0:a:0][f1][2:a]concat=n=2:v=1:a=1[v][a0]");
  CHECK(at("anullsrc=r=48000:cl=stereo") != a.end());
  CHECK(*(at("anullsrc=r=48000:cl=stereo") - 2) == "2.000");  // -t of b's clip
  CHECK(physicscut::ConcatScript(segs) ==
        "ffconcat version 1.0\n"
        "file 'a.mp4'\ninpoint 0.000\noutpoint 1.000\n"
        "file 'b.mp4'\ninpoint 0.500\noutpoint 2.500\n");
}

void Subtitles() {
  CHECK(physicscut::SubtitleCodec("out.mp4") == "mov_text");
  CHECK(physicscut::SubtitleCodec("X:/a.b/OUT.MKV") == "srt");
  CHECK(physicscut::SubtitleCodec("out.webm") == "webvtt");

  const Args ll = physicscut::LosslessArgs("list.txt", "out.mkv", "subs.srt");
  const auto at = [&](const Args& a, std::string_view v) {
    return std::ranges::find(a, v);
  };
  CHECK(*(at(ll, "-map") + 1) == "0");
  CHECK(at(ll, "1:s") != ll.end());
  CHECK(*(at(ll, "-c:s") + 1) == "srt");

  const Args re = physicscut::ReencodeArgs(
      Segs("in.mp4", {{0, 1'000}, {2'000, 3'000}}, 1), "libx264", "out.mp4",
      {.soft = "C:/t/s.srt", .burn = "s.srt"});
  CHECK(*(at(re, "-filter_complex") + 1) ==
        "[0:v:0][0:a:0][1:v:0][1:a:0]concat=n=2:v=1:a=1[cv][a0];"
        "[cv]subtitles=filename='s.srt'[v]");
  CHECK(at(re, "2:s") != re.end());  // after the two clip inputs
  CHECK(*(at(re, "-c:s") + 1) == "mov_text");
}

void Encoders() {
  const auto list = physicscut::ParseEncoders(
      "Encoders:\n"
      " V..... = Video\n"
      " ------\n"
      " V....D libx264              H.264\n"
      " V....D hevc_videotoolbox    HEVC\n"
      " A....D aac                  AAC\n"
      " V....D h264_videotoolbox    H.264\n");
  CHECK(list.size() == 3);
  CHECK(list[0].name == "libx264");
  CHECK(list[1].name == "h264_videotoolbox");
  CHECK(list[2].name == "hevc_videotoolbox");
  CHECK(physicscut::ParseEncoders("").empty());

  const Args probe = physicscut::EncoderProbeArgs("h264_videotoolbox");
  CHECK(*(std::ranges::find(probe, "-c:v") + 1) == "h264_videotoolbox");
  CHECK(*(std::ranges::find(probe, "-q:v") + 1) == "75");
  CHECK(probe.back() == "-");
}

void Progress() {
  CHECK(physicscut::ParseProgress("out_time_us=1234567") == 1'234);
  CHECK(!physicscut::ParseProgress("out_time_us=N/A"));
  CHECK(!physicscut::ParseProgress("frame=12"));
}

}  // namespace

int main() {
  Basics();
  Keyframes();
  Concat();
  Reencode();
  MixedVideos();
  Subtitles();
  Encoders();
  Progress();
  return check::Finish("export_plan_test");
}
