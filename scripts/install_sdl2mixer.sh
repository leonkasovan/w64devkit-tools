#!/bin/bash
set -e
#deps: sdl2, ogg, vorbis, opus, opusfile, xmp, wavpack, mpg123, flac, gme
#desc: SDL2 audio mixer
#version: 2.8.2
#name: sdl2mixer

source "$(dirname "$0")/common.sh"
skip_if_installed "SDL2_mixer" "$INSTALL_PREFIX/lib/libSDL2_mixer.a" "sdl2mixer"

# Fresh, verified input every run: a leftover archive or tree is never reused
# and an extraction failure is fatal instead of silently ignored.
make_workdir sdl2mixer
fetch_verified sdl2_mixer-release-2.8.2.zip https://github.com/libsdl-org/SDL_mixer/archive/refs/tags/release-2.8.2.zip
unzip -qo sdl2_mixer-release-2.8.2.zip

cmake -S SDL_mixer-release-2.8.2 -B build_sdl2mixer -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_DO_STRIP=1 -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" -DCMAKE_PREFIX_PATH="$INSTALL_PREFIX" -DBUILD_SHARED_LIBS=OFF -DSDL2MIXER_SAMPLES=OFF -DSDL2MIXER_MIDI=ON -DSDL2MIXER_MIDI_NATIVE=ON -DSDL2MIXER_MIDI_FLUIDSYNTH=OFF -DSDL2MIXER_MIDI_TIMIDITY=OFF -DSDL2MIXER_OPUS_SHARED=OFF -DSDL2MIXER_MOD_XMP=ON -DSDL2MIXER_MOD_XMP_SHARED=OFF -DSDL2MIXER_WAVPACK_SHARED=OFF -DSDL2MIXER_MP3_MPG123=ON -DSDL2MIXER_MP3_MPG123_SHARED=OFF -DSDL2MIXER_MP3_MINIMP3=OFF -DSDL2MIXER_FLAC=ON -DSDL2MIXER_FLAC_LIBFLAC=ON -DSDL2MIXER_FLAC_LIBFLAC_SHARED=OFF -DSDL2MIXER_FLAC_DRFLAC=OFF -DSDL2MIXER_GME=ON -DSDL2MIXER_GME_SHARED=OFF -DSDL2MIXER_VORBIS=VORBISFILE -DSDL2MIXER_VORBIS_VORBISFILE_SHARED=OFF -DVorbis_FILE_LIBRARY="$INSTALL_PREFIX/lib/libvorbisfile.a" -DVorbis_FILE_INCLUDE_PATH="$INSTALL_PREFIX/include" -DVorbis_Vorbis_LIBRARY="$INSTALL_PREFIX/lib/libvorbis.a" -DOpusFile_LIBRARY="$INSTALL_PREFIX/lib/libopusfile.a" -DOpusFile_INCLUDE_PATH="$INSTALL_PREFIX/include" -Dmpg123_LIBRARY="$INSTALL_PREFIX/lib/libmpg123.a" -Dmpg123_INCLUDE_PATH="$INSTALL_PREFIX/include"
cmake --build build_sdl2mixer --parallel
cmake --install build_sdl2mixer
echo "Test: pkg-config --cflags --libs SDL2_mixer"
