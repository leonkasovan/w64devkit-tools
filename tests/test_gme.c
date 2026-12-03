#include <gme/gme.h>
#include <stdio.h>

int main(void) {
    /* gme_identify_header needs no file: it inspects a buffer. */
    const char vgz_header[4] = {'V', 'g', 'm', ' '};
    const char *type = gme_identify_header(vgz_header);

    printf("gme %d.%d.%d\n",
           (GME_VERSION >> 16) & 0xFF,
           (GME_VERSION >> 8) & 0xFF,
           GME_VERSION & 0xFF);
    printf("identify(Vgm ) = %s\n", type ? type : "(none)");

    if (!type || type[0] == '\0') {
        fprintf(stderr, "gme_identify_header did not recognise a known header\n");
        return 1;
    }

    printf("OK\n");
    return 0;
}
