#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: sdl1ttf
#desc: Test SDL 1.2 TTF installation

# Compile the test program
gcc test_sdl1ttf.c -o test_sdl1ttf $(pkg-config --cflags sdl SDL_ttf) $(pkg-config --static --libs sdl SDL_ttf) -mconsole

# Grab a font to render. Prefer one already on the system so the test does not
# need the network, and fall back to downloading a known-good one.
FONT=""
for candidate in /c/Windows/Fonts/arial.ttf /c/Windows/Fonts/segoeui.ttf \
                 /c/Windows/Fonts/tahoma.ttf /c/Windows/Fonts/verdana.ttf; do
    if [ -f "$candidate" ]; then
        FONT="$candidate"
        break
    fi
done

if [ -z "$FONT" ]; then
    if [ ! -f sample.ttf ]; then
        wget https://github.com/google/fonts/raw/refs/heads/main/ofl/abeezee/ABeeZee-Regular.ttf -O sample.ttf
    fi
    FONT="sample.ttf"
fi

# Run the test program
./test_sdl1ttf "$FONT"
