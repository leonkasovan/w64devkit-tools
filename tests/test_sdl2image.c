/* The wrapper builds this with SDL_MAIN_HANDLED so main() is not renamed to
 * SDL_main; define it here too so the file compiles consistently. */
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif

#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <stdio.h>

/* A 4x3 solid-red 8-bit RGB PNG. Embedded so the test needs no network access
 * and cannot pass because of a leftover fixture from an earlier run. */
static const unsigned char red_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x03,
    0x08, 0x02, 0x00, 0x00, 0x00, 0x3b, 0x96, 0x39, 0x91, 0x00, 0x00, 0x00,
    0x10, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0x00,
    0x47, 0x0c, 0x38, 0x39, 0x00, 0xf5, 0x31, 0x0b, 0xf5, 0x35, 0x7b, 0xfb,
    0x82, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60,
    0x82
};

/* Codecs the installer enables: SDL2IMAGE_AVIF/JXL/TIF are OFF. */
#define REQUIRED_CODECS (IMG_INIT_JPG | IMG_INIT_PNG | IMG_INIT_WEBP)

int main(void) {
    /* The wrapper compiles with SDL_MAIN_HANDLED, so the startup shim is
     * skipped and SDL must be told that the caller owns initialisation. */
    SDL_SetMainReady();

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    const int flags = IMG_Init(REQUIRED_CODECS);
    printf("JPEG : %s\n", (flags & IMG_INIT_JPG) ? "yes" : "no");
    printf("PNG  : %s\n", (flags & IMG_INIT_PNG) ? "yes" : "no");
    printf("WEBP : %s\n", (flags & IMG_INIT_WEBP) ? "yes" : "no");

    if ((flags & REQUIRED_CODECS) != REQUIRED_CODECS) {
        fprintf(stderr, "IMG_Init missing required codecs (0x%x): %s\n",
                REQUIRED_CODECS & ~flags, IMG_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_RWops *rw = SDL_RWFromConstMem(red_png, (int)sizeof red_png);
    if (!rw) {
        fprintf(stderr, "SDL_RWFromConstMem failed: %s\n", SDL_GetError());
        IMG_Quit();
        SDL_Quit();
        return 1;
    }

    SDL_Surface *image = IMG_LoadPNG_RW(rw);
    SDL_RWclose(rw);
    if (!image) {
        fprintf(stderr, "IMG_LoadPNG_RW failed: %s\n", IMG_GetError());
        IMG_Quit();
        SDL_Quit();
        return 1;
    }

    printf("decoded %dx%d\n", image->w, image->h);
    if (image->w != 4 || image->h != 3) {
        fprintf(stderr, "unexpected image size %dx%d, expected 4x3\n",
                image->w, image->h);
        SDL_FreeSurface(image);
        IMG_Quit();
        SDL_Quit();
        return 1;
    }

    int rc = 1;
    SDL_Window *window = SDL_CreateWindow("Image Viewer",
                                          SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          image->w, image->h, 0);
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        goto done_image;
    }

    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if (!renderer) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        goto done_image;
    }

    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, image);
    if (!texture) {
        fprintf(stderr, "SDL_CreateTextureFromSurface failed: %s\n", SDL_GetError());
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        goto done_image;
    }

    const Uint32 start = SDL_GetTicks();
    int running = 1;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = 0;
            if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE) running = 0;
        }
        if (SDL_GetTicks() - start >= 3000) running = 0;

        if (SDL_RenderClear(renderer) != 0 || SDL_RenderCopy(renderer, texture, NULL, NULL) != 0) {
            fprintf(stderr, "rendering failed: %s\n", SDL_GetError());
            break;
        }
        SDL_RenderPresent(renderer);
        SDL_Delay(10);
    }
    if (running) fprintf(stderr, "render loop stopped early\n");
    else rc = 0;

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);

done_image:
    SDL_FreeSurface(image);
    IMG_Quit();
    SDL_Quit();
    if (rc == 0) printf("OK\n");
    return rc;
}
