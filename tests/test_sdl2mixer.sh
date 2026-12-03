#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: sdl2mixer
#desc: Test SDL2 mixer installation (generated WAV fixture, no network)

require_pkg_config sdl2 SDL2_mixer

# SDL_MAIN_HANDLED: the demo calls SDL_SetMainReady() itself.
gcc "$SOURCE_DIR/test_sdl2mixer.c" -o test_sdl2mixer \
    $(pkg-config --cflags sdl2 SDL2_mixer) \
    -Umain -DSDL_MAIN_HANDLED \
    $(pkg-config --static --libs sdl2 SDL2_mixer) -mconsole

./test_sdl2mixer
