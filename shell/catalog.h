#ifndef FOS_CATALOG_H
#define FOS_CATALOG_H

#include <SDL.h>
#include <math.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <sys/wait.h>
#include "library.h"
#include "player.h"
#include "system.h"

/*
 * The video catalogue behind the home and film pages. A worker thread scans the
 * media directory. Pictures are decoded by a separate process, so a damaged
 * file or a slow drive can never stop the interface.
 */

#define CATALOG_LIMIT 96
#define RESUME_LIMIT 100
#define PICTURE_W 480
#define PICTURE_H 270
#define PICTURE_TIMEOUT_MS 20000

typedef struct {
    char path[PATH_MAX];
    char title[256];
    uint64_t key;
    long long modified;
    int width;
    int height;
    double duration;
    bool tried;
} CatalogItem;

typedef struct {
    char magic[8];
    int32_t width;
    int32_t height;
    double duration;
} PictureHeader;

typedef struct {
    uint64_t key;
    double position;
    double duration;
    long long when;
} ResumePoint;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *wake;
    SDL_Thread *thread;
    SDL_atomic_t version;
    SDL_atomic_t working;
    SDL_atomic_t paused;
    SDL_atomic_t stopping;
    /* Shared state, guarded by the mutex. */
    CatalogItem items[CATALOG_LIMIT];
    SDL_Surface *pictures[CATALOG_LIMIT];
    int count;
    int videos;
    int tracks;
    bool ready;
    /* Worker state. */
    CatalogItem scan[CATALOG_LIMIT];
    int scan_count;
    int scan_videos;
    int scan_tracks;
    int visited;
} Catalog;

static uint64_t catalog_key(const char *path, unsigned long long size) {
    uint64_t hash = UINT64_C(1469598103934665603) ^ size;
    for (const unsigned char *c = (const unsigned char *)path; *c; ++c) hash = (hash ^ *c) * UINT64_C(1099511628211);
    return hash;
}

/* Turn "Some.Film.2024.mkv" into "Some Film 2024". */
static void catalog_title(char *title, size_t size, const char *name) {
    snprintf(title, size, "%.255s", name);
    char *extension = strrchr(title, '.');
    if (extension && extension != title) *extension = '\0';
    bool spaced = strchr(title, ' ') != NULL;
    for (char *c = title; *c; ++c)
        if (*c == '_' || (*c == '.' && !spaced)) *c = ' ';
}

static void catalog_walk(Catalog *catalog, const char *path, int depth) {
    DIR *directory = opendir(path);
    if (!directory) return;
    struct dirent *entry;
    while (!SDL_AtomicGet(&catalog->stopping) && catalog->visited < 20000 && (entry = readdir(directory))) {
        if (entry->d_name[0] == '.') continue;
        ++catalog->visited;
        char child[PATH_MAX];
        struct stat status;
        if (snprintf(child, sizeof(child), "%s/%s", path, entry->d_name) >= (int)sizeof(child) ||
            lstat(child, &status) != 0) continue;
        if (S_ISDIR(status.st_mode)) {
            if (depth < 6) catalog_walk(catalog, child, depth + 1);
            continue;
        }
        if (!S_ISREG(status.st_mode)) continue;
        if (library_matches(entry->d_name, LIBRARY_AUDIO)) ++catalog->scan_tracks;
        if (!library_matches(entry->d_name, LIBRARY_VIDEO)) continue;
        ++catalog->scan_videos;
        /* Keep the newest files when there are more than fit. */
        int slot = catalog->scan_count;
        if (slot == CATALOG_LIMIT) {
            slot = 0;
            for (int i = 1; i < CATALOG_LIMIT; ++i)
                if (catalog->scan[i].modified < catalog->scan[slot].modified) slot = i;
            if (catalog->scan[slot].modified >= (long long)status.st_mtime) continue;
        } else {
            ++catalog->scan_count;
        }
        CatalogItem *item = &catalog->scan[slot];
        memset(item, 0, sizeof(*item));
        snprintf(item->path, sizeof(item->path), "%s", child);
        catalog_title(item->title, sizeof(item->title), entry->d_name);
        item->modified = (long long)status.st_mtime;
        item->key = catalog_key(child, (unsigned long long)status.st_size);
    }
    closedir(directory);
}

static int catalog_compare(const void *left, const void *right) {
    const CatalogItem *a = left, *b = right;
    if (a->modified != b->modified) return a->modified < b->modified ? 1 : -1;
    return strcasecmp(a->title, b->title);
}

