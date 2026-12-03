#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: bz2
#desc: Test bzip2 installation

# No pkg-config file for bz2, so use the selected prefix argument with a fallback.
PREFIX="${INSTALL_PREFIX:-${1:-C:/w64devkit}}"

# Compile the test program
gcc test_bz2.c -o test_bz2 -I"$PREFIX/include" -L"$PREFIX/lib" -lbz2 -mconsole

# Run the test program
./test_bz2
