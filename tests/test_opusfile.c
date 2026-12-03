#include <opus/opusfile.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    /* Feed invalid data: the library must reject it cleanly, which proves the
     * decode path is actually linked and reachable. */
    const unsigned char garbage[64] = {'O', 'g', 'g', 'S', 0};
    int error = 0;

    OggOpusFile *file = op_open_memory(garbage, sizeof garbage, &error);
    if (file != NULL) {
        fprintf(stderr, "op_open_memory accepted invalid data\n");
        op_free(file);
        return 1;
    }
    if (error == 0) {
        fprintf(stderr, "op_open_memory reported no error for invalid data\n");
        return 1;
    }

    const char *message = op_strerror(error);
    if (message == NULL || message[0] == '\0') {
        fprintf(stderr, "op_strerror returned no message for %d\n", error);
        return 1;
    }

    printf("opusfile rejected invalid data: %s\n", message);
    printf("OK\n");
    return 0;
}
