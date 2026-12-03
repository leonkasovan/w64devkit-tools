#!/bin/bash
set -e
#deps: none
#desc: FFmpeg audio/video libraries
#version: 7.1
#name: ffmpeg

source "$(dirname "$0")/common.sh"
skip_if_installed "libavutil" "$INSTALL_PREFIX/lib/libavutil.a" "ffmpeg"

# Build only from a freshly verified download. Reusing whatever archive or
# source tree happened to be in the working directory made an interrupted or
# tampered run the input to the next build.
make_workdir ffmpeg
fetch_verified ffmpeg-n7.1.zip https://github.com/FFmpeg/FFmpeg/archive/refs/tags/n7.1.zip
unzip -qo ffmpeg-n7.1.zip

( 
  cd FFmpeg-n7.1
  # Cache tool paths for configure (avoids PATH format issues with MSYS2)
  export CC="gcc"
  export LD="$(command -v ld)"
  export AR="$(command -v ar)"
  export AS="$(command -v as)"
  export RANLIB="$(command -v ranlib)"
  export STRIP="$(command -v strip)"
  export NM="$(command -v nm)"
  ./configure \
    --prefix="$INSTALL_PREFIX" \
    --enable-static \
    --disable-shared \
    --disable-programs \
    --disable-doc \
    --disable-network \
    --disable-debug \
    --enable-small \
    --disable-x86asm \
    --target-os=mingw32 \
    --arch="$(gcc -dumpmachine | cut -d- -f1)" \
    --extra-cflags="-O2 -DNDEBUG -I$INSTALL_PREFIX/include" \
    --extra-ldflags="-s -L$INSTALL_PREFIX/lib"
  make V=1 -j8
  make V=1 install
)
echo "Test: pkg-config --cflags --libs libavutil"
