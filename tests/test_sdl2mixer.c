/* The wrapper builds this with SDL_MAIN_HANDLED so main() is not renamed to
 * SDL_main; define it here too so the file compiles consistently. */
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif

#include <SDL2/SDL.h>
#include <SDL2/SDL_mixer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Codecs the installer enables: FLAC (libFLAC), MOD (xmp), MP3 (mpg123),
 * OGG (vorbisfile). A partial mask means the install is incomplete. */
#define REQUIRED_CODECS (MIX_INIT_FLAC | MIX_INIT_MOD | MIX_INIT_MP3 | MIX_INIT_OGG)

static const char *music_type_name(int t) {
    switch (t) {
    case MUS_NONE:    return "NONE";
    case MUS_CMD:     return "CMD";
    case MUS_WAV:     return "WAV";
    case MUS_MOD:     return "MOD";
    case MUS_MID:     return "MIDI";
    case MUS_OGG:     return "OGG";
    case MUS_MP3:     return "MP3";
    case MUS_FLAC:    return "FLAC";
    case MUS_OPUS:    return "OPUS";
    case MUS_WAVPACK: return "WAVPACK";
    case MUS_GME:     return "GME";
    default:          return "?";
    }
}

/* Write a short silent 16-bit stereo WAV so the playback path can be tested
 * without downloading (or reusing) a sample file. */
static int write_wav(const char *path, int frames) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    const unsigned data_bytes = (unsigned)frames * 4u; /* stereo, 16-bit */
    unsigned char hdr[44] = {
        'R','I','F','F', 0,0,0,0, 'W','A','V','E',
        'f','m','t',' ', 16,0,0,0, 1,0, 2,0,
        0x44,0xac,0,0,   /* 44100 */
        0x10,0xb1,0x02,0, /* byte rate */
        4,0, 16,0,
        'd','a','t','a', 0,0,0,0
    };
    const unsigned riff = 36u + data_bytes;
    hdr[4] = (unsigned char)(riff & 0xff);
    hdr[5] = (unsigned char)((riff >> 8) & 0xff);
    hdr[6] = (unsigned char)((riff >> 16) & 0xff);
    hdr[7] = (unsigned char)((riff >> 24) & 0xff);
    hdr[40] = (unsigned char)(data_bytes & 0xff);
    hdr[41] = (unsigned char)((data_bytes >> 8) & 0xff);
    hdr[42] = (unsigned char)((data_bytes >> 16) & 0xff);
    hdr[43] = (unsigned char)((data_bytes >> 24) & 0xff);

    int ok = fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr;
    for (int i = 0; ok && i < frames; ++i) {
        const unsigned char silence[4] = {0, 0, 0, 0};
        ok = fwrite(silence, 1, sizeof silence, f) == sizeof silence;
    }
    ok = fclose(f) == 0 && ok;
    return ok;
}

int main(void) {
    /* Compiled with SDL_MAIN_HANDLED: the caller owns initialisation. */
    SDL_SetMainReady();

    int rc = 1;
    int audio_open = 0;
    int mix_init_done = 0;
    Mix_Music *music = NULL;
    char wav_path[256] = {0};

    if (SDL_Init(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    const int got = Mix_Init(REQUIRED_CODECS);
    mix_init_done = 1;
    printf("codecs: FLAC=%d MOD=%d MP3=%d OGG=%d\n",
           !!(got & MIX_INIT_FLAC), !!(got & MIX_INIT_MOD),
           !!(got & MIX_INIT_MP3), !!(got & MIX_INIT_OGG));

    if ((got & REQUIRED_CODECS) != REQUIRED_CODECS) {
        fprintf(stderr, "Mix_Init missing required codecs (0x%x): %s\n",
                REQUIRED_CODECS & ~got, Mix_GetError());
        goto cleanup;
    }

    /* A dummy driver keeps the test runnable on machines without audio. */
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0) {
        fprintf(stderr, "Mix_OpenAudio failed: %s\n", Mix_GetError());
        goto cleanup;
    }
    audio_open = 1;

    printf("chunk decoders: %d, music decoders: %d\n",
           Mix_GetNumChunkDecoders(), Mix_GetNumMusicDecoders());

    snprintf(wav_path, sizeof wav_path, "mixer-selftest-%ld.wav", (long)SDL_GetTicks());
    if (!write_wav(wav_path, 4410)) { /* 100 ms */
        fprintf(stderr, "cannot write %s\n", wav_path);
        goto cleanup;
    }

    music = Mix_LoadMUS(wav_path);
    if (!music) {
        fprintf(stderr, "Mix_LoadMUS failed: %s\n", Mix_GetError());
        goto cleanup;
    }
    printf("loaded %s (music type %s)\n", wav_path,
           music_type_name(Mix_GetMusicType(music)));

    if (Mix_PlayMusic(music, 1) < 0) {
        fprintf(stderr, "Mix_PlayMusic failed: %s\n", Mix_GetError());
        goto cleanup;
    }

    const Uint32 start = SDL_GetTicks();
    while (Mix_PlayingMusic()) {
        if (SDL_GetTicks() - start > 5000) {
            fprintf(stderr, "playback did not finish within 5s\n");
            goto cleanup;
        }
        SDL_Delay(50);
    }

    printf("music decoders supported=%d\n", Mix_GetNumMusicDecoders());
    rc = 0;

cleanup:
    if (music) Mix_FreeMusic(music);
    if (audio_open) Mix_CloseAudio();
    if (mix_init_done) Mix_Quit();
    SDL_Quit();
    if (wav_path[0]) remove(wav_path);
    if (rc == 0) printf("OK\n");
    return rc;
}
