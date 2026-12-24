#ifndef FOS_LYRICS_H
#define FOS_LYRICS_H

/*
 * The words of a song: from a file with the same name and ".lrc" beside it, else from LRCLIB, which is free and
 * needs no key. Only the song that is on the screen is asked for, by its artist, title and length. A thread of its
 * own does this, so that nobody waits for the names of albums. Included by archive.h.
 */

#define LYRICS_SITE "https://lrclib.net/api/"
#define LYRICS_AGE (14 * 86400) /* After this, a song without words is asked for again. */
#define LYRICS_CACHE 1000
#define LYRICS_NEAR 3.0         /* Seconds that a song may differ when its words have times. */

typedef enum { LYRICS_NONE, LYRICS_READY, LYRICS_MISSING, LYRICS_WORDLESS, LYRICS_OFFLINE } LyricsState;

typedef struct {
    double at; /* Seconds, if the words have times. */
    const char *text;
} LyricsLine;

typedef struct Lyrics {
    LyricsState state;
    uint64_t song;
    bool timed, own; /* From a file of the viewer. */
    char *text;
    LyricsLine *lines;
    int count;
} Lyrics;

static void lyrics_free(Lyrics *lyrics) {
    if (!lyrics) return;
    free(lyrics->text);
    free(lyrics->lines);
    free(lyrics);
}

static int lyrics_compare(const void *left, const void *right) {
    const LyricsLine *a = left, *b = right;
    return a->at != b->at ? (a->at < b->at ? -1 : 1) : (a->text > b->text) - (a->text < b->text);
}

/* "[01:23.45]" at the start of a line. Returns what follows, or NULL. */
static const char *lyrics_time(const char *line, double *seconds) {
    int minutes, length = 0;
    double rest;
    if (sscanf(line, "[%3d:%lf]%n", &minutes, &rest, &length) != 2 || !length || minutes < 0 || !(rest >= 0 && rest < 60)) return NULL;
    *seconds = minutes * 60 + rest;
    return line + length;
}

/* Take the lines out of a text, with their times if it has any. */
static bool lyrics_parse(Lyrics *lyrics, const char *text) {
    if (strncmp(text, "\xef\xbb\xbf", 3) == 0) text += 3;
#ifdef FOS_HAVE_GSTREAMER
    if (!g_utf8_validate(text, -1, NULL)) return false;
#endif
    char *copy = strdup(text), *rest = copy, *line;
    int room = 1, words = 0;
    double offset = 0, at;
    for (const char *c = text; *c; ++c) room += *c == '\n' || *c == '[';
    lyrics->lines = calloc((size_t)room, sizeof(*lyrics->lines));
    lyrics->text = copy;
    lyrics->count = 0;
    if (!copy || !lyrics->lines) return false;
    for (const char *c = text; c && !lyrics->timed; c = strchr(c, '\n') ? strchr(c, '\n') + 1 : NULL) lyrics->timed = lyrics_time(c, &at) != NULL;
    while ((line = strsep(&rest, "\n")) != NULL) {
        size_t length = strlen(line);
        while (length && isspace((unsigned char)line[length - 1])) line[--length] = '\0';
        if (!lyrics->timed) {
            while (isspace((unsigned char)*line)) ++line;
            /* One empty line between verses, none at the start. */
            if (!*line && (!lyrics->count || !lyrics->lines[lyrics->count - 1].text[0])) continue;
            lyrics->lines[lyrics->count++] = (LyricsLine){0, line};
            words += *line != '\0';
            continue;
        }
        if (strncmp(line, "[offset:", 8) == 0) offset = atof(line + 8) / 1000;
        const char *said = line, *next;
        int first = lyrics->count;
        while ((next = lyrics_time(said, &at)) != NULL && lyrics->count < room) {
            lyrics->lines[lyrics->count++].at = at;
            said = next;
        }
        while (isspace((unsigned char)*said)) ++said;
        for (int i = first; i < lyrics->count; ++i) lyrics->lines[i].text = said;
        words += lyrics->count > first && *said;
    }
    while (!lyrics->timed && lyrics->count && !lyrics->lines[lyrics->count - 1].text[0]) --lyrics->count;
    if (lyrics->timed) {
        for (int i = 0; i < lyrics->count; ++i) lyrics->lines[i].at = fmax(0, lyrics->lines[i].at - offset);
        qsort(lyrics->lines, (size_t)lyrics->count, sizeof(*lyrics->lines), lyrics_compare);
    }
    return words > 0;
}

