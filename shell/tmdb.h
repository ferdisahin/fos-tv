#ifndef FOS_TMDB_H
#define FOS_TMDB_H

/*
 * The TMDB add-on: details of films and series from The Movie Database, with the key of the viewer.
 * Included by archive.h. Their terms: name the source, and do not keep details longer than six months.
 */

#define TMDB_NOTICE "This product uses the TMDB API but is not endorsed or certified by TMDB."
#define TMDB_AGE (150 * 86400)

typedef enum { TMDB_UNKNOWN, TMDB_WORKS, TMDB_REFUSED, TMDB_UNREACHABLE } TmdbState;

/* The short key, or the long token that carries dots. */
static bool tmdb_key_valid(const char *key) {
    size_t length = strlen(key);
    for (const char *at = key; *at; ++at) if (!isalnum((unsigned char)*at) && !strchr("._-", *at)) return false;
    return strchr(key, '.') ? length > 60 && length < TMDB_KEY : length == 32;
}

static Download tmdb_fetch(const char *key, const char *path, size_t limit) {
    const char *base = getenv("FOS_TMDB_URL"); /* Tests have a server of their own. */
    char url[1400], header[TMDB_KEY + 32] = "";
    bool token = strchr(key, '.') != NULL;
    snprintf(url, sizeof(url), "%s%s%s%s", base && *base ? base : "https://api.themoviedb.org/3", path, token ? "" : strchr(path, '?') ? "&api_key=" : "?api_key=", token ? "" : key);
    if (token) snprintf(header, sizeof(header), "Authorization: Bearer %s\r\n", key);
    Download download = request_send("GET", url, header, NULL, limit, 25);
    download.address[0] = '\0';
    memset(url, 0, sizeof(url));
    memset(header, 0, sizeof(header));
    return download;
}

static TmdbState tmdb_check(const char *key) {
    Download download = tmdb_fetch(key, "/configuration", 1 << 20);
    free(download.data);
    return download.status == 200 ? TMDB_WORKS : download.status == 401 || download.status == 403 ? TMDB_REFUSED : TMDB_UNREACHABLE;
}

/* Give the key to the archive thread, or take it away with an empty one. */
static void tmdb_use(Films *films, const char *key) {
    if (!films->mutex) return;
    SDL_LockMutex(films->mutex);
    bool changed = strcmp(films->tmdb_key, key) != 0;
    if (changed) snprintf(films->tmdb_key, sizeof(films->tmdb_key), "%s", key);
    if (changed) SDL_AtomicSet(&films->tmdb_state, TMDB_UNKNOWN);
    SDL_AtomicSet(&films->tmdb, tmdb_key_valid(key) && SDL_AtomicGet(&films->tmdb_state) != TMDB_REFUSED);
    SDL_CondBroadcast(films->condition);
    SDL_UnlockMutex(films->mutex);
}

/* What the service said about a key. A refused one is not used again. */
static void tmdb_report(Films *films, const char *key, TmdbState state) {
    SDL_LockMutex(films->mutex);
    if (strcmp(films->tmdb_key, key) == 0) {
        SDL_AtomicSet(&films->tmdb_state, state);
        if (state == TMDB_REFUSED) SDL_AtomicSet(&films->tmdb, 0);
    }
    SDL_UnlockMutex(films->mutex);
}

/* How well a result fits. The titles in the language of the interface and in the original one count. */
static int tmdb_score(const char *title, const char *original, const char *name, int found, int year, bool series, int rank) {
    char wanted[200], words[2][200];
    int score = rank ? 0 : 20;
    web_words(name, wanted, sizeof(wanted));
    web_words(title, words[0], sizeof(words[0]));
    web_words(original, words[1], sizeof(words[1]));
    if (!wanted[0]) return 0;
    if (strcmp(words[0], wanted) == 0 || strcmp(words[1], wanted) == 0) score += 60;
    else if (web_contains(words[0], wanted) || web_contains(words[1], wanted)) score += 25;
    if (year && found) score += found == year ? 40 : abs(found - year) == 1 ? 20 : series ? 0 : -60;
    return score;
}

/* The number of the best result, 0 when nothing fits, or -1 when the service did not answer. */
static int tmdb_search(Films *films, const char *key, const Work *work, const char *language, bool dated) {
    char query[600], path[900], title[200], original[200], date[16];
    bool series = work->kind == WORK_SERIES;
    web_escape(work->name, query, sizeof(query));
    int used = snprintf(path, sizeof(path), "/search/%s?query=%s&language=%s&include_adult=false", series ? "tv" : "movie", query, language);
    if (dated) snprintf(path + used, sizeof(path) - (size_t)used, "&%s=%d", series ? "first_air_date_year" : "year", work->year);
    Download download = tmdb_fetch(key, path, 4 << 20);
    films->web_status = download.status;
    if (download.status != 200) {
        free(download.data);
        return -1;
    }
    int best = 59, id = 0, rank = 0;
    for (const char *entry = json_first(json_member(download.data, "results")); entry; entry = json_next(entry), ++rank) {
        json_text(json_member(entry, series ? "name" : "title"), title, sizeof(title));
        json_text(json_member(entry, series ? "original_name" : "original_title"), original, sizeof(original));
        json_text(json_member(entry, series ? "first_air_date" : "release_date"), date, sizeof(date));
        int score = tmdb_score(title, original, work->name, atoi(date), work->year, series, rank);
        if (score > best) {
            best = score;
            id = json_number(json_member(entry, "id"));
        }
    }
    free(download.data);
    return id;
}

