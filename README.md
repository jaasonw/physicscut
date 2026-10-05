# pbsub

A simple video cutter with automatic captions from local speech-to-text models.

- Cut: split, trim, remove ranges on a timeline, with undo. Playback skips the cuts.
- Export lossless (stream copy, starts snap to keyframes) or re-encode (frame exact; x264 or NVIDIA NVENC H.264/HEVC/AV1). Every audio track is kept.
- Captions: transcribe any audio track (or all mixed) with a Whisper or NVIDIA Parakeet GGML model, on the GPU via Vulkan. Edit the text, then export as a subtitle track, burned in, or .srt/.vtt files.

## Models

Put GGML model files in a `models` folder beside the app (or pick a folder in the app). Files with `parakeet` in the name run on Parakeet, `silero` files are used as voice activity detection for Whisper, everything else runs on whisper.cpp. Tested:

- OpenAI Whisper: `ggml-large-v3-turbo-q5_0.bin` from huggingface.co/ggerganov/whisper.cpp
- Hugging Face Distil-Whisper: `ggml-model.bin` from huggingface.co/distil-whisper/distil-large-v3.5-ggml
- NVIDIA Parakeet: `ggml-parakeet-tdt-0.6b-v3-q8_0.bin` from huggingface.co/ggml-org/parakeet-GGUF
- Silero VAD: `ggml-silero-v6.2.0.bin` from huggingface.co/ggml-org/whisper-vad

## Keys

Space play/pause, Left/Right 1 s (Shift 5 s, Alt 0.2 s), S split, X/Delete remove (or restore a cut), I/O trim clip start/end to the playhead, [ ] previous/next edge, Ctrl+Z/Ctrl+Y undo/redo, Ctrl+O open, Ctrl+S export.

## Build (Windows, MSYS2)

Needs MSYS2 mingw64 packages: `clang`, `cmake`, `ninja`, `qt6-base`, `qt6-declarative`, `qt6-multimedia`, `qt6-multimedia-ffmpeg`, `whisper.cpp`.

```bash
cmake --preset release
cmake --build --preset release
```

Run with `C:\msys64\mingw64\bin` on `PATH`:

```bash
build/release/pbsub.exe path/to/video.mp4
```

## Check

```bash
bash scripts/gate.sh
```

## License

MIT
