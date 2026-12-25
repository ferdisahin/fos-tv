#ifndef FOS_FAR_H
#define FOS_FAR_H

/*
 * Computers at home whose games are played on the TV. The work is done by a program of the game center, in the box of
 * the app: it finds the computers, pairs, and shows the stream. Here is what it has told, see fos-app-games/play.
 */
#include "app_screen.h"
#include "game_covers.h"

#define FAR_HOSTS 16
#define FAR_GAMES 400
#define FAR_TILES 4 /* Computers on the first page. */

typedef struct {
    char key[17], name[64];
    bool online, paired;
    int current; /* The game that is open there, or 0. */
} FarHost;

enum { FAR_ART_NONE, FAR_ART_KNOWN, FAR_ART_ASKED, FAR_ART_READY, FAR_ART_FAILED };

typedef struct {
    int id, art;
    char name[80];
} FarGame;

/* The pictures come from the computer, so a child process turns them into plain pixels. */
typedef struct {
    SDL_Thread *thread;
    SDL_mutex *mutex;
    SDL_atomic_t stopping, paused, version;
    char data[PATH_MAX - 80], cache[PATH_MAX - 64];
    /* Under the mutex */
    struct { char key[32]; int state; } jobs[FAR_GAMES];
    int count;
} FarArt;

typedef enum { FAR_IDLE, FAR_BEGINS, FAR_RUNS } FarState;

typedef struct {
    AppScreen screen;
    bool started, live;
    int failures;
    Uint64 started_at, look_at;
    FarHost hosts[FAR_HOSTS];
    int host_count;
    /* The page */
    bool open;
    char chosen[17]; /* The computer. Empty for the last tile, which adds one. */
    int row, column, scroll; /* Row 0 are the computers. */
    bool adding;
    /* Its games */
    char listed[17];
    bool loading, failed;
    FarGame games[FAR_GAMES], fresh[FAR_GAMES];
    int count, fresh_count;
    FarArt art;
    int art_version;
    char pairing[17], pin[8];
    /* The game that runs */
    FarState state;
    char key[17], title[80], quitting[17];
    int id, next; /* `next` begins when the other one was closed. */
    bool leaving, poor;
    int way; /* The remote and the controller are 0 a controller, 1 a mouse, 2 a keyboard with a mouse. */
    int pads_version, stage;
    double aspect;
    Uint64 begun_at;
    uint32_t remote;
    int moved;
} FarUi;

static bool far_key_valid(const char *key) {
    return strlen(key) == 16 && strspn(key, "0123456789abcdef") == 16;
}

static bool far_art_path(const FarArt *art, const char *key, char *path, size_t size) {
    char name[48];
    snprintf(name, sizeof(name), "far:%s", key);
    return snprintf(path, size, "%s/%016llx", art->cache, (unsigned long long)live_hash(name)) < (int)size;
}

/* Takes the picture out of the folder of the app first, where the app could still change it. */
static bool far_art_copy(const char *from, const char *to) {
    struct stat status;
    size_t size = 0;
    int file = open(from, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    bool ok = file >= 0 && fstat(file, &status) == 0 && S_ISREG(status.st_mode) && status.st_size > 0 && status.st_size < 12 << 20;
    char *data = ok ? malloc((size_t)status.st_size) : NULL;
    for (ssize_t part; data && size < (size_t)status.st_size && (part = read(file, data + size, (size_t)status.st_size - size)) > 0;) size += (size_t)part;
    ok = data && size && live_write(to, data, size);
    free(data);
    if (file >= 0) close(file);
    return ok;
}

static int far_art_thread(void *context) {
    FarArt *art = context;
    char key[32], path[PATH_MAX], from[PATH_MAX], fresh[PATH_MAX + 8];
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    while (!SDL_AtomicGet(&art->stopping)) {
        key[0] = '\0';
        SDL_LockMutex(art->mutex);
        for (int i = art->count - 1; i >= 0 && !key[0] && !SDL_AtomicGet(&art->paused); --i) if (art->jobs[i].state == FAR_ART_ASKED) SDL_strlcpy(key, art->jobs[i].key, sizeof(key));
        SDL_UnlockMutex(art->mutex);
        if (!key[0]) {
            SDL_Delay(60);
            continue;
        }
        bool ok = far_art_path(art, key, path, sizeof(path)) && snprintf(from, sizeof(from), "%s/art/%s", art->data, key) < (int)sizeof(from);
        if (ok && access(path, R_OK) != 0) {
            snprintf(fresh, sizeof(fresh), "%s.web", path);
            ok = far_art_copy(from, fresh) && picture_request(&art->stopping, &art->paused, PICTURE_BOX, true, fresh, path);
            unlink(fresh);
        }
        SDL_LockMutex(art->mutex);
        for (int i = 0; i < art->count; ++i) if (strcmp(art->jobs[i].key, key) == 0 && (ok || !SDL_AtomicGet(&art->paused))) art->jobs[i].state = ok ? FAR_ART_READY : FAR_ART_FAILED;
        SDL_UnlockMutex(art->mutex);
        SDL_AtomicAdd(&art->version, 1);
    }
    return 0;
}

static void far_art_stop(FarArt *art) {
    SDL_AtomicSet(&art->stopping, 1);
    if (art->thread) SDL_WaitThread(art->thread, NULL);
    if (art->mutex) SDL_DestroyMutex(art->mutex);
    memset(art, 0, sizeof(*art));
}

static void far_art_start(FarArt *art, const char *app) {
    far_art_stop(art);
    if (!live_cache(art->cache, sizeof(art->cache), "boxes") || !app_data(app, art->data, sizeof(art->data))) return;
    if ((art->mutex = SDL_CreateMutex())) art->thread = SDL_CreateThread(far_art_thread, "fos-far", art);
}

/* Asks for a picture, or says how far it is. */
static int far_art_state(FarArt *art, const char *key) {
    int state = FAR_ART_NONE;
    if (!art->thread) return state;
    SDL_LockMutex(art->mutex);
    int at = 0;
    while (at < art->count && strcmp(art->jobs[at].key, key) != 0) ++at;
    if (at == art->count && at < FAR_GAMES) {
        SDL_strlcpy(art->jobs[at].key, key, sizeof(art->jobs[at].key));
        art->jobs[at].state = FAR_ART_ASKED;
        ++art->count;
    }
    if (at < art->count) state = art->jobs[at].state;
    SDL_UnlockMutex(art->mutex);
    return state;
}

#endif
