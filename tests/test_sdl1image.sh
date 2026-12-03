#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: sdl1image
#desc: Test SDL 1.2 image installation

# Compile the test program. The PNG used for decoding is embedded in the test
# source, so no download is needed.
gcc test_sdl1image.c -o test_sdl1image $(pkg-config --cflags sdl SDL_image) $(pkg-config --static --libs sdl SDL_image) -mconsole

# Run the test program
./test_sdl1image