static bool catalog_cache(char *path, size_t size) {
    const char *cache = getenv("FOS_CACHE_DIR"), *home = getenv("HOME");
    char parent[PATH_MAX];
    if (cache && *cache) {
        if (snprintf(parent, sizeof(parent), "%s", cache) >= (int)sizeof(parent)) return false;
    } else {
        if (snprintf(parent, sizeof(parent), "%s/.cache", home && *home ? home : "/root") >= (int)sizeof(parent)) return false;
        mkdir(parent, 0700);
        if (snprintf(parent, sizeof(parent), "%s/.cache/fos-tv", home && *home ? home : "/root") >= (int)sizeof(parent)) return false;
    }
    mkdir(parent, 0700);
    if (snprintf(path, size, "%s/pictures", parent) >= (int)size) return false;
    mkdir(path, 0700);
    return true;
}

static SDL_Surface *picture_load(const char *path, PictureHeader *header) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    SDL_Surface *surface = NULL;
    if (fread(header, sizeof(*header), 1, file) == 1 && memcmp(header->magic, "FOSPIC1", 8) == 0 &&
        header->width > 0 && header->height > 0 && isfinite(header->duration))
        surface = SDL_CreateRGBSurfaceWithFormat(0, PICTURE_W, PICTURE_H, 32, SDL_PIXELFORMAT_ARGB8888);
    unsigned char row[PICTURE_W * 3];
    for (int y = 0; surface && y < PICTURE_H; ++y) {
        if (fread(row, sizeof(row), 1, file) != 1) {
            SDL_FreeSurface(surface);
            surface = NULL;
            break;
        }
        Uint32 *target = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        for (int x = 0; x < PICTURE_W; ++x)
            target[x] = 0xff000000u | (Uint32)row[x * 3] << 16 | (Uint32)row[x * 3 + 1] << 8 | row[x * 3 + 2];
    }
    fclose(file);
    return surface;
}

/* Run "fos-shell --picture" for one file. */
static bool picture_request(Catalog *catalog, const char *source, const char *target) {
    extern char **environ;
    char *arguments[] = {"fos-shell", "--picture", (char *)source, (char *)target, NULL};
    pid_t child;
    if (posix_spawn(&child, "/proc/self/exe", NULL, NULL, arguments, environ) != 0) return false;
    Uint64 deadline = SDL_GetTicks64() + PICTURE_TIMEOUT_MS;
    int status = 0;
    for (;;) {
        pid_t result = waitpid(child, &status, WNOHANG);
        if (result == child) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (result < 0 && errno != EINTR) return false;
        if (SDL_GetTicks64() > deadline || SDL_AtomicGet(&catalog->stopping) || SDL_AtomicGet(&catalog->paused)) {
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            return false;
        }
        SDL_Delay(20);
    }
}

/* Drop pictures of files that are gone once the cache has grown. */
static void catalog_trim(Catalog *catalog, const char *cache) {
    DIR *directory = opendir(cache);
    if (!directory) return;
    int total = 0;
    struct dirent *entry;
    while ((entry = readdir(directory))) total += entry->d_name[0] != '.';
    if (total > CATALOG_LIMIT + 40) {
        rewinddir(directory);
        while ((entry = readdir(directory))) {
            if (entry->d_name[0] == '.') continue;
            uint64_t key = strtoull(entry->d_name, NULL, 16);
            bool used = false;
            for (int i = 0; i < catalog->scan_count && !used; ++i) used = catalog->scan[i].key == key;
            char path[PATH_MAX];
            if (!used && snprintf(path, sizeof(path), "%s/%s", cache, entry->d_name) < (int)sizeof(path)) unlink(path);
        }
    }
    closedir(directory);
}

