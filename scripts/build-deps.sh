#!/usr/bin/env bash
# Builds the speech stack from source on one shared ggml, so every library
# agrees on it and nothing needs an isolated loader:
#   ggml          shared: its CPU variants and GPU backend are runtime plugins
#                 picked per machine, which ggml supports only as DLLs.
#   whisper.cpp   static (whisper + parakeet)
#   llama.cpp     static (llama + mtmd)
#   transcribe.cpp static (speaker detection)
# ggml is the copy transcribe.cpp vendors (0.25.3 plus its two patches); the
# whisper.cpp and llama.cpp pins below were released against 0.25.3.
#
#   scripts/build-deps.sh [work dir]   (default build/deps)
#   cmake --preset release             (pass -DPHYSICSCUT_DEPS_DIR=<work dir>/install
#                                       for a non-default work dir)
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
work=${1:-$root/build/deps}
prefix=$work/install
transcribe_version=0.3.1
whisper_commit=d09f61a708f3487afa956ff578e60eae5e7a233c
llama_version=0.5.0

common=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix"
  -DCMAKE_PREFIX_PATH="$prefix" -DCMAKE_INSTALL_LIBDIR=lib)
case "$(uname -s)" in
  MINGW* | MSYS*)
    export PATH=/c/msys64/clang64/bin:$PATH
    # Too many parallel vulkan-shaders-gen + glslc processes fail with
    # STATUS_DLL_INIT_FAILED (desktop heap).
    export CMAKE_BUILD_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-8}
    common+=(-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
      # No libc++.dll or libunwind.dll beside the exe.
      "-DCMAKE_SHARED_LINKER_FLAGS=-static-libstdc++ -static-libgcc"
      "-DCMAKE_MODULE_LINKER_FLAGS=-static-libstdc++ -static-libgcc")
    gpu=(-DGGML_VULKAN=ON -DGGML_NATIVE=OFF -DGGML_CPU_ALL_VARIANTS=ON) ;;
  Linux)
    gpu=(-DGGML_VULKAN=ON -DGGML_NATIVE=OFF -DGGML_CPU_ALL_VARIANTS=ON) ;;
  Darwin)
    gpu=(-DGGML_METAL=ON -DGGML_METAL_EMBED_LIBRARY=ON) ;;
  *) echo "unsupported OS $(uname -s)" >&2; exit 1 ;;
esac

src=$work/src
mkdir -p "$src"
fetch() {
  [ -d "$src/$1" ] && return
  mkdir "$src/$1.tmp"
  # .pi holds symlinks Windows tar can't create; it's agent docs, not code.
  curl -fsSL "$2" | tar -xz -C "$src/$1.tmp" --strip-components=1 --exclude=.pi
  mv "$src/$1.tmp" "$src/$1"
}
fetch transcribe-$transcribe_version \
  https://github.com/handy-computer/transcribe.cpp/archive/refs/tags/v$transcribe_version.tar.gz
fetch whisper-$whisper_commit \
  https://github.com/ggml-org/whisper.cpp/archive/$whisper_commit.tar.gz
fetch llama-$llama_version \
  https://github.com/ggml-org/llama.cpp/archive/refs/tags/v$llama_version.tar.gz

build() {
  local name=$1 dir=$2
  shift 2
  cmake -S "$dir" -B "$work/build-$name" "${common[@]}" "$@"
  cmake --build "$work/build-$name"
}

build ggml "$src/transcribe-$transcribe_version/ggml" "${gpu[@]}" \
  -DBUILD_SHARED_LIBS=ON -DGGML_BACKEND_DL=ON -DGGML_OPENMP=OFF \
  -DGGML_BUILD_TESTS=OFF -DGGML_BUILD_EXAMPLES=OFF
cmake --install "$work/build-ggml"

build whisper "$src/whisper-$whisper_commit" -DBUILD_SHARED_LIBS=OFF \
  -DWHISPER_USE_SYSTEM_GGML=ON -DWHISPER_BUILD_TESTS=OFF \
  -DWHISPER_BUILD_EXAMPLES=OFF -DWHISPER_BUILD_SERVER=OFF
cmake --install "$work/build-whisper"

build llama "$src/llama-$llama_version" -DBUILD_SHARED_LIBS=OFF \
  -DLLAMA_USE_SYSTEM_GGML=ON -DLLAMA_BUILD_COMMON=OFF -DLLAMA_BUILD_TOOLS=OFF \
  -DLLAMA_BUILD_MTMD=ON -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_EXAMPLES=OFF \
  -DLLAMA_BUILD_SERVER=OFF -DLLAMA_BUILD_APP=OFF -DLLAMA_OPENSSL=OFF
cmake --install "$work/build-llama"
# mtmd needs llama's internal hash lib, which llama does not install.
install -m644 "$work/build-llama/vendor/hash/libvendor-hash.a" "$prefix/lib/"

# transcribe.cpp always builds its vendored ggml; point it at the installed one.
t=$src/transcribe-$transcribe_version
sed -i 's|^add_subdirectory(ggml)$|find_package(ggml REQUIRED)|' "$t/CMakeLists.txt"
sed -i '/^target_link_libraries(transcribe$/,/^)$/ s|^        ggml$|        ggml::ggml|' \
  "$t/src/CMakeLists.txt"
cmake -S "$t" -B "$work/build-transcribe" "${common[@]}" \
  -DTRANSCRIBE_BUILD_SHARED=OFF -DTRANSCRIBE_BUILD_TESTS=OFF \
  -DTRANSCRIBE_BUILD_EXAMPLES=OFF -DTRANSCRIBE_USE_SYSTEM_BLAS=OFF
cmake --build "$work/build-transcribe" --target transcribe
install -m644 "$(find "$work/build-transcribe" -name 'libtranscribe.a' | head -1)" "$prefix/lib/"

echo "deps -> $prefix"
