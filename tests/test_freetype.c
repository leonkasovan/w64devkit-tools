#include <ft2build.h>
#include FT_FREETYPE_H
#include <stdio.h>

int main(void) {
    FT_Library library = NULL;
    FT_Int major = 0, minor = 0, patch = 0;

    if (FT_Init_FreeType(&library) != 0) {
        fprintf(stderr, "FT_Init_FreeType failed\n");
        return 1;
    }

    /* Report the version of the library that was actually linked, not just the
     * version of the headers that happened to be installed. */
    FT_Library_Version(library, &major, &minor, &patch);
    printf("freetype %d.%d.%d\n", (int)major, (int)minor, (int)patch);

    if (major <= 0) {
        fprintf(stderr, "unexpected FreeType version %d.%d.%d\n",
                (int)major, (int)minor, (int)patch);
        FT_Done_FreeType(library);
        return 1;
    }

    if (FT_Done_FreeType(library) != 0) {
        fprintf(stderr, "FT_Done_FreeType failed\n");
        return 1;
    }

    printf("OK\n");
    return 0;
}