/* The line that is sung at a moment, or -1 before the first. */
static int lyrics_at(const Lyrics *lyrics, double moment) {
    int low = 0, high = lyrics->count;
    while (low < high) {
        int middle = (low + high) / 2;
        if (lyrics->lines[middle].at <= moment) low = middle + 1;
        else high = middle;
    }
    return low - 1;
}

/* "Name (Remastered 2011)" and "Name - Live" without what was added. */
static void lyrics_title(const char *title, char *plain, size_t size) {
    SDL_utf8strlcpy(plain, title, size);
    char *cut = strstr(plain, " (");
    if (!cut) cut = strstr(plain, " [");
    if (!cut) cut = strstr(plain, " - ");
    if (cut && cut > plain) *cut = '\0';
}

static bool lyrics_same(const char *left, const char *right) {
    char a[256], b[256];
    text_fold(left, a, sizeof(a));
    text_fold(right, b, sizeof(b));
    return a[0] && b[0] && (strstr(a, b) || strstr(b, a));
}

/* How well an entry of the site fits, or -1. Words with times that are off are worse than none. */
static double lyrics_score(const char *entry, const LyricsSong *song) {
    char artist[200], title[200];
    const char *length = json_member(entry, "duration"), *timed = json_member(entry, "syncedLyrics"), *plain = json_member(entry, "plainLyrics");
    double away = song->seconds > 0 && length ? fabs(atof(length) - song->seconds) : 0;
    if (!json_text(json_member(entry, "artistName"), artist, sizeof(artist)) || !json_text(json_member(entry, "trackName"), title, sizeof(title))) return -1;
    if (!lyrics_same(artist, song->artist) || !lyrics_same(title, song->title)) return -1;
    if (timed && *timed == '"' && away <= LYRICS_NEAR) return away;
    if (((plain && *plain == '"') || json_true(json_member(entry, "instrumental"))) && away <= 45) return 100 + away;
    return -1;
}

/* What an entry holds, to be kept in a file: a line with the state, then the words. */
static char *lyrics_take(const char *entry, const LyricsSong *song) {
    const char *length = json_member(entry, "duration");
    double away = song->seconds > 0 && length ? fabs(atof(length) - song->seconds) : 0;
    size_t size = 1 << 17;
    char *text = malloc(size);
    if (!text) return NULL;
    strcpy(text, "ready\n");
    if ((away <= LYRICS_NEAR && json_decode(json_member(entry, "syncedLyrics"), text + 6, size - 6, true)) || json_decode(json_member(entry, "plainLyrics"), text + 6, size - 6, true)) return text;
    strcpy(text, json_true(json_member(entry, "instrumental")) ? "wordless\n" : "missing\n");
    return text;
}

/* Ask the site. Returns NULL when it was not reached. */
static char *lyrics_ask(Films *films, const LyricsSong *song) {
    char artist[600], title[600], plain[200], url[1500];
    web_escape(song->artist, artist, sizeof(artist));
    lyrics_title(song->title, plain, sizeof(plain));
    web_escape(plain, title, sizeof(title));
    snprintf(url, sizeof(url), LYRICS_SITE "search?artist_name=%s&track_name=%s", artist, title);
    Download download = live_fetch(&films->stopping, url, NULL, 8 << 20, 15, NULL, NULL, 0);
    if (download.status != 200 || !download.data) {
        fprintf(stderr, "FOS_LYRICS_FAILED status=%d\n", download.status);
        free(download.data);
        return NULL;
    }
    const char *best = NULL;
    double least = -1;
    for (const char *entry = json_first(download.data); entry; entry = json_next(entry)) {
        double score = lyrics_score(entry, song);
        if (score >= 0 && (least < 0 || score < least)) {
            least = score;
            best = entry;
        }
    }
    char *text = best ? lyrics_take(best, song) : strdup("missing\n");
    free(download.data);
    return text;
}

