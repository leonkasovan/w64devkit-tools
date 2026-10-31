#!/bin/bash
set -e
#deps: none
#desc: Simple DirectMedia Layer 1.2 (legacy)
#version: 1.2.15
#name: sdl1

source "$(dirname "$0")/common.sh"
skip_if_installed "sdl" "$INSTALL_PREFIX/lib/libSDL.a" "sdl1"

# SDL 1.2 predates CMake: upstream only ships configure/autotools, and the
# autotools that generated it are not part of w64devkit. Build the library
# with a plain gcc invocation instead of running configure.
#
# Release archives are on the SDL-1.2 repository (the SDL repository dropped
# the 1.2 line, so its release-1.2.x tags 404).
wget https://github.com/libsdl-org/SDL-1.2/archive/refs/tags/release-1.2.15.zip -O sdl1-1.2.15.zip
unzip -o sdl1-1.2.15.zip || true

SRC=SDL-1.2-release-1.2.15
# The app runs install scripts with scripts/ as the working directory, so a
# failed build would otherwise leave the unpacked tree and the build dir
# behind, and the next run would silently reuse them. Record the work dir
# up front (the build happens in a subdirectory) and clean up on any exit.
WORK_DIR=$(pwd)
trap 'cd "$WORK_DIR" 2>/dev/null; rm -rf "build-sdl1" "SDL-1.2-release-1.2.15" "sdl1-1.2.15.zip"' EXIT
SRC_ABS=$(cd "$SRC" && pwd)

# configure generates SDL_config.h from SDL_config.h.in; the shipped default
# does the same thing by delegating to SDL_config_win32.h at compile time.
cp "$SRC/include/SDL_config.h.default" "$SRC/include/SDL_config.h"

# Use the WINDIB (GDI) video driver instead of DirectDraw. The DDRAW driver
# needs a DirectX SDK that w64devkit does not ship, while windib only needs
# plain GDI. DSOUND audio is kept because its headers ship inside SDL.
#
# The `typedef unsigned int size_t;` in SDL_config_win32.h's fallback #else
# branch is for non-GCC/non-MSVC compilers, so it is dead code here and is
# left untouched.
sed -i 's|^#define SDL_VIDEO_DRIVER_DDRAW.*|/* #define SDL_VIDEO_DRIVER_DDRAW 1 */|' \
    "$SRC/include/SDL_config_win32.h"

mkdir -p build-sdl1
cd build-sdl1

