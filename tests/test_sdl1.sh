#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: sdl1
#desc: Test SDL 1.2 installation

# Compile the test program
gcc test_sdl1.c -o test_sdl1 $(pkg-config --cflags sdl) $(pkg-config --static --libs sdl) -mconsole

# Run the test program
./test_sdl1
