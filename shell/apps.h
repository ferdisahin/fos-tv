#ifndef FOS_APPS_H
#define FOS_APPS_H

/*
 * The store: which apps there are, and installing, updating and removing them. The list is a file in the
 * fos-store repository. It names for every app the package in the repository of that app, with its size
 * and SHA-256, so a package only runs here after it was entered there. The list is read when the viewer
 * opens the store, never on its own.
 *
 * A package is a tar file with app.json, which describes the app, and the program itself.
 */

#include "app_run.h"
#include "update.h"

#define APPS_SOURCE "https://raw.githubusercontent.com/ferdisahin/fos-store/main/catalog.json"
#define APPS_FILES "https://github.com/ferdisahin/"
#define APPS_FORMAT 5 /* Apps for a later format need a newer FOS TV. */
#define APPS_AGE 600000
#define APP_LIMIT 40
#define APP_FIELDS 4
#define APP_PACKAGE (400u << 20) /* An app that draws its own pictures brings a system. */
#define APP_MEMBERS 16
#define APP_ABOUT (256u << 10) /* app.json with a logo */
#define APP_LOGOS 64
#define APP_LOGO 256 /* Longest side */

typedef enum { APP_BROWSE = 1, APP_FILMS = 2, APP_SUBTITLES = 4, APP_CHECK = 8, APP_SCREEN = 16, APP_CAST = 32, APP_HISTORY = 64, APP_DISC = 128, APP_GAMES = 256, APP_SETS = 512 } AppAbility;

typedef struct {
    char id[24];
    char name[64];
    char hint[150];
    bool secret;
    bool required;
    int limit;
} AppField;

typedef struct {
    char id[APP_ID];
    char version[24];
    long number;
    int format;
    char name[48];
    char summary[180];
    char notice[160]; /* What the service wants to be shown. */
    Icon icon;
    int logo; /* In app_logos, from 1. 0 when there is only the icon. */
    SDL_Color top, bottom;
    unsigned abilities;
    AppField fields[APP_FIELDS];
    int field_count;
    /* In the store only */
    char url[400];
    char digest[72]; /* json_text() needs some room at the end. */
    long size;
} AppFacts;

typedef enum { STATE_UNKNOWN, STATE_WAITING, STATE_WORKS, STATE_REFUSED, STATE_INACTIVE, STATE_UNREACHABLE } AppState;

typedef struct {
    AppFacts items[APP_LIMIT];
    int count;
} AppList;

typedef enum { STORE_NONE, STORE_READING, STORE_READY, STORE_UNREACHABLE } StoreState;
typedef enum { INSTALL_NONE, INSTALL_WAITING, INSTALL_FETCHING, INSTALL_DONE, INSTALL_UNREACHABLE, INSTALL_DAMAGED, INSTALL_FAILED } InstallState;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *condition;
    SDL_Thread *thread;
    SDL_atomic_t stopping;
    SDL_atomic_t version;
    SDL_atomic_t received;
    /* Wishes */
    bool look, reload;
    AppFacts wanted[APP_LIMIT]; /* To be installed, in this order. */
    int wanted_count;
    AppHandle checks[APP_LIMIT];
    int check_count;
    /* Answers */
    AppList installed, offered;
    StoreState store;
    Uint64 looked_at;
    char installing[APP_ID];
    long installing_size;
    char finished[APP_ID]; /* Until the interface has said so. */
    InstallState result;
    char checked[APP_ID];
    AppState check_result;
} Apps;

/* Descriptions */

/* A text, or an object with one text for each language. */
static bool app_text(const char *value, char *output, size_t size) {
    if (value && *value == '{') {
        const char *own = json_member(value, language_code_now());
        value = own ? own : json_member(value, "en");
    }
    if (!json_text(value, output, size)) return false;
    text_plain(output);
    return output[0] != '\0';
}

/* Lift a colour until its strongest part reaches this. Greys and what is nearly black are meant so. */
static void app_lively(SDL_Color *color, int most) {
    int high = SDL_max(color->r, SDL_max(color->g, color->b)), low = SDL_min(color->r, SDL_min(color->g, color->b));
    if (high >= most || high < 64 || high - low < 40) return;
    color->r = (Uint8)(color->r * most / high);
    color->g = (Uint8)(color->g * most / high);
    color->b = (Uint8)(color->b * most / high);
}

