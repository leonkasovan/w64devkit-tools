#!/bin/bash
set -e
#deps: none
#desc: Compression library
#version: 1.3.2
#name: zlib

source "$(dirname "$0")/common.sh"
skip_if_installed "zlib" "$INSTALL_PREFIX/lib/libz.a" "zlib"

make_workdir zlib
fetch_verified zlib-v1.3.2.zip https://github.com/madler/zlib/archive/refs/tags/v1.3.2.zip
unzip -qo zlib-v1.3.2.zip
cmake -S zlib-1.3.2 -B build-zlib -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_DO_STRIP=1 -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_TESTING=OFF -DZLIB_BUILD_TESTZLIB=OFF
cmake --build build-zlib --parallel
cmake --install build-zlib
# The ZLIB pkg-config file says -lz but the static lib is named libzs.a.
# Fix the .pc to use the exact filename so the linker picks the static lib.
if [ -f "$INSTALL_PREFIX/lib/pkgconfig/zlib.pc" ]; then
    sed -i 's/-lz\b/-l:libzs.a/' "$INSTALL_PREFIX/lib/pkgconfig/zlib.pc"
fi
# CMake's find_package(ZLIB) looks for libz.a. Refresh the compatibility copy
# on every install so a forced update cannot leave stale bytes next to the new
# libzs.a, which would let a consumer link an old library with new headers.
if [ -f "$INSTALL_PREFIX/lib/libzs.a" ]; then
    cp -f "$INSTALL_PREFIX/lib/libzs.a" "$INSTALL_PREFIX/lib/libz.a"
fi
echo "Test: pkg-config --libs zlib"