static void catalog_rescan(Catalog *catalog) {
    char root[PATH_MAX];
    library_root(root, sizeof(root));
    catalog->scan_count = catalog->scan_videos = catalog->scan_tracks = catalog->visited = 0;
    catalog_walk(catalog, root, 0);
    qsort(catalog->scan, (size_t)catalog->scan_count, sizeof(catalog->scan[0]), catalog_compare);

    SDL_LockMutex(catalog->mutex);
    bool same = catalog->ready && catalog->count == catalog->scan_count &&
                catalog->videos == catalog->scan_videos && catalog->tracks == catalog->scan_tracks;
    for (int i = 0; same && i < catalog->count; ++i) same = catalog->items[i].key == catalog->scan[i].key;
    if (!same) {
        SDL_Surface *pictures[CATALOG_LIMIT] = {NULL};
        for (int i = 0; i < catalog->scan_count; ++i) {
            for (int j = 0; j < catalog->count; ++j) {
                if (catalog->items[j].key != catalog->scan[i].key) continue;
                long long modified = catalog->scan[i].modified;
                catalog->scan[i] = catalog->items[j];
                catalog->scan[i].modified = modified;
                pictures[i] = catalog->pictures[j];
                catalog->pictures[j] = NULL;
                break;
            }
        }
        for (int j = 0; j < catalog->count; ++j) SDL_FreeSurface(catalog->pictures[j]);
        memcpy(catalog->pictures, pictures, sizeof(pictures));
        memcpy(catalog->items, catalog->scan, sizeof(catalog->items[0]) * (size_t)catalog->scan_count);
        catalog->count = catalog->scan_count;
        catalog->videos = catalog->scan_videos;
        catalog->tracks = catalog->scan_tracks;
        catalog->ready = true;
        SDL_AtomicAdd(&catalog->version, 1);
    }
    SDL_UnlockMutex(catalog->mutex);
}

/* Prepare one missing picture. Returns false when none is left. */
static bool catalog_picture(Catalog *catalog, const char *cache) {
    char source[PATH_MAX] = "", target[PATH_MAX];
    uint64_t key = 0;
    SDL_LockMutex(catalog->mutex);
    for (int i = 0; i < catalog->count; ++i) {
        if (catalog->items[i].tried) continue;
        snprintf(source, sizeof(source), "%s", catalog->items[i].path);
        key = catalog->items[i].key;
        break;
    }
    SDL_UnlockMutex(catalog->mutex);
    if (!source[0]) return false;
    PictureHeader header = {0};
    SDL_Surface *surface = NULL;
    if (snprintf(target, sizeof(target), "%s/%016llx", cache, (unsigned long long)key) < (int)sizeof(target)) {
        surface = picture_load(target, &header);
        if (!surface && picture_request(catalog, source, target)) surface = picture_load(target, &header);
    }
    if (!surface && (SDL_AtomicGet(&catalog->paused) || SDL_AtomicGet(&catalog->stopping))) return true;
    SDL_LockMutex(catalog->mutex);
    for (int i = 0; i < catalog->count; ++i) {
        if (catalog->items[i].key != key) continue;
        catalog->items[i].tried = true;
        if (surface) {
            catalog->items[i].width = header.width;
            catalog->items[i].height = header.height;
            catalog->items[i].duration = header.duration;
            SDL_FreeSurface(catalog->pictures[i]);
            catalog->pictures[i] = surface;
            surface = NULL;
        }
        SDL_AtomicAdd(&catalog->version, 1);
        break;
    }
    SDL_UnlockMutex(catalog->mutex);
    SDL_FreeSurface(surface);
    return true;
}

static int catalog_thread(void *context) {
    Catalog *catalog = context;
    char cache[PATH_MAX];
    bool caching = catalog_cache(cache, sizeof(cache)), scanned = false;
    unsigned long generation = 0;
    Uint64 scanned_at = 0;
    while (!SDL_AtomicGet(&catalog->stopping)) {
        unsigned long current = library_generation();
        if (!SDL_AtomicGet(&catalog->paused)) {
            if (!scanned || current != generation || SDL_GetTicks64() - scanned_at > 30000) {
                generation = current;
                catalog_rescan(catalog);
                if (caching && !scanned) catalog_trim(catalog, cache);
                scanned = true;
                scanned_at = SDL_GetTicks64();
            }
            if (caching && catalog_picture(catalog, cache)) continue;
        }
        SDL_AtomicSet(&catalog->working, 0);
        SDL_LockMutex(catalog->mutex);
        if (!SDL_AtomicGet(&catalog->stopping)) SDL_CondWaitTimeout(catalog->wake, catalog->mutex, 1000);
        SDL_UnlockMutex(catalog->mutex);
    }
    return 0;
}

static bool catalog_start(Catalog *catalog) {
    catalog->mutex = SDL_CreateMutex();
    catalog->wake = SDL_CreateCond();
    if (!catalog->mutex || !catalog->wake) return false;
    SDL_AtomicSet(&catalog->working, 1);
    catalog->thread = SDL_CreateThread(catalog_thread, "fos-catalog", catalog);
    return catalog->thread != NULL;
}