static Lyrics *lyrics_find(Films *films, const LyricsSong *song) {
    char path[PATH_MAX], directory[PATH_MAX - 64], identity[480];
    struct stat status;
    Lyrics *lyrics = calloc(1, sizeof(*lyrics));
    if (!lyrics) return NULL;
    lyrics->song = song->key;
    lyrics->state = LYRICS_MISSING;
    /* A file of the viewer comes first. */
    snprintf(path, sizeof(path), "%s", song->path);
    char *dot = strrchr(path, '.');
    if (dot && !strchr(dot, '/') && dot + 5 <= path + sizeof(path)) {
        strcpy(dot, ".lrc");
        char *text = live_read(path, 1 << 18, NULL);
        bool good = text && lyrics_parse(lyrics, text);
        free(text);
        if (good) {
            lyrics->own = true;
            lyrics->state = LYRICS_READY;
            return lyrics;
        }
        free(lyrics->text);
        free(lyrics->lines);
        *lyrics = (Lyrics){.state = LYRICS_MISSING, .song = song->key};
    }
    if (!song->artist[0] || !song->title[0]) return lyrics;
    snprintf(identity, sizeof(identity), "%s\n%s\n%.0f", song->artist, song->title, song->seconds);
    if (!live_cache(directory, sizeof(directory), "lyrics")) return lyrics;
    snprintf(path, sizeof(path), "%s/%016llx", directory, (unsigned long long)catalog_key(identity, 0));
    char *text = live_read(path, 1 << 18, NULL);
    if (text && strncmp(text, "missing", 7) == 0) {
        long long age = stat(path, &status) == 0 ? (long long)time(NULL) - (long long)status.st_mtime : -1;
        if ((age < 0 || age > LYRICS_AGE) && SDL_AtomicGet(&films->music_web)) {
            free(text);
            text = NULL;
        }
    }
    if (!text) {
        text = SDL_AtomicGet(&films->music_web) ? lyrics_ask(films, song) : NULL;
        if (text) {
            live_write(path, text, strlen(text));
            picture_trim(directory, LYRICS_CACHE);
        }
    }
    if (!text) lyrics->state = LYRICS_OFFLINE;
    else if (strncmp(text, "wordless", 8) == 0) lyrics->state = LYRICS_WORDLESS;
    else if (strncmp(text, "ready\n", 6) == 0 && lyrics_parse(lyrics, text + 6)) lyrics->state = LYRICS_READY;
    fprintf(stderr, "FOS_LYRICS state=%d lines=%d timed=%d\n", lyrics->state, lyrics->count, lyrics->timed);
    free(text);
    return lyrics;
}

static int lyrics_thread(void *context) {
    Films *films = context;
    Music *music = films->music;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    while (!SDL_AtomicGet(&films->stopping)) {
        SDL_LockMutex(films->mutex);
        LyricsSong song = music->song;
        music->song.key = 0;
        SDL_UnlockMutex(films->mutex);
        if (!song.key) {
            films_wait(films, 1000);
            continue;
        }
        Lyrics *found = lyrics_find(films, &song);
        SDL_LockMutex(films->mutex);
        lyrics_free(music->lyrics);
        music->lyrics = found;
        SDL_UnlockMutex(films->mutex);
        SDL_AtomicAdd(&films->version, 1);
    }
    return 0;
}

/* The words of this song are wanted. The answer comes with films_sync. */
static void lyrics_want(Films *films, const LyricsSong *song) {
    if (!films->music) return;
    SDL_LockMutex(films->mutex);
    films->music->song = *song;
    SDL_CondBroadcast(films->condition);
    SDL_UnlockMutex(films->mutex);
}

#endif
