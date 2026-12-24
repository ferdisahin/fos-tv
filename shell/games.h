#ifndef FOS_GAMES_H
#define FOS_GAMES_H

/*
 * The games of the viewer: finds them on USB drives, in network folders and on the device. The game center,
 * an app, brings the engines and two games of its own. FOS TV brings no games of others.
 */
#include <ctype.h>
#include <dirent.h>
#include "live.h"

#define GAMES_LIMIT 4000
#define GAME_PARTS 60

enum { GAME_OWN, GAME_NES, GAME_SNES, GAME_BOY, GAME_ADVANCE, GAME_MASTER, GAME_MEGA, GAME_PS1, GAME_SYSTEMS };

static const struct { const char *id, *name, *engine, *endings; SDL_Color top, bottom; } game_systems[GAME_SYSTEMS] = {
    {"own", "FOS", "", "", {124, 96, 255, 255}, {70, 44, 190, 255}},
    {"nes", "NES", "fceumm", ".nes", {214, 70, 66, 255}, {134, 30, 40, 255}},
    {"snes", "SNES", "mednafen_supafaust", ".sfc.smc", {126, 108, 196, 255}, {72, 58, 136, 255}},
    {"gb", "Game Boy", "mgba", ".gb.gbc", {112, 158, 62, 255}, {56, 98, 40, 255}},
    {"gba", "GBA", "mgba", ".gba", {84, 88, 206, 255}, {44, 42, 136, 255}},
    {"sms", "Master System", "gearsystem", ".sms.gg", {40, 150, 200, 255}, {16, 84, 138, 255}},
    {"md", "Mega Drive", "clownmdemu", ".md.gen.smd", {70, 78, 100, 255}, {34, 38, 54, 255}},
    {"ps1", "PlayStation", "pcsx_rearmed", ".cue.chd.pbp", {52, 124, 214, 255}, {22, 62, 142, 255}},
};

typedef struct {
    char *path;      /* NULL for the games of the app itself. */
    const char *engine;
    char title[100];
    char key[32];    /* Name of what is saved. */
    int system;
} Game;

typedef struct {
    Game *games;
    int count, capacity, visited;
} GameList;

typedef struct {
    SDL_Thread *thread;
    SDL_atomic_t stopping, done;
    GameList found;
    char root[PATH_MAX];
} GameScan;

static void games_free(GameList *list) {
    for (int i = 0; i < list->count; ++i) free(list->games[i].path);
    free(list->games);
    memset(list, 0, sizeof(*list));
}

/* The system that a file name belongs to, 0 for none. */
static int game_system(const char *name) {
    const char *dot = strrchr(name, '.');
    size_t length = dot ? strlen(dot) : 0;
    if (length < 3 || length > 4) return 0;
    for (int i = 1; i < GAME_SYSTEMS; ++i)
        for (const char *at = game_systems[i].endings; (at = strchr(at, '.')); ++at)
            if (strncasecmp(at, dot, length) == 0 && (at[length] == '.' || !at[length])) return i;
    return 0;
}

/* "Super Game, The (Europe) (Disc 2) [!].zip" is "The Super Game – 2". */
static void game_title(const char *file, char *title, size_t size) {
    char name[256];
    size_t used = 0;
    int disc = 0;
    SDL_strlcpy(name, file, sizeof(name));
    char *dot = strrchr(name, '.');
    if (dot && dot != name) *dot = '\0';
    const char *mark = SDL_strcasestr(name, "(dis"); /* Disc and Disk */
    if (mark && (mark[4] == 'c' || mark[4] == 'C' || mark[4] == 'k' || mark[4] == 'K')) disc = atoi(mark + 5 + strspn(mark + 5, " "));
    int depth = 0;
    char plain[256];
    for (const char *at = name; *at; ++at) {
        if (*at == '(' || *at == '[') ++depth;
        else if ((*at == ')' || *at == ']') && depth) --depth;
        else if (!depth) {
            char letter = *at == '_' ? ' ' : *at;
            if (letter != ' ' || (used && plain[used - 1] != ' ')) plain[used++] = letter;
        }
    }
    while (used && plain[used - 1] == ' ') --used;
    plain[used] = '\0';
    const char *comma = SDL_strcasestr(plain, ", the");
    if (comma && (!comma[5] || comma[5] == ' ')) {
        char turned[256];
        snprintf(turned, sizeof(turned), "The %.*s%s", (int)(comma - plain), plain, comma + 5);
        memcpy(plain, turned, sizeof(plain));
    }
    if (!plain[0]) SDL_strlcpy(plain, name, sizeof(plain));
    SDL_utf8strlcpy(title, plain, size);
    used = strlen(title);
    if (disc > 0 && disc < 10 && used + 6 < size) snprintf(title + used, size - used, " – %d", disc);
    text_plain(title);
}

