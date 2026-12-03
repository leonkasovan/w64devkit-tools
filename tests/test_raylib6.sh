#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: raylib6
#desc: Test raylib installation

# Compile the test program
gcc test_raylib6.c -o test_raylib6 $(pkg-config --cflags raylib) $(pkg-config --static --libs raylib) -mconsole

# Run the test program
./test_raylib6
