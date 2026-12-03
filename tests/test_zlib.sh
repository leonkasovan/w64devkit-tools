#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: zlib
#desc: Test zlib installation

# Compile the test program
gcc test_zlib.c -o test_zlib $(pkg-config --cflags zlib) $(pkg-config --static --libs zlib) -mconsole

# Run the test program
./test_zlib
