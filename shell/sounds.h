#ifndef FOS_SOUNDS_H
#define FOS_SOUNDS_H

/*
 * Short sounds for the menus, made from sine waves. The output stays open for a while with silence,
 * because a TV swallows the first moment after it opens. It must be let go before a film starts:
 * only one program can use the HDMI sound at a time.
 */

#include <SDL.h>
#include <alsa/asoundlib.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>

typedef enum { SOUND_NONE, SOUND_MOVE, SOUND_SELECT, SOUND_BACK, SOUND_EDGE, SOUND_COUNT } SoundKind;

#define SOUND_RATE 48000
#define SOUND_FRAMES 3840 /* 80 ms */
#define SOUND_PERIOD 480
#define SOUND_IDLE_MS 60000

typedef struct {
    SDL_Thread *thread;
    SDL_mutex *lock;
    SDL_cond *wake;
    char device[96];
    int next;
    int volume;
    bool held;    /* A film has the output. */
    bool open;
    bool stopping;
    Sint16 waves[SOUND_COUNT][SOUND_FRAMES];
} Sounds;

static void sounds_make(Sounds *sounds) {
    /* Start and end pitch, length in seconds, level. */
    static const float shapes[SOUND_COUNT][4] = {
        [SOUND_MOVE] = {1250, 1050, 0.030f, 0.16f}, [SOUND_SELECT] = {740, 1180, 0.075f, 0.24f},
        [SOUND_BACK] = {820, 520, 0.070f, 0.20f}, [SOUND_EDGE] = {210, 170, 0.045f, 0.20f}};
    for (int kind = SOUND_MOVE; kind < SOUND_COUNT; ++kind) {
        const float *shape = shapes[kind];
        float phase = 0;
        for (int i = 0; i < SOUND_FRAMES; ++i) {
            float moment = (float)i / SOUND_RATE, part = moment / shape[2];
            if (part >= 1) break;
            phase += 2 * (float)M_PI * (shape[0] + (shape[1] - shape[0]) * part) / SOUND_RATE;
            float rise = fminf(moment / 0.002f, 1), fall = (1 - part) * (1 - part);
            sounds->waves[kind][i] = (Sint16)(32767 * shape[3] * rise * fall * (sinf(phase) + 0.18f * sinf(2 * phase)) / 1.18f);
        }
    }
}

static int sounds_thread(void *context) {
    Sounds *sounds = context;
    snd_pcm_t *output = NULL;
    Sint16 buffer[SOUND_PERIOD * 2];
    int playing = SOUND_NONE, at = 0;
    Uint64 used = 0;
    SDL_LockMutex(sounds->lock);
    while (!sounds->stopping) {
        if (output && (sounds->held || (!sounds->next && !playing && SDL_GetTicks64() - used > SOUND_IDLE_MS))) {
            snd_pcm_drop(output);
            snd_pcm_close(output);
            output = NULL;
            sounds->open = false;
            playing = SOUND_NONE;
            SDL_CondBroadcast(sounds->wake);
        }
        if (sounds->held) sounds->next = SOUND_NONE;
        if (!output && !sounds->next) {
            SDL_CondWait(sounds->wake, sounds->lock);
            continue;
        }
        if (sounds->next) {
            playing = sounds->next;
            sounds->next = SOUND_NONE;
            at = 0;
            used = SDL_GetTicks64();
        }
        if (!output) {
            /* Opened under the lock, so that a film that starts now waits for the answer. */
            int error = snd_pcm_open(&output, sounds->device, SND_PCM_STREAM_PLAYBACK, 0);
            if (error == 0) error = snd_pcm_set_params(output, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, SOUND_RATE, 1, 40000);
            if (error != 0) {
                static bool reported;
                if (!reported) fprintf(stderr, "FOS_SOUNDS_UNAVAILABLE %s\n", snd_strerror(error));
                reported = true;
                if (output) snd_pcm_close(output);
                output = NULL;
                playing = SOUND_NONE;
                continue;
            }
            sounds->open = true;
        }
        int volume = sounds->volume;
        SDL_UnlockMutex(sounds->lock);
        for (int i = 0; i < SOUND_PERIOD; ++i) {
            int value = playing && at < SOUND_FRAMES ? sounds->waves[playing][at++] * volume / 100 : 0;
            buffer[i * 2] = buffer[i * 2 + 1] = (Sint16)value;
        }
        if (at >= SOUND_FRAMES) playing = SOUND_NONE;
        snd_pcm_sframes_t written = snd_pcm_writei(output, buffer, SOUND_PERIOD);
        bool lost = written < 0 && snd_pcm_recover(output, (int)written, 1) < 0;
        SDL_LockMutex(sounds->lock);
        if (lost) {
            snd_pcm_close(output);
            output = NULL;
            sounds->open = false;
            playing = SOUND_NONE;
            SDL_CondBroadcast(sounds->wake);
        }
    }
    if (output) {
        snd_pcm_drop(output);
        snd_pcm_close(output);
    }
    sounds->open = false;
    SDL_UnlockMutex(sounds->lock);
    return 0;
}

static void sounds_start(Sounds *sounds, const char *device) {
    if (!device || !*device) return;
    snprintf(sounds->device, sizeof(sounds->device), "%s", device);
    sounds_make(sounds);
    sounds->lock = SDL_CreateMutex();
    sounds->wake = SDL_CreateCond();
    if (sounds->lock && sounds->wake) sounds->thread = SDL_CreateThread(sounds_thread, "fos-sounds", sounds);
}

static void sounds_play(Sounds *sounds, SoundKind kind, int volume) {
    if (!sounds->thread || !kind || volume <= 0) return;
    SDL_LockMutex(sounds->lock);
    if (!sounds->held) {
        sounds->next = kind;
        sounds->volume = volume;
        SDL_CondBroadcast(sounds->wake);
    }
    SDL_UnlockMutex(sounds->lock);
}

/* Give the output to a film, or take it back. Returns once the output is free. */
static void sounds_hold(Sounds *sounds, bool held) {
    if (!sounds->thread) return;
    SDL_LockMutex(sounds->lock);
    sounds->held = held;
    SDL_CondBroadcast(sounds->wake);
    Uint64 until = SDL_GetTicks64() + 500;
    while (held && sounds->open && SDL_GetTicks64() < until) SDL_CondWaitTimeout(sounds->wake, sounds->lock, 50);
    SDL_UnlockMutex(sounds->lock);
}

static void sounds_stop(Sounds *sounds) {
    if (sounds->thread) {
        SDL_LockMutex(sounds->lock);
        sounds->stopping = true;
        SDL_CondBroadcast(sounds->wake);
        SDL_UnlockMutex(sounds->lock);
        SDL_WaitThread(sounds->thread, NULL);
    }
    if (sounds->wake) SDL_DestroyCond(sounds->wake);
    if (sounds->lock) SDL_DestroyMutex(sounds->lock);
    memset(sounds, 0, sizeof(*sounds));
}

#endif
