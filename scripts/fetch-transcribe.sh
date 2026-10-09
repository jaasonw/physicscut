#!/usr/bin/env bash
# Downloads the pinned transcribe.cpp runtime (speaker diarization) into
# third_party/transcribe/<platform>/. The header beside it matches this version.
set -euo pipefail
cd "$(dirname "$0")/../third_party/transcribe"

version=0.3.1
case "$(uname -s)" in
  MINGW* | MSYS*)
    platform=windows-x86_64-vulkan
    asset=transcribe-native-$version-windows-x86_64-cpu-vulkan.tar.gz
    sha=d06229a1e854f0cbbf90cb547bb6c7dd14d9bab16ca53b808493ad8eaa55ffa6 ;;
  Linux)
    platform=linux-x86_64-vulkan
    asset=transcribe-native-$version-linux-x86_64-cpu-vulkan.tar.gz
    sha=7656cd88b563d79af4e483400aebd149c50aad2c3b20ced1f5a06ce1e50f435a ;;
  *) echo "no prebuilt transcribe.cpp for $(uname -s)" >&2; exit 1 ;;
esac

curl -fsSL -o "$asset" \
  "https://github.com/handy-computer/transcribe.cpp/releases/download/v$version/$asset"
echo "$sha  $asset" | sha256sum -c -
rm -rf "$platform" extract
mkdir extract
tar -xzf "$asset" -C extract
mv extract/* "$platform"
rmdir extract
rm "$asset"
echo "transcribe.cpp $version -> third_party/transcribe/$platform"