static bool app_color(const char *value, SDL_Color *color) {
    char text[16];
    unsigned number;
    if (!json_text(value, text, sizeof(text)) || strlen(text) != 7 || sscanf(text, "#%6x", &number) != 1) return false;
    *color = (SDL_Color){(Uint8)(number >> 16), (Uint8)(number >> 8 & 255), (Uint8)(number & 255), 245};
    return true;
}

/*
 * Logos. They are part of app.json, as a small QOI picture in Base64, so they are there before the app is
 * installed and without a connection. A logo is decoded once and stays until the end.
 */
static struct {
    uint64_t key;
    SDL_Surface *surface;
    SDL_Texture *texture; /* Belongs to the interface. */
} app_logos[APP_LOGOS];
static int app_logo_count;
static SDL_SpinLock app_logo_lock;

/* Every read is checked, because this comes from outside. */
static SDL_Surface *logo_unpack(const unsigned char *data, size_t length) {
    if (length < 22 || memcmp(data, "qoif", 4) != 0 || data[4] || data[5] || data[8] || data[9]) return NULL;
    int width = data[6] << 8 | data[7], height = data[10] << 8 | data[11], run = 0;
    if (width < 1 || height < 1 || width > APP_LOGO || height > APP_LOGO) return NULL;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return NULL;
    Uint8 table[64][4] = {{0}}, color[4] = {0, 0, 0, 255};
    size_t at = 14;
    for (int i = 0; i < width * height; ++i) {
        if (run) --run;
        else {
            Uint8 code = at < length ? data[at++] : 0xc0;
            size_t more = code == 0xfe ? 3 : code == 0xff ? 4 : code >> 6 == 2 ? 1 : 0;
            if (at + more > length) {
                SDL_FreeSurface(surface);
                return NULL;
            }
            const unsigned char *next = data + at;
            at += more;
            if (code >= 0xfe) memcpy(color, next, more);
            else if (code >> 6 == 0) memcpy(color, table[code], 4);
            else if (code >> 6 == 1) for (int c = 0; c < 3; ++c) color[c] = (Uint8)(color[c] + (code >> (4 - 2 * c) & 3) - 2);
            else if (code >> 6 == 2) {
                int green = (code & 63) - 32;
                color[0] = (Uint8)(color[0] + green - 8 + (next[0] >> 4));
                color[1] = (Uint8)(color[1] + green);
                color[2] = (Uint8)(color[2] + green - 8 + (next[0] & 15));
            } else run = code & 63;
            memcpy(table[(color[0] * 3 + color[1] * 5 + color[2] * 7 + color[3] * 11) % 64], color, 4);
        }
        ((Uint32 *)((Uint8 *)surface->pixels + i / width * surface->pitch))[i % width] =
            (Uint32)color[3] << 24 | (Uint32)color[0] << 16 | (Uint32)color[1] << 8 | color[2];
    }
    return surface;
}

static int app_logo(const char *value) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t length = value && *value == '"' ? strspn(++value, digits) : 0, used = 0;
    if (length < 30 || length > APP_ABOUT) return 0;
    uint64_t key = 14695981039346656037u;
    for (size_t i = 0; i < length; ++i) key = (key ^ (unsigned char)value[i]) * 1099511628211u;
    int found = 0;
    SDL_AtomicLock(&app_logo_lock);
    for (int i = 0; i < app_logo_count && !found; ++i) if (app_logos[i].key == key) found = i + 1;
    if (!found && app_logo_count < APP_LOGOS) {
        unsigned char *data = malloc(length);
        unsigned bits = 0;
        for (size_t i = 0; data && i < length; ++i) {
            bits = bits << 6 | (unsigned)(strchr(digits, value[i]) - digits);
            if (i % 4) data[used++] = (unsigned char)(bits >> (6 - 2 * (i % 4)));
        }
        SDL_Surface *surface = data ? logo_unpack(data, used) : NULL;
        free(data);
        if (surface) {
            app_logos[app_logo_count].key = key;
            app_logos[app_logo_count].surface = surface;
            found = ++app_logo_count;
        }
    }
    SDL_AtomicUnlock(&app_logo_lock);
    return found;
}

