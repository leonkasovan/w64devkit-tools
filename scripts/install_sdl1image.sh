#!/bin/bash
set -e
#deps: sdl1, png, jpeg, webp
#desc: SDL 1.2 image loading library
#version: 1.2.12
#name: sdl1image

source "$(dirname "$0")/common.sh"
skip_if_installed "SDL_image" "$INSTALL_PREFIX/lib/libSDL_image.a" "sdl1image"

# SDL_image 1.2 predates CMake and its generated configure is tied to the
# autotools/m4 that produced it -- not shipped with w64devkit. Compile the
# handful of .c files directly instead.
wget https://github.com/libsdl-org/SDL_image/archive/refs/tags/release-1.2.12.zip -O sdl1image-1.2.12.zip
unzip -o sdl1image-1.2.12.zip || true

SRC=SDL_image-release-1.2.12
# The app runs install scripts with scripts/ as the working directory, so a
# failed build would otherwise leave the unpacked tree and the build dir
# behind, and the next run would silently reuse them. Record the work dir
# up front (the build happens in a subdirectory) and clean up on any exit.
WORK_DIR=$(pwd)
trap 'cd "$WORK_DIR" 2>/dev/null; rm -rf "build-sdl1image" "SDL_image-release-1.2.12" "sdl1image-1.2.12.zip"' EXIT
SRC_ABS=$(cd "$SRC" && pwd)

mkdir -p build-sdl1image
cd build-sdl1image

# The LOAD_* macros are what configure would have written into the build
# after probing, and an explicit source list keeps demo programs
# (showimage.c) out of the library.
#
# Formats are limited to those whose backends this repo installs. TIFF is
# omitted (no tiff dependency), but IMG_tif.c is still compiled: with LOAD_TIF
# undefined it yields IMG_isTIF/IMG_LoadTIF_RW stubs that IMG.c's format table
# references unconditionally.
#
# IMG_xxx.c is left out -- it is the LOAD_XXX-guarded "format not supported"
# fallback and contributes nothing.
#
# LIBPNG_VERSION_12 must NOT be defined -- it selects the pre-1.4 libpng
# code path, and libpng 1.6 is what this repo installs.
#
# The IMG_png.c / IMG_webp.c loaders store libpng/libwebp entry points in
# function pointers declared without the `const` qualifiers that current
# libpng/webp headers use, so -Wno-incompatible-pointer-types is required.
#
# -DDECLSPEC= empties SDL's __declspec(dllexport) decoration (see
# install_sdl1.sh), otherwise libpng/SDL_image declarations stamp .drectve
# -export records into the objects and every consumer executable re-exports
# the SDL_image API.
gcc -c -O2 -Wno-incompatible-pointer-types -DDECLSPEC= \
    -DLOAD_BMP -DLOAD_GIF -DLOAD_JPG -DLOAD_LBM -DLOAD_PCX \
    -DLOAD_PNG -DLOAD_PNM -DLOAD_TGA -DLOAD_WEBP -DLOAD_XCF \
    -DLOAD_XPM -DLOAD_XV \
    -I"$SRC_ABS" -I"$INSTALL_PREFIX/include" \
    $(pkg-config --cflags sdl) \
    "$SRC_ABS/IMG.c" \
    "$SRC_ABS/IMG_bmp.c" \
    "$SRC_ABS/IMG_gif.c" \
    "$SRC_ABS/IMG_jpg.c" \
    "$SRC_ABS/IMG_lbm.c" \
    "$SRC_ABS/IMG_pcx.c" \
    "$SRC_ABS/IMG_png.c" \
    "$SRC_ABS/IMG_pnm.c" \
    "$SRC_ABS/IMG_tga.c" \
    "$SRC_ABS/IMG_tif.c" \
    "$SRC_ABS/IMG_webp.c" \
    "$SRC_ABS/IMG_xcf.c" \
    "$SRC_ABS/IMG_xpm.c" \
    "$SRC_ABS/IMG_xv.c"

ar rcs libSDL_image.a ./*.o

# Self-check: link every object in the archive (--whole-archive) against the
# codec libraries, so an unresolvable symbol fails here and not in a
# consumer's build.
printf 'int main(void){return 0;}\n' > selfcheck.c
gcc selfcheck.c -o selfcheck.exe \
    -Wl,--whole-archive -L. -lSDL_image -Wl,--no-whole-archive \
    $(pkg-config --static --libs sdl libpng libjpeg libwebp)
rm -f selfcheck.c selfcheck.exe

mkdir -p "$INSTALL_PREFIX/lib/pkgconfig" "$INSTALL_PREFIX/include/SDL"
cp libSDL_image.a "$INSTALL_PREFIX/lib/"
cp "$SRC_ABS/SDL_image.h" "$INSTALL_PREFIX/include/SDL/"

# Libs.private lists the codecs so `pkg-config --static` produces a link line
# that actually resolves. Names match the .pc files shipped by the png, jpeg
# and webp scripts (libpng16.a, libjpeg.a, libwebp.a, libzs.a).
cat > "$INSTALL_PREFIX/lib/pkgconfig/SDL_image.pc" <<EOF
prefix=$INSTALL_PREFIX
exec_prefix=\${prefix}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: SDL_image
Description: image loading library for Simple DirectMedia Layer
Version: 1.2.12
Requires: sdl >= 1.2.10
Libs: -L\${libdir} -lSDL_image
Libs.private: -ljpeg -lpng16 -lwebp -lzs
Cflags: -I\${includedir}/SDL
EOF

cd ..
echo "Test: pkg-config --cflags --libs SDL_image"
