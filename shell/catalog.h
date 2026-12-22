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
 * Shared pieces of the video archive: names and keys of files, small pictures and
 * viewing positions. Pictures are decoded by a separate process, so a damaged file
 * or a slow drive can never stop the interface.
 */

#define RESUME_LIMIT 100
#define PICTURE_W 480
#define PICTURE_H 270
#define POSTER_PICTURE_W 276
#define POSTER_PICTURE_H 414
#define WATCHED_LIMIT 4000
#define PICTURE_TIMEOUT_MS 20000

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

static uint64_t catalog_key(const char *path, unsigned long long size) {
    uint64_t hash = UINT64_C(1469598103934665603) ^ size;
    for (const unsigned char *c = (const unsigned char *)path; *c; ++c) hash = (hash ^ *c) * UINT64_C(1099511628211);
    return hash;
}

/* Turn "Some.Film.2024.mkv" into "Some Film 2024". */
static void catalog_title(char *title, size_t size, const char *name) {
    snprintf(title, size, "%.*s", size > 256 ? 255 : (int)size - 1, name);
    char *extension = strrchr(title, '.');
    if (extension && extension != title) *extension = '\0';
    bool spaced = strchr(title, ' ') != NULL;
    for (char *c = title; *c; ++c)
        if (*c == '_' || (*c == '.' && !spaced)) *c = ' ';
}

/* Text without case and Turkish marks, so the plain screen keyboard finds every name. */
static void text_fold(const char *value, char *output, size_t size) {
    static const struct { const char *from; char to; } marks[] = {
        {"ç", 'c'}, {"Ç", 'c'}, {"ğ", 'g'}, {"Ğ", 'g'}, {"ı", 'i'}, {"İ", 'i'},
        {"ö", 'o'}, {"Ö", 'o'}, {"ş", 's'}, {"Ş", 's'}, {"ü", 'u'}, {"Ü", 'u'},
    };
    size_t used = 0;
    while (*value && used + 1 < size) {
        char c = (char)tolower((unsigned char)*value);
        int width = 1;
        for (int i = 0; (*value & 0x80) && i < (int)(sizeof(marks) / sizeof(marks[0])); ++i)
            if (strncmp(value, marks[i].from, 2) == 0) {
                c = marks[i].to;
                width = 2;
                break;
            }
        output[used++] = c;
        value += width;
    }
    output[used] = '\0';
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

/* Frames are wide and posters are tall. The mark at the start tells them apart. */
static SDL_Surface *picture_load(const char *path, bool poster, PictureHeader *header) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    int width = poster ? POSTER_PICTURE_W : PICTURE_W, height = poster ? POSTER_PICTURE_H : PICTURE_H;
    SDL_Surface *surface = NULL;
    if (fread(header, sizeof(*header), 1, file) == 1 && memcmp(header->magic, poster ? "FOSPOS1" : "FOSPIC1", 8) == 0 &&
        header->width > 0 && header->height > 0 && isfinite(header->duration))
        surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
    unsigned char row[PICTURE_W * 3];
    for (int y = 0; surface && y < height; ++y) {
        if (fread(row, (size_t)width * 3, 1, file) != 1) {
            SDL_FreeSurface(surface);
            surface = NULL;
            break;
        }
        Uint32 *target = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        for (int x = 0; x < width; ++x)
            target[x] = 0xff000000u | (Uint32)row[x * 3] << 16 | (Uint32)row[x * 3 + 1] << 8 | row[x * 3 + 2];
    }
    fclose(file);
    return surface;
}

