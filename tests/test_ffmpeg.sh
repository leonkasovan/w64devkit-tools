#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: ffmpeg
#desc: Test FFmpeg installation

# Compile the test program
gcc test_ffmpeg.c -o test_ffmpeg $(pkg-config --cflags libavutil) $(pkg-config --static --libs libavutil) -mconsole

# Run the test program
./test_ffmpeg
