#ifndef FOS_GAME_COVERS_H
#define FOS_GAME_COVERS_H

/*
 * The boxes of the games, and a scene for those that were not played yet. The app brings a list of the pictures in
 * the libretro-thumbnails archive, and the games are looked up in it on the device. Only the pictures of games that
 * come into sight are fetched, one after the other, and a child process turns them into plain pixels.
 */
#include "games.h"

#define COVERS_SITE "https://raw.githubusercontent.com/libretro-thumbnails/"
#define COVERS_QUEUE 48
#define COVERS_LIST (8 << 20)
#define COVERS_CACHE 800
#define COVER_COUNT(list) ((int)(sizeof(list) / sizeof((list)[0])))

enum { COVER_BOX, COVER_SCENE, COVER_PICTURES };
enum { COVER_NONE, COVER_KNOWN, COVER_ASKED, COVER_READY, COVER_FAILED };

typedef struct {
    char key[32];
    char *file;                    /* The name of the game file. */
    int system, best[COVER_PICTURES];
    char *address[COVER_PICTURES]; /* Behind COVERS_SITE. */
    int state[COVER_PICTURES];
} GameCover;

typedef struct {
    SDL_Thread *thread;
    SDL_mutex *mutex;
    SDL_atomic_t stopping, paused;
    char list[PATH_MAX], cache[PATH_MAX - 64];
    GameCover *covers; /* By key. The address and what it was found by belong to the thread until it is `ready`. */
    int count;
    /* Under the mutex */
    bool ready;
    int version;
    struct { int cover, picture; } wanted[COVERS_QUEUE]; /* The last one is the next one. */
    int wanted_count;
} GameCovers;

static const struct { const char *id, *ending; int system; } cover_systems[] = {
    {"nes", ".nes", GAME_NES}, {"snes", ".sfc", GAME_SNES}, {"gb", ".gb", GAME_BOY}, {"gbc", ".gbc", GAME_BOY}, {"gba", ".gba", GAME_ADVANCE},
    {"sms", ".sms", GAME_MASTER}, {"gg", ".gg", GAME_MASTER}, {"md", ".md", GAME_MEGA}, {"ps1", ".cue", GAME_PS1},
};

/* What two names of one game have in common: no brackets, signs, spaces or articles, and "II" is 2. */
static uint64_t cover_words(const char *name, size_t length) {
    static const char *const numbers[] = {"ii", "2", "iii", "3", "iv", "4", "vi", "6", "vii", "7", "viii", "8", "ix", "9"};
    char all[256], word[256];
    size_t used = 0, letters = 0;
    int depth = 0;
    for (size_t i = 0; i <= length; ++i) {
        unsigned char c = i < length ? (unsigned char)name[i] : ' ';
        if (c == '(' || c == '[') ++depth;
        if (depth) {
            if (c == ')' || c == ']') --depth;
            if (i < length) continue;
        }
        if (c == '\'') continue;
        if (isalnum(c) || c >= 0x80) {
            if (letters + 1 < sizeof(word)) word[letters++] = (char)tolower(c);
            continue;
        }
        word[letters] = '\0';
        letters = 0;
        const char *kept = word;
        if (strcmp(word, "the") == 0 || strcmp(word, "and") == 0 || strcmp(word, "a") == 0) continue;
        for (int k = 0; k < COVER_COUNT(numbers); k += 2) if (strcmp(word, numbers[k]) == 0) kept = numbers[k + 1];
        size_t size = strlen(kept);
        if (used + size < sizeof(all)) memcpy(all + used, kept, size), used += size;
    }
    all[used] = '\0';
    return used ? live_hash(all) : 0;
}

/* A word in the brackets of a name. */
static bool cover_says(const char *name, const char *word) {
    const char *open = strpbrk(name, "([");
    size_t length = strlen(word);
    for (const char *at = open; at && (at = SDL_strcasestr(at, word)); ++at)
        if (!isalnum((unsigned char)at[-1]) && !isalnum((unsigned char)at[length])) return true;
    return false;
}

