#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: fmt
#desc: Test fmt installation

# Compile the test program
g++ test_fmt.cpp -o test_fmt $(pkg-config --cflags fmt) $(pkg-config --static --libs fmt) -mconsole

# Run the test program
./test_fmt
