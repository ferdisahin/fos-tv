#ifndef FOS_WEATHER_H
#define FOS_WEATHER_H

/*
 * The weather, from Open-Meteo. The place is the one that the viewer has chosen, or the town that GeoJS finds
 * for the address of the internet connection. It goes out rounded to about a kilometre, and nothing else about
 * the device or the viewer. Switched off, nothing is asked at all.
 */

#define WEATHER_SOURCE "https://api.open-meteo.com/v1/forecast"
#define WEATHER_SEARCH "https://geocoding-api.open-meteo.com/v1/search"
#define WEATHER_LOCATE "https://get.geojs.io/v1/ip/geo.json"
#define WEATHER_AGAIN (30 * 60000)
#define WEATHER_RETRY 5000 /* Doubles with every failure, up to 32 times this. */
#define WEATHER_OLD (3 * 3600000) /* Older than this it is no longer shown. */
#define WEATHER_FOUND 6

enum { WEATHER_OFF, WEATHER_HERE, WEATHER_CHOSEN };

typedef struct {
    char name[96];
    char region[128]; /* Tells places with the same name apart. */
    double latitude, longitude;
} WeatherPlace;

typedef struct {
    double now, high[2], low[2]; /* In degrees Celsius. The second is tomorrow. */
    int code, codes[2];
    bool day;
} WeatherReport;

typedef enum { WEATHER_QUIET, WEATHER_SEARCHING, WEATHER_PLACES, WEATHER_NOWHERE, WEATHER_UNREACHABLE } WeatherSearch;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *condition;
    SDL_Thread *thread;
    SDL_atomic_t stopping, version;
    bool locating;      /* The place is not known yet and has to be found. */
    WeatherPlace place; /* No name: switched off, or not found yet. */
    WeatherReport report;
    Uint64 reported; /* 0 while nothing is known. */
    Uint64 look_at;
    int failures;
    bool told; /* The log knows about the last change. */
    char wanted[128]; /* A name to search for. */
    char language[8];
    WeatherSearch search;
    WeatherPlace found[WEATHER_FOUND];
    int found_count;
} Weather;

/* What the codes of the World Meteorological Organization come down to on a small sign. */
static const char *weather_words(int code, bool day, Icon *icon) {
    static const char *const names[] = {"Güneşli", "Bulutsuz", "Az bulutlu", "Parçalı bulutlu", "Çok bulutlu", "Sisli", "Çisenti", "Yağmurlu", "Karlı", "Gök gürültülü"};
    static const Icon icons[] = {ICON_SUN, ICON_MOON, ICON_SUN_CLOUD, ICON_SUN_CLOUD, ICON_CLOUD, ICON_FOG, ICON_RAIN, ICON_RAIN, ICON_SNOW, ICON_STORM};
    int kind = 4;
    if (code == 0) kind = day ? 0 : 1;
    else if (code == 1 || code == 2) kind = code + 1;
    else if (code == 45 || code == 48) kind = 5;
    else if (code >= 51 && code <= 57) kind = 6;
    else if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) kind = 7;
    else if ((code >= 71 && code <= 77) || code == 85 || code == 86) kind = 8;
    else if (code >= 95 && code <= 99) kind = 9;
    *icon = icons[kind] == ICON_SUN_CLOUD && !day ? ICON_MOON_CLOUD : icons[kind];
    return names[kind];
}

static bool weather_number(const char *value, double low, double high, double *number) {
    if (!value) return false;
    if (*value == '"') ++value; /* GeoJS writes its numbers as text. */
    if (!(*value == '-' || (*value >= '0' && *value <= '9'))) return false;
    *number = strtod(value, NULL);
    return *number >= low && *number <= high;
}

static bool weather_read(const char *data, WeatherReport *report) {
    WeatherReport next = {0};
    if (!data || data[strspn(data, " \r\n\t")] != '{') return false;
    const char *now = json_member(data, "current"), *daily = json_member(data, "daily");
    double code, day;
    if (!now || !weather_number(json_member(now, "temperature_2m"), -100, 70, &next.now) || !weather_number(json_member(now, "weather_code"), 0, 99, &code) ||
        !weather_number(json_member(now, "is_day"), 0, 1, &day)) return false;
    next.code = (int)code;
    next.day = day > 0;
    const char *high = daily ? json_first(json_member(daily, "temperature_2m_max")) : NULL, *low = daily ? json_first(json_member(daily, "temperature_2m_min")) : NULL;
    const char *codes = daily ? json_first(json_member(daily, "weather_code")) : NULL;
    for (int i = 0; i < 2; ++i) {
        if (!weather_number(high, -100, 70, &next.high[i]) || !weather_number(low, -100, 70, &next.low[i]) || !weather_number(codes, 0, 99, &code)) return false;
        next.codes[i] = (int)code;
        high = json_next(high);
        low = json_next(low);
        codes = json_next(codes);
    }
    *report = next;
    return true;
}

