#ifndef FOS_APP_ASK_H
#define FOS_APP_ASK_H

/*
 * Questions to apps while the viewer waits: a page of an app, and subtitles for a video. One thread
 * does the work. A new question ends the one before it, because nobody waits for that any more.
 */

#include "app_run.h"
#include "subtitles.h"

#define OFFER_LIMIT 15

typedef enum { ASK_NONE, ASK_BROWSE, ASK_SEARCH, ASK_DOWNLOAD } AskKind;

typedef struct {
    char path[PATH_MAX]; /* Of the video. */
    uint64_t key;
    char name[200];
    int year;
    int season;
    int episode;
    int tmdb; /* Of the film, or of the series. */
    char languages[4][4]; /* In the order the viewer prefers. */
} SubtitleWish;

typedef struct {
    char id[24];
    bool match; /* Made for exactly this file. */
    bool machine;
    char language[4];
    char release[90];
} SubtitleOffer;

typedef struct {
    AskKind kind; /* ASK_NONE when there is nothing new. */
    int serial;
    AppError error;
    char *data; /* A page of an app, to be freed. */
    SubtitleOffer offers[OFFER_LIMIT];
    int count;
    char path[PATH_MAX]; /* Where the subtitles were saved, or empty. */
    int remaining; /* Downloads left today, or -1. */
} AppAnswer;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *condition;
    SDL_Thread *thread;
    SDL_atomic_t serial; /* Of the newest question. */
    SDL_atomic_t version;
    bool stopping;
    AskKind kind;
    AppHandle app;
    char fields[1600];
    SubtitleWish wish;
    SubtitleOffer chosen;
    AppAnswer answer;
} Asker;

/* Sum of the size and of the first and last 64 KB, as described by OpenSubtitles. */
static bool subtitle_hash(const char *path, char *value, size_t size) {
    static const size_t part = 65536;
    uint64_t hash = 0;
    bool ok = false;
    unsigned char *data = malloc(part);
    FILE *file = fopen(path, "rb");
    value[0] = '\0';
    if (data && file && fseeko(file, 0, SEEK_END) == 0 && ftello(file) >= (off_t)part * 2) {
        off_t length = ftello(file);
        hash = (uint64_t)length;
        ok = true;
        for (int end = 0; ok && end < 2; ++end) {
            ok = fseeko(file, end ? length - (off_t)part : 0, SEEK_SET) == 0 && fread(data, 1, part, file) == part;
            for (size_t i = 0; ok && i < part; i += 8)
                for (int byte = 0; byte < 8; ++byte) hash += (uint64_t)data[i + (size_t)byte] << (8 * byte);
        }
    }
    if (file) fclose(file);
    free(data);
    if (ok) snprintf(value, size, "%016llx", (unsigned long long)hash);
    return ok;
}

