# physicscut

Desktop video cutter with local and cloud speech-to-text captions.

- Cut, split, and trim clips on a timeline with video thumbnails and the waveform of the picked audio track, with full undo/redo.
- Join several videos: add them, hold a clip and drag it to reorder, and export one file.
- Export with lossless stream copy or re-encoding (x264, NVENC, VideoToolbox) as MP4 or MKV, with resolution, quality, rotation, audio, and separate-clip options.
- Transcribe locally on your GPU (Whisper, Parakeet, Qwen3-ASR) or via OpenAI-compatible cloud APIs (OpenRouter, OpenAI, Groq, custom) with speaker detection. Edit and split captions, then export burned in (styled ASS), as a subtitle track, or as `.srt`/`.vtt`.

## Models

Put GGML model files in a `models` folder next to the executable, or select a folder in the app. physicscut chooses the backend from the filename:

- `parakeet` or `bark`: Parakeet
- `qwen` and `asr`: llama.cpp (needs its matching `mmproj-` projector in the same folder)
- `silero`: Silero voice activity detection
- Everything else: whisper.cpp

### Cloud API (OpenAI-compatible / OpenRouter)

Switch the Captions panel to **Cloud API** to transcribe through any OpenAI-compatible `/audio/transcriptions` endpoint.

1. Choose **OpenRouter**, **OpenAI**, **Groq**, or **Custom**. Available speech-to-text models and speaker support load automatically.
2. Paste an API key or set `OPENROUTER_API_KEY`, `GROQ_API_KEY`, or `OPENAI_API_KEY` in your environment.
3. Click **Transcribe**. Reported token and cost usage show in the panel.

### Tested models

- OpenAI Whisper: `ggml-large-v3-turbo-q5_0.bin` ([ggerganov/whisper.cpp](https://huggingface.co/ggerganov/whisper.cpp))
- Hugging Face Distil-Whisper: `ggml-model.bin` ([distil-whisper/distil-large-v3.5-ggml](https://huggingface.co/distil-whisper/distil-large-v3.5-ggml))
- NVIDIA Parakeet: `ggml-parakeet-tdt-0.6b-v3-q8_0.bin` ([ggml-org/parakeet-GGUF](https://huggingface.co/ggml-org/parakeet-GGUF))
- Alibaba Qwen3-ASR: `Qwen3-ASR-1.7B-Q8_0.gguf` and `mmproj-Qwen3-ASR-1.7B-Q8_0.gguf` ([ggml-org/Qwen3-ASR-1.7B-GGUF](https://huggingface.co/ggml-org/Qwen3-ASR-1.7B-GGUF)). Qwen3-ASR produces no timestamps, so physicscut splits speech with Silero and spreads words across each segment.
- Silero VAD: `ggml-silero-v6.2.0.bin` ([ggml-org/whisper-vad](https://huggingface.co/ggml-org/whisper-vad))
- NVIDIA Sortformer (speaker detection, up to 4 voices): `diar_streaming_sortformer_4spk-v2.1-Q8_0.gguf` ([handy-computer/diar_streaming_sortformer_4spk-v2.1-gguf](https://huggingface.co/handy-computer/diar_streaming_sortformer_4spk-v2.1-gguf))

### Underdog Bark 3.0

Underdog Bark 3.0 is an English Parakeet finetune (CC-BY 4.0). Download `model.bark` and `bark_loader.py` from [ConwayResearch/Underdog-Bark-3.0](https://huggingface.co/ConwayResearch/Underdog-Bark-3.0) into one folder, convert it using the stock Parakeet model as a template, and quantize:

```bash
uv run scripts/convert-bark.py <bark folder> models/ggml-parakeet-tdt-0.6b-v3-q8_0.bin bark-f16.bin
parakeet-quantize bark-f16.bin models/ggml-bark-3.0-q8_0.bin q8_0
```

### Speaker detection

Local speaker detection uses Sortformer via [transcribe.cpp](https://github.com/handy-computer/transcribe.cpp) (MIT). Run `bash scripts/fetch-transcribe.sh` to install the runtime, then enable **Tell speakers apart** before transcribing.

## Shortcuts

| Key | Action |
| --- | --- |
| `Space` | Play or pause |
| `0`–`9` | Jump to 0%–90% of the video |
| `Left` / `Right` | Seek 1 s (`Shift` 5 s, `Alt` 0.2 s) |
| `Ctrl+Left` / `Ctrl+Right` | Jump to previous or next keyframe |
| `[` / `]` | Jump to previous or next clip edge |
| `S` | Split clip at playhead |
| `X` / `Delete` / `Backspace` | Remove clip or restore a cut |
| `Ctrl+Space` (`I`) | Trim clip start to playhead (`Alt+Space` on macOS) |
| `Ctrl+Shift+Space` (`O`) | Trim clip end to playhead (`Alt+Shift+Space` on macOS) |
| `Alt+[` / `Alt+]` | Move clip earlier or later (or hold a clip and drag it) |
| `Ctrl+Z` / `Ctrl+Shift+Z` (`Ctrl+Y`) | Undo / redo |
| `Z` | Zoom timeline around playhead (`Ctrl+wheel` zooms at cursor, `wheel` scrolls) |
| `C` | Add caption at playhead |
| `Shift+C` | Split caption at playhead (`Shift+Enter` while editing) |
| `M` / `Up` / `Down` | Mute or adjust volume |
| `-` / `+` | Slower or faster playback |
| `Ctrl+O` | Open video (pick several to join them) |
| `Ctrl+Shift+O` | Add video after the clip under the playhead (or drop files on the timeline) |
| `Ctrl+S` | Export |
| `Q` | Quit |
| `?` | Show shortcut reference |

## Building (Windows, MSYS2)

The default `release` preset builds a portable `physicscut.exe` with Qt6 linked statically. Settings save to `physicscut.ini` beside the executable.

1. Install [MSYS2](https://www.msys2.org/) into `C:\msys64` and open the **MSYS2 CLANG64** shell.
2. Install the toolchain and libraries:

   ```bash
   pacman -S --needed \
     mingw-w64-clang-x86_64-clang \
     mingw-w64-clang-x86_64-cmake \
     mingw-w64-clang-x86_64-ninja \
     mingw-w64-clang-x86_64-qt6-static \
     mingw-w64-clang-x86_64-whisper.cpp \
     mingw-w64-clang-x86_64-llama.cpp
   ```

3. Recommended: MSYS2's static Qt plays video through Media Foundation, which cannot preview AV1. Build a copy with the FFmpeg backend (decode-only LGPL FFmpeg, about 15 minutes, needs `mingw-w64-clang-x86_64-nasm` and `mingw-w64-clang-x86_64-dav1d`), then pass it to the first configure:

   ```bash
   bash scripts/build-static-qt-ffmpeg.sh X:/physicscut
   cmake --preset release -DPHYSICSCUT_QT_DIR=X:/physicscut/qt6-static
   ```

4. Build (also stages the speech-to-text DLLs and `ffmpeg.exe`/`ffprobe.exe` beside `physicscut.exe`):

   ```bash
   cmake --preset release
   cmake --build --preset release --target physicscut
   ```

5. Optional: download the speaker detection runtime:

   ```bash
   bash scripts/fetch-transcribe.sh
   ```

6. Run directly without extra `PATH` setup:

   ```powershell
   .\build\Windows-release\physicscut.exe path\to\video.mp4
   ```

## Tests

Run formatting, clang-tidy, qmllint, a debug build, and the test suite:

```bash
bash scripts/gate.sh
```

## License

MIT
