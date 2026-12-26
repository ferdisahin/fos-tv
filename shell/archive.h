#ifndef FOS_ARCHIVE_H
#define FOS_ARCHIVE_H

#include "film_names.h"
#include "photos.h"
#include "live.h"
#include "app_run.h"
#include <sys/statvfs.h>

/*
 * The film archive. One thread scans the media directory, groups files into films and
 * series, and looks for their details: first in files beside the video, then on the web.
 * Another thread prepares the pictures that the interface asks for.
 */

#define ARCHIVE_FILES 8000
#define ARCHIVE_EPISODES 1200
#define ARCHIVE_PATIENCE 60000 /* How long the start waits for folders on the network, in ms. */
#define ARCHIVE_WEB_PAUSE 1500
#define ARCHIVE_WEB_AGE (7 * 86400)
#define PICTURE_QUEUE 24
#define FRAME_CACHE 160
#define POSTER_CACHE 240
#define SCENE_CACHE 36
#define FACE_CACHE 300
#define THUMB_CACHE 700
#define COVER_CACHE 200

typedef enum { WORK_FILM, WORK_SERIES, WORK_VIDEO } WorkKind;

typedef struct {
    const char *path;
    const char *title;    /* For an episode the name, which may be empty. */
    const char *overview;
    uint64_t key;
    long long modified;
    int work;
    int season;
    int episode;
} ArchiveFile;

typedef struct {
    uint64_t key;
    const char *name;
    const char *other; /* The name under which the details were found. */
    const char *overview;
    const char *genres;
    const char *source;
    const char *poster; /* A path or an address, or empty. */
    const char *backdrop; /* The address of a wide picture, or empty. */
    const char *director; /* Or who created the series. */
    const char *cast; /* "name|address|name|address|…" */
    const char *set_name; /* The films that belong together, or empty. */
    const char *set_poster;
    uint64_t set; /* The same for all films of the set, or 0. */
    char rating[8];
    int tmdb;
    WorkKind kind;
    int year;
    int first;
    int count;
    long long modified;
    uint64_t stamp;
    bool looked;
    bool named; /* The viewer corrected the name. */
} Work;

typedef struct ArchiveText {
    struct ArchiveText *next;
    size_t used;
    size_t size;
    char data[];
} ArchiveText;

typedef struct {
    ArchiveFile *files;
    Work *works;
    int file_count;
    int work_count;
    ArchiveText *text;
} Archive;

typedef struct {
    char *path;
    uint64_t key;
    uint64_t work;
    long long modified;
    FilmName name;
} ScanFile;

typedef struct {
    int season;
    int episode;
    char name[160];
    char overview[600];
} EpisodeInfo;

typedef struct {
    uint64_t stamp;
    bool web;
    bool dated;  /* Looked up by a version that found less. */
    char language[4]; /* Of the summary that was looked for. */
    bool found;
    long long when;
    int year;
    char other[160];
    char overview[1600];
    char genres[96];
    char source[48];
    char poster[1024];
    char backdrop[300];
    char director[120];
    char cast[2400];
    char rating[8];
    int tmdb; /* Number of the work for the film app, -1 when it does not know it, 0 when not asked. */
    int set; /* Number of the set of films there, -1 for none, 0 when not asked. */
    char set_name[120];
    char set_poster[300];
    EpisodeInfo *episodes;
    int episode_count;
    /* While looking up only: */
    bool beside; /* The viewer keeps an own .nfo file beside the video. */
    bool kept;   /* Read back from the hidden file of an earlier lookup. */
} WorkInfo;

typedef struct {
    uint64_t key;
    int kind;
    char source[PATH_MAX];
} PictureRequest;

typedef struct {
    uint64_t key;
    int kind;
    SDL_Surface *surface;
    PictureHeader header;
} PictureResult;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *condition;
    SDL_Thread *threads[3];
    SDL_atomic_t stopping;
    SDL_atomic_t paused;
    SDL_atomic_t version;
    SDL_atomic_t working;
    SDL_atomic_t rescan;
    SDL_atomic_t online;  /* Counts how often the network came back. */
    SDL_atomic_t waiting; /* Some files are only remembered, their folder is not connected yet. */
    SDL_atomic_t arrived; /* Counts how often such folders came or were given up. */
    int web_status; /* Of the last lookup, for the log. */
    int web_refused; /* Lookups refused in a row. */
    Uint64 web_next;
    SDL_atomic_t web;
    SDL_atomic_t music_web, music_faces; /* The same for music, and whether photos of artists are wanted. */
    AppHandle app;           /* The app that knows films, such as TMDB. */
    bool app_sets;           /* It also knows which films belong together. */
    SDL_atomic_t app_on;     /* 0, 1, or 2 when it knows that. */
    SDL_atomic_t app_refused; /* The service did not accept the key. */
    uint64_t repainted[PICTURE_QUEUE]; /* Works with a new poster. */
    int repainted_count;
    Archive *ready; /* The newest archive, until the interface takes it. */
    Gallery *photos; /* The same for the photos. */
    SDL_atomic_t helper;
    PictureRequest wanted[PICTURE_QUEUE];
    int wanted_count;
    PictureResult results[PICTURE_QUEUE];
    int result_count;
    struct Music *music; /* See music.h. */
} Films;

static const char *archive_keep(Archive *archive, const char *value) {
    size_t length = strlen(value) + 1;
    if (length == 1) return "";
    if (!archive->text || archive->text->size - archive->text->used < length) {
        size_t size = length > 65536 ? length : 65536;
        ArchiveText *block = malloc(sizeof(*block) + size);
        if (!block) return "";
        *block = (ArchiveText){archive->text, 0, size};
        archive->text = block;
    }
    char *kept = archive->text->data + archive->text->used;
    memcpy(kept, value, length);
    archive->text->used += length;
    return kept;
}

static void archive_free(Archive *archive) {
    if (!archive) return;
    for (ArchiveText *block = archive->text, *next; block; block = next) {
        next = block->next;
        free(block);
    }
    free(archive->files);
    free(archive->works);
    free(archive);
}

#include "music.h"

/* Names corrected by the viewer, as "key<TAB>name (year)" lines beside the settings. */

static bool names_path(char *path, size_t size) {
    char directory[PATH_MAX - 16];
    return settings_directory(directory, sizeof(directory), true) && snprintf(path, size, "%s/film_names", directory) < (int)size;
}

static bool names_find(const char *data, uint64_t key, char *name, size_t size) {
    char wanted[24];
    snprintf(wanted, sizeof(wanted), "%016llx\t", (unsigned long long)key);
    const char *at = data ? strstr(data, wanted) : NULL;
    if (!at) return false;
    at += strlen(wanted);
    snprintf(name, size, "%.*s", (int)strcspn(at, "\r\n"), at);
    return name[0] != '\0';
}

static bool names_save(uint64_t key, const char *name) {
    char path[PATH_MAX], own[24];
    size_t length = 0, used = 0;
    if (!names_path(path, sizeof(path))) return false;
    char *old = live_read(path, 4 << 20, &length), *text = malloc(length + strlen(name) + 32);
    if (!text) {
        free(old);
        return false;
    }
    snprintf(own, sizeof(own), "%016llx\t", (unsigned long long)key);
    for (char *line = old; line && *line;) {
        size_t width = strcspn(line, "\n");
        width += line[width] == '\n';
        if (strncmp(line, own, strlen(own)) != 0) {
            memcpy(text + used, line, width);
            used += width;
        }
        line += width;
    }
    used += (size_t)sprintf(text + used, "%s%s\n", own, name);
    bool ok = live_write(path, text, used);
    free(old);
    free(text);
    return ok;
}

/* Details of one work, stored as "field<TAB>value" lines in the cache. */

static bool info_path(char *path, size_t size, uint64_t key) {
    char directory[PATH_MAX - 32];
    return live_cache(directory, sizeof(directory), "works") && snprintf(path, size, "%s/%016llx", directory, (unsigned long long)key) < (int)size;
}

static void info_free(WorkInfo *info) {
    free(info->episodes);
    memset(info, 0, sizeof(*info));
}

static EpisodeInfo *info_episode(WorkInfo *info, int season, int episode) {
    if (info->episode_count >= ARCHIVE_EPISODES) return NULL;
    if (info->episode_count % 64 == 0) {
        EpisodeInfo *grown = realloc(info->episodes, sizeof(*grown) * (size_t)(info->episode_count + 64));
        if (!grown) return NULL;
        info->episodes = grown;
    }
    EpisodeInfo *item = &info->episodes[info->episode_count++];
    memset(item, 0, sizeof(*item));
    item->season = season;
    item->episode = episode;
    return item;
}