static void catalog_stop(Catalog *catalog) {
    SDL_AtomicSet(&catalog->stopping, 1);
    if (catalog->thread) {
        SDL_LockMutex(catalog->mutex);
        SDL_CondSignal(catalog->wake);
        SDL_UnlockMutex(catalog->mutex);
        SDL_WaitThread(catalog->thread, NULL);
    }
    for (int i = 0; i < catalog->count; ++i) SDL_FreeSurface(catalog->pictures[i]);
    if (catalog->wake) SDL_DestroyCond(catalog->wake);
    if (catalog->mutex) SDL_DestroyMutex(catalog->mutex);
}

/* Viewing positions, stored as one small text file beside the settings. */

typedef struct {
    ResumePoint points[RESUME_LIMIT];
    int count;
} ResumeList;

static bool resume_path(char *path, size_t size, bool create) {
    char directory[PATH_MAX];
    return settings_directory(directory, sizeof(directory), create) &&
           snprintf(path, size, "%s/resume", directory) < (int)size;
}

static void resume_load(ResumeList *list) {
    char path[PATH_MAX];
    list->count = 0;
    FILE *file = resume_path(path, sizeof(path), false) ? fopen(path, "r") : NULL;
    if (!file) return;
    unsigned long long key;
    ResumePoint point;
    while (list->count < RESUME_LIMIT &&
           fscanf(file, "%llx %lf %lf %lld", &key, &point.position, &point.duration, &point.when) == 4) {
        point.key = key;
        if (isfinite(point.position) && isfinite(point.duration) && point.position > 0 && point.duration > point.position)
            list->points[list->count++] = point;
    }
    fclose(file);
}

static bool resume_save(const ResumeList *list) {
    char path[PATH_MAX], temporary[PATH_MAX + 8];
    if (!resume_path(path, sizeof(path), true)) return false;
    snprintf(temporary, sizeof(temporary), "%s.new", path);
    FILE *file = fopen(temporary, "w");
    if (!file) return false;
    bool ok = true;
    for (int i = 0; i < list->count; ++i)
        ok = fprintf(file, "%016llx %.1f %.1f %lld\n", (unsigned long long)list->points[i].key,
                     list->points[i].position, list->points[i].duration, list->points[i].when) > 0 && ok;
    ok = fflush(file) == 0 && fsync(fileno(file)) == 0 && ok;
    ok = fclose(file) == 0 && ok;
    if (ok) ok = rename(temporary, path) == 0;
    if (!ok) unlink(temporary);
    return ok;
}

static const ResumePoint *resume_find(const ResumeList *list, uint64_t key) {
    for (int i = 0; i < list->count; ++i)
        if (list->points[i].key == key) return &list->points[i];
    return NULL;
}

/* Remember a position, newest first. The opening seconds and the credits do not count. */
static bool resume_note(ResumeList *list, uint64_t key, double position, double duration) {
    int found = 0;
    while (found < list->count && list->points[found].key != key) ++found;
    bool keep = duration > 60 && position >= 15 && position < duration * 0.95;
    if (!keep && found == list->count) return false;
    if (found < list->count) {
        memmove(&list->points[found], &list->points[found + 1], sizeof(ResumePoint) * (size_t)(list->count - found - 1));
        --list->count;
    }
    if (keep) {
        if (list->count == RESUME_LIMIT) --list->count;
        memmove(&list->points[1], &list->points[0], sizeof(ResumePoint) * (size_t)list->count);
        list->points[0] = (ResumePoint){key, position, duration, (long long)time(NULL)};
        ++list->count;
    }
    return true;
}