/* After the thread has ended, and before the renderer goes. */
static void app_logos_free(void) {
    for (int i = 0; i < app_logo_count; ++i) {
        SDL_FreeSurface(app_logos[i].surface);
        if (app_logos[i].texture) SDL_DestroyTexture(app_logos[i].texture);
    }
    memset(app_logos, 0, sizeof(app_logos));
    app_logo_count = 0;
}

static bool app_read(const char *data, AppFacts *app) {
    static const struct { const char *name; Icon icon; } icons[] = {
        {"radio", ICON_RADIO}, {"film", ICON_FILM}, {"music", ICON_NOTE}, {"tv", ICON_TV}, {"subtitles", ICON_LIST}, {"server", ICON_DISK},
        {"globe", ICON_GLOBE}, {"cast", ICON_CAST}, {"star", ICON_STAR}, {"play", ICON_PLAY}, {"disc", ICON_DISC}, {"game", ICON_GAMEPAD},
    };
    static const struct { const char *name; AppAbility ability; } abilities[] = {
        {"browse", APP_BROWSE}, {"films", APP_FILMS}, {"subtitles", APP_SUBTITLES}, {"check", APP_CHECK}, {"screen", APP_SCREEN}, {"cast", APP_CAST},
        {"history", APP_HISTORY}, {"disc", APP_DISC}, {"games", APP_GAMES}, {"sets", APP_SETS},
    };
    char value[40];
    memset(app, 0, sizeof(*app));
    if (!json_text(json_member(data, "id"), app->id, sizeof(app->id)) || !app_id_valid(app->id) ||
        !json_text(json_member(data, "version"), app->version, sizeof(app->version)) || !(app->number = update_number(app->version)) ||
        !app_text(json_member(data, "name"), app->name, sizeof(app->name))) return false;
    app->format = json_number(json_member(data, "format"));
    app_text(json_member(data, "summary"), app->summary, sizeof(app->summary));
    app_text(json_member(data, "notice"), app->notice, sizeof(app->notice));
    app->icon = ICON_STAR;
    json_text(json_member(data, "icon"), value, sizeof(value));
    for (size_t i = 0; i < sizeof(icons) / sizeof(icons[0]); ++i) if (strcmp(icons[i].name, value) == 0) app->icon = icons[i].icon;
    app->logo = app_logo(json_member(data, "logo"));
    const char *color = json_first(json_member(data, "colors"));
    app->top = (SDL_Color){50, 50, 60, 245};
    app->bottom = (SDL_Color){30, 30, 37, 245};
    if (color && app_color(color, &app->top)) app_color(json_next(color), &app->bottom);
    if (!app->logo) {
        /* Beside the tiles of FOS TV itself a dull plate looks switched off. A logo has the colours that belong to it. */
        app_lively(&app->top, 250);
        app_lively(&app->bottom, 222);
    }
    for (const char *entry = json_first(json_member(data, "abilities")); entry; entry = json_next(entry)) {
        json_text(entry, value, sizeof(value));
        for (size_t i = 0; i < sizeof(abilities) / sizeof(abilities[0]); ++i) if (strcmp(abilities[i].name, value) == 0) app->abilities |= abilities[i].ability;
    }
    for (const char *entry = json_first(json_member(data, "settings")); entry && app->field_count < APP_FIELDS; entry = json_next(entry)) {
        AppField *field = &app->fields[app->field_count];
        memset(field, 0, sizeof(*field));
        if (!json_text(json_member(entry, "id"), field->id, sizeof(field->id)) || strspn(field->id, "abcdefghijklmnopqrstuvwxyz") != strlen(field->id) ||
            !app_text(json_member(entry, "name"), field->name, sizeof(field->name))) continue;
        app_text(json_member(entry, "hint"), field->hint, sizeof(field->hint));
        field->secret = json_true(json_member(entry, "secret"));
        field->required = json_true(json_member(entry, "required"));
        field->limit = json_number(json_member(entry, "limit"));
        if (field->limit < 1 || field->limit > 400) field->limit = 100;
        ++app->field_count;
    }
    return app->format > 0;
}

static const AppFacts *app_find(const AppList *list, const char *id) {
    for (int i = 0; i < list->count; ++i) if (strcmp(list->items[i].id, id) == 0) return &list->items[i];
    return NULL;
}