/* Returns -1 when this is not an answer to a search. */
static int weather_places(const char *data, WeatherPlace *places, int limit) {
    int count = 0;
    if (!data || data[strspn(data, " \r\n\t")] != '{' || json_member(data, "error")) return -1;
    for (const char *entry = json_first(json_member(data, "results")); entry && count < limit; entry = json_next(entry)) {
        WeatherPlace place = {0};
        char area[64] = "", country[64] = "";
        if (!json_text(json_member(entry, "name"), place.name, sizeof(place.name)) || !place.name[0] ||
            !weather_number(json_member(entry, "latitude"), -90, 90, &place.latitude) || !weather_number(json_member(entry, "longitude"), -180, 180, &place.longitude)) continue;
        json_text(json_member(entry, "admin1"), area, sizeof(area));
        json_text(json_member(entry, "country"), country, sizeof(country));
        if (strcmp(area, place.name) == 0) area[0] = '\0';
        snprintf(place.region, sizeof(place.region), "%s%s%s", area, area[0] && country[0] ? ", " : "", country);
        places[count++] = place;
    }
    return count;
}

/* "39.92 32.85 Ankara" */
static bool weather_place_read(const char *value, WeatherPlace *place) {
    int end = 0;
    memset(place, 0, sizeof(*place));
    if (sscanf(value, "%lf %lf %n", &place->latitude, &place->longitude, &end) != 2 || !end || !value[end] ||
        !(fabs(place->latitude) <= 90) || !(fabs(place->longitude) <= 180)) return false;
    snprintf(place->name, sizeof(place->name), "%s", value + end);
    return true;
}

static void weather_query(const char *value, char *output, size_t size) {
    size_t used = 0;
    for (; *value && used + 4 < size; ++value) {
        if (isalnum((unsigned char)*value) && (unsigned char)*value < 0x80) output[used++] = *value;
        else used += (size_t)snprintf(output + used, size - used, "%%%02X", (unsigned char)*value);
    }
    output[used] = '\0';
}

/* A name in the language of the interface, for a place that is known by its English one. */
static void weather_rename(WeatherPlace *place, const char *language) {
    char query[384], url[640];
    WeatherPlace found[WEATHER_FOUND];
    weather_query(place->name, query, sizeof(query));
    snprintf(url, sizeof(url), "%s?name=%s&count=%d&language=%s&format=json", update_setting("FOS_WEATHER_SEARCH", WEATHER_SEARCH), query, WEATHER_FOUND, language);
    Download answer = request_send("GET", url, NULL, NULL, 1u << 20, 15);
    int count = answer.status == 200 ? weather_places(answer.data, found, WEATHER_FOUND) : 0;
    free(answer.data);
    for (int i = 0; i < count; ++i) {
        if (fabs(found[i].latitude - place->latitude) > 0.5 || fabs(found[i].longitude - place->longitude) > 0.5) continue;
        *place = found[i];
        return;
    }
}

/* The town of this connection, as far as its address tells. */
static bool weather_here(WeatherPlace *place, const char *language) {
    Download answer = request_send("GET", update_setting("FOS_WEATHER_LOCATE", WEATHER_LOCATE), NULL, NULL, 64u << 10, 15);
    memset(place, 0, sizeof(*place));
    bool found = answer.status == 200 && answer.data && answer.data[strspn(answer.data, " \r\n\t")] == '{' &&
                 weather_number(json_member(answer.data, "latitude"), -90, 90, &place->latitude) &&
                 weather_number(json_member(answer.data, "longitude"), -180, 180, &place->longitude);
    /* Some addresses only tell the country, and the middle of a country says nothing about the weather here. */
    found = found && json_text(json_member(answer.data, "city"), place->name, sizeof(place->name)) && place->name[0];
    if (found) weather_rename(place, language);
    free(answer.data);
    return found;
}

/* When to ask again. The network is often a little late after the start. */
static void weather_next(Weather *weather, bool known, Uint64 pause) {
    weather->failures = known ? 0 : SDL_min(weather->failures + 1, 6);
    weather->look_at = SDL_GetTicks64() + (known ? pause : (Uint64)WEATHER_RETRY << (weather->failures - 1));
}