/* Child process: decode one representative frame of a video into a picture file. */
static int picture_main(const char *source, const char *target) {
#ifdef FOS_HAVE_GSTREAMER
    if (nice(10) < 0) errno = 0;
    player_registry();
    if (!gst_init_check(NULL, NULL, NULL)) return 1;
    /* Leave the hardware decoder to the player. */
    player_decoder_policy(true);
    char *uri = gst_filename_to_uri(source, NULL);
    GstElement *pipeline = gst_element_factory_make("playbin", NULL), *sink = gst_element_factory_make("appsink", NULL);
    if (!uri || !pipeline || !sink) return 1;
    GstCaps *caps = gst_caps_from_string("video/x-raw,format=(string)BGRx,width=(int)[1,1920],height=(int)[1,1080]");
    gst_app_sink_set_caps(GST_APP_SINK(sink), caps);
    gst_caps_unref(caps);
    g_object_set(sink, "sync", FALSE, "max-buffers", 1, NULL);
    /* Video only: flag 1 keeps audio and subtitles unselected. */
    g_object_set(pipeline, "uri", uri, "video-sink", sink, "flags", 1, NULL);
    const GstClockTime patience = 8 * GST_SECOND;
    gst_element_set_state(pipeline, GST_STATE_PAUSED);
    if (gst_element_get_state(pipeline, NULL, NULL, patience) != GST_STATE_CHANGE_SUCCESS) return 1;
    gint64 duration = 0;
    gst_element_query_duration(pipeline, GST_FORMAT_TIME, &duration);
    gint64 moment = duration / 6;
    if (moment > 300 * GST_SECOND) moment = 300 * GST_SECOND;
    if (moment > GST_SECOND &&
        gst_element_seek_simple(pipeline, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, moment))
        gst_element_get_state(pipeline, NULL, NULL, patience);
    GstSample *sample = gst_app_sink_try_pull_preroll(GST_APP_SINK(sink), patience);
    GstVideoInfo info;
    GstVideoFrame frame;
    if (!sample || !gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) ||
        !gst_video_frame_map(&frame, &info, gst_sample_get_buffer(sample), GST_MAP_READ)) return 1;
    int width = GST_VIDEO_INFO_WIDTH(&info), height = GST_VIDEO_INFO_HEIGHT(&info);
    double pixel = GST_VIDEO_INFO_PAR_D(&info) > 0 ? (double)GST_VIDEO_INFO_PAR_N(&info) / GST_VIDEO_INFO_PAR_D(&info) : 1;
    PictureHeader header = {"FOSPIC1", width, height, (double)duration / GST_SECOND};
    /* The scaler may have reduced a larger picture. Report the size of the original stream. */
    GstPad *pad = NULL;
    g_signal_emit_by_name(pipeline, "get-video-pad", 0, &pad);
    GstCaps *original = pad ? gst_pad_get_current_caps(pad) : NULL;
    if (original) {
        GstStructure *structure = gst_caps_get_structure(original, 0);
        gst_structure_get_int(structure, "width", &header.width);
        gst_structure_get_int(structure, "height", &header.height);
    }
    char temporary[PATH_MAX];
    if (snprintf(temporary, sizeof(temporary), "%s.new", target) >= (int)sizeof(temporary)) return 1;
    FILE *file = fopen(temporary, "wb");
    if (!file) return 1;
    bool ok = fwrite(&header, sizeof(header), 1, file) == 1;
    /* Average source blocks while cropping to 16:9. */
    double step_y = fmin((double)height / PICTURE_H, width * pixel / PICTURE_W), step_x = step_y / pixel;
    double left = (width - step_x * PICTURE_W) / 2, top = (height - step_y * PICTURE_H) / 2;
    const unsigned char *pixels = GST_VIDEO_FRAME_PLANE_DATA(&frame, 0);
    int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
    for (int y = 0; ok && y < PICTURE_H; ++y) {
        unsigned char row[PICTURE_W * 3];
        for (int x = 0; x < PICTURE_W; ++x) {
            int x0 = (int)(left + x * step_x), x1 = (int)(left + (x + 1) * step_x);
            int y0 = (int)(top + y * step_y), y1 = (int)(top + (y + 1) * step_y);
            x0 = x0 < 0 ? 0 : x0 >= width ? width - 1 : x0;
            y0 = y0 < 0 ? 0 : y0 >= height ? height - 1 : y0;
            x1 = x1 <= x0 ? x0 + 1 : x1 > width ? width : x1;
            y1 = y1 <= y0 ? y0 + 1 : y1 > height ? height : y1;
            unsigned sum[3] = {0}, count = 0;
            for (int sy = y0; sy < y1; ++sy) {
                for (int sx = x0; sx < x1; ++sx, ++count) {
                    const unsigned char *p = pixels + (size_t)sy * (size_t)stride + (size_t)sx * 4;
                    for (int c = 0; c < 3; ++c) sum[c] += p[2 - c];
                }
            }
            for (int c = 0; c < 3; ++c) row[x * 3 + c] = (unsigned char)(sum[c] / count);
        }
        ok = fwrite(row, sizeof(row), 1, file) == 1;
    }
    ok = fclose(file) == 0 && ok;
    if (!ok || rename(temporary, target) != 0) {
        unlink(temporary);
        return 1;
    }
    /* The process is about to end, which releases the pipeline faster than a teardown. */
    fflush(NULL);
    _exit(0);
#else
    (void)source;
    (void)target;
    return 1;
#endif
}

#endif
