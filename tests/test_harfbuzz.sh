#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: harfbuzz
#desc: Test HarfBuzz installation

# Compile the test program
gcc test_harfbuzz.c -o test_harfbuzz $(pkg-config --cflags harfbuzz) $(pkg-config --static --libs harfbuzz) -mconsole

# Run the test program
./test_harfbuzz