/* False when this is not a list of apps. Entries that are not understood are left out. */
static bool apps_catalog(const char *data, const char *files, AppList *list) {
    list->count = 0;
    if (!data || !json_skip(data)) return false;
    const char *entries = json_member(data, "apps");
    if (!entries || *entries != '[') return false;
    for (const char *entry = json_first(entries); entry && list->count < APP_LIMIT; entry = json_next(entry)) {
        AppFacts *app = &list->items[list->count];
        if (!app_read(entry, app) || app_find(list, app->id) || !json_text(json_member(entry, "url"), app->url, sizeof(app->url)) ||
            strncmp(app->url, files, strlen(files)) != 0 || strstr(app->url, "..") ||
            !json_text(json_member(entry, "sha256"), app->digest, sizeof(app->digest)) || strlen(app->digest) != 64 || strspn(app->digest, "0123456789abcdef") != 64) continue;
        app->size = json_number(json_member(entry, "size"));
        if (app->size > 0 && app->size <= (long)APP_PACKAGE) ++list->count;
    }
    return true;
}

/* Folders */

/* Delete a folder of a package, or of the data of an app. Links are removed, never followed. */
static void app_erase(const char *path) {
    char inner[PATH_MAX];
    struct dirent *entry;
    struct stat status;
    if (lstat(path, &status) != 0) return;
    DIR *directory = S_ISDIR(status.st_mode) ? opendir(path) : NULL;
    if (!directory) {
        unlink(path);
        return;
    }
    while ((entry = readdir(directory)))
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0 && snprintf(inner, sizeof(inner), "%s/%s", path, entry->d_name) < (int)sizeof(inner)) app_erase(inner);
    closedir(directory);
    rmdir(path);
}

static int app_compare(const void *left, const void *right) {
    return strcmp(((const AppFacts *)left)->id, ((const AppFacts *)right)->id);
}

static bool app_describe(const char *directory, AppFacts *app) {
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/app.json", directory) >= (int)sizeof(path)) return false;
    char *data = live_read(path, APP_ABOUT, NULL);
    bool ok = data && json_skip(data) && app_read(data, app) && app->format <= APPS_FORMAT;
    free(data);
    return ok;
}

static void apps_installed(AppList *list) {
    char root[PATH_MAX - 64], path[PATH_MAX];
    struct dirent *entry;
    list->count = 0;
    DIR *directory = apps_root(root, sizeof(root)) ? opendir(root) : NULL;
    while (directory && (entry = readdir(directory)) && list->count < APP_LIMIT) {
        AppFacts *app = &list->items[list->count];
        if (!app_id_valid(entry->d_name) || snprintf(path, sizeof(path), "%s/%s", root, entry->d_name) >= (int)sizeof(path)) continue;
        if (app_describe(path, app) && strcmp(app->id, entry->d_name) == 0) ++list->count;
    }
    if (directory) closedir(directory);
    qsort(list->items, (size_t)list->count, sizeof(list->items[0]), app_compare);
}

/* What an interrupted installation left. The old version comes back when the new one is not there. */
static void apps_repair(void) {
    char root[PATH_MAX - 64], path[PATH_MAX], place[PATH_MAX];
    struct dirent *entry;
    DIR *directory = apps_root(root, sizeof(root)) ? opendir(root) : NULL;
    while (directory && (entry = readdir(directory))) {
        bool old = strncmp(entry->d_name, ".old-", 5) == 0;
        if ((!old && strncmp(entry->d_name, ".new-", 5) != 0) || !app_id_valid(entry->d_name + 5)) continue;
        snprintf(path, sizeof(path), "%.4000s/%.60s", root, entry->d_name);
        snprintf(place, sizeof(place), "%.4000s/%.60s", root, entry->d_name + 5);
        if (!old || access(place, F_OK) == 0 || rename(path, place) != 0) app_erase(path);
    }
    if (directory) closedir(directory);
}

/* Packages */

static bool app_file(const char *path, const char *data, size_t length, mode_t mode) {
    int file = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, mode);
    if (file < 0) return false;
    size_t done = 0;
    while (done < length) {
        ssize_t count = write(file, data + done, length - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        done += (size_t)count;
    }
    bool ok = done == length && fchmod(file, mode) == 0 && fsync(file) == 0;
    return close(file) == 0 && ok;
}

