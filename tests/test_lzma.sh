#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: lzma
#desc: Test liblzma installation

# Compile the test program
gcc test_lzma.c -o test_lzma $(pkg-config --cflags liblzma) $(pkg-config --static --libs liblzma) -mconsole

# Run the test program
./test_lzma
