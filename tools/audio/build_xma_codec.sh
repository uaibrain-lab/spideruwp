#!/bin/sh
# SPDX-License-Identifier: MIT
# Builds libwos_xma.a (the XMA decoder of the game host) from an unpacked FFmpeg
# source tree, with everything but WMA Pro/XMA decoding left out.
#   build_xma_codec.sh <ffmpeg source folder> <output .a> [make program]
# Run in an MSYS2 CLANG64 shell. FFmpeg 7.1.1 was used; LGPL 2.1 or later.
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$(cd "$(dirname "$2")" && pwd)/$(basename "$2")
make=${3:-make}
cd "$1"
[ -f config.h ] || ./configure --cc=clang --ar=llvm-ar --nm=llvm-nm --ranlib=llvm-ranlib --target-os=mingw32 \
  --arch=x86_64 --disable-everything --disable-autodetect --disable-programs --disable-doc --disable-avdevice \
  --disable-avformat --disable-avfilter --disable-swscale --disable-swresample --disable-network \
  --disable-x86asm --disable-debug --enable-decoder=xma2 --extra-cflags="-O2 -march=x86-64-v3"
"$make" -j8 libavutil/libavutil.a libavcodec/libavcodec.a
clang -O2 -march=x86-64-v3 -w -DHAVE_AV_CONFIG_H -I. -I"$here" -c "$here/wos_xma_codec.c" -o wos_xma_codec.o
rm -f "$out"
printf 'create %s\naddlib libavcodec/libavcodec.a\naddlib libavutil/libavutil.a\naddmod wos_xma_codec.o\nsave\nend\n' wos_xma.a | llvm-ar -M
mv wos_xma.a "$out"
