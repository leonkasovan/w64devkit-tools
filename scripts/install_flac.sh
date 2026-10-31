#!/bin/bash
set -e
#deps: ogg
#desc: FLAC audio codec
#version: 1.5.0
#name: flac

source "$(dirname "$0")/common.sh"
skip_if_installed "flac" "$INSTALL_PREFIX/lib/libFLAC.a" "flac"

wget https://ftp.osuosl.org/pub/xiph/releases/flac/flac-1.5.0.tar.xz
tar -xJf flac-1.5.0.tar.xz
cmake -S flac-1.5.0 -B build_flac -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_DO_STRIP=1 -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" -DCMAKE_PREFIX_PATH="$INSTALL_PREFIX" -DBUILD_SHARED_LIBS=OFF -DBUILD_CXXLIBS=OFF -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DBUILD_DOCS=OFF -DINSTALL_MANPAGES=OFF -DWITH_OGG=ON -DENABLE_MULTITHREADING=OFF
cmake --build build_flac --parallel
cmake --install build_flac

# FLAC's headers default FLAC_API to __declspec(dllimport) on Windows unless
# FLAC__NO_DLL is defined (see include/FLAC/export.h). Upstream CMake attaches
# FLAC__NO_DLL to the PUBLIC interface of a static build, so CMake consumers
# get it automatically -- but flac.pc.in hardcodes `Cflags: -I${includedir}`
# and drops it, leaving every pkg-config consumer with __imp_FLAC_* symbols
# that a static libFLAC.a cannot resolve. Add the define to the installed .pc
# so `pkg-config --cflags flac` yields a usable build line.
FLAC_PC="$INSTALL_PREFIX/lib/pkgconfig/flac.pc"
sed -i 's|^Cflags: -I${includedir}$|Cflags: -I${includedir} -DFLAC__NO_DLL|' "$FLAC_PC"

# Fail loudly if the pattern above stopped matching, rather than installing a
# prefix whose flac.pc silently still breaks downstream builds.
if ! grep -q -- '-DFLAC__NO_DLL' "$FLAC_PC"; then
    echo "error: failed to add FLAC__NO_DLL to $FLAC_PC" >&2
    echo "       static FLAC consumers will fail to link" >&2
    exit 1
fi

rm -r build_flac flac-1.5.0 flac-1.5.0.tar.xz
echo "Test: pkg-config --cflags --libs flac"