static bool info_load(uint64_t key, WorkInfo *info) {
    char path[PATH_MAX];
    size_t length;
    memset(info, 0, sizeof(*info));
    char *data = info_path(path, sizeof(path), key) ? live_read(path, 4 << 20, &length) : NULL, *state = NULL;
    if (!data) return false;
    for (char *line = strtok_r(data, "\n", &state); line; line = strtok_r(NULL, "\n", &state)) {
        char *value = strchr(line, '\t');
        if (!value) continue;
        *value++ = '\0';
#define FIELD(name, target) else if (strcmp(line, name) == 0) snprintf(target, sizeof(target), "%s", value)
        if (strcmp(line, "stamp") == 0) info->stamp = strtoull(value, NULL, 16);
        else if (strcmp(line, "web") == 0) {
            info->web = *value != '0';
            info->dated = *value == '1';
        }
        else if (strcmp(line, "found") == 0) info->found = *value == '1';
        else if (strcmp(line, "when") == 0) info->when = atoll(value);
        else if (strcmp(line, "year") == 0) info->year = atoi(value);
        else if (strcmp(line, "tmdb") == 0) info->tmdb = atoi(value);
        else if (strcmp(line, "set") == 0) info->set = atoi(value);
        FIELD("setname", info->set_name);
        FIELD("setposter", info->set_poster);
        FIELD("language", info->language);
        FIELD("other", info->other);
        FIELD("overview", info->overview);
        FIELD("genres", info->genres);
        FIELD("source", info->source);
        FIELD("poster", info->poster);
        FIELD("rating", info->rating);
        FIELD("backdrop", info->backdrop);
        FIELD("director", info->director);
        FIELD("cast", info->cast);
#undef FIELD
        else if (strcmp(line, "episode") == 0) {
            int season, episode, used = 0;
            if (sscanf(value, "%d %d %n", &season, &episode, &used) < 2) continue;
            EpisodeInfo *item = info_episode(info, season, episode);
            char *overview = strchr(value + used, '\t');
            if (!item) continue;
            if (overview) *overview++ = '\0';
            snprintf(item->name, sizeof(item->name), "%s", value + used);
            snprintf(item->overview, sizeof(item->overview), "%s", overview ? overview : "");
        }
    }
    free(data);
    if (!info->language[0]) strcpy(info->language, "tr"); /* From before there were others. */
    return true;
}

static bool info_save(uint64_t key, const WorkInfo *info) {
    char path[PATH_MAX];
    size_t size = 8192 + (size_t)info->episode_count * 800, used = 0;
    char *text = malloc(size);
    if (!text || !info_path(path, sizeof(path), key)) {
        free(text);
        return false;
    }
    used += (size_t)snprintf(text, size, "stamp\t%016llx\nweb\t%d\nfound\t%d\nwhen\t%lld\nlanguage\t%s\nyear\t%d\nother\t%s\noverview\t%s\ngenres\t%s\nsource\t%s\nposter\t%s\nrating\t%s\ntmdb\t%d\nbackdrop\t%s\ndirector\t%s\ncast\t%s\nset\t%d\nsetname\t%s\nsetposter\t%s\n",
        (unsigned long long)info->stamp, info->web ? 2 : 0, info->found, info->when, info->language, info->year, info->other, info->overview,
        info->genres, info->source, info->poster, info->rating, info->tmdb, info->backdrop, info->director, info->cast,
        info->set, info->set_name, info->set_poster);
    for (int i = 0; i < info->episode_count && used < size; ++i)
        used += (size_t)snprintf(text + used, size - used, "episode\t%d %d %s\t%s\n", info->episodes[i].season, info->episodes[i].episode,
                                 info->episodes[i].name, info->episodes[i].overview);
    bool ok = used < size && live_write(path, text, used);
    free(text);
    return ok;
}

/* Scanning */

typedef struct {
    ScanFile *files;
    int count;
    int capacity;
    int visited;
    char root[PATH_MAX];
    Gallery photos;
    Gallery music; /* The files, with nothing in it but them. */
} Scan;

static void scan_free(Scan *scan) {
    for (int i = 0; i < scan->count; ++i) free(scan->files[i].path);
    free(scan->files);
    gallery_free(&scan->photos);
    gallery_free(&scan->music);
    memset(scan, 0, sizeof(*scan));
}

static bool scan_add(Scan *scan, const char *path, long long modified, uint64_t key) {
    if (scan->count == scan->capacity) {
        int capacity = scan->capacity ? scan->capacity * 2 : 128;
        ScanFile *grown = realloc(scan->files, sizeof(*grown) * (size_t)capacity);
        if (!grown) return false;
        scan->files = grown;
        scan->capacity = capacity;
    }
    ScanFile *file = &scan->files[scan->count];
    memset(file, 0, sizeof(*file));
    file->path = strdup(path);
    if (!file->path) return false;
    file->modified = modified;
    file->key = key;
    name_from_path(path, scan->root, &file->name);
    char folded[200], identity[240];
    text_fold(file->name.name, folded, sizeof(folded));
    if (file->name.episode) snprintf(identity, sizeof(identity), "series/%s", folded);
    else if (file->name.release) snprintf(identity, sizeof(identity), "film/%s/%d", folded, file->name.year);
    else snprintf(identity, sizeof(identity), "video/%016llx", (unsigned long long)file->key);
    file->work = live_hash(identity);
    ++scan->count;
    return true;
}

static void scan_walk(Films *films, Scan *scan, const char *path, int depth) {
    DIR *directory = opendir(path);
    struct dirent *entry;
    int first_file = scan->count, first_photo = scan->photos.count, own_files = 0, own_photos = 0;
    if (!directory) return;
    while (!SDL_AtomicGet(&films->stopping) && scan->visited < 100000 && scan->count < ARCHIVE_FILES && (entry = readdir(directory))) {
        if (entry->d_name[0] == '.') continue;
        ++scan->visited;
        char child[PATH_MAX];
        struct stat status;
        if (snprintf(child, sizeof(child), "%s/%s", path, entry->d_name) >= (int)sizeof(child) || strpbrk(entry->d_name, "\t\r\n")) continue;
        bool video = library_matches(entry->d_name, LIBRARY_VIDEO);
        bool photo = !video && photo_file(entry->d_name) && !photo_artwork(entry->d_name);
        bool music = !video && !photo && music_file(entry->d_name);
        if (entry->d_type == DT_REG && !video && !photo && !music) continue;
        if (lstat(child, &status) != 0) continue;
        if (S_ISDIR(status.st_mode)) {
            if (depth < 7 && !folder_ignored(entry->d_name)) scan_walk(films, scan, child, depth + 1);
            continue;
        }
        if (S_ISREG(status.st_mode) && photo && status.st_size >= PHOTO_SMALLEST)
            own_photos += gallery_add(&scan->photos, child, (long long)status.st_mtime, catalog_key(child, (unsigned long long)status.st_size));
        if (S_ISREG(status.st_mode) && music) gallery_add(&scan->music, child, (long long)status.st_mtime, catalog_key(child, (unsigned long long)status.st_size));
        if (!S_ISREG(status.st_mode) || !video || strncasecmp(entry->d_name, "sample", 6) == 0) continue;
        if (!scan_add(scan, child, (long long)status.st_mtime, catalog_key(child, (unsigned long long)status.st_size))) break;
        ++own_files;
    }
    closedir(directory);
    /*
     * "Film.jpg" beside "Film.mkv" is its poster. An iPhone puts "IMG_1.MOV" beside "IMG_1.HEIC" for the
     * seconds around a photo, and there the photo is what counts. Files of folders in between are left alone.
     */
    for (int i = first_photo; own_files && own_photos && i < scan->photos.count; ++i) {
        Photo *photo = &scan->photos.photos[i];
        if ((size_t)photo_folder(photo->path) != strlen(path)) continue;
        size_t stem = (size_t)(strrchr(photo->path, '.') - photo->path);
        for (int j = first_file; j < scan->count && !photo->artwork; ++j) {
            if (strncmp(scan->files[j].path, photo->path, stem) != 0 || strrchr(scan->files[j].path, '.') != scan->files[j].path + stem) continue;
            if (!photo_apple(photo->path)) photo->artwork = true;
            else if (strcasecmp(scan->files[j].path + stem, ".mov") == 0) {
                free(scan->files[j].path);
                memmove(&scan->files[j], &scan->files[j + 1], (size_t)(scan->count - j - 1) * sizeof(*scan->files));
                --scan->count;
                break;
            }
        }
    }
}