/* The length of a file name without its ending. */
static size_t cover_stem(const char *file) {
    const char *dot = strrchr(file, '.');
    return dot ? (size_t)(dot - file) : strlen(file);
}

/* How well a picture suits a file of the same game. */
static int cover_worth(const char *file, const char *name, bool same_console) {
    static const struct { const char *region, *letter; int worth; } regions[] = {{"World", "W", 40}, {"USA", "U", 38}, {"Europe", "E", 34}, {"Japan", "J", 10}};
    static const char *const odd[] = {"Beta", "Proto", "Demo", "Sample", "Pirate", "Hack", "Unl", "Aftermarket", "Alt"};
    size_t stem = cover_stem(file);
    int worth = same_console ? 100 : 95, native = 0, home = 0;
    bool equal = strlen(name) == stem;
    for (size_t i = 0; equal && i < stem; ++i) equal = name[i] == (strchr("&*/:`<>?\\|\"", file[i]) ? '_' : file[i]);
    if (equal) return 1000;
    for (int i = 0; i < COVER_COUNT(regions); ++i) {
        if (!cover_says(name, regions[i].region)) continue;
        home = SDL_max(home, regions[i].worth);
        if (cover_says(file, regions[i].region) || cover_says(file, regions[i].letter)) native = 200;
    }
    worth += native + home;
    for (int i = 0; i < COVER_COUNT(odd); ++i) if (cover_says(name, odd[i]) != cover_says(file, odd[i])) worth -= 60;
    char disc[8];
    for (int i = 1; i < 7; ++i) {
        snprintf(disc, sizeof(disc), "Disc %d", i);
        if (cover_says(name, disc)) worth += cover_says(file, disc) ? 20 : -5 * i;
    }
    return worth;
}

/* The part of an address for a name. */
static char *cover_address(const char *repository, const char *commit, int picture, const char *name) {
    static const char *const folders[COVER_PICTURES] = {"Named_Boxarts", "Named_Snaps"};
    char address[1200];
    size_t used = (size_t)snprintf(address, sizeof(address), "%s/%s/%s/", repository, commit, folders[picture]);
    for (const unsigned char *c = (const unsigned char *)name; *c && used + 12 < sizeof(address); ++c)
        used += (size_t)snprintf(address + used, sizeof(address) - used, isalnum(*c) || strchr("-_.~", *c) ? "%c" : "%%%02X", *c);
    snprintf(address + used, sizeof(address) - used, ".png");
    return strdup(address);
}

typedef struct {
    uint64_t words;
    int cover;
} CoverWords;

static int cover_words_compare(const void *left, const void *right) {
    const CoverWords *a = left, *b = right;
    return a->words < b->words ? -1 : a->words > b->words;
}

