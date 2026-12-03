#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: png
#desc: Test libpng installation

# Compile the test program
gcc test_png.c -o test_png $(pkg-config --cflags libpng) $(pkg-config --static --libs libpng) -mconsole

# Run the test program
./test_png