static int scan_compare(const void *left, const void *right) {
    const ScanFile *a = left, *b = right;
    if (a->work != b->work) return a->work < b->work ? -1 : 1;
    if (a->name.season != b->name.season) return a->name.season - b->name.season;
    if (a->name.episode != b->name.episode) return a->name.episode - b->name.episode;
    return strcasecmp(a->path, b->path);
}

/*
 * The files of the last scan, one "time<TAB>key<TAB>path" line each. The next start shows them at once,
 * while the folders on the network are still being connected.
 */
static bool scan_memory(char *path, size_t size) {
    char directory[PATH_MAX - 16];
    return live_cache(directory, sizeof(directory), "library") && snprintf(path, size, "%s/files", directory) < (int)size;
}

static void scan_remember(const Scan *scan) {
    char path[PATH_MAX];
    size_t size = 1, used = 0;
    for (int i = 0; i < scan->count; ++i) size += strlen(scan->files[i].path) + 48;
    char *text = malloc(size);
    for (int i = 0; text && i < scan->count; ++i)
        used += (size_t)snprintf(text + used, size - used, "%lld\t%016llx\t%s\n", scan->files[i].modified, (unsigned long long)scan->files[i].key, scan->files[i].path);
    if (text && scan_memory(path, sizeof(path))) live_write(path, text, used);
    free(text);
}

static void scan_recall(Scan *scan) {
    char path[PATH_MAX];
    size_t length, base = strlen(scan->root);
    char *text = scan_memory(path, sizeof(path)) ? live_read(path, 16 << 20, &length) : NULL;
    for (char *line = text, *next; line && *line && scan->count < ARCHIVE_FILES; line = next) {
        next = line + strcspn(line, "\n");
        if (*next) *next++ = '\0';
        char *end;
        long long modified = strtoll(line, &end, 10);
        if (*end != '\t') continue;
        unsigned long long key = strtoull(end + 1, &end, 16);
        if (*end != '\t') continue;
        ++end;
        if (strncmp(end, scan->root, base) != 0 || end[base] != '/' || strstr(end, "/../")) continue;
        if (!scan_add(scan, end, modified, key)) break;
    }
    free(text);
    if (scan->count) qsort(scan->files, (size_t)scan->count, sizeof(*scan->files), scan_compare);
}

/* True when the network folder or USB drive of a file is not there yet: "<root>/<kind>/<name>" is missing or empty. */
static bool scan_place_missing(const char *root, const char *path) {
    static const char *kinds[] = {LIBRARY_SHARES "/", "USB/"};
    char place[PATH_MAX];
    const char *inside = path + strlen(root) + 1, *end = NULL;
    for (int i = 0; i < 2; ++i) if (strncmp(inside, kinds[i], strlen(kinds[i])) == 0) end = strchr(inside + strlen(kinds[i]), '/');
    if (!end || end - path >= (long)sizeof(place)) return false;
    snprintf(place, sizeof(place), "%.*s", (int)(end - path), path);
    DIR *directory = opendir(place);
    if (!directory) return true;
    bool empty = true;
    for (struct dirent *entry; empty && (entry = readdir(directory));) empty = strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0;
    closedir(directory);
    return empty;
}

/* Adds the remembered files whose place is not there yet. Returns how many there are. */
static int scan_expect(Scan *scan, const Scan *memory) {
    int added = 0;
    char last[PATH_MAX] = "";
    bool missing = false;
    for (int i = 0; i < memory->count && scan->count < ARCHIVE_FILES; ++i) {
        const ScanFile *file = &memory->files[i];
        /* Files of one folder have the same answer. */
        size_t folder = (size_t)(strrchr(file->path, '/') - file->path);
        if (strncmp(last, file->path, folder) != 0 || last[folder]) {
            missing = scan_place_missing(scan->root, file->path);
            snprintf(last, sizeof(last), "%.*s", (int)folder, file->path);
        }
        if (missing && scan_add(scan, file->path, file->modified, file->key)) ++added;
    }
    return added;
}

/* The number of a set from the app counts, or else the name that the viewer gave it. */
static uint64_t info_set(const WorkInfo *info) {
    char folded[160], identity[180];
    if (!info->set_name[0]) return 0;
    text_fold(info->set_name, folded, sizeof(folded));
    if (info->set > 0) snprintf(identity, sizeof(identity), "set/%d", info->set);
    else snprintf(identity, sizeof(identity), "set/%s", folded);
    return live_hash(identity);
}

static Archive *archive_build(const Scan *scan) {
    Archive *archive = calloc(1, sizeof(*archive));
    if (!archive) return NULL;
    archive->files = calloc((size_t)scan->count + 1, sizeof(*archive->files));
    archive->works = calloc((size_t)scan->count + 1, sizeof(*archive->works));
    if (!archive->files || !archive->works) {
        archive_free(archive);
        return NULL;
    }
    char path[PATH_MAX], name[200];
    size_t length;
    char *names = names_path(path, sizeof(path)) ? live_read(path, 4 << 20, &length) : NULL;
    WorkInfo info = {0};
    for (int i = 0; i < scan->count; ++i) {
        const ScanFile *file = &scan->files[i];
        Work *work = archive->work_count ? &archive->works[archive->work_count - 1] : NULL;
        if (!work || work->key != file->work) {
            info_free(&info);
            bool looked = info_load(file->work, &info);
            work = &archive->works[archive->work_count++];
            work->looked = looked;
            work->key = file->work;
            work->first = i;
            work->kind = file->name.episode ? WORK_SERIES : file->name.release || info.found ? WORK_FILM : WORK_VIDEO;
            work->year = file->name.year ? file->name.year : info.year;
            if (names_find(names, work->key, name, sizeof(name))) {
                FilmName typed;
                work->named = true;
                name_parse(name, true, &typed);
                if (typed.year) work->year = typed.year;
                if (work->kind == WORK_VIDEO) work->kind = WORK_FILM;
                work->name = archive_keep(archive, typed.name[0] ? typed.name : name);
            } else work->name = archive_keep(archive, file->name.name);
            work->other = archive_keep(archive, info.other);
            work->overview = archive_keep(archive, info.overview);
            work->genres = archive_keep(archive, info.genres);
            work->source = archive_keep(archive, info.source);
            work->poster = archive_keep(archive, info.poster);
            work->backdrop = archive_keep(archive, info.backdrop);
            work->director = archive_keep(archive, info.director);
            work->cast = archive_keep(archive, info.cast);
            work->set = work->kind == WORK_FILM ? info_set(&info) : 0;
            work->set_name = archive_keep(archive, info.set_name);
            work->set_poster = archive_keep(archive, info.set_poster);
            memcpy(work->rating, info.rating, sizeof(work->rating));
            work->tmdb = info.tmdb > 0 ? info.tmdb : 0;
            work->stamp = 1469598103934665603ull;
        }
        work->stamp = (work->stamp ^ file->key) * 1099511628211ull;
        if (file->modified > work->modified) work->modified = file->modified;
        if (!work->year && file->name.year) work->year = file->name.year;
        ++work->count;
        ArchiveFile *item = &archive->files[i];
        *item = (ArchiveFile){archive_keep(archive, file->path), "", "", file->key, file->modified, archive->work_count - 1,
                              file->name.season, file->name.episode};
        if (file->name.episode) {
            item->title = archive_keep(archive, file->name.episode_name);
            for (int e = 0; e < info.episode_count; ++e)
                if (info.episodes[e].season == item->season && info.episodes[e].episode == item->episode) {
                    if (info.episodes[e].name[0]) item->title = archive_keep(archive, info.episodes[e].name);
                    item->overview = archive_keep(archive, info.episodes[e].overview);
                    break;
                }
        } else {
            catalog_title(name, sizeof(name), strrchr(file->path, '/') + 1);
            item->title = archive_keep(archive, name);
        }
    }
    archive->file_count = scan->count;
    info_free(&info);
    free(names);
    return archive;
}

/* Details from files beside the video */

static bool local_file(char *path, size_t size, const char *directory, const char *name) {
    struct stat status;
    return snprintf(path, size, "%s/%s", directory, name) < (int)size && stat(path, &status) == 0 && S_ISREG(status.st_mode) && status.st_size > 0;
}

/* True when a directory holds one work only, so that "poster.jpg" there belongs to it. */
static bool local_alone(const Archive *archive, int work, const char *directory) {
    size_t length = strlen(directory);
    for (int i = 0; i < archive->file_count; ++i)
        if (archive->files[i].work != work && strncmp(archive->files[i].path, directory, length) == 0 && archive->files[i].path[length] == '/') return false;
    return true;
}

