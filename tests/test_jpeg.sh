#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: jpeg
#desc: Test libjpeg installation

# Compile the test program
gcc test_jpeg.c -o test_jpeg $(pkg-config --cflags libjpeg) $(pkg-config --static --libs libjpeg) -mconsole

# Run the test program
./test_jpeg
