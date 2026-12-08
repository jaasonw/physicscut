# FFmpeg (LGPL, decode only)

Static FFmpeg 8.0.4 for the Qt Multimedia FFmpeg backend in the static Windows build, so
`scripts/build-static-qt-ffmpeg.sh` does not have to compile it. License: LGPL 2.1 or later
(`LICENSE`). No GPL or nonfree parts.

- Source: https://ffmpeg.org/releases/ffmpeg-8.0.4.tar.xz
  (sha256 `4ac09a40b68b0d5328c195b264ed92021d821bfc26dfba80c3be25c47aec2e3a`, signed by FFmpeg release key FCF986EA15E6E293A5644F10B4322F04D67658D8)
- Toolchain: MSYS2 clang64. External libs linked by the app: dav1d and zlib (MSYS2 static).
- Debug info stripped with `llvm-strip --strip-debug`.

To rebuild or relink with your own FFmpeg, delete `windows-x86_64-clang64/` and run the script;
it downloads the source and configures it with:

```
--enable-static --disable-shared --disable-programs --disable-doc --disable-debug
--disable-network --disable-autodetect --disable-everything
--disable-avdevice --disable-avfilter
--enable-d3d11va --enable-dxva2 --enable-d3d12va --enable-w32threads
--enable-libdav1d --enable-zlib
--enable-decoder=h264,hevc,av1,libdav1d,vp8,vp9,mpeg4,mpeg2video,mjpeg,aac,aac_latm,mp3float,mp3,opus,vorbis,flac,alac,ac3,eac3,pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le
--enable-demuxer=mov,matroska,avi,mp3,aac,wav,flac,ogg,mpegts,h264,hevc,ivf
--enable-parser=h264,hevc,av1,vp8,vp9,mpeg4video,mpegvideo,aac,aac_latm,mpegaudio,opus,vorbis,flac,ac3
--enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,vp9_superframe_split,av1_frame_split,extract_extradata
--enable-hwaccel=h264_d3d11va,h264_d3d11va2,h264_dxva2,h264_d3d12va,hevc_d3d11va,hevc_d3d11va2,hevc_dxva2,hevc_d3d12va,av1_d3d11va,av1_d3d11va2,av1_dxva2,av1_d3d12va,vp9_d3d11va,vp9_d3d11va2,vp9_dxva2,vp9_d3d12va
--enable-protocol=file,pipe
```
