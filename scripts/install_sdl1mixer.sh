#!/bin/bash
set -e
#deps: sdl1, ogg, vorbis, flac, mpg123, wavpack, gme, opus, opusfile
#desc: SDL 1.2 audio mixer
#version: 1.2.13
#name: sdl1mixer

source "$(dirname "$0")/common.sh"
skip_if_installed "SDL_mixer" "$INSTALL_PREFIX/lib/libSDL_mixer.a" "sdl1mixer"

# Use the SDL-1.2 branch rather than the release-1.2.12 tag: mpg123 and
# libmodplug backends were only added after 1.2.12, and the branch carries
# them as music_mpg.c. There is no 1.2.x release tag past 1.2.12, so the
# branch tip (1.2.13) is the maintained 1.2 line.
wget https://github.com/libsdl-org/SDL_mixer/archive/refs/heads/SDL-1.2.zip -O sdl1mixer.zip
unzip -o sdl1mixer.zip || true

SRC=SDL_mixer-SDL-1.2
# The app runs install scripts with scripts/ as the working directory, so a
# failed build would otherwise leave the unpacked tree and the build dir
# behind, and the next run would silently reuse them. Record the work dir
# up front (the build happens in a subdirectory) and clean up on any exit.
WORK_DIR=$(pwd)
trap 'cd "$WORK_DIR" 2>/dev/null; rm -rf "build-sdl1mixer" "SDL_mixer-SDL-1.2" "sdl1mixer.zip"' EXIT
SRC_ABS=$(cd "$SRC" && pwd)

mkdir -p build-sdl1mixer
cd build-sdl1mixer

# Backends enabled, matching the SDL2 mixer script where the 1.2 line has an
# equivalent. MOD/MODPLUG are left out: SDL_mixer 1.2 only supports libmikmod
# and libmodplug for tracker music, and neither is available in this repo
# (the xmp here is libxmp, which only SDL2_mixer/SDL3_mixer can drive).
#
# FLAC__NO_DLL is needed because FLAC's export.h defaults FLAC_API to
# __declspec(dllimport) on Windows, which routes every call through an
# __imp_ symbol that a static libFLAC.a does not provide. install_flac.sh now
# adds it to flac.pc's Cflags, but it is passed explicitly here too so the
# build does not hinge on how the flac package was installed.
#
# -Wno-incompatible-pointer-types is needed because the dynamic_*.c crate
# loader structs predate the `const` qualifiers current vorbis/mpg123 headers
# made to their prototypes.
#
# -DDECLSPEC= empties SDL's __declspec(dllexport) decoration (see
# install_sdl1.sh); otherwise SDL_mixer's declarations stamp .drectve -export
# records into the objects and every consumer executable re-exports the
# SDL_mixer API.
CFLAGS="-c -O2 -Wno-incompatible-pointer-types -DFLAC__NO_DLL -DDECLSPEC="
DEFS="-DWAV_MUSIC -DOGG_MUSIC -DOGG_USE_VORBIS -DMP3_MUSIC -DFLAC_MUSIC -DMID_MUSIC -DUSE_NATIVE_MIDI -DWAVPACK_MUSIC -DGME_MUSIC"

gcc $CFLAGS $DEFS \
    -I"$SRC_ABS" -I"$SRC_ABS/native_midi" -I"$INSTALL_PREFIX/include" \
    $(pkg-config --cflags sdl flac vorbis vorbisfile ogg libmpg123 wavpack libgme opusfile opus) \
    "$SRC_ABS/mixer.c" \
    "$SRC_ABS/music.c" \
    "$SRC_ABS/mp3utils.c" \
    "$SRC_ABS/load_aiff.c" \
    "$SRC_ABS/load_flac.c" \
    "$SRC_ABS/load_ogg.c" \
    "$SRC_ABS/load_voc.c" \
    "$SRC_ABS/wavestream.c" \
    "$SRC_ABS/music_ogg.c" \
    "$SRC_ABS/music_mpg.c" \
    "$SRC_ABS/music_flac.c" \
    "$SRC_ABS/dynamic_ogg.c" \
    "$SRC_ABS/dynamic_mp3.c" \
    "$SRC_ABS/dynamic_flac.c" \
    "$SRC_ABS/effect_position.c" \
    "$SRC_ABS/effect_stereoreverse.c" \
    "$SRC_ABS/effects_internal.c" \
    "$SRC_ABS/native_midi/native_midi_common.c" \
    "$SRC_ABS/native_midi/native_midi_win32.c"

ar rcs libSDL_mixer.a ./*.o

# Self-check: link every object in the archive (--whole-archive) against the
# codec libraries, so a missing translation unit fails the install instead of
# a consumer's build. Referencing a single symbol would only pull the object
# that defines it, which is how a missing music_*.c goes unnoticed.
printf 'int main(void){return 0;}\n' > selfcheck.c
gcc selfcheck.c -o selfcheck.exe \
    -Wl,--whole-archive -L. -lSDL_mixer -Wl,--no-whole-archive \
    $(pkg-config --static --libs sdl flac vorbis vorbisfile ogg libmpg123 wavpack libgme opusfile opus)
rm -f selfcheck.c selfcheck.exe

mkdir -p "$INSTALL_PREFIX/lib/pkgconfig" "$INSTALL_PREFIX/include/SDL"
cp libSDL_mixer.a "$INSTALL_PREFIX/lib/"
cp "$SRC_ABS/SDL_mixer.h" "$INSTALL_PREFIX/include/SDL/"

# libmpg123.a needs shlwapi for its wide-path helpers; that dependency is
# already declared in libmpg123.pc's Libs.private, so ask pkg-config for the
# static link lines rather than hardcoding them here.
CODEC_LIBS=$(pkg-config --static --libs flac vorbis vorbisfile ogg libmpg123 wavpack libgme opusfile opus)

cat > "$INSTALL_PREFIX/lib/pkgconfig/SDL_mixer.pc" <<EOF
prefix=$INSTALL_PREFIX
exec_prefix=\${prefix}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: SDL_mixer
Description: mixer library for Simple DirectMedia Layer
Version: 1.2.13
Requires: sdl >= 1.2.10
Libs: -L\${libdir} -lSDL_mixer
Libs.private: $CODEC_LIBS
Cflags: -I\${includedir}/SDL
EOF

cd ..
echo "Test: pkg-config --cflags --libs SDL_mixer"