/* Beside the video, under a name that is still free. */
static bool subtitle_save(const char *video, const char *language, const char *data, size_t length, char *path, size_t size) {
    char base[PATH_MAX], temporary[PATH_MAX];
    snprintf(base, sizeof(base), "%s", video);
    char *slash = strrchr(base, '/'), *extension = strrchr(base, '.');
    if (extension && extension > slash + 1) *extension = '\0';
    for (int i = 1; i < 30; ++i) {
        char number[8] = "";
        if (i > 1) snprintf(number, sizeof(number), "-%d", i);
        if (snprintf(path, size, "%s.%s%s.srt", base, language, number) >= (int)size || snprintf(temporary, sizeof(temporary), "%s.new", path) >= (int)sizeof(temporary)) return false;
        if (access(path, F_OK) == 0) continue;
        int descriptor = open(temporary, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
        FILE *file = descriptor >= 0 ? fdopen(descriptor, "wb") : NULL;
        if (!file) return false;
        bool ok = fwrite(data, 1, length, file) == length;
        ok = fclose(file) == 0 && ok;
        if (ok && rename(temporary, path) == 0) return true;
        unlink(temporary);
        return false;
    }
    return false;
}

/* Folders on the network are only read. Their subtitles are kept on the device, under the key of the video. */
static bool subtitle_keep(uint64_t key, const char *language, const char *data, size_t length, char *path, size_t size) {
    char directory[PATH_MAX - 64], name[40];
    snprintf(name, sizeof(name), "/%016llx.mkv", (unsigned long long)key);
    if (!live_cache(directory, sizeof(directory) - sizeof(name), "subtitles")) return false;
    strcat(directory, name);
    return subtitle_save(directory, language, data, length, path, size);
}

/* Files that were kept that way, after those beside the video. */
static int subtitles_kept(uint64_t key, SubtitleFile *files, int count) {
    char directory[PATH_MAX - 64];
    SubtitleFile kept[SUBTITLE_FILES];
    if (!key || !live_cache(directory, sizeof(directory) - 40, "subtitles")) return count;
    snprintf(directory + strlen(directory), 40, "/%016llx.mkv", (unsigned long long)key);
    int found = subtitles_find(directory, kept);
    for (int i = 0; i < found && count < SUBTITLE_FILES; ++i) files[count++] = kept[i];
    qsort(files, (size_t)count, sizeof(*files), subtitle_file_compare);
    return count;
}

static void subtitle_ask_search(Asker *asker, const AppHandle *app, const SubtitleWish *wish, AppAnswer *answer) {
    char fields[1400], name[900], hash[20];
    subtitle_hash(wish->path, hash, sizeof(hash));
    request_quote(wish->name, name, sizeof(name));
    int used = snprintf(fields, sizeof(fields), "\"name\":\"%s\",\"hash\":\"%s\",\"year\":%d,\"season\":%d,\"episode\":%d,\"tmdb\":%d,\"languages\":[",
                        name, hash, wish->year, wish->season, wish->episode, wish->tmdb);
    for (int i = 0; i < 4 && wish->languages[i][0]; ++i) used += snprintf(fields + used, sizeof(fields) - (size_t)used, "%s\"%s\"", i ? "," : "", wish->languages[i]);
    snprintf(fields + used, sizeof(fields) - (size_t)used, "]");
    Download found = app_run(app, "search", fields, 70, &asker->serial, answer->serial);
    answer->error = app_error(&found);
    for (const char *entry = answer->error ? NULL : json_first(json_member(found.data, "offers")); entry && answer->count < OFFER_LIMIT; entry = json_next(entry)) {
        SubtitleOffer *offer = &answer->offers[answer->count];
        char code[16];
        if (!json_text(json_member(entry, "id"), offer->id, sizeof(offer->id)) || !json_text(json_member(entry, "language"), code, sizeof(code)) || !language_code(code)[0]) continue;
        snprintf(offer->language, sizeof(offer->language), "%s", language_code(code));
        json_text(json_member(entry, "name"), offer->release, sizeof(offer->release));
        text_plain(offer->release);
        offer->match = json_true(json_member(entry, "match"));
        offer->machine = json_true(json_member(entry, "machine"));
        ++answer->count;
    }
    free(found.data);
}

static void subtitle_ask_download(Asker *asker, const AppHandle *app, const SubtitleWish *wish, const SubtitleOffer *offer, AppAnswer *answer) {
    char fields[200], id[150];
    request_quote(offer->id, id, sizeof(id));
    snprintf(fields, sizeof(fields), "\"id\":\"%s\"", id);
    Download found = app_run(app, "download", fields, 90, &asker->serial, answer->serial);
    answer->error = app_error(&found);
    if (!answer->error) {
        const char *left = json_member(found.data, "remaining");
        if (left) answer->remaining = json_number(left);
        char *text = json_copy(json_member(found.data, "text"));
        size_t length = text ? strlen(text) : 0;
        if (!text || !strstr(text, "-->") ||
            (!subtitle_save(wish->path, offer->language, text, length, answer->path, sizeof(answer->path)) &&
             !subtitle_keep(wish->key, offer->language, text, length, answer->path, sizeof(answer->path)))) answer->error = APP_FAILED;
        free(text);
    }
    free(found.data);
}

static int asker_thread(void *context) {
    Asker *asker = context;
    static SubtitleWish wish;
    static AppAnswer answer;
    static char fields[sizeof(asker->fields)];
    SDL_LockMutex(asker->mutex);
    while (!asker->stopping) {
        if (!asker->kind) {
            SDL_CondWait(asker->condition, asker->mutex);
            continue;
        }
        AskKind kind = asker->kind;
        AppHandle app = asker->app;
        SubtitleOffer chosen = asker->chosen;
        wish = asker->wish;
        strcpy(fields, asker->fields);
        asker->kind = ASK_NONE;
        memset(&answer, 0, sizeof(answer));
        answer.kind = kind;
        answer.serial = SDL_AtomicGet(&asker->serial);
        answer.remaining = -1;
        SDL_UnlockMutex(asker->mutex);
        if (kind == ASK_SEARCH) subtitle_ask_search(asker, &app, &wish, &answer);
        else if (kind == ASK_DOWNLOAD) subtitle_ask_download(asker, &app, &wish, &chosen, &answer);
        else {
            Download page = app_run(&app, "browse", fields, 60, &asker->serial, answer.serial);
            answer.error = app_error(&page);
            if (!answer.error) answer.data = page.data;
            else free(page.data);
        }
        SDL_LockMutex(asker->mutex);
        free(asker->answer.data);
        asker->answer = answer;
        SDL_AtomicAdd(&asker->version, 1);
    }
    SDL_UnlockMutex(asker->mutex);
    return 0;
}

static bool asker_start(Asker *asker) {
    asker->mutex = SDL_CreateMutex();
    asker->condition = SDL_CreateCond();
    if (asker->mutex && asker->condition) asker->thread = SDL_CreateThread(asker_thread, "fos-ask", asker);
    return asker->thread != NULL;
}

static void asker_stop(Asker *asker) {
    if (asker->thread) {
        SDL_LockMutex(asker->mutex);
        asker->stopping = true;
        SDL_AtomicAdd(&asker->serial, 1);
        SDL_CondBroadcast(asker->condition);
        SDL_UnlockMutex(asker->mutex);
        SDL_WaitThread(asker->thread, NULL);
    }
    free(asker->answer.data);
    if (asker->condition) SDL_DestroyCond(asker->condition);
    if (asker->mutex) SDL_DestroyMutex(asker->mutex);
    memset(asker, 0, sizeof(*asker));
}

/* Returns the number that the answer will carry, or 0. Without a kind, only the running question ends. */
static int asker_ask(Asker *asker, AskKind kind, const AppHandle *app, const char *fields, const SubtitleWish *wish, const SubtitleOffer *offer) {
    if (!asker->thread) return 0;
    SDL_LockMutex(asker->mutex);
    asker->kind = kind;
    if (app) asker->app = *app;
    if (wish) asker->wish = *wish;
    if (offer) asker->chosen = *offer;
    snprintf(asker->fields, sizeof(asker->fields), "%s", fields ? fields : "");
    int serial = SDL_AtomicAdd(&asker->serial, 1) + 1;
    SDL_CondBroadcast(asker->condition);
    SDL_UnlockMutex(asker->mutex);
    return serial;
}

/* Take the answer over. False when there is none. */
static bool asker_take(Asker *asker, AppAnswer *answer) {
    if (!asker->thread) return false;
    SDL_LockMutex(asker->mutex);
    *answer = asker->answer;
    asker->answer.data = NULL;
    asker->answer.kind = ASK_NONE;
    SDL_UnlockMutex(asker->mutex);
    return answer->kind != ASK_NONE;
}

#endif
