#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: webp
#desc: Test WebP installation

# Compile the test program
gcc test_webp.c -o test_webp $(pkg-config --cflags libwebp) $(pkg-config --static --libs libwebp) -mconsole

# Run the test program
./test_webp
