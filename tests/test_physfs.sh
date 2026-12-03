#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: physfs
#desc: Test PhysicsFS installation

# Compile the test program
gcc test_physfs.c -o test_physfs $(pkg-config --cflags physfs) -DPHYSFS_STATIC $(pkg-config --static --libs physfs) -mconsole

# Run the test program
./test_physfs