/* Hidden files for the details of a work. False when no folder belongs to it alone. */
static bool kept_paths(const Archive *archive, int index, const char *root, char *nfo, char *poster) {
    const Work *work = &archive->works[index];
    char directory[PATH_MAX];
    snprintf(directory, sizeof(directory), "%s", archive->files[work->first].path);
    char *slash = strrchr(directory, '/');
    if (!slash) return false;
    *slash = '\0';
    if (work->kind != WORK_SERIES) {
        char base[256];
        snprintf(base, sizeof(base), "%.255s", slash + 1);
        char *extension = strrchr(base, '.');
        if (extension) *extension = '\0';
        if (strlen(base) > 235) return false;
        return snprintf(nfo, PATH_MAX, "%s/.%s.nfo", directory, base) < PATH_MAX && snprintf(poster, PATH_MAX, "%s/.%s-poster.jpg", directory, base) < PATH_MAX;
    }
    /* The topmost folder that holds this series only, so above its seasons. */
    bool found = false;
    for (int level = 0; level < 2 && strcmp(directory, root) != 0 && local_alone(archive, index, directory); ++level) {
        found = snprintf(nfo, PATH_MAX, "%s/.tvshow.nfo", directory) < PATH_MAX && snprintf(poster, PATH_MAX, "%s/.poster.jpg", directory) < PATH_MAX;
        slash = strrchr(directory, '/');
        if (!slash) break;
        *slash = '\0';
    }
    return found;
}

static bool nfo_read(const char *path, const Work *work, WorkInfo *info) {
    size_t length;
    char text[1600], wanted[260];
    char *data = live_read(path, 4 << 20, &length);
    if (data) data = live_utf8(data, length);
    if (!data) return false;
    char *episode = strstr(data, "<episodedetails>");
    if (episode) *episode++ = '\0';
    /* An earlier lookup under another name is no longer of use. */
    snprintf(wanted, sizeof(wanted), "%s/%d", work->name, work->year);
    if (work->named && xml_text(data, "fosname", text, sizeof(text)) && strcmp(text, wanted) != 0) {
        free(data);
        return false;
    }
    xml_text(data, "title", info->other, sizeof(info->other));
    if (xml_text(data, "plot", info->overview, sizeof(info->overview)) || xml_text(data, "outline", info->overview, sizeof(info->overview))) info->found = true;
    if (xml_text(data, "year", text, sizeof(text))) info->year = atoi(text);
    if (xml_text(data, "rating", text, sizeof(text)) && atof(text) > 0 && atof(text) <= 10) snprintf(info->rating, sizeof(info->rating), "%.1f", atof(text));
    xml_text(data, "fossource", info->source, sizeof(info->source));
    if (xml_text(data, "fosbackdrop", text, sizeof(info->backdrop)) && live_web(text)) strcpy(info->backdrop, text);
    xml_text(data, "fosdirector", info->director, sizeof(info->director));
    xml_text(data, "foscast", info->cast, sizeof(info->cast));
    if (xml_text(data, "fostmdb", text, sizeof(text))) info->tmdb = atoi(text);
    /* Kodi writes <set><name>…</name></set>, older files only <set>…</set>. */
    const char *set = strstr(data, "<set>"), *set_end = set ? strstr(set, "</set>") : NULL, *set_name = set ? strstr(set, "<name>") : NULL;
    if (set_end) xml_text(set, set_name && set_name < set_end ? "name" : "set", info->set_name, sizeof(info->set_name));
    if (xml_text(data, "fosset", text, sizeof(text))) info->set = atoi(text);
    if (xml_text(data, "fossetposter", text, sizeof(info->set_poster)) && live_web(text)) strcpy(info->set_poster, text);
    if (xml_text(data, "foswhen", text, sizeof(text)) && atoll(text) > 0) info->when = atoll(text);
    if (!xml_text(data, "foslanguage", info->language, sizeof(info->language))) strcpy(info->language, "tr");
    const char *at = data;
    while ((at = strstr(at, "<genre>")) && xml_text(at, "genre", text, 60)) {
        size_t used = strlen(info->genres);
        snprintf(info->genres + used, sizeof(info->genres) - used, "%s%s", used ? ", " : "", text);
        at += 7;
    }
    text_trim(info->genres);
    while (episode) {
        char *next = strstr(episode, "<episodedetails>");
        if (next) *next++ = '\0';
        char number[16];
        int season = xml_text(episode, "season", number, sizeof(number)) ? atoi(number) : 0;
        EpisodeInfo *item = xml_text(episode, "episode", number, sizeof(number)) ? info_episode(info, season, atoi(number)) : NULL;
        if (item) {
            xml_text(episode, "title", item->name, sizeof(item->name));
            xml_text(episode, "plot", item->overview, sizeof(item->overview));
        }
        episode = next;
    }
    free(data);
    return true;
}

static void local_info(const Archive *archive, int index, const char *root, WorkInfo *info) {
    static const char *const pictures[] = {"poster.jpg", "poster.png", "folder.jpg", "folder.png", "cover.jpg", "cover.png"};
    const Work *work = &archive->works[index];
    char directory[PATH_MAX], base[300], name[340], path[PATH_MAX];
    snprintf(directory, sizeof(directory), "%s", archive->files[work->first].path);
    char *slash = strrchr(directory, '/');
    if (!slash) return;
    *slash = '\0';
    snprintf(base, sizeof(base), "%.255s", slash + 1);
    char *extension = strrchr(base, '.');
    if (extension) *extension = '\0';
    bool nfo = false;
    if (work->kind != WORK_SERIES) {
        static const char *const endings[] = {"-poster.jpg", "-poster.png", ".jpg", ".png"};
        for (int i = 0; i < 4 && !info->poster[0]; ++i) {
            snprintf(name, sizeof(name), "%s%s", base, endings[i]);
            if (local_file(path, sizeof(path), directory, name) && strlen(path) < sizeof(info->poster)) strcpy(info->poster, path);
        }
        snprintf(name, sizeof(name), "%s.nfo", base);
        nfo = local_file(path, sizeof(path), directory, name);
    }
    /* A series keeps its files beside or above the seasons. */
    for (int level = 0; level < (work->kind == WORK_SERIES ? 2 : 1); ++level) {
        if (strcmp(directory, root) == 0 || !local_alone(archive, index, directory)) break;
        for (size_t i = 0; i < sizeof(pictures) / sizeof(pictures[0]) && !info->poster[0]; ++i) {
            char picture[PATH_MAX];
            if (local_file(picture, sizeof(picture), directory, pictures[i]) && strlen(picture) < sizeof(info->poster)) strcpy(info->poster, picture);
        }
        if (!nfo) nfo = local_file(path, sizeof(path), directory, work->kind == WORK_SERIES ? "tvshow.nfo" : "movie.nfo");
        slash = strrchr(directory, '/');
        if (!slash) break;
        *slash = '\0';
    }
    if (nfo) info->beside = nfo_read(path, work, info);
    if (info->found || info->poster[0]) snprintf(info->source, sizeof(info->source), "Dosyanın yanındaki bilgiler");
    char poster[PATH_MAX];
    if (!info->beside && kept_paths(archive, index, root, path, poster) && nfo_read(path, work, info)) {
        info->kept = info->found;
        struct stat status;
        if (!info->poster[0] && strlen(poster) < sizeof(info->poster) && stat(poster, &status) == 0 && status.st_size > 0) strcpy(info->poster, poster);
    }
    info->found = info->found || info->poster[0];
}

/* The sites refuse a quick series of requests, so there is a pause between two of them. */
static void web_pace(Films *films) {
    while (!SDL_AtomicGet(&films->stopping)) {
        Uint64 now = SDL_GetTicks64();
        if (now >= films->web_next) break;
        SDL_Delay((Uint32)SDL_min(films->web_next - now, 100));
    }
    films->web_next = SDL_GetTicks64() + ARCHIVE_WEB_PAUSE;
}

static void xml_put(FILE *file, const char *tag, const char *value) {
    fprintf(file, "  <%s>", tag);
    for (; *value; ++value) {
        if (*value == '&') fputs("&amp;", file);
        else if (*value == '<') fputs("&lt;", file);
        else if (*value == '>') fputs("&gt;", file);
        else fputc(*value, file);
    }
    fprintf(file, "</%s>\n", tag);
}

