#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: brotli
#desc: Test brotli installation

# Compile the test program
gcc test_brotli.c -o test_brotli $(pkg-config --cflags libbrotlidec libbrotlicommon) $(pkg-config --static --libs libbrotlidec libbrotlicommon) -mconsole

# Run the test program
./test_brotli
