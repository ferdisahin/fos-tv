#ifndef FOS_OPENSUBTITLES_H
#define FOS_OPENSUBTITLES_H

/*
 * The add-ons that ask a service while the viewer waits: a check of the TMDB key, and subtitles from
 * OpenSubtitles.com. One thread does the work, the interface reads the answers.
 *
 * OpenSubtitles wants one key for the whole program, which comes from the build, and never one from
 * the viewer. Viewers sign in with their own account, or get a few subtitles a day without one.
 */

#ifndef FOS_OPENSUBTITLES_KEY
#define FOS_OPENSUBTITLES_KEY ""
#endif
#define OFFER_LIMIT 15
#define OPENSUBTITLES_NOTICE "Subtitles provided by OpenSubtitles.com"

typedef enum { ACCOUNT_NONE, ACCOUNT_WAITING, ACCOUNT_WORKS, ACCOUNT_REFUSED, ACCOUNT_UNREACHABLE } AccountState;
typedef enum {
    ANSWER_NONE, ANSWER_OFFERS, ANSWER_NOTHING, ANSWER_SAVED, ANSWER_UNREACHABLE, ANSWER_BUSY, ANSWER_QUOTA, ANSWER_ACCOUNT, ANSWER_KEY, ANSWER_FAILED
} AnswerKind;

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
    int file;
    int downloads;
    int rank;
    bool match; /* Made for exactly this file. */
    bool machine;
    char language[4];
    char release[90];
} SubtitleOffer;

typedef struct {
    AnswerKind kind;
    int serial;
    SubtitleOffer offers[OFFER_LIMIT];
    int count;
    char path[PATH_MAX]; /* Where the subtitles were saved. */
    int remaining; /* Downloads left today, or -1. */
} SubtitleAnswer;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *condition;
    SDL_Thread *thread;
    SDL_atomic_t stopping;
    SDL_atomic_t version;
    Films *films;
    /* Wishes */
    bool check;
    bool sign_in;
    int job; /* 0 for none, 1 to search, 2 to download. */
    int serial;
    SubtitleWish wish;
    SubtitleOffer chosen;
    char user[64];
    char password[128];
    /* Answers */
    AccountState account;
    SubtitleAnswer answer;
    /* Of the thread alone */
    char token[2048];
    char host[40];
    Uint64 token_at;
} Addons;

static const char *opensubtitles_key(void) {
    const char *key = getenv("FOS_OPENSUBTITLES_KEY"); /* For tests. */
    return key && *key ? key : FOS_OPENSUBTITLES_KEY;
}