/* Only plain files with plain names, right in the folder. Anything else makes the package invalid. */
static bool app_unpack(const char *data, size_t length, const char *directory) {
    int members = 0;
    for (size_t at = 0; at + 512 <= length;) {
        const char *head = data + at;
        char name[101] = "", number[13] = "", path[PATH_MAX], *end;
        if (!head[0]) return members > 0;
        memcpy(name, head, 100);
        memcpy(number, head + 124, 12);
        unsigned long long size = strtoull(number, &end, 8);
        if ((*end && *end != ' ') || (head[156] != '0' && head[156]) || head[345] || name[0] == '.' || ++members > APP_MEMBERS ||
            strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") != strlen(name) || size > length - at - 512 ||
            snprintf(path, sizeof(path), "%s/%s", directory, name) >= (int)sizeof(path) ||
            !app_file(path, head + 512, (size_t)size, strcmp(name, "app") == 0 ? 0755 : 0644)) return false;
        at += 512 + ((size_t)size + 511) / 512 * 512;
    }
    return members > 0;
}

/* Unpack beside the old version, check, and change places. */
static bool app_place(const AppFacts *offer, const char *data, size_t length) {
    char root[PATH_MAX - 64], fresh[PATH_MAX], old[PATH_MAX], place[PATH_MAX], program[PATH_MAX + 8];
    static AppFacts app;
    if (!apps_root(root, sizeof(root))) return false;
    snprintf(fresh, sizeof(fresh), "%s/.new-%s", root, offer->id);
    snprintf(old, sizeof(old), "%s/.old-%s", root, offer->id);
    snprintf(place, sizeof(place), "%s/%s", root, offer->id);
    snprintf(program, sizeof(program), "%s/app", fresh);
    app_erase(fresh);
    app_erase(old);
    bool ok = mkdir(fresh, 0755) == 0 && chmod(fresh, 0755) == 0 && app_unpack(data, length, fresh) && app_describe(fresh, &app) &&
              strcmp(app.id, offer->id) == 0 && app.number == offer->number &&
              (app.abilities & (APP_SCREEN | APP_CAST | APP_GAMES) ? snprintf(program, sizeof(program), "%s/system.img", fresh) > 0 && access(program, R_OK) == 0 : access(program, X_OK) == 0);
    if (ok) {
        bool had = rename(place, old) == 0;
        ok = rename(fresh, place) == 0;
        if (!ok && had) rename(old, place);
        int directory = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (directory >= 0) {
            fsync(directory);
            close(directory);
        }
    }
    app_erase(fresh);
    app_erase(old);
    return ok;
}

/* The same file in a folder of this device. Byte for byte, and only what the owner of this system has put there. */
static int store_file(const char *url, size_t limit, struct stat *status) {
    char path[PATH_MAX];
    const char *name = strrchr(url, '/');
    if (!name || snprintf(path, sizeof(path), "%s%s", update_setting("FOS_STORE_DIR", "/var/lib/fos/store"), name) >= (int)sizeof(path)) return -1;
    int source = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (source < 0) return -1;
    if (fstat(source, status) == 0 && S_ISREG(status->st_mode) && status->st_uid == geteuid() && status->st_size > 0 && (size_t)status->st_size <= limit) return source;
    close(source);
    return -1;
}

/* From the web, or from a folder of this device that has the same files. That is for trying apps that are not published. */
static Download store_get(const char *url, size_t limit, int seconds) {
    Download file = request_send("GET", url, NULL, NULL, limit, seconds);
    struct stat status;
    int source = file.status == 200 ? -1 : store_file(url, limit, &status);
    char *data = NULL;
    if (source >= 0 && (data = malloc((size_t)status.st_size + 1))) {
        size_t length = 0;
        ssize_t count;
        while (length < (size_t)status.st_size && (count = read(source, data + length, (size_t)status.st_size - length)) > 0) length += (size_t)count;
        data[length] = '\0';
        free(file.data);
        file.data = data;
        file.length = length;
        file.status = 200;
    }
    if (source >= 0) close(source);
    return file;
}