/*
 * Keep what was found on the web beside the video, in hidden files, so that it moves with
 * the film and is not looked up again. A place that cannot be written is left alone.
 */
static void kept_write(Films *films, const Archive *archive, int index, const char *root, WorkInfo *info) {
    const Work *work = &archive->works[index];
    char path[PATH_MAX], poster[PATH_MAX], temporary[PATH_MAX + 8], value[260];
    struct statvfs space;
    if (info->beside || !kept_paths(archive, index, root, path, poster)) return;
    snprintf(temporary, sizeof(temporary), "%s.new", path);
    int descriptor = open(temporary, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    FILE *file = descriptor >= 0 ? fdopen(descriptor, "w") : NULL;
    if (!file) return;
    bool full = fstatvfs(descriptor, &space) != 0 || (double)space.f_bavail * (double)space.f_frsize < 20e6;
    const char *kind = work->kind == WORK_SERIES ? "tvshow" : "movie";
    fprintf(file, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<%s>\n", kind);
    xml_put(file, "title", info->other);
    xml_put(file, "plot", info->overview);
    snprintf(value, sizeof(value), "%d", info->year);
    if (info->year) xml_put(file, "year", value);
    if (info->rating[0]) xml_put(file, "rating", info->rating);
    if (info->genres[0]) xml_put(file, "genre", info->genres);
    xml_put(file, "fossource", info->source);
    xml_put(file, "foslanguage", info->language);
    snprintf(value, sizeof(value), "%lld", info->when);
    xml_put(file, "foswhen", value);
    snprintf(value, sizeof(value), "%d", info->tmdb);
    if (info->tmdb) xml_put(file, "fostmdb", value);
    if (info->set_name[0]) xml_put(file, "set", info->set_name);
    snprintf(value, sizeof(value), "%d", info->set);
    if (info->set) xml_put(file, "fosset", value);
    if (info->set_poster[0]) xml_put(file, "fossetposter", info->set_poster);
    if (info->backdrop[0]) xml_put(file, "fosbackdrop", info->backdrop);
    if (info->director[0]) xml_put(file, "fosdirector", info->director);
    if (info->cast[0]) xml_put(file, "foscast", info->cast);
    snprintf(value, sizeof(value), "%s/%d", work->name, work->year);
    xml_put(file, "fosname", value);
    fprintf(file, "</%s>\n", kind);
    for (int i = 0; i < info->episode_count; ++i) {
        fputs("<episodedetails>\n", file);
        xml_put(file, "title", info->episodes[i].name);
        snprintf(value, sizeof(value), "%d", info->episodes[i].season);
        xml_put(file, "season", value);
        snprintf(value, sizeof(value), "%d", info->episodes[i].episode);
        xml_put(file, "episode", value);
        xml_put(file, "plot", info->episodes[i].overview);
        fputs("</episodedetails>\n", file);
    }
    bool ok = !ferror(file) && !full;
    ok = fclose(file) == 0 && ok;
    if (!ok || rename(temporary, path) != 0) {
        unlink(temporary);
        return;
    }
    if (strncmp(info->poster, "http", 4) != 0) return;
    snprintf(temporary, sizeof(temporary), "%s.new", poster);
    web_pace(films);
    Download download = live_fetch(&films->stopping, info->poster, NULL, 12 << 20, 30, temporary, NULL, 0);
    free(download.data);
    if (download.status == 200 && download.length && strlen(poster) < sizeof(info->poster) && rename(temporary, poster) == 0) strcpy(info->poster, poster);
    else unlink(temporary);
}

/* Details from the web */

typedef struct {
    int score;
    char title[160];
    char extract[1600];
    char picture[1024];
    char local[200]; /* Title of the same article in the language of the interface. */
    int year;
} WebPage;

static int web_first_year(const char *value) {
    for (const char *at = value; *at; ++at) {
        if (!isdigit((unsigned char)*at) || (at > value && isdigit((unsigned char)at[-1]))) continue;
        char *end;
        long year = strtol(at, &end, 10);
        if (end - at == 4 && year >= 1890 && year <= 2039) return (int)year;
        at = end - 1;
    }
    return 0;
}

/* How well an article fits: the name, the kind of work and the year have to agree. */
static int web_score(const char *title, const char *description, const char *extract, const char *name, int year, bool series) {
    char base[200], page[200], wanted[200], start[500], about[260], year_text[8];
    snprintf(base, sizeof(base), "%.*s", (int)strcspn(title, "("), title);
    size_t length = strlen(base);
    while (length && base[length - 1] == ' ') base[--length] = '\0';
    web_words(base, page, sizeof(page));
    web_words(name, wanted, sizeof(wanted));
    web_words(extract, start, sizeof(start));
    text_fold(description, about, sizeof(about));
    const char *note = strchr(title, '(');
    char kind[120] = "";
    if (note) text_fold(note, kind, sizeof(kind));
    int score = 0;
    bool same = strcmp(page, wanted) == 0, inside = web_contains(start, wanted);
    if (same) score += 50;
    if (inside) score += 20;
    if (!same && !inside) return 0;
    bool film = strstr(start, "film") || strstr(about, "film") || strstr(kind, "film") || strstr(start, "movie");
    bool show = strstr(start, "dizi") || strstr(about, "dizi") || strstr(start, "series") || strstr(about, "series") || strstr(start, "sitcom");
    if (!(series ? show : film)) return 0;
    score += 20;
    if (!series && (strstr(kind, "seri") || strstr(about, "film seri") || strstr(about, "film dizisi") || strstr(about, "franchise"))) score -= 50;
    if (series && (strstr(kind, "film") || strstr(kind, "sezon") || strstr(kind, "season") || strstr(about, "film"))) score -= 40;
    /* Games and music of a film carry its name too. The first sentence tells. */
    static const char *others[] = {"video oyun", "video game", "soundtrack", "film score", "film muzi", "album"};
    char first_words[160];
    snprintf(first_words, sizeof(first_words), "%.159s", start);
    for (int i = 0; i < (int)(sizeof(others) / sizeof(others[0])); ++i)
        if (strstr(about, others[i]) || strstr(kind, others[i]) || strstr(first_words, others[i])) {
            score -= 80;
            break;
        }
    if (year) {
        snprintf(year_text, sizeof(year_text), "%d", year);
        int noted = web_first_year(note ? note : ""), first = web_first_year(extract), described = web_first_year(description);
        if (noted && abs(noted - year) > 1) score -= 40;
        if (first == year || described == year || noted == year) score += 30;
        else if ((first && abs(first - year) == 1) || (described && abs(described - year) == 1)) score += 15;
        else if (strstr(extract, year_text)) score += 10;
        else score -= 20;
    }
    return score;
}

static bool web_portrait(const char *thumbnail) {
    int width = json_number(json_member(thumbnail, "width")), height = json_number(json_member(thumbnail, "height"));
    return width >= 100 && height > width * 11 / 10;
}

/* The year of production, which is not always the first year in an article. */
static int web_film_year(const char *extract) {
    const char *made = strstr(extract, " yapımı");
    if (made && made - extract >= 4) {
        int year = web_first_year(made - 4);
        if (year && isdigit((unsigned char)made[-1])) return year;
    }
    return web_first_year(extract);
}

/* Best article for a search in one edition of Wikipedia. Returns false when the server was not reached. */
static bool web_wikipedia(Films *films, const char *language, const char *edition, const char *search, const char *exact, const char *name, int year, bool series, WebPage *best) {
    char query[700], url[1400];
    web_escape(exact ? exact : search, query, sizeof(query));
    snprintf(url, sizeof(url), "https://%s.wikipedia.org/w/api.php?action=query&format=json&formatversion=2&redirects=1&%s%s"
        "&prop=pageimages|extracts|langlinks|description&piprop=thumbnail&pithumbsize=500&pilicense=any"
        "&exintro=1&explaintext=1&exlimit=6&lllang=%s&lllimit=20%s", edition,
        exact ? "titles=" : "generator=search&gsrlimit=6&gsrsearch=", query, language, strcmp(edition, "zh") == 0 ? "&variant=zh-cn" : "");
    memset(best, 0, sizeof(*best));
    web_pace(films);
    Download download = live_fetch(&films->stopping, url, NULL, 4 << 20, 20, NULL, NULL, 0);
    films->web_status = download.status;
    if (download.status != 200) {
        free(download.data);
        return false;
    }
    /* A busy search service answers with an error instead of an empty list. */
    if (json_member(download.data, "error") || (!json_member(download.data, "query") && !json_member(download.data, "batchcomplete"))) {
        films->web_status = 503;
        free(download.data);
        return false;
    }
    const char *pages = json_member(json_member(download.data, "query"), "pages");
    for (const char *page = json_first(pages); page; page = json_next(page)) {
        static WebPage item;
        char description[260];
        memset(&item, 0, sizeof(item));
        if (!json_text(json_member(page, "title"), item.title, sizeof(item.title)) ||
            !json_text(json_member(page, "extract"), item.extract, sizeof(item.extract))) continue;
        json_text(json_member(page, "description"), description, sizeof(description));
        const char *thumbnail = json_member(page, "thumbnail"), *link = json_first(json_member(page, "langlinks"));
        if (thumbnail && web_portrait(thumbnail)) json_text(json_member(thumbnail, "source"), item.picture, sizeof(item.picture));
        json_text(json_member(link, "title"), item.local, sizeof(item.local));
        item.score = exact ? 100 : web_score(item.title, description, item.extract, name, year, series) + (item.picture[0] ? 5 : 0);
        item.year = web_first_year(description);
        if (!item.year) item.year = web_film_year(item.extract);
        if (item.score > best->score) *best = item;
    }
    free(download.data);
    return true;
}

/* Episode names, and details of series without an article. */
static bool web_tvmaze(Films *films, const char *name, WorkInfo *info) {
    char query[500], url[700], found[160], folded[160], wanted[160], text[1600];
    web_escape(name, query, sizeof(query));
    snprintf(url, sizeof(url), "https://api.tvmaze.com/singlesearch/shows?q=%s&embed=episodes", query);
    web_pace(films);
    Download download = live_fetch(&films->stopping, url, NULL, 12 << 20, 20, NULL, NULL, 0);
    films->web_status = download.status;
    if (download.status != 200) {
        free(download.data);
        return download.status == 404;
    }
    const char *show = download.data;
    json_text(json_member(show, "name"), found, sizeof(found));
    web_words(found, folded, sizeof(folded));
    web_words(name, wanted, sizeof(wanted));
    if (strcmp(folded, wanted) == 0) {
        if (!info->overview[0] && json_text(json_member(show, "summary"), info->overview, sizeof(info->overview))) web_summary(info->overview, 900);
        if (!info->poster[0]) json_text(json_member(json_member(show, "image"), "original"), info->poster, sizeof(info->poster));
        if (!info->rating[0] && json_text(json_member(show, "premiered"), text, sizeof(text)) && !info->year) info->year = atoi(text);
        const char *rating = json_member(json_member(show, "rating"), "average");
        if (!info->rating[0] && rating && atof(rating) > 0) snprintf(info->rating, sizeof(info->rating), "%.1f", atof(rating));
        const char *episodes = json_member(json_member(show, "_embedded"), "episodes");
        for (const char *entry = json_first(episodes); entry; entry = json_next(entry)) {
            EpisodeInfo *item = info_episode(info, json_number(json_member(entry, "season")), json_number(json_member(entry, "number")));
            if (!item) break;
            json_text(json_member(entry, "name"), item->name, sizeof(item->name));
            if (json_text(json_member(entry, "summary"), text, sizeof(text))) {
                web_summary(text, 420);
                snprintf(item->overview, sizeof(item->overview), "%.590s", text);
                text_trim(item->overview);
            }
        }
        size_t used = strlen(info->source);
        snprintf(info->source + used, sizeof(info->source) - used, "%sTVmaze", used ? ", " : "Kaynak: ");
        info->found = true;
    }
    free(download.data);
    return true;
}

#include "film_app.h"

/* Returns false when the web was not reached, so that the search is repeated later. */
static bool web_info(Films *films, const Archive *archive, const Work *work, WorkInfo *info) {
    static WebPage page, other;
    char search[260];
    const char *language = info->language;
    bool series = work->kind == WORK_SERIES, turkish = strcmp(language, "tr") == 0;
    /* The Turkish edition knows Turkish films best. For other languages the English one is the way to all others. */
    const char *editions[] = {turkish ? "tr" : "en", turkish ? "en" : "tr"}, *from = editions[0];
    const int enough = work->year ? 60 : 85;
    if (SDL_AtomicGet(&films->app_on)) {
        if (!film_app_info(films, archive, work, info)) return false;
        /* The other sources only fill gaps. */
        if (info->tmdb > 0 && info->overview[0] && info->poster[0]) return true;
    }
    memset(&page, 0, sizeof(page));
    for (int i = 0; i < 2 && (!page.score || !page.picture[0]); ++i) {
        const char *kind = !series ? "film" : strcmp(editions[i], "tr") == 0 ? "dizi" : "television series";
        if (work->year) snprintf(search, sizeof(search), "%s %d %s", work->name, work->year, kind);
        else snprintf(search, sizeof(search), "%s %s", work->name, kind);
        if (!web_wikipedia(films, language, editions[i], search, NULL, work->name, work->year, series, &other)) return false;
        if (other.score < enough) continue;
        if (page.score) strcpy(page.picture, other.picture);
        else {
            page = other;
            from = editions[i];
        }
    }
    if (page.score && page.local[0] && strcmp(from, language) != 0 &&
        web_wikipedia(films, language, language, NULL, page.local, work->name, work->year, series, &other) && other.score) {
        if (!other.picture[0]) strcpy(other.picture, page.picture);
        if (page.year) other.year = page.year;
        page = other;
    }
    if (page.score) {
        bool local = info->found, told = !info->overview[0];
        web_summary(page.extract, 900);
        if (!info->overview[0]) snprintf(info->overview, sizeof(info->overview), "%s", page.extract);
        if (!info->poster[0]) snprintf(info->poster, sizeof(info->poster), "%s", page.picture);
        if (!info->other[0]) {
            snprintf(info->other, sizeof(info->other), "%.*s", (int)strcspn(page.title, "("), page.title);
            /* The text comes in simplified characters, the title of the page does not. */
            const char *open = "《", *close = strstr(page.extract, "》");
            size_t length = close ? (size_t)(close - page.extract) - 3 : 0;
            if (strcmp(language, "zh") == 0 && strncmp(page.extract, open, 3) == 0 && close && length < sizeof(info->other))
                snprintf(info->other, sizeof(info->other), "%.*s", (int)length, page.extract + 3);
            text_plain(info->other);
        }
        if (!info->year && !series) info->year = work->year ? work->year : page.year;
        if (!local) snprintf(info->source, sizeof(info->source), "Kaynak: Vikipedi");
        else if (told && info->tmdb > 0) {
            char source[sizeof(info->source)];
            strcpy(source, info->source);
            snprintf(info->source, sizeof(info->source), "%.36s, Vikipedi", source);
        }
        info->found = true;
    }
    return !series || info->episode_count || web_tvmaze(films, work->name, info);
}

/* Threads */

static void films_publish(Films *films, Archive *archive) {
    SDL_LockMutex(films->mutex);
    archive_free(films->ready);
    films->ready = archive;
    SDL_UnlockMutex(films->mutex);
    SDL_AtomicAdd(&films->version, 1);
}

/* The interface takes the list over. */
static void films_photos(Films *films, Gallery *found) {
    Gallery *gallery = malloc(sizeof(*gallery));
    if (!gallery) return;
    gallery_build(found);
    *gallery = *found;
    memset(found, 0, sizeof(*found));
    SDL_LockMutex(films->mutex);
    gallery_free(films->photos);
    free(films->photos);
    films->photos = gallery;
    SDL_UnlockMutex(films->mutex);
    SDL_AtomicAdd(&films->version, 1);
}

/* Details that are looked up again: in another language, not yet asked at TMDB or not for the set, or older than its terms allow. */
static bool info_old(const WorkInfo *info) {
    long long now = (long long)time(NULL);
    return now > 1700000000 && strstr(info->source, "TMDB") && now - info->when > FILM_APP_AGE; /* Unless the clock is not set yet. */
}

static bool info_stale(const WorkInfo *info, WorkKind kind, int app) {
    return strcmp(info->language, language_code_now()) != 0 || (app && !info->tmdb) || (app == 2 && kind == WORK_FILM && info->tmdb > 0 && !info->set) || info_old(info);
}

/* A new poster: forget the picture that was made from the old one. */
static void work_repaint(Films *films, uint64_t key) {
    char path[PATH_MAX];
    if (live_cache(path, sizeof(path) - 20, "posters")) {
        size_t used = strlen(path);
        snprintf(path + used, sizeof(path) - used, "/%016llx", (unsigned long long)key);
        unlink(path);
    }
    SDL_LockMutex(films->mutex);
    if (films->repainted_count < PICTURE_QUEUE) films->repainted[films->repainted_count++] = key;
    SDL_UnlockMutex(films->mutex);
}

static bool info_wanted(const Work *work, bool web, int app) {
    WorkInfo info;
    bool known = info_load(work->key, &info) && info.stamp == work->stamp;
    bool eligible = web && work->kind != WORK_VIDEO;
    long long age = (long long)time(NULL) - info.when;
    if (known && eligible) known = info.web && !info_stale(&info, work->kind, app) &&
                                   (info.found || (!info.dated && age >= 0 && age < ARCHIVE_WEB_AGE));
    info_free(&info);
    return !known;
}

static void films_wait(Films *films, int milliseconds) {
    SDL_LockMutex(films->mutex);
    if (!SDL_AtomicGet(&films->stopping)) SDL_CondWaitTimeout(films->condition, films->mutex, (Uint32)milliseconds);
    SDL_UnlockMutex(films->mutex);
}

static int archive_thread(void *context) {
    Films *films = context;
    Scan scan = {0}, memory = {0};
    Archive *own = NULL;
    unsigned long generation = 0;
    uint64_t signature = 0, photos = 1, music = 1;
    int rescan = -1, next = 0, news = 0, web = -1, language = -1, tmdb = 0, online_count = 0;
    Uint64 scanned_at = 0, published_at = 0, offline_until = 0;
    char shares[PATH_MAX + 16];
    Uint64 begun = SDL_GetTicks64();
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    library_root(memory.root, sizeof(memory.root));
    scan_recall(&memory);
    while (!SDL_AtomicGet(&films->stopping)) {
        if (SDL_AtomicGet(&films->paused)) {
            films_wait(films, 1000);
            continue;
        }
        SDL_AtomicSet(&films->working, 1);
        unsigned long current = library_generation();
        /* Folders on the network are read again less often. */
        Uint64 now = SDL_GetTicks64(), age = 30000;
        library_root(scan.root, sizeof(scan.root));
        snprintf(shares, sizeof(shares), "%s/%s", scan.root, LIBRARY_SHARES);
        if (access(shares, F_OK) == 0) age = 600000;
        bool forced = rescan != SDL_AtomicGet(&films->rescan), given_up = memory.count && now - begun > ARCHIVE_PATIENCE;
        if (forced || given_up || current != generation || now - scanned_at > age) {
            rescan = SDL_AtomicGet(&films->rescan);
            generation = current;
            scan_free(&scan);
            library_root(scan.root, sizeof(scan.root));
            scan_walk(films, &scan, scan.root, 0);
            if (given_up) scan_free(&memory);
            int expected = scan_expect(&scan, &memory);
            bool waited = SDL_AtomicGet(&films->waiting);
            SDL_AtomicSet(&films->waiting, expected > 0);
            if (!expected) scan_free(&memory);
            if (scan.count) qsort(scan.files, (size_t)scan.count, sizeof(*scan.files), scan_compare);
            uint64_t found = 1469598103934665603ull + (uint64_t)scan.count;
            for (int i = 0; i < scan.count; ++i) found = (found ^ scan.files[i].key ^ (uint64_t)scan.files[i].modified) * 1099511628211ull;
            uint64_t seen = (uint64_t)scan.photos.count * 2; /* Never the 1 of the start. */
            for (int i = 0; i < scan.photos.count; ++i) seen += (scan.photos.photos[i].key ^ (uint64_t)scan.photos.photos[i].modified) * 1099511628211ull * 2;
            if (seen != photos && !SDL_AtomicGet(&films->stopping)) films_photos(films, &scan.photos);
            photos = seen;
            gallery_free(&scan.photos);
            seen = (uint64_t)scan.music.count * 2;
            for (int i = 0; i < scan.music.count; ++i) seen += (scan.music.photos[i].key ^ (uint64_t)scan.music.photos[i].modified) * 1099511628211ull * 2;
            if (seen != music && !SDL_AtomicGet(&films->stopping)) music_offer(films, &scan.music);
            music = seen;
            gallery_free(&scan.music);
            scanned_at = SDL_GetTicks64();
            if (!expected && !SDL_AtomicGet(&films->stopping) && (!own || waited || found != signature)) scan_remember(&scan);
            if (!own || forced || found != signature) {
                signature = found;
                archive_free(own);
                own = archive_build(&scan);
                films_publish(films, archive_build(&scan));
                published_at = SDL_GetTicks64();
                next = news = 0;
            }
            if (waited && !expected) {
                SDL_AtomicAdd(&films->arrived, 1);
                SDL_AtomicAdd(&films->version, 1);
            }
        }
        if (online_count != SDL_AtomicGet(&films->online)) {
            online_count = SDL_AtomicGet(&films->online);
            if (offline_until) offline_until = 1; /* Over. */
        }
        if (web != SDL_AtomicGet(&films->web) || language != SDL_AtomicGet(&language_now) || tmdb != SDL_AtomicGet(&films->app_on)) {
            tmdb = SDL_AtomicGet(&films->app_on);
            language = SDL_AtomicGet(&language_now);
            web = SDL_AtomicGet(&films->web);
            next = 0;
            offline_until = 0;
        }
        /* Look up one work at a time, and show the results in small groups. */
        bool busy = false;
        while (own && !SDL_AtomicGet(&films->waiting) && next < own->work_count && !busy && !SDL_AtomicGet(&films->stopping)) {
            const Work *work = &own->works[next];
            bool online = web && SDL_GetTicks64() >= offline_until;
            if (info_wanted(work, online, tmdb)) {
                static WorkInfo info, old;
                char poster[sizeof(info.poster)] = "";
                memset(&info, 0, sizeof(info));
                info.stamp = work->stamp;
                info.when = (long long)time(NULL);
                local_info(own, next, scan.root, &info);
                info.web = online && work->kind != WORK_VIDEO;
                /* Details in another language are only given up for new ones. */
                bool again = info.web && info.kept && info_stale(&info, work->kind, tmdb);
                if (again) {
                    old = info;
                    memset(&info, 0, sizeof(info));
                    info.stamp = old.stamp;
                    info.when = (long long)time(NULL);
                    info.web = true;
                    /* A poster of the viewer stays. One from an earlier lookup makes room for that of TMDB. */
                    const char *name = strrchr(old.poster, '/');
                    if (old.poster[0] == '/' && !(tmdb && !old.tmdb && name[1] == '.')) strcpy(info.poster, old.poster);
                } else if (info_load(work->key, &old) && (!old.found || old.stamp != work->stamp)) info_free(&old);
                strcpy(poster, old.poster);
                if (!info.kept) snprintf(info.language, sizeof(info.language), "%s", language_code_now());
                bool reached = !info.web || info.kept || web_info(films, own, work, &info);
                if (!info.poster[0] && poster[0] == '/' && info.web && again) strcpy(info.poster, poster);
                if (!reached) {
                    /* Without the name of the film, which is nobody else's business. */
                    if (!SDL_AtomicGet(&films->stopping)) fprintf(stderr, "FOS_ARCHIVE_WEB_FAILED status=%d\n", films->web_status);
                    /* A busy server gets a longer pause every time. */
                    bool refused = films->web_status == 429 || films->web_status == 503;
                    if (refused) films->web_refused = SDL_min(films->web_refused + 1, 5);
                    offline_until = SDL_GetTicks64() + (refused ? 15000u << films->web_refused : 120000u);
                    info.web = false;
                }
                else if (info.web && !info.kept) {
                    films->web_refused = 0;
                    if (info.overview[0]) kept_write(films, own, next, scan.root, &info);
                    if (poster[0] && (strcmp(poster, info.poster) != 0 || (again && tmdb && !old.tmdb))) work_repaint(films, work->key);
                }
                if (old.found && old.overview[0] && (!reached || !info_old(&old)) && (!reached || (again && !info.overview[0]))) {
                    /* Not found in this language is an answer too, which is not asked for again. */
                    if (reached) snprintf(old.language, sizeof(old.language), "%s", language_code_now());
                    int asked = reached ? info.tmdb : old.tmdb;
                    if (reached && info.set) {
                        old.set = info.set;
                        strcpy(old.set_name, info.set_name);
                        strcpy(old.set_poster, info.set_poster);
                    }
                    info_free(&info);
                    info = old;
                    info.web = true;
                    info.tmdb = asked;
                    memset(&old, 0, sizeof(old));
                }
                info_free(&old);
                if (!SDL_AtomicGet(&films->stopping)) info_save(work->key, &info);
                info_free(&info);
                ++news;
                busy = true;
            }
            ++next;
        }
        if (own && next >= own->work_count && offline_until && SDL_GetTicks64() >= offline_until) {
            offline_until = 0;
            next = 0;
        }
        if (news && (!busy || news >= 12 || SDL_GetTicks64() - published_at > 4000)) {
            films_publish(films, archive_build(&scan));
            published_at = SDL_GetTicks64();
            news = 0;
        }
        if (busy) continue;
        SDL_AtomicSet(&films->working, 0);
        films_wait(films, 1000);
    }
    archive_free(own);
    scan_free(&scan);
    scan_free(&memory);
    return 0;
}

typedef struct {
    char name[32];
    long long when;
} CacheEntry;

static int cache_compare(const void *left, const void *right) {
    const CacheEntry *a = left, *b = right;
    return a->when < b->when ? -1 : a->when > b->when;
}

/* Keep the most recently used pictures. The others are made again when they are needed. */
static void picture_trim(const char *cache, int limit) {
    CacheEntry *entries = calloc(4000, sizeof(*entries));
    int count = 0;
    char path[PATH_MAX];
    struct dirent *entry;
    struct stat status;
    DIR *directory = opendir(cache);
    while (directory && entries && count < 4000 && (entry = readdir(directory))) {
        if (entry->d_name[0] == '.' || strlen(entry->d_name) >= sizeof(entries[0].name) ||
            snprintf(path, sizeof(path), "%s/%s", cache, entry->d_name) >= (int)sizeof(path) || lstat(path, &status) != 0) continue;
        strcpy(entries[count].name, entry->d_name);
        entries[count++].when = (long long)status.st_mtime;
    }
    if (directory) closedir(directory);
    if (count <= limit) {
        free(entries);
        return;
    }
    qsort(entries, (size_t)count, sizeof(entries[0]), cache_compare);
    for (int i = 0; i < count - limit; ++i)
        if (snprintf(path, sizeof(path), "%s/%s", cache, entries[i].name) < (int)sizeof(path)) unlink(path);
    free(entries);
}

/* A folder in memory for pictures on their way from the other process. */
static const char *picture_passing(void) {
    const char *directory = getenv("FOS_RUNTIME_DIR");
    return directory && *directory ? directory : "/tmp";
}

#include "lyrics.h"
#include "music_lists.h"

static int picture_thread(void *context) {
    Films *films = context;
    static const int limits[PICTURE_KINDS] = {FRAME_CACHE, POSTER_CACHE, SCENE_CACHE, FACE_CACHE, COVER_CACHE, THUMB_CACHE};
    /* The second of these threads only makes photos, of which a page wants many at once. */
    bool helper = SDL_AtomicAdd(&films->helper, 1) > 0;
    char directories[PICTURE_KINDS][PATH_MAX - 64];
    int written = 0;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    for (int i = 0; i < PICTURE_KINDS; ++i)
        if (picture_kinds[i].directory && !live_cache(directories[i], sizeof(directories[i]), picture_kinds[i].directory)) return 0;
    while (!SDL_AtomicGet(&films->stopping)) {
        SDL_LockMutex(films->mutex);
        int at = films->wanted_count - 1;
        while (helper && at >= 0 && films->wanted[at].kind < PICTURE_THUMB) --at;
        if (at < 0 || films->result_count >= PICTURE_QUEUE - 1 || SDL_AtomicGet(&films->paused)) {
            SDL_CondWaitTimeout(films->condition, films->mutex, 1000);
            SDL_UnlockMutex(films->mutex);
            continue;
        }
        PictureRequest request = films->wanted[at];
        memmove(films->wanted + at, films->wanted + at + 1, (size_t)(--films->wanted_count - at) * sizeof(films->wanted[0]));
        SDL_UnlockMutex(films->mutex);
        char target[PATH_MAX], download_path[PATH_MAX];
        const char *source = request.source;
        PictureHeader header = {0};
        bool passing = request.kind == PICTURE_PHOTO; /* Large, and quick to make again: writing them all would wear the card. */
        if (passing) snprintf(target, sizeof(target), "%s/fos-photo.%ld.%d", picture_passing(), (long)getpid(), helper);
        else snprintf(target, sizeof(target), "%s/%016llx", directories[request.kind], (unsigned long long)request.key);
        SDL_Surface *surface = passing ? NULL : picture_load(target, request.kind, &header);
        if (surface) utimensat(AT_FDCWD, target, NULL, 0);
        else {
            bool web = request.kind != PICTURE_FRAME && request.kind < PICTURE_THUMB && live_web(source);
            for (int i = 0; written % 8 == 0 && i < PICTURE_KINDS; ++i) if (limits[i]) picture_trim(directories[i], limits[i]);
            ++written;
            if (web) {
                snprintf(download_path, sizeof(download_path), "%s/.download", directories[PICTURE_POSTER]);
                Download download = live_fetch(&films->stopping, source, NULL, 12 << 20, 20, download_path, NULL, 0);
                source = download.status == 200 ? download_path : NULL;
                free(download.data);
            }
            if (source && picture_request(&films->stopping, &films->paused, request.kind, web, source, target))
                surface = picture_load(target, request.kind, &header);
            if (web) unlink(download_path);
            if (passing) unlink(target);
        }
        if (surface && request.kind == PICTURE_SCENE) picture_shade(surface);
        SDL_LockMutex(films->mutex);
        if (!surface && SDL_AtomicGet(&films->paused) && films->wanted_count < PICTURE_QUEUE)
            films->wanted[films->wanted_count++] = request; /* Playback interrupted the work. */
        else films->results[films->result_count++] = (PictureResult){request.key, request.kind, surface, header};
        SDL_UnlockMutex(films->mutex);
        SDL_AtomicAdd(&films->version, 1);
    }
    return 0;
}

static void films_picture(Films *films, uint64_t key, int kind, const char *source) {
    if (!films->mutex) return;
    SDL_LockMutex(films->mutex);
    if (films->wanted_count == PICTURE_QUEUE) memmove(films->wanted, films->wanted + 1, --films->wanted_count * sizeof(films->wanted[0]));
    PictureRequest *request = &films->wanted[films->wanted_count++];
    request->key = key;
    request->kind = kind;
    snprintf(request->source, sizeof(request->source), "%s", source);
    SDL_CondBroadcast(films->condition);
    SDL_UnlockMutex(films->mutex);
}

/* Read the media directory again. */
static void films_reload(Films *films) {
    if (!films->mutex) return;
    SDL_LockMutex(films->mutex);
    SDL_AtomicAdd(&films->rescan, 1);
    SDL_CondBroadcast(films->condition);
    SDL_UnlockMutex(films->mutex);
}

static bool films_start(Films *films) {
    films->mutex = SDL_CreateMutex();
    films->condition = SDL_CreateCond();
    if (!films->mutex || !films->condition) return false;
    SDL_AtomicSet(&films->working, 1);
    films->music = calloc(1, sizeof(*films->music));
    films->threads[0] = SDL_CreateThread(archive_thread, "fos-archive", films);
    films->threads[1] = SDL_CreateThread(picture_thread, "fos-pictures", films);
    films->threads[2] = SDL_CreateThread(picture_thread, "fos-photos", films);
    if (films->music) {
        films->music->thread = SDL_CreateThread(music_thread, "fos-music", films);
        films->music->singer = SDL_CreateThread(lyrics_thread, "fos-lyrics", films);
    }
    return films->threads[0] && films->threads[1];
}

static void films_stop(Films *films) {
    SDL_AtomicSet(&films->stopping, 1);
    if (films->mutex && films->condition) {
        SDL_LockMutex(films->mutex);
        SDL_CondBroadcast(films->condition);
        SDL_UnlockMutex(films->mutex);
    }
    for (int i = 0; i < 3; ++i) if (films->threads[i]) SDL_WaitThread(films->threads[i], NULL);
    if (films->music) {
        if (films->music->thread) SDL_WaitThread(films->music->thread, NULL);
        if (films->music->singer) SDL_WaitThread(films->music->singer, NULL);
        lyrics_free(films->music->lyrics);
        music_free(films->music->ready);
        gallery_free(films->music->files);
        free(films->music->files);
        free(films->music);
    }
    for (int i = 0; i < films->result_count; ++i) SDL_FreeSurface(films->results[i].surface);
    archive_free(films->ready);
    gallery_free(films->photos);
    free(films->photos);
    if (films->condition) SDL_DestroyCond(films->condition);
    if (films->mutex) SDL_DestroyMutex(films->mutex);
    memset(films, 0, sizeof(*films));
}

#endif
