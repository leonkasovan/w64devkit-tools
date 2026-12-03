#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: sdl2image
#desc: Test SDL2 image installation (embedded PNG fixture, no network)

require_pkg_config sdl2 SDL2_image

# SDL_MAIN_HANDLED: the demo calls SDL_SetMainReady() itself, so no SDL main
# shim is needed and the program links as a console application.
gcc "$SOURCE_DIR/test_sdl2image.c" -o test_sdl2image \
    $(pkg-config --cflags sdl2 SDL2_image) \
    -Umain -DSDL_MAIN_HANDLED \
    $(pkg-config --static --libs sdl2 SDL2_image) -mconsole

./test_sdl2image
