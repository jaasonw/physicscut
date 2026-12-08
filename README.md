# physicscut

Desktop video cutter with local speech-to-text captions.

- Split, trim, and cut ranges on a timeline with undo and redo. Playback skips cut sections.
- Export with lossless stream copy (clip starts snap to keyframes) or frame-exact re-encoding via x264 or NVIDIA NVENC (H.264, HEVC, AV1). Export supports merged or separate clip files, audio track selection, and 90°/180°/270° rotation.
- Transcribe one audio track or a mix of all tracks on your GPU with Vulkan using Whisper, NVIDIA Parakeet, or Qwen3-ASR. Edit captions in the app and export them as a subtitle track, burned in, or as `.srt`/`.vtt` files.

## Models

Put GGML model files in a `models` folder next to the executable, or select a folder in the app. physicscut chooses the backend from the filename:

- `parakeet` or `bark`: Parakeet
- `qwen` and `asr`: llama.cpp (needs its matching `mmproj-` projector in the same folder)
- `silero`: Silero voice activity detection
- Everything else: whisper.cpp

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

Speaker detection uses Sortformer with the [transcribe.cpp](https://github.com/handy-computer/transcribe.cpp) runtime (MIT). physicscut loads it from its own directory so its ggml build stays separate.

Run `bash scripts/fetch-transcribe.sh` to download and verify the runtime. In the app, enable "Tell speakers apart" before transcribing. After transcribing, you can rename speakers in the panel and include them in exports with "Speaker names in captions".

### External API (OpenAI-compatible / OpenRouter)

Switch the Captions panel from **Local model** to **Cloud API** to send compressed MP3 audio to any OpenAI-compatible `/audio/transcriptions` endpoint.

1. Pick **OpenRouter**, **OpenAI**, **Groq**, or **Custom** in the Provider menu. physicscut queries the endpoint to populate available speech-to-text models and detects which models support speaker distinction.
2. Paste your API key into the key field, or set `OPENROUTER_API_KEY` (or `GROQ_API_KEY` / `OPENAI_API_KEY`) in your environment and leave the field blank.
3. Click **Transcribe**. physicscut encodes the selected audio track to 16 kHz mono MP3 and uploads it. It then shows reported token or cost usage and loads the captions into the editor.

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
| `Ctrl+Z` / `Ctrl+Shift+Z` (`Ctrl+Y`) | Undo / redo |
| `Z` | Zoom timeline around playhead (`Ctrl+wheel` zooms at cursor, `wheel` scrolls) |
| `C` | Add caption at playhead |
| `Shift+C` | Split caption at playhead (`Shift+Enter` while editing) |
| `M` / `Up` / `Down` | Mute or adjust volume |
| `-` / `+` | Slower or faster playback |
| `Ctrl+O` | Open video |
| `Ctrl+S` | Export |
| `Q` | Quit |
| `?` | Show shortcut reference |

## Building (Windows, MSYS2)

1. Install [MSYS2](https://www.msys2.org/) into `C:\msys64` and open the **MSYS2 MINGW64** shell.
2. Install the toolchain and libraries:

   ```bash
   pacman -S --needed \
     mingw-w64-x86_64-clang \
     mingw-w64-x86_64-cmake \
     mingw-w64-x86_64-ninja \
     mingw-w64-x86_64-qt6-base \
     mingw-w64-x86_64-qt6-declarative \
     mingw-w64-x86_64-qt6-multimedia \
     mingw-w64-x86_64-qt6-multimedia-ffmpeg \
     mingw-w64-x86_64-whisper.cpp \
     mingw-w64-x86_64-llama.cpp \
     mingw-w64-x86_64-ffmpeg
   ```

3. Build (replace `release` with `debug` for a debug build):

   ```bash
   cmake --preset release
   cmake --build --preset release
   ```

4. Optional: download the speaker detection runtime:

   ```bash
   bash scripts/fetch-transcribe.sh
   ```

5. Run from the MSYS2 MINGW64 shell:

   ```bash
   build/Windows-release/physicscut.exe path/to/video.mp4
   ```

   Or from PowerShell:

   ```powershell
   $env:PATH = "C:\msys64\mingw64\bin;$env:PATH"
   .\build\Windows-release\physicscut.exe path\to\video.mp4
   ```

## Tests

Run formatting, clang-tidy, qmllint, a debug build, and the test suite:

```bash
bash scripts/gate.sh
```

## License

MIT
