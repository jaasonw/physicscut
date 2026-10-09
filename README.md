# pbsub

A simple video cutter with automatic captions from local speech-to-text models.

- Cut: split, trim, remove ranges on a timeline, with undo. Playback skips the cuts.
- Export lossless (stream copy, starts snap to keyframes) or re-encode (frame exact; x264 or NVIDIA NVENC H.264/HEVC/AV1). Every audio track is kept.
- Captions: transcribe any audio track (or all mixed) with a Whisper, NVIDIA Parakeet or Qwen3-ASR model, on the GPU via Vulkan. Edit the text, then export as a subtitle track, burned in, or .srt/.vtt files.

## Models

Put GGML model files in a `models` folder beside the app (or pick a folder in the app). Files with `parakeet` in the name run on Parakeet, `qwen`+`asr` files run on llama.cpp with their `mmproj-` projector from the same folder, `silero` files are used for voice activity detection, everything else runs on whisper.cpp. Tested:

- OpenAI Whisper: `ggml-large-v3-turbo-q5_0.bin` from huggingface.co/ggerganov/whisper.cpp
- Hugging Face Distil-Whisper: `ggml-model.bin` from huggingface.co/distil-whisper/distil-large-v3.5-ggml
- NVIDIA Parakeet: `ggml-parakeet-tdt-0.6b-v3-q8_0.bin` from huggingface.co/ggml-org/parakeet-GGUF
- Alibaba Qwen3-ASR: `Qwen3-ASR-1.7B-Q8_0.gguf` and `mmproj-Qwen3-ASR-1.7B-Q8_0.gguf` from huggingface.co/ggml-org/Qwen3-ASR-1.7B-GGUF (no timestamps of its own: speech is split with Silero and words spread across each piece)
- Silero VAD: `ggml-silero-v6.2.0.bin` from huggingface.co/ggml-org/whisper-vad
- NVIDIA Sortformer (speaker detection, up to 4 voices): `diar_streaming_sortformer_4spk-v2.1-Q8_0.gguf` from huggingface.co/handy-computer/diar_streaming_sortformer_4spk-v2.1-gguf

Speaker detection also needs the [transcribe.cpp](https://github.com/handy-computer/transcribe.cpp) runtime (MIT), which the app loads from its own folder so its ggml stays separate. Fetch the pinned, checksummed build with `bash scripts/fetch-transcribe.sh`; tick "Tell speakers apart" before transcribing, rename speakers in the panel, and choose "Speaker names in captions" on export.

## Keys

Space play/pause, Left/Right 1 s (Shift 5 s, Alt 0.2 s), S split, X/Delete remove (or restore a cut), I/O trim clip start/end to the playhead, [ ] previous/next edge, Ctrl+Z/Ctrl+Y undo/redo, Ctrl+O open, Ctrl+S export.

## Build (Windows, MSYS2)

Needs MSYS2 mingw64 packages: `clang`, `cmake`, `ninja`, `qt6-base`, `qt6-declarative`, `qt6-multimedia`, `qt6-multimedia-ffmpeg`, `whisper.cpp`, `llama.cpp`.

```bash
cmake --preset release
cmake --build --preset release
```

Run with `C:\msys64\mingw64\bin` on `PATH`:

```bash
build/Windows-release/pbsub.exe path/to/video.mp4
```

## Build (Linux)

Arch: `pacman -S clang cmake ninja qt6-base qt6-declarative qt6-multimedia qt6-multimedia-ffmpeg whisper-cpp ggml-vulkan`.

```bash
cmake --preset release
cmake --build --preset release
build/Linux-release/pbsub path/to/video.mp4
```

## Check

```bash
bash scripts/gate.sh
```

## License

MIT
