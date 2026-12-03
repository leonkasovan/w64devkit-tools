#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: cjson
#desc: Test cJSON installation

# Compile the test program
gcc test_cjson.c -o test_cjson $(pkg-config --cflags libcjson) $(pkg-config --static --libs libcjson) -mconsole

# Run the test program
./test_cjson
