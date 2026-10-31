#!/bin/bash
set -e
#deps: sdl1, freetype
#desc: SDL 1.2 TrueType font rendering
#version: 2.0.11
#name: sdl1ttf

source "$(dirname "$0")/common.sh"
skip_if_installed "SDL_ttf" "$INSTALL_PREFIX/lib/libSDL_ttf.a" "sdl1ttf"

# SDL_ttf 1.2 has no CMake and no release tag past 2.0.11, so track the
# SDL-1.2 branch tip (still 2.0.11) and compile the single translation unit
# directly instead of running configure.
wget https://github.com/libsdl-org/SDL_ttf/archive/refs/heads/SDL-1.2.zip -O sdl1ttf.zip
unzip -o sdl1ttf.zip || true

SRC=SDL_ttf-SDL-1.2
# The app runs install scripts with scripts/ as the working directory, so a
# failed build would otherwise leave the unpacked tree and the build dir
# behind, and the next run would silently reuse them. Record the work dir
# up front (the build happens in a subdirectory) and clean up on any exit.
WORK_DIR=$(pwd)
trap 'cd "$WORK_DIR" 2>/dev/null; rm -rf "build-sdl1ttf" "SDL_ttf-SDL-1.2" "sdl1ttf.zip"' EXIT
SRC_ABS=$(cd "$SRC" && pwd)

mkdir -p build-sdl1ttf
cd build-sdl1ttf

# -DDECLSPEC= empties SDL's __declspec(dllexport) decoration (see
# install_sdl1.sh); without it SDL_ttf's declarations stamp .drectve -export
# records into the object and every consumer executable re-exports the
# SDL_ttf API.
gcc -c -O2 -DDECLSPEC= \
    -I"$SRC_ABS" -I"$INSTALL_PREFIX/include" \
    $(pkg-config --cflags sdl freetype2) \
    "$SRC_ABS/SDL_ttf.c"

ar rcs libSDL_ttf.a ./*.o

# Self-check: link every object in the archive (--whole-archive) against
# freetype, so a broken link fails here and not in a consumer's build.
printf 'int main(void){return 0;}\n' > selfcheck.c
gcc selfcheck.c -o selfcheck.exe \
    -Wl,--whole-archive -L. -lSDL_ttf -Wl,--no-whole-archive \
    $(pkg-config --static --libs sdl freetype2)
rm -f selfcheck.c selfcheck.exe

mkdir -p "$INSTALL_PREFIX/lib/pkgconfig" "$INSTALL_PREFIX/include/SDL"
cp libSDL_ttf.a "$INSTALL_PREFIX/lib/"
cp "$SRC_ABS/SDL_ttf.h" "$INSTALL_PREFIX/include/SDL/"

# Pull the freetype link line from pkg-config so its own private deps
# (bz2, brotli, zlib) come along in --static output.
FREETYPE_LIBS=$(pkg-config --static --libs freetype2)

cat > "$INSTALL_PREFIX/lib/pkgconfig/SDL_ttf.pc" <<EOF
prefix=$INSTALL_PREFIX
exec_prefix=\${prefix}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: SDL_ttf
Description: ttf library for Simple DirectMedia Layer with FreeType 2 support
Version: 2.0.11
Requires: sdl >= 1.2.10
Libs: -L\${libdir} -lSDL_ttf
Libs.private: $FREETYPE_LIBS
Cflags: -I\${includedir}/SDL
EOF

cd ..
echo "Test: pkg-config --cflags --libs SDL_ttf"
