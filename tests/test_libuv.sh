#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: libuv
#desc: Test libuv installation

# Compile the test program
gcc test_libuv.c -o test_libuv $(pkg-config --cflags libuv) $(pkg-config --static --libs libuv) -mconsole

# Run the test program
./test_libuv
