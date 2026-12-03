#include <ogg/ogg.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    /* Drive the stream and sync layers; this exercises libogg rather than just
     * proving that a header is present. */
    ogg_stream_state state;
    ogg_sync_state sync;
    ogg_page page;
    memset(&state, 0, sizeof state);
    memset(&sync, 0, sizeof sync);
    memset(&page, 0, sizeof page);

    if (ogg_stream_init(&state, 12345) != 0) {
        fprintf(stderr, "ogg_stream_init failed\n");
        return 1;
    }
    if (ogg_sync_init(&sync) != 0) {
        fprintf(stderr, "ogg_sync_init failed\n");
        ogg_stream_clear(&state);
        return 1;
    }

    /* No packet queued and no buffered data, so both calls must report
     * "nothing available" instead of failing. */
    if (ogg_stream_flush(&state, &page) != 0) {
        fprintf(stderr, "unexpected page from an empty stream\n");
        ogg_sync_clear(&sync);
        ogg_stream_clear(&state);
        return 1;
    }
    if (ogg_sync_pageout(&sync, &page) != 0) {
        fprintf(stderr, "unexpected page from empty sync state\n");
        ogg_sync_clear(&sync);
        ogg_stream_clear(&state);
        return 1;
    }

    if (ogg_sync_clear(&sync) != 0) {
        fprintf(stderr, "ogg_sync_clear failed\n");
        ogg_stream_clear(&state);
        return 1;
    }
    if (ogg_stream_clear(&state) != 0) {
        fprintf(stderr, "ogg_stream_clear failed\n");
        return 1;
    }

    printf("OK\n");
    return 0;
}
