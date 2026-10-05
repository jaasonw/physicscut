# Progress

Handoff log. Update after every milestone step. Newest state at top of "Status"; append to "Log".
Design + milestones: [design.md](design.md).

## Status (2026-10-05)
- Milestone: M2 done. Next: M3.
- Next step: M3 export — `src/probe.{h,cpp}` (ffprobe JSON: streams, video keyframe pts via `-show_packets -select_streams v:0 -show_entries packet=pts_time,flags`), `src/exporter.{h,cpp}` (QProcess ffmpeg, progress via `-progress pipe:1`, cancel), export dialog (Lossless | Re-encode, output path). Lossless: per clip `-ss <snapped start> -to <end> -i src -map 0 -c copy` → concat demuxer → one file. Snap start to keyframe at/before (UI should show the snap). Re-encode: frame exact, filter_complex trim/atrim+concat or per-range inputs like omacut, encoder av1_nvenc/hevc_nvenc/libx264.
- ffprobe probe (streams + keyframe times via `-show_packets`, no decode) moved to M3 where export needs it; QML MediaPlayer already gives duration + audio tracks.
- Build: `cmake --preset debug && cmake --build --preset debug` (presets put mingw64 on PATH). Run: `build/debug/pbsub.exe <file>` with mingw64 bin on PATH. Gate: `bash scripts/gate.sh` (clang-format, build -Werror, clang-tidy, qmllint, ctest).
- Debug logging: `QT_FORCE_STDERR_LOGGING=1 QT_LOGGING_RULES="qt.multimedia.*=true"`.
- Visual check: `scratchpad/grab.ps1` style PrintWindow(PW_RENDERFULLCONTENT) on the pbsub HWND only. NEVER SendKeys/CopyFromScreen: the user is active on this desktop, focus stealing is blocked, and keys/screenshots hit their other windows (happened once 2026-10-05).
- Interaction tests: Qt Quick Test (`tests/tst_*.qml`, offscreen) instead of driving the real window.
- Models in `X:\pbsub\models` (gitignored; re-download URLs below):
  - OpenAI `ggml-large-v3-turbo-q5_0.bin` ← huggingface.co/ggerganov/whisper.cpp
  - NVIDIA `ggml-parakeet-tdt-0.6b-v3-q8_0.bin` ← huggingface.co/ggml-org/parakeet-GGUF
  - Hugging Face `ggml-distil-large-v3.5.bin` ← huggingface.co/distil-whisper/distil-large-v3.5-ggml (`ggml-model.bin`, renamed)
  - Silero VAD `ggml-silero-v6.2.0.bin` ← huggingface.co/ggml-org/whisper-vad
- App must let user toggle model (see design.md §4).
- Blockers: none.

## Environment
- Windows 11, source on SMB share `X:` = `\\192.168.1.203\jasonw`. C: low on space: models, builds, downloads go on X:.
- Toolchain: MSYS2 mingw64 at `C:\msys64\mingw64\bin` (clang 22.1.8, cmake 4.4.3, ninja, Qt 6.11.2, clang-format, clang-tidy). Put it first on PATH for builds.
- Installed via pacman: `qt6-multimedia`, `qt6-multimedia-ffmpeg`, `whisper.cpp` (+ `ggml` w/ Vulkan backend, `libparakeet`). CMake: `find_package(whisper)`, `find_package(parakeet)`.
- Runtime ffmpeg/ffprobe: winget gyan.dev 8.1 on PATH (also has `whisper` filter); mingw ffmpeg also present.
- GPU: RTX 5070 → use ggml Vulkan.
- git: repo initialized, `safe.directory` added for share. User authorized agent autocommits until MVP (= M1–M5: open, cut, lossless/re-encode export, captions with model toggle, caption export). After MVP: stop autocommitting, suggest messages instead. Commit style: caveman-commit (Conventional Commits, terse). Never add Co-authored-by trailers. Run `bash scripts/gate.sh` before each commit.

## Decisions (user-confirmed)
- New C++/Qt app from scratch (omacut used as reference only, MIT, re-encodes — not lossless).
- STT: embedded whisper.cpp.
- Captions export: soft track, sidecar .srt/.vtt, burn-in — all as options.
- Cut: lossless (`-c copy`, keyframe snap) default, re-encode option.
- Build dir `X:\pbsub\build`. Models `X:\pbsub\models`.
- UI direction: minimalist-ui (warm monochrome, flat, typographic).

## Log
- 2026-10-05: Reviewed omacut. Chose stack. Installed Qt Multimedia + whisper.cpp in MSYS2. git init. Wrote design.md + progress.md.
- 2026-10-05: Verified ggml Vulkan sees RTX 5070 (coopmat2). Downloaded 3 STT models (OpenAI, NVIDIA, HF) + Silero VAD to X:\pbsub\models. Added model toggle to design. User added 23 test clips to repo root (gitignored `*.mp4`); probed — see design.md "Test media". Parakeet per-track test: a:2 = mic speech, a:0/a:1 = game callouts → need audio-track picker. Smoke-tested all 3 via whisper-cli (with `--vad -vm silero`) and parakeet-cli on a TTS clip: all transcribe correctly on Vulkan.
- 2026-10-05: M1. Files: CMakeLists.txt, CMakePresets.json, src/main.cpp, src/Main.qml, src/Theme.qml (singleton tokens, minimalist-ui), .clang-format, .clang-tidy, scripts/gate.sh, LICENSE (MIT, jaasonw), README.md. Window: open (Ctrl+O / drop / argv), play/pause (Space/click), seek slider, Left/Right ±1s, Shift ±5s, Alt ±0.2s, audio track picker. Verified AV1 3-track clip plays (Qt ffmpeg backend, cuda hwaccel). Gate passes. Flags: -Werror, -Wconversion, UBSan trap in Debug, _GLIBCXX_ASSERTIONS; ASan skipped (no mingw runtime). User says a:0 is the combined track — default picker to a:0.
- 2026-10-05: M2. `src/edit.{h,cpp}` pure model (keep-ranges, Split/Trim/Remove/FillGap, Undo/Redo cap 200, ToOutput for caption remap, NextPlayable for gap skipping). `src/timeline.{h,cpp}` QML wrapper (QML_ELEMENT Timeline). `src/TimelineBar.qml`: one MouseArea does seek / handle-trim (one undo step per drag, snaps to press-time playhead) / dbl-click split|restore|join seam; hover x removes. Hotkeys: S split, X/Del remove-or-restore, I/O trim clip start/end to playhead, [ ] edges, Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z. Playback skips cuts (ponytail note: position-update granularity). QML moved to static lib `pbsub_ui` (plugin `PbsubPlugin`) so `ui_test` can import it. Tests: `edit_test` (C++), `ui_test` (6 QuickTest cases). Tidy: disabled braces-around-statements, avoid-unchecked-container-access (reasons in .clang-tidy). Gate fails on qmllint warnings.
