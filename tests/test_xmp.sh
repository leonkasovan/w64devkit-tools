#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: xmp
#desc: Test libxmp installation

# Compile the test program
gcc test_xmp.c -o test_xmp -DLIBXMP_STATIC $(pkg-config --cflags libxmp) $(pkg-config --static --libs libxmp) -mconsole

# Run the test program
./test_xmp