static void tmdb_episodes(const char *season, int number, WorkInfo *info) {
    char text[1600];
    for (const char *entry = json_first(json_member(season, "episodes")); entry; entry = json_next(entry)) {
        EpisodeInfo *item = info_episode(info, number, json_number(json_member(entry, "episode_number")));
        if (!item) break;
        json_text(json_member(entry, "name"), item->name, sizeof(item->name));
        text_plain(item->name);
        if (!json_text(json_member(entry, "overview"), text, sizeof(text))) continue;
        web_summary(text, 420);
        snprintf(item->overview, sizeof(item->overview), "%.590s", text);
        text_trim(item->overview);
    }
}

/* Returns false when the service was not reached. Whether something was found is in info->tmdb. */
static bool tmdb_info(Films *films, const Archive *archive, const Work *work, WorkInfo *info) {
    static const char *const locales[][2] = {{"tr", "tr-TR"}, {"en", "en-US"}, {"de", "de-DE"}, {"zh", "zh-CN"}};
    char key[TMDB_KEY], path[900], text[1600];
    const char *language = "en-US";
    bool series = work->kind == WORK_SERIES;
    for (int i = 0; i < 4; ++i) if (strcmp(info->language, locales[i][0]) == 0) language = locales[i][1];
    SDL_LockMutex(films->mutex);
    memcpy(key, films->tmdb_key, sizeof(key));
    SDL_UnlockMutex(films->mutex);
    int id = tmdb_search(films, key, work, language, work->year != 0);
    if (!id && work->year) id = tmdb_search(films, key, work, language, false);
    if (id < 0) {
        if (films->web_status != 401) return false;
        tmdb_report(films, key, TMDB_REFUSED);
        return true; /* The other sources still know something. */
    }
    tmdb_report(films, key, TMDB_WORKS);
    info->tmdb = id ? id : -1;
    if (!id) return true;

    int seasons[60], season_count = 0;
    for (int i = work->first; series && i < work->first + work->count; ++i) {
        int season = archive->files[i].season;
        if ((!season_count || seasons[season_count - 1] != season) && season_count < 60) seasons[season_count++] = season;
    }
    /* The first answer has the work itself. Seasons are long, so they come in small groups. */
    for (int first = 0; first == 0 || first < season_count; first += 4) {
        int used = snprintf(path, sizeof(path), "/%s/%d?language=%s", series ? "tv" : "movie", id, language);
        for (int i = first; i < season_count && i < first + 4; ++i)
            used += snprintf(path + used, sizeof(path) - (size_t)used, "%sseason/%d", i == first ? "&append_to_response=" : ",", seasons[i]);
        Download download = tmdb_fetch(key, path, 24 << 20);
        films->web_status = download.status;
        if (download.status != 200) {
            free(download.data);
            info->tmdb = 0;
            return false;
        }
        const char *page = download.data;
        for (int i = first; i < season_count && i < first + 4; ++i) {
            char name[24];
            snprintf(name, sizeof(name), "season/%d", seasons[i]);
            tmdb_episodes(json_member(page, name), seasons[i], info);
        }
        if (first == 0) {
            if (!info->overview[0] && json_text(json_member(page, "overview"), info->overview, sizeof(info->overview))) web_summary(info->overview, 900);
            if (!info->other[0] && json_text(json_member(page, series ? "name" : "title"), info->other, sizeof(info->other))) text_plain(info->other);
            if (!info->year && json_text(json_member(page, series ? "first_air_date" : "release_date"), text, sizeof(text))) info->year = atoi(text);
            const char *rating = json_member(page, "vote_average");
            if (!info->rating[0] && rating && atof(rating) > 0 && json_number(json_member(page, "vote_count")) >= 5) snprintf(info->rating, sizeof(info->rating), "%.1f", atof(rating));
            if (!info->genres[0]) {
                int count = 0;
                for (const char *genre = json_first(json_member(page, "genres")); genre && count < 3; genre = json_next(genre)) {
                    char name[40];
                    size_t length = strlen(info->genres);
                    if (!json_text(json_member(genre, "name"), name, sizeof(name)) || length + strlen(name) + 3 > sizeof(info->genres)) continue;
                    text_plain(name);
                    snprintf(info->genres + length, sizeof(info->genres) - length, "%s%s", count++ ? ", " : "", name);
                }
            }
            if (!info->poster[0] && json_text(json_member(page, "poster_path"), text, sizeof(text)) && text[0] == '/' && strlen(text) < 200) {
                const char *images = getenv("FOS_TMDB_IMAGES");
                snprintf(info->poster, sizeof(info->poster), "%.300s/w780%.200s", images && *images ? images : "https://image.tmdb.org/t/p", text);
            }
            if (!info->found) snprintf(info->source, sizeof(info->source), "Kaynak: TMDB");
            info->found = true;
        }
        free(download.data);
    }
    return true;
}

#endif
