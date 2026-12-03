#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: xml
#desc: Test expat XML parser installation

# Compile the test program
gcc test_xml.c -o test_xml $(pkg-config --cflags expat) $(pkg-config --static --libs expat) -mconsole

# Run the test program
./test_xml
