#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: zstd
#desc: Test Zstandard installation

# Compile the test program
gcc test_zstd.c -o test_zstd $(pkg-config --cflags libzstd) $(pkg-config --static --libs libzstd) -mconsole

# Run the test program
./test_zstd
