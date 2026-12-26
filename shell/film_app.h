#ifndef FOS_FILM_APP_H
#define FOS_FILM_APP_H

/* Details of films and series from an app, such as TMDB. Included by archive.h. */

/* TMDB does not allow to keep details longer than six months. */
#define FILM_APP_AGE (150 * 86400)

/* Give an app to the archive thread, or take it away with NULL. */
static void film_app_use(Films *films, const AppHandle *app, bool sets) {
    static const AppHandle none;
    if (!films->mutex) return;
    if (!app) app = &none;
    SDL_LockMutex(films->mutex);
    if (memcmp(&films->app, app, sizeof(*app)) != 0) {
        films->app = *app;
        SDL_AtomicSet(&films->app_refused, 0);
    }
    films->app_sets = sets;
    SDL_AtomicSet(&films->app_on, !app->id[0] || SDL_AtomicGet(&films->app_refused) ? 0 : sets ? 2 : 1);
    SDL_CondBroadcast(films->condition);
    SDL_UnlockMutex(films->mutex);
}

/* A key that was refused is not used again. */
static void film_app_refused(Films *films, const AppHandle *app) {
    SDL_LockMutex(films->mutex);
    if (memcmp(&films->app, app, sizeof(*app)) == 0) {
        SDL_AtomicSet(&films->app_refused, 1);
        SDL_AtomicSet(&films->app_on, 0);
    }
    SDL_UnlockMutex(films->mutex);
}

static void film_app_text(const char *value, char *output, size_t size) {
    if (!json_text(value, output, size)) return;
    text_plain(output);
    text_trim(output);
}

/* Returns false when the service was not reached. The app says in "id" whether something was found. */
static bool film_app_info(Films *films, const Archive *archive, const Work *work, WorkInfo *info) {
    AppHandle app;
    char fields[1600], name[900], text[1700];
    bool series = work->kind == WORK_SERIES;
    SDL_LockMutex(films->mutex);
    app = films->app;
    bool sets = films->app_sets;
    SDL_UnlockMutex(films->mutex);
    request_quote(work->name, name, sizeof(name));
    int used = snprintf(fields, sizeof(fields), "\"kind\":\"%s\",\"name\":\"%s\",\"year\":%d,\"seasons\":[", series ? "series" : "film", name, work->year);
    for (int i = work->first, last = -1, count = 0; series && i < work->first + work->count && count < 60; ++i) {
        int season = archive->files[i].season;
        if (season == last) continue;
        last = season;
        used += snprintf(fields + used, sizeof(fields) - (size_t)used, "%s%d", count++ ? "," : "", season);
    }
    snprintf(fields + used, sizeof(fields) - (size_t)used, "]");
    Download answer = app_run(&app, "film", fields, 90, &films->stopping, 0);
    AppError error = app_error(&answer);
    films->web_status = error == APP_FINE ? 200 : error == APP_BUSY ? 429 : error == APP_REFUSED ? 401 : 0;
    if (error != APP_FINE) {
        free(answer.data);
        if (error == APP_REFUSED) film_app_refused(films, &app);
        /* Without this app the other sources still know something. */
        return error == APP_REFUSED || (error == APP_FAILED && !SDL_AtomicGet(&films->stopping));
    }
    const char *data = answer.data;
    int id = json_number(json_member(data, "id"));
    info->tmdb = id > 0 ? id : -1;
    if (id > 0) {
        if (!info->overview[0] && json_text(json_member(data, "overview"), info->overview, sizeof(info->overview))) web_summary(info->overview, 900);
        if (!info->other[0]) film_app_text(json_member(data, "title"), info->other, sizeof(info->other));
        if (!info->genres[0]) film_app_text(json_member(data, "genres"), info->genres, sizeof(info->genres));
        if (!info->rating[0]) film_app_text(json_member(data, "rating"), info->rating, sizeof(info->rating));
        if (!info->year) info->year = SDL_clamp(json_number(json_member(data, "year")), 0, 2100);
        if (!info->poster[0] && json_text(json_member(data, "poster"), text, sizeof(info->poster)) && live_web(text)) strcpy(info->poster, text);
        if (json_text(json_member(data, "backdrop"), text, sizeof(info->backdrop)) && live_web(text)) strcpy(info->backdrop, text);
        film_app_text(json_member(data, "director"), info->director, sizeof(info->director));
        if (sets) {
            const char *set = json_member(data, "set");
            int number = json_number(json_member(set, "id"));
            info->set = -1;
            /* A set in the viewer's own file stays as it is. */
            if (!series && !info->set_name[0] && number > 0) {
                film_app_text(json_member(set, "name"), info->set_name, sizeof(info->set_name));
                if (info->set_name[0]) info->set = number;
                if (json_text(json_member(set, "poster"), text, sizeof(info->set_poster)) && live_web(text)) strcpy(info->set_poster, text);
            }
        }
        size_t length = 0;
        for (const char *entry = json_first(json_member(data, "cast")); entry; entry = json_next(entry)) {
            char person[120], address[300];
            film_app_text(json_member(entry, "name"), person, sizeof(person));
            if (!json_text(json_member(entry, "picture"), address, sizeof(address)) || !live_web(address)) address[0] = '\0';
            for (char *c = person; *c; ++c) if (*c == '|') *c = ' ';
            if (!person[0] || strchr(address, '|') || length + strlen(person) + strlen(address) + 3 > sizeof(info->cast)) continue;
            length += (size_t)snprintf(info->cast + length, sizeof(info->cast) - length, "%s|%s|", person, address);
        }
        if (!info->found) {
            film_app_text(json_member(data, "source"), text, 24);
            snprintf(info->source, sizeof(info->source), "Kaynak: %.24s", text[0] ? text : app.id);
        }
        info->found = true;
        for (const char *entry = json_first(json_member(data, "episodes")); entry; entry = json_next(entry)) {
            EpisodeInfo *item = info_episode(info, json_number(json_member(entry, "season")), json_number(json_member(entry, "episode")));
            if (!item) break;
            film_app_text(json_member(entry, "name"), item->name, sizeof(item->name));
            if (!json_text(json_member(entry, "overview"), text, sizeof(text))) continue;
            web_summary(text, 420);
            snprintf(item->overview, sizeof(item->overview), "%.590s", text);
            text_trim(item->overview);
        }
    }
    free(answer.data);
    return true;
}

#endif
