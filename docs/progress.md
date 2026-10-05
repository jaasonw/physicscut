# Progress

Handoff log. Update after every milestone step. Newest state at top of "Status"; append to "Log".
Design + milestones: [design.md](design.md).

## Status (2026-10-05)
- Milestone: MVP done (M1-M5). Autocommit permission ended with the M5 commit: from now on, suggest commit messages, do not commit.
- Next step: M6 polish, user to prioritize (see design.md). Candidates: filmstrip thumbnails on the timeline, zoom (Z), hotkey help (?), caption timing edits (drag start/end), split/merge captions, nearest-keyframe snap option, packaging (windeployqt + ggml/ffmpeg DLLs next to exe), first-run model download helper.
- Build: `cmake --preset debug && cmake --build --preset debug` (presets put mingw64 on PATH). Run: `build/debug/pbsub.exe <file>` with mingw64 bin on PATH. Gate: `bash scripts/gate.sh` (clang-format, build -Werror, clang-tidy, qmllint, ctest).
- Debug logging: `QT_FORCE_STDERR_LOGGING=1 QT_LOGGING_RULES="qt.multimedia.*=true"`.
- Visual check: `scratchpad/grab.ps1` style PrintWindow(PW_RENDERFULLCONTENT) on the pbsub HWND only. NEVER SendKeys/CopyFromScreen: the user is active on this desktop, focus stealing is blocked, and keys/screenshots hit their other windows (happened once 2026-10-05).
- Interaction tests: Qt Quick Test (`tests/tst_*.qml`, offscreen) instead of driving the real window.
- Visual check of a component: copy a tst_*.qml to `scratchpad/qt/`, add `grabImage(item).save("<scratchpad>/x.png")`, run `QT_QPA_PLATFORM=offscreen build/debug/ui_test.exe -input <scratchpad>/qt`. Offscreen uses a fallback font (looks condensed); layout is real.
- Test logs: QtTest output goes to the debugger channel; use `-o file.txt,txt` to see it.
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
- git: repo initialized, `safe.directory` added for share. User authorized agent autocommits until MVP (= M1–M5). MVP reached 2026-10-05: autocommit permission is used up; suggest messages instead. Commit style: caveman-commit (Conventional Commits, terse). Never add Co-authored-by trailers. Run `bash scripts/gate.sh` before each commit.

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
- 2026-10-05: M3. `src/export_plan.{h,cpp}` pure: MergeTouching, ParseKeyframes, SnapStarts/MaxSnap, ConcatScript (ffconcat inpoint/outpoint, one pass, no temp segments), LosslessArgs (`-map 0 -c copy`), ReencodeArgs (per-clip `-ss/-t` inputs + concat filter keeping all audio tracks), ParseProgress. Encoders + tuned quality: x264 crf18, h264_nvenc cq23, hevc_nvenc cq26, av1_nvenc cq30 (SSIM >= 0.99 on Medal clips, <= source bitrate). `src/exporter.{h,cpp}` QML Exporter: async ffprobe keyframes on open, ffmpeg via QProcess, progress, cancel deletes partial file, refuses output == source. `ExportDialog.qml` (Ctrl+S / Export button), `Btn.qml`, `Select.qml` shared controls. Tests: export_plan_test, export_test (real ffmpeg on generated lavfi clip: lossless 6.0s/3 streams, re-encode 5.5s, cancel, reject), tst_exportdialog. Verified on real Medal AV1 3-track clip: lossless 0.35s, av1_nvenc ok.
- 2026-10-05: M4. `src/captions.{h,cpp}` pure: Caption/Word, GroupWords (42 chars, 800ms pause, sentence end), ToSrt/ToVtt, Remap (through cuts), CaptionAt, EngineOf/ModelName, AudioDecodeArgs (track or amix). `src/stt.{h,cpp}`: SttModel interface, WhisperModel (beam search, max_len 42 split_on_word, Silero VAD when present, suppress_nst) and ParakeetModel (tokens -> words -> GroupWords; U+2581 word marks; times in centiseconds). LoadBackends finds the loaded ggml-base*.dll dir via K32EnumProcessModules (mingw: &ggml_fn is an import thunk in our exe, so GetModuleHandleEx on it is wrong) then ggml_backend_load_all_from_path. `src/caption_list.{h,cpp}` QAbstractListModel (editable text, remove, revision for bindings). `src/transcriber.{h,cpp}`: models dir (QSettings `modelsDir`, default first `models/` beside exe or parent dirs), worker std::jthread: ffmpeg decode -> cached model load -> run, progress/cancel via std::atomic + queued invokeMethod. `CaptionsPanel.qml` (model/track/language/translate, prefs via QtCore Settings category "captions") + caption overlay on video (scaled to VideoOutput.contentRect). Tests: captions_test, transcribe_test (all models on `tests/data/speech.opus`, a 14KB flite TTS clip; skips without models; ~30s warm). Perf: parakeet 0.33s for 28s audio on Vulkan; cold model load from SMB 6s+.
- 2026-10-05: M5. export_plan: SubtitleCodec (mp4/mov -> mov_text, mkv -> srt, webm -> webvtt), LosslessArgs(soft_srt) adds `-i srt -map 1:s -c:s`, ReencodeArgs(Subtitles{soft, burn}) adds the srt input after clip inputs and `[cv]subtitles=filename='<bare name>'[v]`. Burn SRT is a QTemporaryFile in temp dir and ffmpeg runs with that as working dir, so the filter only sees a bare name (drive colons/quotes in filter options are unreliable to escape). Exporter.start(source, output, timeline, captions, {lossless, encoder, audioTracks, soft, burn, srt, vtt}); captions remapped with SnapStarts clips for lossless / exact clips for re-encode; sidecars `<output base>.srt/.vtt` written after success. keyframesReady now means "probe finished" (audio-only sources never got keyframes). ExportDialog: Captions section (soft default on, burn switches to Re-encode, Save .srt/.vtt), prefs via Settings category "export". Check.qml shared checkbox. E2E verified on Medal clip: parakeet on mic track -> cut 8-14s -> lossless + soft + srt: av1 + 3 aac + mov_text, caption inside the cut dropped. Note: Medal keyframes are at 0.4s steps offset by ~17ms, so snapping can move a start back ~0.38s; working as designed.
