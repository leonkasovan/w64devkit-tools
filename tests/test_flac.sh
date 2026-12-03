#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: flac
#desc: Test FLAC installation

# Compile the test program. FLAC__NO_DLL used to be passed explicitly here as
# a workaround for flac.pc omitting it; install_flac.sh now adds it to the
# installed Cflags, so this line doubles as a regression check that plain
# `pkg-config --cflags flac` is enough to link a static FLAC.
gcc test_flac.c -o test_flac $(pkg-config --cflags flac) $(pkg-config --static --libs flac) -mconsole

# Run the test program
./test_flac
