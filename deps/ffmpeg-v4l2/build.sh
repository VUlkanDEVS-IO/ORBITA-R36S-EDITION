#!/usr/bin/env bash
set -euo pipefail

PREFIX="${1:-$HOME/ffmpeg-v4l2}"
SRC="${FFMPEG_SRC:-$HOME/FFmpeg-v4l2request}"
REF="v4l2-request-n8.0.1"
EXPECTED="8066a27619dc2abafb00f532e3f2e3d6e3cdd022"

if [[ ! -d "$SRC/.git" ]]; then
  git clone --filter=blob:none --depth 1 --branch "$REF" https://github.com/Kwiboo/FFmpeg.git "$SRC"
fi
actual="$(git -C "$SRC" rev-parse HEAD)"
if [[ "$actual" != "$EXPECTED" ]]; then
  echo "FFmpeg source mismatch: expected $EXPECTED, got $actual" >&2
  exit 1
fi

cd "$SRC"
UAPI=""
if [[ -d /opt/linux-uapi/usr/include ]]; then
  UAPI="-I/opt/linux-uapi/usr/include"
fi
export CFLAGS="${CFLAGS:-} $UAPI -O2 -fPIC"
export LDFLAGS="${LDFLAGS:-}"
PKG_CONFIG_PATH="/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/lib/pkgconfig:/usr/share/pkgconfig" \
./configure \
  --prefix="$PREFIX" \
  --arch=aarch64 --cpu=cortex-a35 \
  --cc=gcc --ar=ar --ranlib=ranlib \
  --enable-static --disable-shared --disable-everything \
  --disable-programs --disable-doc --disable-debug \
  --disable-avdevice --disable-avfilter \
  --disable-avformat --disable-swresample \
  --disable-encoders --disable-muxers --disable-demuxers --disable-protocols \
  --disable-network \
  --enable-decoder=h264 --enable-parser=h264 \
  --enable-hwaccel=h264_v4l2request \
  --enable-pthreads \
  --extra-cflags="$UAPI -O2 -fPIC"

grep -q "^#define CONFIG_V4L2_REQUEST 1" config.h
grep -q "^#define CONFIG_H264_V4L2REQUEST_HWACCEL 1" config_components.h
make -j2
make install
"$PREFIX/bin/ffmpeg" -version 2>/dev/null || true
test -f "$PREFIX/lib/libavcodec.a"
test -f "$PREFIX/lib/libavutil.a"
test -f "$PREFIX/lib/libswscale.a"
test -f "$PREFIX/include/libavcodec/avcodec.h"
echo "FFmpeg V4L2 Request API libraries installed in $PREFIX"