static uint32_t game_little(const unsigned char *at, int bytes) {
    uint32_t value = 0;
    while (bytes--) value = value << 8 | at[bytes];
    return value;
}

/* The system of the first game in an archive. */
static int game_zip(int file, off_t length) {
    static unsigned char data[1 << 16];
    size_t size = (size_t)SDL_min(length, (off_t)sizeof(data));
    if (size < 22 || pread(file, data, size, length - (off_t)size) != (ssize_t)size) return 0;
    size_t end = size - 22;
    while (end && game_little(data + end, 4) != 0x06054b50) --end;
    if (game_little(data + end, 4) != 0x06054b50) return 0;
    off_t start = game_little(data + end + 16, 4);
    int entries = (int)game_little(data + end + 10, 2);
    ssize_t count = start < length ? pread(file, data, sizeof(data), start) : 0;
    for (ssize_t at = 0; entries-- > 0 && at + 46 <= count && game_little(data + at, 4) == 0x02014b50;) {
        char name[256];
        ssize_t letters = (ssize_t)game_little(data + at + 28, 2);
        if (at + 46 + letters > count) break;
        snprintf(name, sizeof(name), "%.*s", (int)SDL_min(letters, 255), (char *)data + at + 46);
        int system = game_system(name);
        if (system && system != GAME_PS1) return system;
        at += 46 + letters + (ssize_t)game_little(data + at + 30, 2) + (ssize_t)game_little(data + at + 32, 2);
    }
    return 0;
}

/* The next file that a list of tracks names. Only names in the same folder count. */
static bool game_cue_next(const char **at, char *name, size_t size) {
    while (*at && **at) {
        const char *line = *at + strspn(*at, " \t\r\n"), *end = line + strcspn(line, "\r\n");
        *at = end;
        if (strncasecmp(line, "FILE ", 5) != 0) continue;
        const char *start = line + 5 + strspn(line + 5, " "), *stop;
        if (*start == '"') {
            ++start;
            stop = memchr(start, '"', (size_t)(end - start));
        } else stop = start + strcspn(start, " \t\r\n");
        if (!stop || stop <= start || (size_t)(stop - start) >= size) continue;
        snprintf(name, size, "%.*s", (int)(stop - start), start);
        if (!strpbrk(name, "/\\") && name[0] != '.') return true;
    }
    return false;
}

/* Whether it is what its name says. A README.md is no game, and a list of tracks may belong to music. */
static int game_check(const char *path, int system, off_t size) {
    char data[4096] = "";
    int file = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (file < 0) return 0;
    const char *dot = strrchr(path, '.');
    if (!system) system = game_zip(file, size);
    else {
        ssize_t count = pread(file, data, sizeof(data) - 1, 0);
        data[SDL_max(count, 0)] = '\0';
        if (system == GAME_MEGA && strcasecmp(dot, ".md") == 0 && (count < 0x110 || memcmp(data + 0x100, "SEGA", 4) != 0)) system = 0;
        if (strcasecmp(dot, ".cue") == 0 && !strstr(data, "MODE1/") && !strstr(data, "MODE2/")) system = 0;
        if (strcasecmp(dot, ".chd") == 0 && strncmp(data, "MComprHD", 8) != 0) system = 0;
        if (strcasecmp(dot, ".pbp") == 0 && (count < 4 || memcmp(data, "\0PBP", 4) != 0)) system = 0;
    }
    close(file);
    return system;
}

