#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <jpeglib.h>

int main(void) {
    printf("jpeg %d\n", JPEG_LIB_VERSION);

    /* Initialise a compress object with the library's own error manager. This
     * performs real work in libjpeg instead of merely taking a symbol's
     * address, which the linker is free to discard. */
    struct jpeg_compress_struct cinfo;
    struct jpeg_error_mgr jerr;

    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);

    printf("OK\n");
    return 0;
}
