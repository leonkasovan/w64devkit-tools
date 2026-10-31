#include <FLAC/format.h>
#include <FLAC/stream_decoder.h>
#include <stdio.h>

int main(void) {
    printf("flac %s\n", FLAC__VERSION_STRING);

    /* Construct and destroy a decoder so the link actually resolves real FLAC
     * symbols. Printing FLAC__VERSION_STRING alone only proves the header was
     * found, not that libFLAC.a links -- which is how a missing FLAC__NO_DLL
     * (__imp_FLAC__* undefined references) went unnoticed. */
    FLAC__StreamDecoder *decoder = FLAC__stream_decoder_new();
    if (!decoder) {
        fprintf(stderr, "FLAC__stream_decoder_new failed\n");
        return 1;
    }

    FLAC__stream_decoder_delete(decoder);
    printf("OK\n");
    return 0;
}
