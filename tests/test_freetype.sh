#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: freetype
#desc: Test FreeType installation

# Compile the test program
gcc test_freetype.c -o test_freetype $(pkg-config --cflags freetype2) $(pkg-config --static --libs freetype2) -mconsole

# Run the test program
./test_freetype
