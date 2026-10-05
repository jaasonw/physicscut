# Progress

Handoff log. Update after every milestone step. Newest state at top of "Status"; append to "Log".
Design + milestones: [design.md](design.md).

## Status (2026-10-05)
- Milestone: M1 done (uncommitted, awaiting user review). Next: M2.
- Next step: M2 — pure C++ edit model (`src/edit.{h,cpp}`: keep-ranges, split/trim/remove/join, undo/redo) + `tests/` with ctest, then QML timeline bar replacing the plain Slider.
- ffprobe probe (streams + keyframe times via `-show_packets`, no decode) moved to M3 where export needs it; QML MediaPlayer already gives duration + audio tracks.
- Build: `cmake --preset debug && cmake --build --preset debug` (presets put mingw64 on PATH). Run: `build/debug/pbsub.exe <file>` with mingw64 bin on PATH. Gate: `bash scripts/gate.sh` (clang-format, build -Werror, clang-tidy, qmllint, ctest).
- Debug logging: `QT_FORCE_STDERR_LOGGING=1 QT_LOGGING_RULES="qt.multimedia.*=true"`.
- Screenshot trick for verification: PowerShell `GetWindowRect` + `CopyFromScreen` into scratchpad; `SendKeys` for hotkeys.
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
- git: repo initialized, `safe.directory` added for share. Nothing committed. User commits; agents never `git commit`.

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