static bool games_add(GameList *list, const char *path, int system, long long size) {
    if (list->count >= GAMES_LIMIT) return false;
    if (list->count == list->capacity) {
        int capacity = list->capacity ? list->capacity * 2 : 64;
        Game *grown = realloc(list->games, sizeof(*grown) * (size_t)capacity);
        if (!grown) return false;
        list->games = grown;
        list->capacity = capacity;
    }
    Game *game = &list->games[list->count];
    const char *name = strrchr(path, '/');
    char identity[300];
    memset(game, 0, sizeof(*game));
    name = name ? name + 1 : path;
    if (!(game->path = strdup(path))) return false;
    /* The same file on another drive goes on where it was left. */
    snprintf(identity, sizeof(identity), "%lld/%s", size, name);
    snprintf(game->key, sizeof(game->key), "%s-%016llx", game_systems[system].id, (unsigned long long)live_hash(identity));
    for (int i = 0; i < list->count; ++i) if (strcmp(list->games[i].key, game->key) == 0) {
        free(game->path);
        return true;
    }
    game->system = system;
    game->engine = game_systems[system].engine;
    game_title(name, game->title, sizeof(game->title));
    ++list->count;
    return true;
}

static void games_own(GameList *list) {
    static const struct { const char *path, *title, *engine, *key; } own[] = {{"/a", "2048", "2048", "own-2048"}, {"/b", "Mr.Boom", "mrboom", "own-mrboom"}};
    for (int i = 0; i < 2; ++i) {
        if (!games_add(list, own[i].path, GAME_OWN, i)) return;
        Game *game = &list->games[list->count - 1];
        free(game->path);
        game->path = NULL;
        SDL_strlcpy(game->title, own[i].title, sizeof(game->title));
        SDL_strlcpy(game->key, own[i].key, sizeof(game->key));
        game->engine = own[i].engine;
    }
}

static void games_walk(GameScan *scan, const char *path, int depth) {
    DIR *directory = opendir(path);
    struct dirent *entry;
    while (directory && !SDL_AtomicGet(&scan->stopping) && scan->found.visited < 100000 && (entry = readdir(directory))) {
        char child[PATH_MAX];
        struct stat status;
        if (entry->d_name[0] == '.') continue;
        ++scan->found.visited;
        const char *dot = strrchr(entry->d_name, '.');
        int system = game_system(entry->d_name);
        bool zip = dot && strcasecmp(dot, ".zip") == 0;
        if ((entry->d_type == DT_REG && !system && !zip) || snprintf(child, sizeof(child), "%s/%s", path, entry->d_name) >= (int)sizeof(child) || lstat(child, &status) != 0) continue;
        if (S_ISDIR(status.st_mode)) {
            if (depth < 7) games_walk(scan, child, depth + 1);
        } else if (S_ISREG(status.st_mode) && (system || (zip && status.st_size < 64 << 20)) && (system = game_check(child, system, status.st_size)) && !games_add(&scan->found, child, system, (long long)status.st_size)) break;
    }
    if (directory) closedir(directory);
}

/* Numbers count as numbers, so part 2 comes before part 10. */
static int game_title_compare(const char *a, const char *b) {
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            char *after_a, *after_b;
            unsigned long long left = strtoull(a, &after_a, 10), right = strtoull(b, &after_b, 10);
            if (left != right) return left < right ? -1 : 1;
            a = after_a;
            b = after_b;
            continue;
        }
        int order = tolower((unsigned char)*a++) - tolower((unsigned char)*b++);
        if (order) return order;
    }
    return (*a != '\0') - (*b != '\0');
}

static int games_compare(const void *left, const void *right) {
    const Game *a = left, *b = right;
    if (a->system != b->system) return a->system - b->system;
    int order = game_title_compare(a->title, b->title);
    return order ? order : strcmp(a->key, b->key);
}

static int games_scan_thread(void *context) {
    GameScan *scan = context;
    games_own(&scan->found);
    games_walk(scan, scan->root, 0);
    if (scan->found.count) qsort(scan->found.games, (size_t)scan->found.count, sizeof(Game), games_compare);
    SDL_AtomicSet(&scan->done, 1);
    return 0;
}

static void games_scan_stop(GameScan *scan) {
    if (!scan->thread) return;
    SDL_AtomicSet(&scan->stopping, 1);
    SDL_WaitThread(scan->thread, NULL);
    games_free(&scan->found);
    memset(scan, 0, sizeof(*scan));
}

static void games_scan_start(GameScan *scan) {
    games_scan_stop(scan);
    library_root(scan->root, sizeof(scan->root));
    scan->thread = SDL_CreateThread(games_scan_thread, "fos-games", scan);
}

#endif