/* Goes once through the list, which is much longer than the shelf of a viewer. */
static void covers_match(GameCovers *covers, char *list) {
    CoverWords *words = calloc((size_t)covers->count + 1, sizeof(*words));
    char *repository = NULL, *commit = NULL;
    int section = -1;
    if (!words) return;
    for (int i = 0; i < covers->count; ++i) words[i] = (CoverWords){cover_words(covers->covers[i].file, cover_stem(covers->covers[i].file)), i};
    qsort(words, (size_t)covers->count, sizeof(*words), cover_words_compare);
    for (char *line; list && !SDL_AtomicGet(&covers->stopping) && (line = strsep(&list, "\n"));) {
        char *kinds = strsep(&line, "\t"), *name = strsep(&line, "\t"), *target = strsep(&line, "\t");
        if (kinds[0] == '@') {
            section = -1;
            for (int i = 0; i < COVER_COUNT(cover_systems); ++i) if (strcmp(cover_systems[i].id, kinds + 1) == 0) section = i;
            repository = name;
            commit = target;
            if (!name || !target || strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_-") != strlen(name) || strspn(target, "0123456789abcdef") != strlen(target)) section = -1;
            continue;
        }
        if (section < 0 || !name) continue;
        /* "One ~ Other" has two names. */
        for (const char *part = name; part;) {
            const char *next = strstr(part, " ~ ");
            uint64_t found = cover_words(part, next ? (size_t)(next - part) : strlen(part));
            part = next ? next + 3 : NULL;
            int low = 0, high = covers->count;
            while (low < high) {
                int middle = (low + high) / 2;
                if (words[middle].words < found) low = middle + 1;
                else high = middle;
            }
            for (; found && low < covers->count && words[low].words == found; ++low) {
                GameCover *cover = &covers->covers[words[low].cover];
                if (cover->system != cover_systems[section].system) continue;
                const char *dot = strrchr(cover->file, '.');
                int worth = cover_worth(cover->file, name, !dot || strcasecmp(dot, cover_systems[section].ending) == 0);
                for (int picture = 0; picture < COVER_PICTURES; ++picture) {
                    if (!strchr(kinds, "bs"[picture]) || worth <= cover->best[picture]) continue;
                    free(cover->address[picture]);
                    cover->address[picture] = cover_address(repository, commit, picture, target ? target : name);
                    cover->best[picture] = worth;
                }
            }
        }
    }
    free(words);
}

static bool cover_path(const GameCovers *covers, const char *address, char *path, size_t size) {
    return snprintf(path, size, "%s/%016llx", covers->cache, (unsigned long long)live_hash(address)) < (int)size;
}

static int covers_thread(void *context) {
    GameCovers *covers = context;
    char path[PATH_MAX], fresh[PATH_MAX + 8], url[1400];
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    char *list = live_read(covers->list, COVERS_LIST, NULL);
    int found[COVER_PICTURES] = {0}, fetched = 0;
    if (list) covers_match(covers, list);
    free(list);
    picture_trim(covers->cache, COVERS_CACHE);
    SDL_LockMutex(covers->mutex);
    for (int i = 0; i < covers->count; ++i)
        for (int picture = 0; picture < COVER_PICTURES; ++picture) {
            GameCover *cover = &covers->covers[i];
            if (!cover->address[picture]) continue;
            ++found[picture];
            cover->state[picture] = cover_path(covers, cover->address[picture], path, sizeof(path)) && access(path, R_OK) == 0 ? COVER_READY : COVER_KNOWN;
        }
    covers->ready = true;
    ++covers->version;
    SDL_UnlockMutex(covers->mutex);
    if (covers->count) fprintf(stderr, "FOS_GAME_COVERS boxes=%d scenes=%d of %d games\n", found[COVER_BOX], found[COVER_SCENE], covers->count);
    while (!SDL_AtomicGet(&covers->stopping)) {
        int cover = -1, picture = 0;
        SDL_LockMutex(covers->mutex);
        if (covers->wanted_count && !SDL_AtomicGet(&covers->paused)) {
            --covers->wanted_count;
            cover = covers->wanted[covers->wanted_count].cover;
            picture = covers->wanted[covers->wanted_count].picture;
        }
        SDL_UnlockMutex(covers->mutex);
        if (cover < 0) {
            SDL_Delay(60);
            continue;
        }
        const char *address = covers->covers[cover].address[picture];
        bool ok = false;
        if (cover_path(covers, address, path, sizeof(path))) {
            snprintf(fresh, sizeof(fresh), "%s.web", path);
            snprintf(url, sizeof(url), "%s%s", update_setting("FOS_COVERS_URL", COVERS_SITE), address);
            Download download = live_fetch(&covers->stopping, url, NULL, 12 << 20, 20, fresh, NULL, 0);
            ok = download.status == 200 && picture_request(&covers->stopping, &covers->paused, PICTURE_BOX, true, fresh, path);
            if (!ok && !SDL_AtomicGet(&covers->stopping)) fprintf(stderr, "FOS_GAME_COVER_FAILED status=%d\n", download.status);
            free(download.data);
            unlink(fresh);
            fetched += ok;
        }
        SDL_LockMutex(covers->mutex);
        /* A game that began meanwhile stops the work. It is asked for again. */
        covers->covers[cover].state[picture] = ok ? COVER_READY : SDL_AtomicGet(&covers->paused) ? COVER_KNOWN : COVER_FAILED;
        ++covers->version;
        SDL_UnlockMutex(covers->mutex);
    }
    if (fetched) fprintf(stderr, "FOS_GAME_COVERS fetched=%d\n", fetched);
    return 0;
}

static void covers_stop(GameCovers *covers) {
    SDL_AtomicSet(&covers->stopping, 1);
    if (covers->thread) SDL_WaitThread(covers->thread, NULL);
    if (covers->mutex) SDL_DestroyMutex(covers->mutex);
    for (int i = 0; i < covers->count; ++i) {
        free(covers->covers[i].file);
        for (int picture = 0; picture < COVER_PICTURES; ++picture) free(covers->covers[i].address[picture]);
    }
    free(covers->covers);
    memset(covers, 0, sizeof(*covers));
}

static int cover_compare(const void *left, const void *right) {
    return strcmp(((const GameCover *)left)->key, ((const GameCover *)right)->key);
}

/* `list` is the file of names in the app. */
static void covers_start(GameCovers *covers, const char *list, const GameList *games) {
    covers_stop(covers);
    if (!live_cache(covers->cache, sizeof(covers->cache), "boxes") || !(covers->covers = calloc((size_t)games->count + 1, sizeof(GameCover)))) return;
    SDL_strlcpy(covers->list, list, sizeof(covers->list));
    for (int i = 0; i < games->count; ++i) {
        const Game *game = &games->games[i];
        const char *name = game->path ? strrchr(game->path, '/') : NULL;
        if (!name) continue;
        GameCover *cover = &covers->covers[covers->count];
        if (!(cover->file = strdup(name + 1))) continue;
        SDL_strlcpy(cover->key, game->key, sizeof(cover->key));
        cover->system = game->system;
        ++covers->count;
    }
    qsort(covers->covers, (size_t)covers->count, sizeof(GameCover), cover_compare);
    if (covers->count && (covers->mutex = SDL_CreateMutex())) covers->thread = SDL_CreateThread(covers_thread, "fos-covers", covers);
}

/* The picture of a game, or NULL. What is not here yet is fetched, and `version` counts up when it came. */
static SDL_Surface *cover_load(GameCovers *covers, const char *key, int picture) {
    GameCover wanted;
    char path[PATH_MAX] = "";
    if (!covers->thread) return NULL;
    SDL_strlcpy(wanted.key, key, sizeof(wanted.key));
    GameCover *cover = bsearch(&wanted, covers->covers, (size_t)covers->count, sizeof(GameCover), cover_compare);
    if (!cover) return NULL;
    SDL_LockMutex(covers->mutex);
    if (covers->ready && cover->state[picture] == COVER_READY) cover_path(covers, cover->address[picture], path, sizeof(path));
    else if (covers->ready && cover->state[picture] == COVER_KNOWN) {
        if (covers->wanted_count == COVERS_QUEUE) {
            /* The oldest wish is out of sight by now. */
            covers->covers[covers->wanted[0].cover].state[covers->wanted[0].picture] = COVER_KNOWN;
            memmove(covers->wanted, covers->wanted + 1, sizeof(covers->wanted[0]) * (COVERS_QUEUE - 1));
            --covers->wanted_count;
        }
        covers->wanted[covers->wanted_count].cover = (int)(cover - covers->covers);
        covers->wanted[covers->wanted_count++].picture = picture;
        cover->state[picture] = COVER_ASKED;
    }
    SDL_UnlockMutex(covers->mutex);
    PictureHeader header;
    SDL_Surface *surface = path[0] ? picture_load(path, PICTURE_BOX, &header) : NULL;
    if (surface) utimensat(AT_FDCWD, path, NULL, 0);
    return surface;
}

#endif
