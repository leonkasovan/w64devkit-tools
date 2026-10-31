#include <SDL.h>
#include <stdio.h>

int main(int argc, char *argv[]) {
    const SDL_version *v = SDL_Linked_Version();
    printf("sdl1 %d.%d.%d\n", v->major, v->minor, v->patch);

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    char driver[64];
    SDL_memset(driver, 0, sizeof driver);
    const char *name = SDL_VideoDriverName(driver, sizeof driver);
    printf("video driver: %s\n", name ? name : "(none)");

    SDL_Quit();
    printf("OK\n");
    return 0;
}
