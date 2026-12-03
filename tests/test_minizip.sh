#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: minizip
#desc: Test minizip installation

# Compile the test program
gcc test_minizip.c -o test_minizip $(pkg-config --cflags minizip) $(pkg-config --static --libs minizip) -mconsole

# Run the test program
./test_minizip