static InstallState app_install(Apps *apps, const AppFacts *offer) {
    char root[PATH_MAX];
    struct statvfs space;
    if (offer->format > APPS_FORMAT || !apps_root(root, sizeof(root)) || statvfs(root, &space) != 0 ||
        (unsigned long long)space.f_bavail * space.f_frsize < (unsigned long long)offer->size * 2 + (4 << 20)) return INSTALL_FAILED;
    char path[PATH_MAX + 16];
    snprintf(path, sizeof(path), "%s/.download", root);
    unlink(path);
    int file = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file < 0) return INSTALL_FAILED;
    unlink(path); /* It goes away with the last use, whatever happens. */
    SDL_AtomicSet(&apps->received, 0);
    request_received = &apps->received;
    request_file = file;
    Download answer = request_send("GET", offer->url, NULL, NULL, (size_t)offer->size, 3600);
    request_file = -1;
    request_received = NULL;
    free(answer.data);
    struct stat status;
    if (answer.status != 200) {
        close(file);
        file = store_file(offer->url, (size_t)offer->size, &status);
    }
    InstallState state = INSTALL_UNREACHABLE;
    if (file >= 0) {
        state = INSTALL_DAMAGED;
        size_t size = (size_t)offer->size;
        char *data = fstat(file, &status) == 0 && status.st_size == offer->size ? mmap(NULL, size, PROT_READ, MAP_PRIVATE, file, 0) : MAP_FAILED;
        if (data != MAP_FAILED) {
            if (update_digest(data, size, offer->digest)) state = app_place(offer, data, size) ? INSTALL_DONE : INSTALL_FAILED;
            munmap(data, size);
        }
        close(file);
    }
    fprintf(stderr, "FOS_APP_INSTALL id=%s version=%s result=%d\n", offer->id, offer->version, state);
    return state;
}

/* The thread */

static bool apps_store_path(char *path, size_t size) {
    return live_cache(path, size - 16, "store") && strcat(path, "/catalog") != NULL;
}

static void apps_offer(Apps *apps, const char *data, StoreState state) {
    static AppList list;
    bool ok = apps_catalog(data, update_setting("FOS_APPS_FILES", APPS_FILES), &list);
    SDL_LockMutex(apps->mutex);
    if (ok) apps->offered = list;
    apps->store = ok ? state : STORE_UNREACHABLE;
    SDL_UnlockMutex(apps->mutex);
}

static int apps_thread(void *context) {
    Apps *apps = context;
    static AppList list;
    static AppFacts offer;
    char path[PATH_MAX];
    bool kept = apps_store_path(path, sizeof(path));
    apps_repair();
    apps->reload = true;
    SDL_LockMutex(apps->mutex);
    while (!SDL_AtomicGet(&apps->stopping)) {
        if (apps->reload) {
            /* At the start, and for another language. The list of the last time serves until the store is opened. */
            apps->reload = false;
            StoreState store = apps->store;
            SDL_UnlockMutex(apps->mutex);
            apps_installed(&list);
            char *data = kept ? live_read(path, 4 << 20, NULL) : NULL;
            if (data) apps_offer(apps, data, store);
            free(data);
            SDL_LockMutex(apps->mutex);
            apps->installed = list;
            if (store == STORE_NONE || store == STORE_READING) apps->store = store;
        } else if (apps->look) {
            apps->look = false;
            apps->store = STORE_READING;
            SDL_UnlockMutex(apps->mutex);
            SDL_AtomicAdd(&apps->version, 1);
            Download answer = store_get(update_setting("FOS_APPS_URL", APPS_SOURCE), 4 << 20, 20);
            apps_offer(apps, answer.status == 200 ? answer.data : NULL, STORE_READY);
            SDL_LockMutex(apps->mutex);
            if (apps->store == STORE_READY) {
                apps->looked_at = SDL_GetTicks64();
                if (kept) live_write(path, answer.data, answer.length);
            }
            free(answer.data);
        } else if (apps->wanted_count) {
            offer = apps->wanted[0];
            memmove(apps->wanted, apps->wanted + 1, (size_t)--apps->wanted_count * sizeof(apps->wanted[0]));
            strcpy(apps->installing, offer.id);
            apps->installing_size = offer.size;
            SDL_UnlockMutex(apps->mutex);
            SDL_AtomicAdd(&apps->version, 1);
            InstallState state = app_install(apps, &offer);
            apps_installed(&list);
            SDL_LockMutex(apps->mutex);
            apps->installed = list;
            apps->installing[0] = '\0';
            strcpy(apps->finished, offer.id);
            apps->result = state;
        } else if (apps->check_count) {
            AppHandle app = apps->checks[0];
            memmove(apps->checks, apps->checks + 1, (size_t)--apps->check_count * sizeof(apps->checks[0]));
            SDL_UnlockMutex(apps->mutex);
            Download answer = app_run(&app, "check", "", 40, &apps->stopping, 0);
            AppError error = app_error(&answer);
            free(answer.data);
            SDL_LockMutex(apps->mutex);
            strcpy(apps->checked, app.id);
            apps->check_result = error == APP_FINE ? STATE_WORKS : error == APP_REFUSED ? STATE_REFUSED : error == APP_INACTIVE ? STATE_INACTIVE : STATE_UNREACHABLE;
        } else {
            SDL_CondWait(apps->condition, apps->mutex);
            continue;
        }
        SDL_AtomicAdd(&apps->version, 1);
        /* The interface takes over one result before the next one. */
        while ((apps->finished[0] || apps->checked[0]) && !SDL_AtomicGet(&apps->stopping)) SDL_CondWaitTimeout(apps->condition, apps->mutex, 1000);
    }
    SDL_UnlockMutex(apps->mutex);
    return 0;
}

