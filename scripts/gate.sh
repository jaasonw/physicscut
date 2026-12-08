#!/usr/bin/env bash
# Pre-commit gate: format, lint, build, test. Run from Git Bash or MSYS2.
set -euo pipefail
shopt -s nullglob
cd "$(dirname "$0")/.."
export PATH=/c/msys64/mingw64/bin:$PATH
for d in /opt/homebrew/opt/ffmpeg-full/bin /usr/local/opt/ffmpeg-full/bin; do
  if [ -d "$d" ]; then export PATH="$d:$PATH"; fi
done
for d in /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin; do
  if [ -d "$d" ]; then export PATH="$PATH:$d"; fi
done

sources=(src/*.cpp tests/*.cpp)
# Matches the presets' ${hostSystemName}-debug binary dir.
case "$(uname -s)" in MINGW* | MSYS*) build=build/Windows-debug ;; *) build=build/$(uname -s)-debug ;; esac

clang-format --dry-run --Werror "${sources[@]}" src/*.h
cmake --preset debug >/dev/null
cmake --build --preset debug
tidy_args=()
if [ "$(uname -s)" = Darwin ]; then
  tidy_args=(--extra-arg=-isysroot "--extra-arg=$(xcrun --show-sdk-path)")
fi
clang-tidy -p "$build" --quiet "${tidy_args[@]}" "${sources[@]}"
# qmllint exits 0 on warnings; fail on them anyway.
if cmake --build --preset debug --target all_qmllint 2>&1 | grep -E '^(Warning|Error):'; then exit 1; fi
if [ -d tests ]; then ctest --test-dir "$build" --output-on-failure; fi
echo "gate: ok"
