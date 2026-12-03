#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: json
#desc: Test nlohmann/json installation

# Compile the test program
g++ test_json.cpp -o test_json $(pkg-config --cflags nlohmann_json) $(pkg-config --static --libs nlohmann_json) -mconsole

# Run the test program
./test_json
