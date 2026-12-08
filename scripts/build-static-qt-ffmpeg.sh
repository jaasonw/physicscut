#!/usr/bin/env bash
# Builds a copy of MSYS2's static Qt whose Qt Multimedia plays through FFmpeg
# instead of Media Foundation (which fails on AV1). FFmpeg is the decode-only
# LGPL build in third_party/ffmpeg-lgpl; it is compiled only when missing.
#
#   scripts/build-static-qt-ffmpeg.sh [work dir]   (default X:/physicscut)
#   cmake --preset release -DPHYSICSCUT_QT_DIR=<work dir>/qt6-static
#
# Needs MSYS2 clang64 with qt6-static, dav1d, zlib and nasm installed.
set -euo pipefail

work=${1:-X:/physicscut}
qt_version=6.11.2
ffmpeg_version=8.0.4
src=$work/src
qt=$work/qt6-static
ffmpeg=$(cd "$(dirname "$0")/.." && pwd -W)/third_party/ffmpeg-lgpl/windows-x86_64-clang64
export PATH=/c/msys64/clang64/bin:/c/msys64/usr/bin:$PATH

mkdir -p "$src"
cd "$src"
qtmm=qtmultimedia-everywhere-src-$qt_version
[ -d "$qtmm" ] || curl -fsSL "https://download.qt.io/official_releases/qt/${qt_version%.*}/$qt_version/submodules/$qtmm.tar.xz" | tar -xJ
[ -f "$ffmpeg/lib/libavcodec.a" ] || [ -d "ffmpeg-$ffmpeg_version" ] || curl -fsSL "https://ffmpeg.org/releases/ffmpeg-$ffmpeg_version.tar.xz" | tar -xJ

if [ ! -d "$qt" ]; then
  cp -r /c/msys64/clang64/qt6-static "$qt"
  # The installed Multimedia packages clash with the rebuilt ones.
  old=$work/qtmm-old
  mkdir -p "$old/cmake" "$old/qmlplugins"
  (cd "$qt/lib/cmake" &&
    mv Qt6BundledResonanceAudio Qt6BundledTLSF Qt6Multimedia* Qt6Quick3DSpatialAudioPrivate \
      Qt6SpatialAudio Qt6SpatialAudioPrivate "$old/cmake/" &&
    mv Qt6Qml/QmlPlugins/Qt6quick3dspatialaudio* Qt6Qml/QmlPlugins/Qt6quickmultimedia* "$old/qmlplugins/")
fi

if [ ! -f "$ffmpeg/lib/libavcodec.a" ]; then
  (cd "ffmpeg-$ffmpeg_version" &&
    MSYSTEM=CLANG64 ./configure --prefix="$ffmpeg" --cc=clang --cxx=clang++ \
      --enable-static --disable-shared --disable-programs --disable-doc --disable-debug \
      --disable-network --disable-autodetect --disable-everything \
      --disable-avdevice --disable-avfilter \
      --enable-d3d11va --enable-dxva2 --enable-d3d12va --enable-w32threads \
      --enable-libdav1d --enable-zlib \
      --enable-decoder=h264,hevc,av1,libdav1d,vp8,vp9,mpeg4,mpeg2video,mjpeg,aac,aac_latm,mp3float,mp3,opus,vorbis,flac,alac,ac3,eac3,pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le \
      --enable-demuxer=mov,matroska,avi,mp3,aac,wav,flac,ogg,mpegts,h264,hevc,ivf \
      --enable-parser=h264,hevc,av1,vp8,vp9,mpeg4video,mpegvideo,aac,aac_latm,mpegaudio,opus,vorbis,flac,ac3 \
      --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,vp9_superframe_split,av1_frame_split,extract_extradata \
      --enable-hwaccel=h264_d3d11va,h264_d3d11va2,h264_dxva2,h264_d3d12va,hevc_d3d11va,hevc_d3d11va2,hevc_dxva2,hevc_d3d12va,av1_d3d11va,av1_d3d11va2,av1_dxva2,av1_d3d12va,vp9_d3d11va,vp9_d3d11va2,vp9_dxva2,vp9_d3d12va \
      --enable-protocol=file,pipe \
      --pkg-config-flags=--static &&
    make -j"$(nproc)" && make install &&
    sed -i 's|^prefix=.*|prefix=${pcfiledir}/../..|; s|^libdir=.*|libdir=${prefix}/lib|; s|^includedir=.*|includedir=${prefix}/include|' "$ffmpeg"/lib/pkgconfig/*.pc &&
    rm -rf "$ffmpeg/share")
fi

build=$work/build-qtmm
cmake -S "$src/$qtmm" -B "$build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$qt/lib/cmake/Qt6/qt.toolchain.cmake" \
  -DCMAKE_INSTALL_PREFIX="$qt" -DCMAKE_BUILD_TYPE=Release \
  -DFFMPEG_DIR="$ffmpeg" -DFEATURE_ffmpeg=ON \
  -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF
cmake --build "$build"
cmake --install "$build"
echo "Done. Configure with: cmake --preset release -DPHYSICSCUT_QT_DIR=$qt"
