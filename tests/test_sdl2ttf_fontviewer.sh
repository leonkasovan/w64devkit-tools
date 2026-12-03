#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: sdl2ttf
#desc: Test SDL2_ttf font viewer installation

require_pkg_config sdl2 SDL2_ttf
test_workdir sdl2ttf

gcc "$SOURCE_DIR/test_sdl2ttf_fontviewer.c" -o test_sdl2ttf_fontviewer \
    $(pkg-config --cflags sdl2 SDL2_ttf) \
    $(pkg-config --static --libs sdl2 SDL2_ttf) -mconsole

# Prefer a local, licensed fixture. The download is a convenience for a clean
# checkout only: it uses one path for both the check and the viewer, and a
# failed download is reported instead of leaving a truncated file behind that a
# later run would accept.
FONT=""
for candidate in "$SOURCE_DIR/sample.ttf" "$SOURCE_DIR/DejaVuSans.ttf" "./sample.ttf"; do
    if [ -s "$candidate" ]; then FONT="$candidate"; break; fi
done

if [ -z "$FONT" ]; then
    echo "no local font found; downloading a test font (network required)"
    curl --fail --show-error --location --proto '=https' --proto-redir '=https' \
         --max-time 120 \
         --output sample.ttf \
         https://github.com/google/fonts/raw/refs/heads/main/ofl/abeezee/ABeeZee-Regular.ttf \
        || { echo "error: font download failed" >&2; exit 1; }
    [ -s sample.ttf ] || { echo "error: downloaded font is empty" >&2; exit 1; }
    FONT=sample.ttf
fi

# Renders "The quick brown fox..." for 5 seconds or until ESC is pressed.
./test_sdl2ttf_fontviewer "$FONT" "The quick brown fox jumps over the lazy dog" 24