/* Run "fos-shell --picture" or "--poster" for one file. */
static bool picture_request(SDL_atomic_t *stopping, SDL_atomic_t *paused, bool poster, const char *source, const char *target) {
    extern char **environ;
    char *arguments[] = {"fos-shell", poster ? "--poster" : "--picture", (char *)source, (char *)target, NULL};
    pid_t child;
    if (posix_spawn(&child, "/proc/self/exe", NULL, NULL, arguments, environ) != 0) return false;
    Uint64 deadline = SDL_GetTicks64() + PICTURE_TIMEOUT_MS;
    int status = 0;
    for (;;) {
        pid_t result = waitpid(child, &status, WNOHANG);
        if (result == child) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (result < 0 && errno != EINTR) return false;
        if (SDL_GetTicks64() > deadline || SDL_AtomicGet(stopping) || SDL_AtomicGet(paused)) {
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            return false;
        }
        SDL_Delay(20);
    }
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

/* Films and episodes that were seen to the end, oldest first. */
typedef struct {
    uint64_t keys[WATCHED_LIMIT];
    int count;
} WatchedList;

static bool watched_path(char *path, size_t size) {
    char directory[PATH_MAX - 16];
    return settings_directory(directory, sizeof(directory), true) && snprintf(path, size, "%s/watched", directory) < (int)size;
}

static bool watched_find(const WatchedList *list, uint64_t key) {
    for (int i = 0; i < list->count; ++i) if (list->keys[i] == key) return true;
    return false;
}

static void watched_load(WatchedList *list) {
    char path[PATH_MAX];
    unsigned long long key;
    FILE *file = watched_path(path, sizeof(path)) ? fopen(path, "r") : NULL;
    list->count = 0;
    while (file && list->count < WATCHED_LIMIT && fscanf(file, "%llx", &key) == 1) list->keys[list->count++] = key;
    if (file) fclose(file);
}

static bool watched_set(WatchedList *list, uint64_t key, bool on) {
    int at = 0;
    while (at < list->count && list->keys[at] != key) ++at;
    if ((at < list->count) == on) return true;
    if (!on || list->count == WATCHED_LIMIT) {
        if (on) at = 0;
        memmove(&list->keys[at], &list->keys[at + 1], sizeof(list->keys[0]) * (size_t)(list->count - at - 1));
        --list->count;
    }
    if (on) list->keys[list->count++] = key;
    char path[PATH_MAX], temporary[PATH_MAX + 8];
    if (!watched_path(path, sizeof(path))) return false;
    snprintf(temporary, sizeof(temporary), "%s.new", path);
    FILE *file = fopen(temporary, "w");
    if (!file) return false;
    bool ok = true;
    for (int i = 0; i < list->count; ++i) ok = fprintf(file, "%016llx\n", (unsigned long long)list->keys[i]) > 0 && ok;
    ok = fclose(file) == 0 && ok;
    if (ok && rename(temporary, path) == 0) return true;
    unlink(temporary);
    return false;
}

#ifdef FOS_HAVE_GSTREAMER
/* Crop a frame to the shape of a card, averaging blocks of pixels, and store it. */
static bool picture_store(GstVideoFrame *frame, const GstVideoInfo *info, const PictureHeader *header, int out_w, int out_h, const char *target) {
    int width = GST_VIDEO_INFO_WIDTH(info), height = GST_VIDEO_INFO_HEIGHT(info);
    double pixel = GST_VIDEO_INFO_PAR_D(info) > 0 ? (double)GST_VIDEO_INFO_PAR_N(info) / GST_VIDEO_INFO_PAR_D(info) : 1;
    char temporary[PATH_MAX];
    if (snprintf(temporary, sizeof(temporary), "%s.new", target) >= (int)sizeof(temporary)) return false;
    FILE *file = fopen(temporary, "wb");
    if (!file) return false;
    bool ok = fwrite(header, sizeof(*header), 1, file) == 1;
    double step_y = fmin((double)height / out_h, width * pixel / out_w), step_x = step_y / pixel;
    double left = (width - step_x * out_w) / 2, top = (height - step_y * out_h) / 2;
    const unsigned char *pixels = GST_VIDEO_FRAME_PLANE_DATA(frame, 0);
    int stride = GST_VIDEO_FRAME_PLANE_STRIDE(frame, 0);
    for (int y = 0; ok && y < out_h; ++y) {
        unsigned char row[PICTURE_W * 3];
        for (int x = 0; x < out_w; ++x) {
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
        ok = fwrite(row, (size_t)out_w * 3, 1, file) == 1;
    }
    ok = fclose(file) == 0 && ok;
    if (ok && rename(temporary, target) == 0) return true;
    unlink(temporary);
    return false;
}
#endif

/* Child process: turn a downloaded or local picture into a poster. */
static int poster_main(const char *source, const char *target) {
#ifdef FOS_HAVE_GSTREAMER
    if (nice(10) < 0) errno = 0;
    if (!player_library()) return 1;
    player_decoder_policy(true);
    GError *error = NULL;
    GstElement *pipeline = gst_parse_launch("filesrc name=in ! decodebin ! videoconvert ! video/x-raw,format=BGRx,"
        "width=(int)[1,6000],height=(int)[1,8000] ! appsink name=out sync=false max-buffers=1", &error);
    if (!pipeline || error) return 1;
    GstElement *input = gst_bin_get_by_name(GST_BIN(pipeline), "in"), *output = gst_bin_get_by_name(GST_BIN(pipeline), "out");
    g_object_set(input, "location", source, NULL);
    gst_element_set_state(pipeline, GST_STATE_PAUSED);
    GstSample *sample = gst_app_sink_try_pull_preroll(GST_APP_SINK(output), 8 * GST_SECOND);
    GstVideoInfo info;
    GstVideoFrame frame;
    if (!sample || !gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) ||
        !gst_video_frame_map(&frame, &info, gst_sample_get_buffer(sample), GST_MAP_READ)) return 1;
    PictureHeader header = {"FOSPOS1", GST_VIDEO_INFO_WIDTH(&info), GST_VIDEO_INFO_HEIGHT(&info), 0};
    bool ok = picture_store(&frame, &info, &header, POSTER_PICTURE_W, POSTER_PICTURE_H, target);
    fflush(NULL);
    _exit(ok ? 0 : 1);
#else
    (void)source;
    (void)target;
    return 1;
#endif
}

/* Child process: decode one representative frame of a video into a picture file. */
static int picture_main(const char *source, const char *target) {
#ifdef FOS_HAVE_GSTREAMER
    if (nice(10) < 0) errno = 0;
    if (!player_library()) return 1;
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
    if (!picture_store(&frame, &info, &header, PICTURE_W, PICTURE_H, target)) return 1;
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
