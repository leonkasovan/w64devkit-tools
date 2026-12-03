#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: sdl1gfx
#desc: Test SDL 1.2 gfx installation

# Compile the test program. Everything is drawn to a software surface, so the
# test does not need a display.
gcc test_sdl1gfx.c -o test_sdl1gfx $(pkg-config --cflags sdl SDL_gfx) $(pkg-config --static --libs sdl SDL_gfx) -mconsole

# Run the test program
./test_sdl1gfx
