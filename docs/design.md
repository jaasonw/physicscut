# physicscut v1 — simple cutter + auto captions

## Stack
- MSYS2 mingw64 toolchain (C:\msys64\mingw64): clang 22, CMake 4.4, Ninja, libstdc++.
- C++20. Qt 6.11.2: Quick, QuickControls2, Multimedia (ffmpeg backend).
- whisper.cpp + ggml system pkgs (find_package(whisper)). ggml-vulkan.dll → GPU on RTX 5070, no CUDA. libparakeet also shipped → NVIDIA Parakeet as 2nd engine (M6).
- ffmpeg/ffprobe on PATH at runtime (decode audio, cut, mux, burn).
- clang-format (Google), clang-tidy, -D_GLIBCXX_ASSERTIONS, UBSan in debug. ASan: mingw support spotty, try, drop if broken. MIT.
- Build dir X:\physicscut\build (user choice). Models in X:\physicscut\models (C: low on space); app default model dir configurable, never %APPDATA%. UI direction: minimalist-ui (warm monochrome, flat, typographic).

## Features
1. Open video → ffprobe duration, streams, keyframe times.
2. Timeline: clips (keep ranges); split, trim handles, delete, join, undo/redo. Playhead, play skips gaps.
3. Cut mode: Lossless (`-c copy`, range starts snap to prev keyframe, UI shows snap) | Re-encode (frame exact; x264, h264/hevc/av1 NVENC).
4. Captions: model dropdown lists every `*.bin` in the models dir (default `X:\physicscut\models`, configurable, "Add model…" copies/links a file in). Engine picked by filename: `*parakeet*` → libparakeet, `*silero*` → VAD (not listed, auto-used for whisper), else → whisper.cpp. Both engines behind one small `Transcriber` interface (2 real impls). Options: language / translate (whisper only), GPU on/off, **audio source**: one track or "all tracks mixed" (amix). Default a:0 (combined track per user); a:2 is mic-only if a:0 misses speech. Last choice remembered via QSettings. ffmpeg → 16k mono f32 PCM → whisper_full on worker thread, progress + cancel. Segment list editable (text, start, end). Captions follow cuts (remapped to output timeline).
5. Export captions, any combo: soft track (mov_text MP4 / srt MKV, works lossless), sidecar .srt/.vtt, burn-in (forces re-encode, `subtitles` filter).

## Milestones
- M1 skeleton: CMake, Qt window, open + play video, audio track picker, gate. (done)
- M2 timeline edit model + tests, timeline bar, edit hotkeys. (done)
- M3 export: ffprobe keyframes, lossless one-pass concat, re-encode (x264/NVENC), progress, cancel. (done)
- M4 whisper + parakeet transcription, caption list/editing/overlay, SRT/VTT writer, remap. (done)
- M5 caption export: soft track, sidecar .srt/.vtt, burn-in. (done; overlay landed in M4)
- M6 polish: filmstrip thumbnails, zoom (Z), hotkey help (?), model download helper, packaging (windeployqt).

## Test media (repo root, gitignored)
23 Medal Valorant clips: AV1 1080p60 ~15 Mbps, 28–89 s, keyframe every 0.4 s (lossless snap ≤0.4 s).
18 have 3 AAC tracks (a:0 combined per user, a:1 game, a:2 mic ~-57 dB), 5 have 2.
Implications: lossless export must `-map 0` (keep every track); re-encode should offer av1_nvenc/hevc_nvenc (RTX 5070); AV1 decode via dav1d/cuvid works in ffmpeg.

## Skipped
- Multi-file timelines, transitions, audio mixing. Add if asked.
