#include <SDL.h>
#include <SDL_mixer.h>
#include <stdio.h>

int main(int argc, char *argv[]) {
    const SDL_version *v = Mix_Linked_Version();
    printf("sdl1mixer %d.%d.%d\n", v->major, v->minor, v->patch);

    if (SDL_Init(SDL_INIT_AUDIO) < 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    /* Ask for every compressed format the build is expected to provide. */
    int got = Mix_Init(MIX_INIT_OGG | MIX_INIT_MP3 | MIX_INIT_FLAC);
    printf("ogg=%d mp3=%d flac=%d\n",
           !!(got & MIX_INIT_OGG),
           !!(got & MIX_INIT_MP3),
           !!(got & MIX_INIT_FLAC));

    if ((got & (MIX_INIT_OGG | MIX_INIT_MP3 | MIX_INIT_FLAC)) == 0) {
        fprintf(stderr, "Mix_Init registered no formats: %s\n", Mix_GetError());
        Mix_Quit();
        return 1;
    }

    /* Mix_GetNumChunkDecoders/Mix_GetNumMusicDecoders only report anything
     * after the mixer is open, so the device has to be opened to list them.
     * A missing audio device is an environment problem, not an install
     * problem, so warn and keep going rather than failing the test. */
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0) {
        printf("WARNING: Mix_OpenAudio failed (%s); skipping decoder list\n",
               Mix_GetError());
        Mix_Quit();
        SDL_Quit();
        printf("OK\n");
        return 0;
    }

    int chunks = Mix_GetNumChunkDecoders();
    printf("chunk decoders (%d):", chunks);
    for (int i = 0; i < chunks; i++)
        printf(" %s", Mix_GetChunkDecoder(i));
    printf("\n");

    int musics = Mix_GetNumMusicDecoders();
    printf("music decoders (%d):", musics);
    for (int i = 0; i < musics; i++)
        printf(" %s", Mix_GetMusicDecoder(i));
    printf("\n");

    Mix_CloseAudio();
    Mix_Quit();
    SDL_Quit();

    if (chunks == 0 || musics == 0) {
        fprintf(stderr, "no decoders registered\n");
        return 1;
    }

    printf("OK\n");
    return 0;
}
