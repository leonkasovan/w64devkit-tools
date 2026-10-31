#include <SDL.h>
#include <SDL_ttf.h>
#include <stdio.h>

int main(int argc, char *argv[]) {
    const SDL_version *v = TTF_Linked_Version();
    printf("sdl1ttf %d.%d.%d\n", v->major, v->minor, v->patch);

    if (argc < 2) {
        fprintf(stderr, "Usage: %s <font.ttf>\n", argv[0]);
        return 1;
    }

    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    if (TTF_Init() < 0) {
        fprintf(stderr, "TTF_Init failed: %s\n", TTF_GetError());
        SDL_Quit();
        return 1;
    }

    TTF_Font *font = TTF_OpenFont(argv[1], 24);
    if (!font) {
        fprintf(stderr, "TTF_OpenFont failed: %s\n", TTF_GetError());
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    printf("height=%d ascent=%d descent=%d\n",
           TTF_FontHeight(font), TTF_FontAscent(font), TTF_FontDescent(font));

    /* Render, so the FreeType rasteriser is actually exercised rather than
     * just the font parser. */
    SDL_Color white = { 255, 255, 255, 0 };
    SDL_Surface *text = TTF_RenderText_Blended(font, "Hello SDL 1.2", white);
    if (!text) {
        fprintf(stderr, "TTF_RenderText_Blended failed: %s\n", TTF_GetError());
        TTF_CloseFont(font);
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    printf("rendered %dx%d bpp=%d\n", text->w, text->h,
           text->format->BitsPerPixel);

    SDL_FreeSurface(text);
    TTF_CloseFont(font);
    TTF_Quit();
    SDL_Quit();

    printf("OK\n");
    return 0;
}