static bool apps_start(Apps *apps) {
    apps->mutex = SDL_CreateMutex();
    apps->condition = SDL_CreateCond();
    if (apps->mutex && apps->condition) apps->thread = SDL_CreateThread(apps_thread, "fos-apps", apps);
    return apps->thread != NULL;
}

static void apps_stop(Apps *apps) {
    if (apps->thread) {
        SDL_LockMutex(apps->mutex);
        SDL_AtomicSet(&apps->stopping, 1);
        SDL_CondBroadcast(apps->condition);
        SDL_UnlockMutex(apps->mutex);
        SDL_WaitThread(apps->thread, NULL);
    }
    if (apps->condition) SDL_DestroyCond(apps->condition);
    if (apps->mutex) SDL_DestroyMutex(apps->mutex);
    memset(apps, 0, sizeof(*apps));
}

/* Read the list of the store, unless that was done a moment ago. */
static void apps_look(Apps *apps, bool again) {
    if (!apps->thread) return;
    SDL_LockMutex(apps->mutex);
    if (again || apps->store != STORE_READY || SDL_GetTicks64() - apps->looked_at > APPS_AGE) apps->look = true;
    SDL_CondBroadcast(apps->condition);
    SDL_UnlockMutex(apps->mutex);
}

static void apps_reload(Apps *apps) {
    if (!apps->thread) return;
    SDL_LockMutex(apps->mutex);
    apps->reload = true;
    SDL_CondBroadcast(apps->condition);
    SDL_UnlockMutex(apps->mutex);
}

static void apps_want(Apps *apps, const AppFacts *offer) {
    if (!apps->thread) return;
    SDL_LockMutex(apps->mutex);
    bool known = strcmp(apps->installing, offer->id) == 0;
    for (int i = 0; i < apps->wanted_count; ++i) known = known || strcmp(apps->wanted[i].id, offer->id) == 0;
    if (!known && apps->wanted_count < APP_LIMIT) apps->wanted[apps->wanted_count++] = *offer;
    SDL_CondBroadcast(apps->condition);
    SDL_UnlockMutex(apps->mutex);
}

static bool apps_check(Apps *apps, const AppHandle *app) {
    if (!apps->thread || !app->id[0]) return false;
    SDL_LockMutex(apps->mutex);
    int slot = 0;
    while (slot < apps->check_count && strcmp(apps->checks[slot].id, app->id) != 0) ++slot;
    if (slot < APP_LIMIT) {
        apps->checks[slot] = *app;
        if (slot == apps->check_count) ++apps->check_count;
    }
    SDL_CondBroadcast(apps->condition);
    SDL_UnlockMutex(apps->mutex);
    return slot < APP_LIMIT;
}

/* Take the app off the disk, with everything it has kept. */
static void apps_remove(Apps *apps, const char *id) {
    char root[PATH_MAX - 64], path[PATH_MAX];
    if (!app_id_valid(id) || !apps_root(root, sizeof(root))) return;
    if (apps->mutex) SDL_LockMutex(apps->mutex);
    snprintf(path, sizeof(path), "%s/%s", root, id);
    app_erase(path);
    snprintf(path, sizeof(path), "%s/.data/%s", root, id);
    app_erase(path);
    apps_installed(&apps->installed);
    if (apps->mutex) SDL_UnlockMutex(apps->mutex);
    SDL_AtomicAdd(&apps->version, 1);
}

#endif