# Common sources plus the Win32 driver set. Mirrors the SOURCES list from
# configure.in's *-*-mingw32* case. win_ce_semaphore.c is deliberately not
# built: it needs MSVC's __try/__except, and is Windows CE only.
COMMON="
    $SRC_ABS/src/*.c
    $SRC_ABS/src/audio/*.c
    $SRC_ABS/src/cdrom/*.c
    $SRC_ABS/src/cpuinfo/*.c
    $SRC_ABS/src/events/*.c
    $SRC_ABS/src/file/*.c
    $SRC_ABS/src/stdlib/*.c
    $SRC_ABS/src/thread/*.c
    $SRC_ABS/src/timer/*.c
    $SRC_ABS/src/video/*.c
"
WIN32="
    $SRC_ABS/src/audio/dummy/*.c
    $SRC_ABS/src/audio/disk/*.c
    $SRC_ABS/src/audio/windib/*.c
    $SRC_ABS/src/audio/windx5/*.c
    $SRC_ABS/src/video/dummy/*.c
    $SRC_ABS/src/video/wincommon/*.c
    $SRC_ABS/src/video/windib/*.c
    $SRC_ABS/src/joystick/*.c
    $SRC_ABS/src/joystick/win32/*.c
    $SRC_ABS/src/cdrom/win32/*.c
    $SRC_ABS/src/loadso/win32/*.c
    $SRC_ABS/src/thread/win32/SDL_sysmutex.c
    $SRC_ABS/src/thread/win32/SDL_syssem.c
    $SRC_ABS/src/thread/win32/SDL_systhread.c
    $SRC_ABS/src/thread/generic/SDL_syscond.c
    $SRC_ABS/src/timer/win32/*.c
"

# -DDECLSPEC= empties SDL's export decoration. begin_code.h defines DECLSPEC
# as __declspec(dllexport) for every __WIN32__ build with no BUILD_SDL guard,
# so compiling the library stamps a .drectve `-export:"SDL_..."` record into
# 34 of the objects. Those records are baked into libSDL.a and travel into any
# executable that links it: a trivial console program ends up exporting ~415
# SDL symbols. There is no way to undo it at link time -- .drectve is consumed
# by the linker ahead of the command line, so --exclude-all-symbols and even
# an empty EXPORTS .def are both overridden. Suppressing it has to happen at
# compile time, which is what this define does.
gcc -c -O2 -DDECLSPEC= -I"$SRC_ABS/include" $COMMON $WIN32
ar rcs libSDL.a ./*.o
rm -f ./*.o

# SDLmain provides the WinMain() wrapper that SDL 1.2 needs on Windows.
#
# NO_STDIO_REDIRECT stops SDLmain from reopening stdout/stderr onto
# stdout.txt/stderr.txt next to the executable. Without it SDL 1.2 swallows
# the output of any console program that runs SDL_Init, which breaks test
# scripts and command-line tools. Programs can still opt back in at runtime
# by setting SDL_STDIO_REDIRECT=1 in the environment.
gcc -c -O2 -DNO_STDIO_REDIRECT -DDECLSPEC= -I"$SRC_ABS/include" "$SRC_ABS/src/main/win32/SDL_win32_main.c"
ar rcs libSDLmain.a SDL_win32_main.o
rm -f ./*.o

mkdir -p "$INSTALL_PREFIX/lib/pkgconfig" "$INSTALL_PREFIX/include/SDL"
cp libSDL.a libSDLmain.a "$INSTALL_PREFIX/lib/"

# Install the whole include directory: SDL.h pulls in SDL_config.h, which in
# turn needs the per-platform SDL_config_*.h headers at compile time.# Install the whole include directory: SDL.h pulls in SDL_config.h, which in
# turn needs the per-platform SDL_config_*.h headers at compile time.
#
# The installed headers keep their stock DECLSPEC, so a consumer's own SDL
# calls are still declared dllexport. That is harmless here -- no functions
# are defined in a consumer translation unit, so no .drectve is emitted --
# and leaving the headers untouched keeps them byte-identical to upstream.
cp "$SRC_ABS"/include/*.h "$INSTALL_PREFIX/include/SDL/"/
cp "$SRC_ABS"/include/SDL_config.h.default "$INSTALL_PREFIX/include/SDL/SDL_config.h"

# sdl.pc mirrors what configure would have generated. The public Libs carry
# -Dmain=SDL_main and -lSDLmain, matching upstream's SDL_LIBS for MinGW so
# that consumers link the WinMain shim automatically. Static-only details go
# in Libs.private, which pkg-config only emits with --static.
cat > "$INSTALL_PREFIX/lib/pkgconfig/sdl.pc" <<EOF
prefix=$INSTALL_PREFIX
exec_prefix=\${prefix}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: sdl
Description: Simple DirectMedia Layer is a cross-platform multimedia library designed to provide low level access to audio, keyboard, mouse, joystick, 3D hardware via OpenGL, and 2D video framebuffer.
Version: 1.2.15
Requires:
Conflicts:
Libs: -L\${libdir} -lmingw32 -lSDLmain -lSDL -mwindows
Libs.private: -luser32 -lgdi32 -lwinmm
Cflags: -I\${includedir}/SDL -Dmain=SDL_main
EOF

cd ..
echo "Test: pkg-config --cflags --libs sdl"
