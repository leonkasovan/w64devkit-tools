#include <SDL.h>
#include <SDL_image.h>
#include <stdio.h>

/* A 4x3 solid-red 8-bit RGB PNG, generated once and embedded so the test
 * needs no network access or checked-in binary asset. */
static const unsigned char red_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x03,
    0x08, 0x02, 0x00, 0x00, 0x00, 0x3b, 0x96, 0x39, 0x91, 0x00, 0x00, 0x00,
    0x10, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0x00,
    0x47, 0x0c, 0x38, 0x39, 0x00, 0xf5, 0x31, 0x0b, 0xf5, 0x35, 0x7b, 0xfb,
    0x82, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60,
    0x82
};

int main(int argc, char *argv[]) {
    const SDL_version *v = IMG_Linked_Version();
    printf("sdl1image %d.%d.%d\n", v->major, v->minor, v->patch);

    int got = IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG | IMG_INIT_WEBP);
    printf("jpg=%d png=%d webp=%d\n",
           !!(got & IMG_INIT_JPG),
           !!(got & IMG_INIT_PNG),
           !!(got & IMG_INIT_WEBP));

    if (!(got & IMG_INIT_PNG)) {
        fprintf(stderr, "PNG support missing: %s\n", IMG_GetError());
        return 1;
    }

    /* Decode through SDL_RWops so no intermediate file is needed. */
    SDL_RWops *rw = SDL_RWFromConstMem(red_png, (int)sizeof red_png);
    if (!rw) {
        fprintf(stderr, "SDL_RWFromConstMem failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Surface *img = IMG_LoadPNG_RW(rw);
    SDL_RWclose(rw);
    if (!img) {
        fprintf(stderr, "IMG_LoadPNG_RW failed: %s\n", IMG_GetError());
        return 1;
    }

    printf("decoded %dx%d\n", img->w, img->h);
    if (img->w != 4 || img->h != 3) {
        fprintf(stderr, "unexpected image size %dx%d, expected 4x3\n", img->w, img->h);
        SDL_FreeSurface(img);
        IMG_Quit();
        return 1;
    }
    SDL_FreeSurface(img);
    IMG_Quit();

    printf("OK\n");
    return 0;
}
