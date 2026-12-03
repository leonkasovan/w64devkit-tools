#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: imgui
#desc: Test imgui installation

# Compile the test program (imgui is C++, use g++)
g++ test_imgui.cpp -o test_imgui $(pkg-config --cflags imgui) $(pkg-config --static --libs imgui) -mconsole

# Run the test program
./test_imgui
