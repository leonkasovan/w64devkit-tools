#include <SDL.h>
#include <SDL_gfxPrimitives.h>
#include <SDL_framerate.h>
#include <SDL_gfxBlitFunc.h>
#include <SDL_imageFilter.h>
#include <SDL_rotozoom.h>
#include <stdio.h>

int main(int argc, char *argv[]) {
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    /* Draw into a software surface so no window is needed. */
    SDL_Surface *canvas = SDL_CreateRGBSurface(SDL_SWSURFACE, 64, 64, 32,
                                               0x00FF0000, 0x0000FF00,
                                               0x000000FF, 0xFF000000);
    if (!canvas) {
        fprintf(stderr, "SDL_CreateRGBSurface failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    /* Primitives: each returns 0 on success. Draw the circle last so nothing
     * overwrites the pixel checked below. */
    if (lineRGBA(canvas, 0, 0, 63, 63, 0, 255, 0, 255) != 0 ||
        rectangleRGBA(canvas, 2, 2, 61, 61, 0, 0, 255, 255) != 0 ||
        filledCircleRGBA(canvas, 32, 32, 20, 255, 0, 0, 255) != 0) {
        fprintf(stderr, "SDL_gfx primitives failed\n");
        SDL_FreeSurface(canvas);
        SDL_Quit();
        return 1;
    }

    /* Verify the circle actually filled its centre pixel with opaque red
     * (0xAARRGGBB), rather than trusting the return codes alone. */
    Uint32 centre = ((Uint32 *)canvas->pixels)[32 * (canvas->pitch / 4) + 32];
    printf("primitives: OK, centre pixel %08x\n", (unsigned)centre);
    if (centre != 0xFFFF0000u) {
        fprintf(stderr, "expected centre pixel ffff0000, got %08x\n",
                (unsigned)centre);
        SDL_FreeSurface(canvas);
        SDL_Quit();
        return 1;
    }

    /* rotozoom / zoom */
    SDL_Surface *rotated = rotozoomSurface(canvas, 45.0, 1.5, 1);
    if (!rotated) {
        fprintf(stderr, "rotozoomSurface failed\n");
        SDL_FreeSurface(canvas);
        SDL_Quit();
        return 1;
    }
    printf("rotozoom: %dx%d\n", rotated->w, rotated->h);
    SDL_FreeSurface(rotated);

    SDL_Surface *zoomed = zoomSurface(canvas, 0.5, 0.5, 1);
    if (!zoomed) {
        fprintf(stderr, "zoomSurface failed\n");
        SDL_FreeSurface(canvas);
        SDL_Quit();
        return 1;
    }
    printf("zoom: %dx%d\n", zoomed->w, zoomed->h);
    SDL_FreeSurface(zoomed);

    /* Framerate manager */
    FPSmanager fps;
    SDL_initFramerate(&fps);
    SDL_setFramerate(&fps, 60);
    printf("framerate: %d\n", SDL_getFramerate(&fps));

    /* Image filters: D = saturation255(S1 + S2). Use inputs whose sum is not
     * saturated so the result is distinguishable from an untouched buffer. */
    unsigned char a[16] = { 10, 20, 30, 40, 50, 60, 70, 80,
                            90, 100, 110, 120, 130, 140, 150, 160 };
    unsigned char b[16] = { 1, 2, 3, 4, 5, 6, 7, 8,
                            9, 10, 11, 12, 13, 14, 15, 16 };
    unsigned char out[16] = { 0 };
    if (SDL_imageFilterAdd(a, b, out, 16) != 0) {
        fprintf(stderr, "SDL_imageFilterAdd failed\n");
        SDL_FreeSurface(canvas);
        SDL_Quit();
        return 1;
    }
    printf("imagefilter add: out[0]=%d out[15]=%d\n", out[0], out[15]);
    if (out[0] != 11 || out[15] != 176) {
        fprintf(stderr, "expected out[0]=11 out[15]=176\n");
        SDL_FreeSurface(canvas);
        SDL_Quit();
        return 1;
    }

    SDL_FreeSurface(canvas);
    SDL_Quit();
    printf("OK\n");
    return 0;
}