static int weather_thread(void *context) {
    Weather *weather = context;
    SDL_LockMutex(weather->mutex);
    while (!SDL_AtomicGet(&weather->stopping)) {
        Uint64 now = SDL_GetTicks64();
        char url[640];
        if (weather->wanted[0]) {
            char query[384], language[sizeof(weather->language)];
            weather_query(weather->wanted, query, sizeof(query));
            strcpy(language, weather->language);
            weather->wanted[0] = '\0';
            SDL_UnlockMutex(weather->mutex);
            WeatherPlace found[WEATHER_FOUND];
            snprintf(url, sizeof(url), "%s?name=%s&count=%d&language=%s&format=json", update_setting("FOS_WEATHER_SEARCH", WEATHER_SEARCH), query, WEATHER_FOUND, language);
            Download answer = request_send("GET", url, NULL, NULL, 1u << 20, 15);
            int count = answer.status == 200 ? weather_places(answer.data, found, WEATHER_FOUND) : -1;
            free(answer.data);
            SDL_LockMutex(weather->mutex);
            if (weather->wanted[0]) continue; /* Another name was typed meanwhile. */
            weather->search = count < 0 ? WEATHER_UNREACHABLE : count ? WEATHER_PLACES : WEATHER_NOWHERE;
            weather->found_count = count < 0 ? 0 : count;
            if (count > 0) memcpy(weather->found, found, sizeof(found[0]) * (size_t)count);
            SDL_AtomicAdd(&weather->version, 1);
        } else if (weather->locating && now >= weather->look_at) {
            char language[sizeof(weather->language)];
            WeatherPlace place;
            strcpy(language, weather->language);
            SDL_UnlockMutex(weather->mutex);
            bool found = weather_here(&place, language);
            SDL_LockMutex(weather->mutex);
            if (!weather->locating) continue; /* The viewer has chosen a place meanwhile. */
            weather_next(weather, found, 0);
            if (!found) continue;
            weather->place = place;
            weather->locating = false;
            SDL_AtomicAdd(&weather->version, 1);
        } else if (weather->place.name[0] && now >= weather->look_at) {
            WeatherPlace place = weather->place;
            SDL_UnlockMutex(weather->mutex);
            snprintf(url, sizeof(url), "%s?latitude=%.2f&longitude=%.2f&current=temperature_2m,weather_code,is_day&daily=weather_code,temperature_2m_max,temperature_2m_min"
                     "&timezone=auto&forecast_days=2", update_setting("FOS_WEATHER_URL", WEATHER_SOURCE), place.latitude, place.longitude);
            Download answer = request_send("GET", url, NULL, NULL, 1u << 20, 15);
            WeatherReport report;
            bool known = answer.status == 200 && weather_read(answer.data, &report);
            free(answer.data);
            SDL_LockMutex(weather->mutex);
            if (memcmp(&place, &weather->place, sizeof(place)) != 0) continue; /* It is about another place. */
            weather_next(weather, known, WEATHER_AGAIN);
            if (known != weather->told) fprintf(stderr, "FOS_WEATHER %s status=%d\n", known ? "ready" : "missing", answer.status);
            weather->told = known;
            if (known) {
                weather->report = report;
                weather->reported = SDL_GetTicks64();
                SDL_AtomicAdd(&weather->version, 1);
            }
        } else if (weather->place.name[0] || weather->locating) SDL_CondWaitTimeout(weather->condition, weather->mutex, (Uint32)(weather->look_at - now));
        else SDL_CondWait(weather->condition, weather->mutex);
    }
    SDL_UnlockMutex(weather->mutex);
    return 0;
}

static bool weather_start(Weather *weather) {
    weather->mutex = SDL_CreateMutex();
    weather->condition = SDL_CreateCond();
    if (weather->mutex && weather->condition) weather->thread = SDL_CreateThread(weather_thread, "fos-weather", weather);
    return weather->thread != NULL;
}

static void weather_stop(Weather *weather) {
    if (weather->thread) {
        SDL_LockMutex(weather->mutex);
        SDL_AtomicSet(&weather->stopping, 1);
        SDL_CondBroadcast(weather->condition);
        SDL_UnlockMutex(weather->mutex);
        SDL_WaitThread(weather->thread, NULL);
    }
    if (weather->condition) SDL_DestroyCond(weather->condition);
    if (weather->mutex) SDL_DestroyMutex(weather->mutex);
    memset(weather, 0, sizeof(*weather));
}

/* Follow this place from now on. Without one, find out where this is, or stop. */
static void weather_follow(Weather *weather, int mode, const WeatherPlace *place, const char *language) {
    if (!weather->thread) return;
    SDL_LockMutex(weather->mutex);
    memset(&weather->place, 0, sizeof(weather->place));
    if (mode == WEATHER_CHOSEN && place) weather->place = *place;
    weather->locating = mode == WEATHER_HERE;
    snprintf(weather->language, sizeof(weather->language), "%s", language);
    weather->reported = weather->look_at = 0;
    weather->failures = 0;
    SDL_CondBroadcast(weather->condition);
    SDL_UnlockMutex(weather->mutex);
}

/* Look again at once if the last time failed, for example because the network has only come up now. */
static void weather_wake(Weather *weather) {
    if (!weather->thread) return;
    SDL_LockMutex(weather->mutex);
    if (!weather->reported) weather->look_at = 0;
    SDL_CondBroadcast(weather->condition);
    SDL_UnlockMutex(weather->mutex);
}

static void weather_search(Weather *weather, const char *name, const char *language) {
    if (!weather->thread) return;
    SDL_LockMutex(weather->mutex);
    snprintf(weather->wanted, sizeof(weather->wanted), "%.127s", name);
    snprintf(weather->language, sizeof(weather->language), "%s", language);
    weather->search = WEATHER_SEARCHING;
    SDL_CondBroadcast(weather->condition);
    SDL_UnlockMutex(weather->mutex);
}

#endif
