#include <minizip/mz.h>
#include <minizip/mz_zip.h>
#include <stddef.h>
#include <stdio.h>

/* The minizip-ng entry points have version-dependent prototypes, so this probe
 * keeps live references in a volatile table: the compiler cannot fold them
 * away and the linker must resolve the archive members. */
static void (*volatile keep_alive[])(void) = {
    (void (*)(void))mz_zip_close,
};

int main(void) {
    printf("minizip %s\n", MZ_VERSION);

    if (keep_alive[0] == NULL) {
        fprintf(stderr, "mz_zip_close was not resolved\n");
        return 1;
    }

    printf("OK\n");
    return 0;
}
