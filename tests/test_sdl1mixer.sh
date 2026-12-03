#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: sdl1mixer
#desc: Test SDL 1.2 mixer installation

# Compile the test program. -mconsole keeps the console attached so the
# test's output is visible in the app's output pane.
gcc test_sdl1mixer.c -o test_sdl1mixer $(pkg-config --cflags sdl SDL_mixer) $(pkg-config --static --libs sdl SDL_mixer) -mconsole

# Run the test program
./test_sdl1mixer