/* Sum of the size and of the first and last 64 KB, as described by OpenSubtitles. */
static bool opensubtitles_hash(const char *path, char *value, size_t size) {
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

static Download opensubtitles_send(const Addons *addons, const char *method, const char *path, const char *body) {
    const char *base = getenv("FOS_OPENSUBTITLES_URL"); /* Tests have a server of their own. */
    char url[1800], headers[sizeof(addons->token) + 300];
    if (base && *base) snprintf(url, sizeof(url), "%s%s", base, path);
    else snprintf(url, sizeof(url), "https://%s/api/v1%s", addons->host[0] ? addons->host : "api.opensubtitles.com", path);
    int used = snprintf(headers, sizeof(headers), "Api-Key: %.100s\r\n", opensubtitles_key());
    if (addons->token[0]) snprintf(headers + used, sizeof(headers) - (size_t)used, "Authorization: Bearer %s\r\n", addons->token);
    Download download = request_send(method, url, headers, body, 8 << 20, 25);
    memset(headers, 0, sizeof(headers));
    return download;
}

static void opensubtitles_forget(Addons *addons) {
    memset(addons->token, 0, sizeof(addons->token));
    addons->host[0] = '\0';
    addons->token_at = 0;
}

static AnswerKind opensubtitles_refusal(int status) {
    return status == 0 || status >= 500 ? ANSWER_UNREACHABLE : status == 429 ? ANSWER_BUSY : status == 403 ? ANSWER_KEY : ANSWER_FAILED;
}

/* Sign in when there is an account and no fresh token. ANSWER_NONE when all is well. */
static AnswerKind opensubtitles_sign_in(Addons *addons) {
    char user[64], password[128], quoted[2][800], body[1700], text[80];
    SDL_LockMutex(addons->mutex);
    strcpy(user, addons->user);
    strcpy(password, addons->password);
    AccountState state = addons->account;
    SDL_UnlockMutex(addons->mutex);
    if (!user[0] || !password[0]) {
        opensubtitles_forget(addons);
        return ANSWER_NONE;
    }
    if (state == ACCOUNT_REFUSED) return ANSWER_ACCOUNT; /* Not again with the same password. */
    if (addons->token[0] && SDL_GetTicks64() - addons->token_at < 20ull * 3600 * 1000) return ANSWER_NONE;
    opensubtitles_forget(addons);
    request_quote(user, quoted[0], sizeof(quoted[0]));
    request_quote(password, quoted[1], sizeof(quoted[1]));
    snprintf(body, sizeof(body), "{\"username\":\"%s\",\"password\":\"%s\"}", quoted[0], quoted[1]);
    Download download = opensubtitles_send(addons, "POST", "/login", body);
    memset(body, 0, sizeof(body));
    memset(quoted, 0, sizeof(quoted));
    AnswerKind answer = ANSWER_NONE;
    if (download.status == 200 && json_text(json_member(download.data, "token"), addons->token, sizeof(addons->token)) &&
        strspn(addons->token, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.=+/") == strlen(addons->token)) {
        addons->token_at = SDL_GetTicks64();
        state = ACCOUNT_WORKS;
        if (json_text(json_member(download.data, "base_url"), text, sizeof(text)) && strcmp(text, "vip-api.opensubtitles.com") == 0) strcpy(addons->host, text);
    } else {
        opensubtitles_forget(addons);
        state = download.status == 401 ? ACCOUNT_REFUSED : ACCOUNT_UNREACHABLE;
        answer = download.status == 401 ? ANSWER_ACCOUNT : download.status == 200 ? ANSWER_FAILED : opensubtitles_refusal(download.status);
    }
    free(download.data);
    SDL_LockMutex(addons->mutex);
    /* Unless the account was changed in the meantime. */
    if (strcmp(user, addons->user) == 0 && strcmp(password, addons->password) == 0) addons->account = state;
    SDL_UnlockMutex(addons->mutex);
    memset(password, 0, sizeof(password));
    return answer;
}

static int offer_compare(const void *left, const void *right) {
    const SubtitleOffer *a = left, *b = right;
    if (a->match != b->match) return a->match ? -1 : 1;
    if (a->rank != b->rank) return a->rank - b->rank;
    if (a->machine != b->machine) return a->machine ? 1 : -1;
    return a->downloads < b->downloads ? 1 : a->downloads > b->downloads ? -1 : a->file - b->file;
}

static int text_compare(const void *left, const void *right) {
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

/* The service redirects unless the parameters are sorted by name and in small letters. */
static void opensubtitles_query(const SubtitleWish *wish, const char *hash, bool dated, char *path, size_t size) {
    const char *codes[6], *type = wish->episode ? "episode" : "movie";
    char list[60] = "", name[200], query[600] = "";
    int count = 0;
    for (int i = 0; i < 4 && wish->languages[i][0]; ++i) {
        bool chinese = strcmp(wish->languages[i], "zh") == 0, portuguese = strcmp(wish->languages[i], "pt") == 0;
        if (count + 2 > 6) break;
        codes[count++] = chinese ? "zh-cn" : portuguese ? "pt-br" : wish->languages[i];
        if (chinese || portuguese) codes[count++] = chinese ? "zh-tw" : "pt-pt";
    }
    qsort(codes, (size_t)count, sizeof(codes[0]), text_compare);
    for (int i = 0; i < count; ++i) snprintf(list + strlen(list), sizeof(list) - strlen(list), "%s%s", i ? "," : "", codes[i]);
    snprintf(name, sizeof(name), "%s", wish->name);
    for (char *at = name; *at; ++at) if (*at >= 'A' && *at <= 'Z') *at = (char)(*at + 32);
    /* Percent signs of the encoding, and "+" for a space. */
    size_t used = 0;
    for (const char *at = name; *at && used + 4 < sizeof(query); ++at) {
        if (isalnum((unsigned char)*at) || strchr("-_.~", *at)) query[used++] = *at;
        else if (*at == ' ') query[used++] = '+';
        else used += (size_t)snprintf(query + used, sizeof(query) - used, "%%%02X", (unsigned char)*at);
    }
    query[used] = '\0';
    used = (size_t)snprintf(path, size, "/subtitles?");
    if (wish->episode) used += (size_t)snprintf(path + used, size - used, "episode_number=%d&", wish->episode);
    used += (size_t)snprintf(path + used, size - used, "languages=%s", list);
    if (hash[0]) used += (size_t)snprintf(path + used, size - used, "&moviehash=%s", hash);
    if (wish->tmdb && wish->episode) used += (size_t)snprintf(path + used, size - used, "&parent_tmdb_id=%d", wish->tmdb);
    if (!wish->tmdb) used += (size_t)snprintf(path + used, size - used, "&query=%s", query);
    if (wish->episode) used += (size_t)snprintf(path + used, size - used, "&season_number=%d", wish->season);
    if (wish->tmdb && !wish->episode) used += (size_t)snprintf(path + used, size - used, "&tmdb_id=%d", wish->tmdb);
    if (!wish->tmdb && (wish->episode || wish->year)) used += (size_t)snprintf(path + used, size - used, "&type=%s", type);
    if (!wish->tmdb && !wish->episode && wish->year && dated) snprintf(path + used, size - used, "&year=%d", wish->year);
}

static int opensubtitles_offers(const char *data, const SubtitleWish *wish, SubtitleAnswer *answer) {
    static SubtitleOffer found[100];
    int count = 0, taken[5] = {0};
    for (const char *entry = json_first(json_member(data, "data")); entry && count < 100; entry = json_next(entry)) {
        const char *facts = json_member(entry, "attributes"), *file = json_first(json_member(facts, "files")), *yes;
        /* Films in several parts do not fit one file. */
        if (!file || json_next(file)) continue;
        SubtitleOffer *offer = &found[count];
        char code[16];
        memset(offer, 0, sizeof(*offer));
        offer->file = json_number(json_member(file, "file_id"));
        if (offer->file <= 0 || !json_text(json_member(facts, "language"), code, sizeof(code)) || !language_code(code)[0]) continue;
        snprintf(offer->language, sizeof(offer->language), "%s", language_code(code));
        offer->rank = 4;
        for (int i = 3; i >= 0; --i) if (strcmp(wish->languages[i], offer->language) == 0) offer->rank = i;
        offer->downloads = json_number(json_member(facts, "download_count"));
        offer->match = (yes = json_member(facts, "moviehash_match")) && strncmp(yes, "true", 4) == 0;
        offer->machine = ((yes = json_member(facts, "ai_translated")) && strncmp(yes, "true", 4) == 0) ||
                         ((yes = json_member(facts, "machine_translated")) && strncmp(yes, "true", 4) == 0);
        if (!json_text(json_member(facts, "release"), offer->release, sizeof(offer->release)))
            json_text(json_member(file, "file_name"), offer->release, sizeof(offer->release));
        text_plain(offer->release);
        ++count;
    }
    qsort(found, (size_t)count, sizeof(found[0]), offer_compare);
    /* Leave room for the other languages. */
    answer->count = 0;
    for (int i = 0; i < count && answer->count < OFFER_LIMIT; ++i)
        if (taken[found[i].rank]++ < 8) answer->offers[answer->count++] = found[i];
    return answer->count;
}

static void opensubtitles_search(Addons *addons, const SubtitleWish *wish, SubtitleAnswer *answer) {
    char hash[20], path[1400];
    opensubtitles_hash(wish->path, hash, sizeof(hash));
    for (int pass = 0; pass < 2; ++pass) {
        opensubtitles_query(wish, hash, pass == 0, path, sizeof(path));
        Download download = opensubtitles_send(addons, "GET", path, NULL);
        if (download.status == 401) { /* The token ended. A search does not need one. */
            free(download.data);
            opensubtitles_forget(addons);
            download = opensubtitles_send(addons, "GET", path, NULL);
        }
        if (download.status != 200) {
            free(download.data);
            answer->kind = opensubtitles_refusal(download.status);
            return;
        }
        int count = opensubtitles_offers(download.data, wish, answer);
        free(download.data);
        answer->kind = count ? ANSWER_OFFERS : ANSWER_NOTHING;
        /* The year may differ by one, so the second try goes without. */
        if (count || wish->tmdb || wish->episode || !wish->year) return;
    }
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

static void opensubtitles_download(Addons *addons, const SubtitleWish *wish, const SubtitleOffer *offer, SubtitleAnswer *answer) {
    char body[60], link[2048], text[300];
    answer->remaining = -1;
    answer->kind = opensubtitles_sign_in(addons);
    if (answer->kind != ANSWER_NONE) return;
    snprintf(body, sizeof(body), "{\"file_id\":%d}", offer->file);
    Download download = {0};
    for (int pass = 0; pass < 2; ++pass) {
        free(download.data);
        download = opensubtitles_send(addons, "POST", "/download", body);
        json_text(json_member(download.data, "message"), text, sizeof(text));
        bool expired = addons->token[0] && (download.status == 401 || (download.status != 200 && strstr(text, "invalid token")));
        if (pass || !expired) break;
        opensubtitles_forget(addons);
        if ((answer->kind = opensubtitles_sign_in(addons)) != ANSWER_NONE) {
            free(download.data);
            return;
        }
    }
    const char *remaining = json_member(download.data, "remaining");
    if (remaining) answer->remaining = json_number(remaining);
    if (download.status != 200 || !json_text(json_member(download.data, "link"), link, sizeof(link))) {
        answer->kind = download.status == 406 && remaining ? ANSWER_QUOTA : download.status == 401 ? ANSWER_ACCOUNT :
                       download.status == 200 ? ANSWER_FAILED : opensubtitles_refusal(download.status);
        free(download.data);
        return;
    }
    free(download.data);
    const char *test = getenv("FOS_OPENSUBTITLES_URL");
    answer->kind = ANSWER_FAILED;
    if (strncmp(link, "https://", 8) != 0 && !(test && *test)) return;
    download = request_send("GET", link, NULL, NULL, 4 << 20, 25);
    if (download.status != 200) answer->kind = opensubtitles_refusal(download.status);
    else if (strstr(download.data, "-->") &&
             (subtitle_save(wish->path, offer->language, download.data, download.length, answer->path, sizeof(answer->path)) ||
              subtitle_keep(wish->key, offer->language, download.data, download.length, answer->path, sizeof(answer->path)))) answer->kind = ANSWER_SAVED;
    free(download.data);
}

static int addons_thread(void *context) {
    Addons *addons = context;
    static SubtitleWish wish;
    static SubtitleAnswer answer;
    SDL_LockMutex(addons->mutex);
    while (!SDL_AtomicGet(&addons->stopping)) {
        if (!addons->check && !addons->sign_in && !addons->job) {
            SDL_CondWait(addons->condition, addons->mutex);
            continue;
        }
        bool check = addons->check, sign_in = !check && addons->sign_in;
        int job = check || sign_in ? 0 : addons->job, serial = addons->serial;
        SubtitleOffer chosen = addons->chosen;
        if (check) addons->check = false;
        else if (sign_in) addons->sign_in = false;
        else {
            addons->job = 0;
            wish = addons->wish;
        }
        SDL_UnlockMutex(addons->mutex);
        if (check) {
            char key[TMDB_KEY];
            SDL_LockMutex(addons->films->mutex);
            memcpy(key, addons->films->tmdb_key, sizeof(key));
            SDL_UnlockMutex(addons->films->mutex);
            if (key[0]) tmdb_report(addons->films, key, tmdb_check(key));
        } else if (sign_in) {
            opensubtitles_forget(addons);
            opensubtitles_sign_in(addons);
        } else {
            memset(&answer, 0, sizeof(answer));
            answer.serial = serial;
            if (job == 1) opensubtitles_search(addons, &wish, &answer);
            else opensubtitles_download(addons, &wish, &chosen, &answer);
        }
        SDL_LockMutex(addons->mutex);
        if (job) addons->answer = answer;
        SDL_AtomicAdd(&addons->version, 1);
    }
    SDL_UnlockMutex(addons->mutex);
    return 0;
}

static bool addons_start(Addons *addons, Films *films) {
    addons->films = films;
    addons->mutex = SDL_CreateMutex();
    addons->condition = SDL_CreateCond();
    if (addons->mutex && addons->condition) addons->thread = SDL_CreateThread(addons_thread, "fos-addons", addons);
    return addons->thread != NULL;
}

static void addons_stop(Addons *addons) {
    if (addons->thread) {
        SDL_LockMutex(addons->mutex);
        SDL_AtomicSet(&addons->stopping, 1);
        SDL_CondBroadcast(addons->condition);
        SDL_UnlockMutex(addons->mutex);
        SDL_WaitThread(addons->thread, NULL);
    }
    if (addons->condition) SDL_DestroyCond(addons->condition);
    if (addons->mutex) SDL_DestroyMutex(addons->mutex);
    memset(addons, 0, sizeof(*addons));
}

static void addons_check(Addons *addons) {
    if (!addons->thread) return;
    SDL_LockMutex(addons->mutex);
    addons->check = true;
    SDL_CondBroadcast(addons->condition);
    SDL_UnlockMutex(addons->mutex);
}

/* Use another account, or none. It is tried at once, so that a typing error shows. */
static void addons_account(Addons *addons, const char *user, const char *password) {
    if (!addons->thread) return;
    SDL_LockMutex(addons->mutex);
    snprintf(addons->user, sizeof(addons->user), "%s", user);
    memset(addons->password, 0, sizeof(addons->password));
    snprintf(addons->password, sizeof(addons->password), "%s", password);
    bool complete = user[0] && password[0] && opensubtitles_key()[0];
    addons->account = complete ? ACCOUNT_WAITING : ACCOUNT_NONE;
    addons->sign_in = true;
    SDL_CondBroadcast(addons->condition);
    SDL_UnlockMutex(addons->mutex);
}

/* Search, or download an offer. Returns the number that the answer will carry. */
static int addons_ask(Addons *addons, const SubtitleWish *wish, const SubtitleOffer *offer) {
    if (!addons->thread) return 0;
    SDL_LockMutex(addons->mutex);
    addons->wish = *wish;
    if (offer) addons->chosen = *offer;
    addons->job = offer ? 2 : 1;
    int serial = ++addons->serial;
    SDL_CondBroadcast(addons->condition);
    SDL_UnlockMutex(addons->mutex);
    return serial;
}

#endif
