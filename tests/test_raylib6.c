#include <raylib.h>
#include <stdio.h>

int main(void) {
    /* Colour packing is pure computation, so it exercises the library without
     * opening a window or an audio device. */
    const Color red = {255, 0, 0, 255};
    const int packed = ColorToInt(red);
    printf("raylib %d.%d, ColorToInt(red)=0x%08x\n",
           RAYLIB_VERSION_MAJOR, RAYLIB_VERSION_MINOR, (unsigned)packed);

    if (TextLength("abc") != 3) {
        fprintf(stderr, "TextLength mismatch\n");
        return 1;
    }
    printf("OK\n");
    return 0;
}
