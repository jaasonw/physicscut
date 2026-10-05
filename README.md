# pbsub

A simple video cutter with automatic captions from local speech-to-text models (Whisper, Parakeet). Work in progress.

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
