#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: sdl2
#desc: Test SDL2 installation

# Compile the test program
gcc test_sdl2.c -o test_sdl2 $(pkg-config --cflags sdl2) -Umain -DSDL_MAIN_HANDLED $(pkg-config --static --libs sdl2) -mconsole

# Run the test program
./test_sdl2
