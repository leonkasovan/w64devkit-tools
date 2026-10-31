#!/bin/bash
set -e
#deps: sdl1
#desc: SDL 1.2 graphics primitives and effects
#version: 2.0.27
#name: sdl1gfx

source "$(dirname "$0")/common.sh"
skip_if_installed "SDL_gfx" "$INSTALL_PREFIX/lib/libSDL_gfx.a" "sdl1gfx"

# SDL_gfx is still distributed as a SourceForge/tarball release with autotools
# only -- there is no upstream git repository (ferzkopp/SDL_gfx is a stale
# mirror whose SVN copy is the real source). Compile the five library sources
# directly rather than running configure.
wget https://www.ferzkopp.net/Software/SDL_gfx-2.0/SDL_gfx-2.0.27.tar.gz
tar -xzf SDL_gfx-2.0.27.tar.gz

SRC=SDL_gfx-2.0.27
# The app runs install scripts with scripts/ as the working directory, so a
# failed build would otherwise leave the unpacked tree and the build dir
# behind, and the next run would silently reuse them. Record the work dir
# up front (the build happens in a subdirectory) and clean up on any exit.
WORK_DIR=$(pwd)
trap 'cd "$WORK_DIR" 2>/dev/null; rm -rf "build-sdl1gfx" "SDL_gfx-2.0.27" "SDL_gfx-2.0.27.tar.gz"' EXIT
SRC_ABS=$(cd "$SRC" && pwd)

mkdir -p build-sdl1gfx
cd build-sdl1gfx

# These are the five sources from Makefile.am. Makefile.am also passes
# -DBUILD_DLL, but that macro is not referenced by any source here, so it is
# omitted -- this is a static-only build.
#
# -DUSE_MMX works around a real x86-64 bug in SDL_imageFilter.c. Every filter
# does `if (SDL_imageFilterMMXdetect() && length > 7)` before calling its MMX
# routine, and MMXdetect returns SDL_HasMMX(), which is true on modern CPUs.
# But the MMX body is only compiled when USE_MMX is defined, and nothing
# defines it -- so the routine falls through to `#else return (-1);`, a no-op
# whose result nobody checks, and the filter then returns 0 having written
# nothing for the first `length & ~7` bytes. The whole output buffer is thus
# silently left untouched on x86-64.
#
# Defining USE_MMX selects the GCC <mmintrin.h> intrinsics, which upstream's
# own comment confirms support both i386 and x86_64 (the inline-asm variant
# below them is 32-bit only). Verified on this toolchain: without the define
# SDL_imageFilterAdd reports rc=0 with all-zero output; with it, the sums are
# correct.
gcc -c -O2 -DUSE_MMX \
    -I"$SRC_ABS" -I"$INSTALL_PREFIX/include/SDL" \
    $(pkg-config --cflags sdl) \
    "$SRC_ABS/SDL_gfxPrimitives.c" \
    "$SRC_ABS/SDL_rotozoom.c" \
    "$SRC_ABS/SDL_framerate.c" \
    "$SRC_ABS/SDL_imageFilter.c" \
    "$SRC_ABS/SDL_gfxBlitFunc.c"

ar rcs libSDL_gfx.a ./*.o

# Self-check: link every object in the archive (--whole-archive) against SDL,
# so an unresolvable symbol fails here and not in a consumer's build.
printf 'int main(void){return 0;}\n' > selfcheck.c
gcc selfcheck.c -o selfcheck.exe \
    -Wl,--whole-archive -L. -lSDL_gfx -Wl,--no-whole-archive \
    $(pkg-config --static --libs sdl)
rm -f selfcheck.c selfcheck.exe

mkdir -p "$INSTALL_PREFIX/lib/pkgconfig" "$INSTALL_PREFIX/include/SDL"
cp libSDL_gfx.a "$INSTALL_PREFIX/lib/"

# Install the six headers Makefile.am declares. SDL_gfxPrimitives_font.h is
# only needed by SDL_gfxPrimitives.c (the embedded bitmap font table), but
# upstream lists it as public, so ship it to match.
cp "$SRC_ABS/SDL_gfxPrimitives.h" \
   "$SRC_ABS/SDL_gfxPrimitives_font.h" \
   "$SRC_ABS/SDL_rotozoom.h" \
   "$SRC_ABS/SDL_framerate.h" \
   "$SRC_ABS/SDL_imageFilter.h" \
   "$SRC_ABS/SDL_gfxBlitFunc.h" \
   "$INSTALL_PREFIX/include/SDL/"

# SDL_gfx.pc mirrors the upstream template. Note the tarball's configure.in
# still says MICRO_VERSION=26 (upstream forgot to bump it for 2.0.27), so the
# version is taken from the release itself rather than from configure.
cat > "$INSTALL_PREFIX/lib/pkgconfig/SDL_gfx.pc" <<EOF
prefix=$INSTALL_PREFIX
exec_prefix=\${prefix}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: SDL_gfx
Description: drawing and graphical effects extension for SDL
Version: 2.0.27
Requires: sdl >= 1.2.10
Libs: -L\${libdir} -lSDL_gfx
Cflags: -I\${includedir}/SDL
EOF

cd ..
echo "Test: pkg-config --cflags --libs SDL_gfx"
