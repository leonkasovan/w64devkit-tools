#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: gme
#desc: Test game-music-emu installation

# Compile the test program
gcc test_gme.c -o test_gme $(pkg-config --cflags libgme) $(pkg-config --static --libs libgme) -mconsole

# Run the test program
./test_gme
