#ifndef FOS_CATALOG_H
#define FOS_CATALOG_H

#include <SDL.h>
#include <math.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <sys/wait.h>
#include "../sdk/text.h"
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
#define FACE_SIZE 284
#define COVER_SIZE 480
#define BOX_SIZE 480
#define SCENE_W 1280
#define SCENE_H 720
#define THUMB_W 420
#define THUMB_H 280
#define PHOTO_W 1920
#define PHOTO_H 1080
#define WATCHED_LIMIT 4000
#define PICTURE_TIMEOUT_MS 20000

/* A small frame for cards, a poster, and a large frame for the top of the home page. */
enum { PICTURE_FRAME, PICTURE_POSTER, PICTURE_SCENE, PICTURE_FACE, PICTURE_COVER, PICTURE_THUMB, PICTURE_PHOTO, PICTURE_BOX, PICTURE_KINDS };
static const struct { int width, height; const char *mark, *option, *directory; } picture_kinds[PICTURE_KINDS] = {
    {PICTURE_W, PICTURE_H, "FOSPIC3", "--picture", "pictures"},
    {POSTER_PICTURE_W, POSTER_PICTURE_H, "FOSPOS1", "--poster", "posters"},
    {SCENE_W, SCENE_H, "FOSBIG2", "--scene", "scenes"},
    {FACE_SIZE, FACE_SIZE, "FOSFAC1", "--face", "faces"},
    {COVER_SIZE, COVER_SIZE, "FOSCOV1", "--cover", "covers"}, /* Of an album. */
    {THUMB_W, THUMB_H, "FOSTHU1", "--thumb", "thumbs"},
    {PHOTO_W, PHOTO_H, "FOSPHO1", "--photo", NULL}, /* The largest. It keeps the shape of the photo, and is not stored. */
    {BOX_SIZE, BOX_SIZE, "FOSBOX1", "--box", NULL}, /* Of a game. It keeps its shape, and game_covers.h stores it. */
};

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

/* The mark at the start tells the kinds apart. */
static SDL_Surface *picture_load(const char *path, int kind, PictureHeader *header) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    int width = picture_kinds[kind].width, height = picture_kinds[kind].height;
    SDL_Surface *surface = NULL;
    if (fread(header, sizeof(*header), 1, file) == 1 && memcmp(header->magic, picture_kinds[kind].mark, 8) == 0 &&
        header->width > 0 && header->height > 0 && isfinite(header->duration) &&
        ((kind != PICTURE_PHOTO && kind != PICTURE_BOX) || (header->width <= width && header->height <= height))) {
        if (kind == PICTURE_PHOTO || kind == PICTURE_BOX) {
            width = header->width;
            height = header->height;
        }
        surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
    }
    unsigned char row[PHOTO_W * 3];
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

static float picture_step(float value, float from, float length) {
    float t = (value - from) / length;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return t * t * (3 - 2 * t);
}

/* How much of a large picture stays: all but the corner of the title, the clock and the rows below. */
static float picture_light(int x, int y) {
    float corner = 1 - 0.5f * (1 - picture_step((float)x, 60, 640)) * (1 - picture_step((float)y, 110, 230));
    return corner * (0.72f + 0.28f * picture_step((float)y, 0, 110)) * (1 - 0.93f * picture_step((float)y, 330, 300));
}

/* The same for pages with more words, which lie over the left half. */
static float picture_light_words(int x, int y) {
    return (0.13f + 0.83f * picture_step((float)x, 0.34f * SCENE_W, 0.42f * SCENE_W)) * (1 - 0.95f * picture_step((float)y, 250, 270)) *
           (0.42f + 0.58f * picture_step((float)y, 0, 130));
}

static const Uint8 picture_grain[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

/* A sheet that turns the first light into the second. On light pages it only darkens the part with the words. */
static SDL_Surface *picture_sheet(bool day) {
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, SCENE_W, SCENE_H, 32, SDL_PIXELFORMAT_ARGB8888);
    for (int y = 0; surface && y < SCENE_H; ++y) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        for (int x = 0; x < SCENE_W; ++x) {
            float keep = picture_light_words(x, y) / picture_light(x, y), cover = 255 * (1 - (keep > 1 ? 1 : keep));
            if (day) cover = 255 * 0.62f * (1 - picture_step((float)x, 0.34f * SCENE_W, 0.42f * SCENE_W)) * (1 - picture_leave(y));
            row[x] = (Uint32)(cover + (float)picture_grain[y & 3][x & 3] / 16) << 24 | 0x0a0a0d;
        }
    }
    return surface;
}

static SDL_atomic_t picture_day; /* Pictures are for light pages now. */

/* For a light page: darker only behind the title and the clock, and pale grey below. */
static void picture_shade_day(SDL_Surface *surface) {
    for (int y = 0; y < SCENE_H; ++y) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        float leave = picture_leave(y), top = 0.58f + 0.42f * picture_step((float)y, 10, 120);
        for (int x = 0; x < SCENE_W; ++x) {
            float light = top * (1 - 0.45f * (1 - picture_step((float)x, 60, 640)) * (1 - picture_step((float)y, 110, 230)));
            float grain = (float)picture_grain[y & 3][x & 3] / 16;
            Uint32 pixel = 0xff000000u;
            for (int shift = 0; shift < 24; shift += 8) {
                float value = (float)(row[x] >> shift & 255) * light, base = shift == 16 ? 232 : shift ? 234 : 240;
                pixel |= (Uint32)(value + (base - value) * leave + grain) << shift;
            }
            row[x] = pixel;
        }
    }
}

/* Darken a large frame where the text and the rows of the page lie over it. */
static void picture_shade(SDL_Surface *surface) {
    if (SDL_AtomicGet(&picture_day)) {
        picture_shade_day(surface);
        return;
    }
    for (int y = 0; y < SCENE_H; ++y) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        for (int x = 0; x < SCENE_W; ++x) {
            int light = (int)(picture_light(x, y) * 4096);
            Uint32 pixel = 0xff000000u;
            for (int shift = 0; shift < 24; shift += 8) {
                int base = shift ? 10 : 13; /* A trace of blue, like the wallpaper. */
                int value = (base * 4096 + ((int)(row[x] >> shift & 255) - base) * light + picture_grain[y & 3][x & 3] * 256) >> 12;
                pixel |= (Uint32)(value > 255 ? 255 : value) << shift;
            }
            row[x] = pixel;
        }
    }
}

/* Run "fos-shell --picture", "--poster" or "--scene" for one file. */
static bool picture_request(SDL_atomic_t *stopping, SDL_atomic_t *paused, int kind, bool image, const char *source, const char *target) {
    extern char **environ;
    char *arguments[] = {"fos-shell", (char *)(image && kind == PICTURE_SCENE ? "--backdrop" : picture_kinds[kind].option), (char *)source, (char *)target, NULL};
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
    return settings_place("resume", path, size, create);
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

static bool watched_find(const WatchedList *list, uint64_t key) {
    for (int i = 0; i < list->count; ++i) if (list->keys[i] == key) return true;
    return false;
}

static void keys_load(WatchedList *list, const char *name) {
    char path[PATH_MAX];
    unsigned long long key;
    FILE *file = settings_place(name, path, sizeof(path), false) ? fopen(path, "r") : NULL;
    list->count = 0;
    while (file && list->count < WATCHED_LIMIT && fscanf(file, "%llx", &key) == 1) list->keys[list->count++] = key;
    if (file) fclose(file);
}

static bool keys_set(WatchedList *list, const char *name, uint64_t key, bool on) {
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
    if (!settings_place(name, path, sizeof(path), true)) return false;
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

static void watched_load(WatchedList *list) {
    keys_load(list, "watched");
}

static bool watched_set(WatchedList *list, uint64_t key, bool on) {
    return keys_set(list, "watched", key, on);
}

#ifdef FOS_HAVE_GSTREAMER
/* The size of the black bars above and below a wide film, or beside a narrow one. */
static void picture_bars(const GstVideoFrame *frame, const GstVideoInfo *info, int bars[2]) {
    int width = GST_VIDEO_INFO_WIDTH(info), height = GST_VIDEO_INFO_HEIGHT(info), stride = GST_VIDEO_FRAME_PLANE_STRIDE(frame, 0);
    const unsigned char *pixels = GST_VIDEO_FRAME_PLANE_DATA(frame, 0);
    for (int upright = 0; upright < 2; ++upright) {
        int lines = upright ? width : height, length = upright ? height : width, limit = lines / 4, bar = 0;
        for (bool dark = true; dark && bar < limit; bar += dark) {
            /* The line has to be black on both sides of the picture. */
            for (int side = 0; side < 2 && dark; ++side) {
                int line = side ? lines - 1 - bar : bar, bright = 0;
                for (int i = 0; i < length; i += 2) {
                    const unsigned char *p = pixels + (size_t)(upright ? i : line) * (size_t)stride + (size_t)(upright ? line : i) * 4;
                    bright += p[0] > 24 || p[1] > 24 || p[2] > 24;
                }
                dark = bright * 200 < length;
            }
        }
        /* A little more, because the edge of a bar is soft. A picture that is dark all over has no bars. */
        bars[upright] = bar == limit || !bar ? 0 : bar + 2;
    }
}

/* Crop a frame to the shape of a card, averaging blocks of pixels, and store it. */
static bool picture_store(GstVideoFrame *frame, const GstVideoInfo *info, const PictureHeader *header, const int bars[2], int out_w, int out_h, const char *target) {
    int width = GST_VIDEO_INFO_WIDTH(info) - 2 * bars[1], height = GST_VIDEO_INFO_HEIGHT(info) - 2 * bars[0];
    double pixel = GST_VIDEO_INFO_PAR_D(info) > 0 ? (double)GST_VIDEO_INFO_PAR_N(info) / GST_VIDEO_INFO_PAR_D(info) : 1;
    char temporary[PATH_MAX];
    if (snprintf(temporary, sizeof(temporary), "%s.new", target) >= (int)sizeof(temporary)) return false;
    FILE *file = fopen(temporary, "wb");
    if (!file) return false;
    bool ok = fwrite(header, sizeof(*header), 1, file) == 1;
    double step_y = fmin((double)height / out_h, width * pixel / out_w), step_x = step_y / pixel;
    double left = (width - step_x * out_w) / 2, top = (height - step_y * out_h) * (out_w == out_h ? 0.2 : 0.5); /* Portraits have the face high up. */
    int stride = GST_VIDEO_FRAME_PLANE_STRIDE(frame, 0);
    const unsigned char *pixels = (const unsigned char *)GST_VIDEO_FRAME_PLANE_DATA(frame, 0) + (size_t)bars[0] * (size_t)stride + (size_t)bars[1] * 4;
    for (int y = 0; ok && y < out_h; ++y) {
        unsigned char row[SCENE_W * 3];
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
static int poster_main(const char *source, const char *target, int kind) {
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
    PictureHeader header = {"", GST_VIDEO_INFO_WIDTH(&info), GST_VIDEO_INFO_HEIGHT(&info), 0};
    snprintf(header.magic, sizeof(header.magic), "%s", picture_kinds[kind].mark);
    int width = picture_kinds[kind].width, height = picture_kinds[kind].height;
    if (kind == PICTURE_BOX) {
        double fit = fmin(1, fmin((double)width / header.width, (double)height / header.height));
        width = header.width = SDL_max((int)lround(header.width * fit), 1);
        height = header.height = SDL_max((int)lround(header.height * fit), 1);
    }
    bool ok = picture_store(&frame, &info, &header, (const int[2]){0, 0}, width, height, target);
    fflush(NULL);
    _exit(ok ? 0 : 1);
#else
    (void)source;
    (void)target;
    (void)kind;
    return 1;
#endif
}

/* How well a frame suits a large picture: light enough, and with something to see. */
static double picture_worth(GstSample *sample) {
    GstVideoInfo info;
    GstVideoFrame frame;
    if (!sample || !gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) ||
        !gst_video_frame_map(&frame, &info, gst_sample_get_buffer(sample), GST_MAP_READ)) return -1;
    double sum = 0, squares = 0, count = 0;
    for (int y = 0; y < GST_VIDEO_INFO_HEIGHT(&info); y += 9) {
        const unsigned char *row = (const unsigned char *)GST_VIDEO_FRAME_PLANE_DATA(&frame, 0) + (size_t)y * (size_t)GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
        for (int x = 0; x < GST_VIDEO_INFO_WIDTH(&info); x += 9, ++count) {
            double light = 0.11 * row[x * 4] + 0.59 * row[x * 4 + 1] + 0.3 * row[x * 4 + 2];
            sum += light;
            squares += light * light;
        }
    }
    gst_video_frame_unmap(&frame);
    double mean = sum / count, spread = sqrt(fmax(0, squares / count - mean * mean));
    return fmin(spread, 60) + fmin(mean, 90) * 0.5;
}

/* Child process: decode one representative frame of a video into a picture file. */
static int picture_main(const char *source, const char *target, int kind) {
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
    g_signal_connect(pipeline, "element-setup", G_CALLBACK(player_whole_pictures), NULL);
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
    /* A film is dark or empty at many moments, so the large picture is the best of a few. */
    Uint64 begin = SDL_GetTicks64();
    for (int i = 1; kind == PICTURE_SCENE && i < 5 && duration > 60 * GST_SECOND && SDL_GetTicks64() - begin < 7000; ++i) {
        if (!gst_element_seek_simple(pipeline, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, moment + duration / 11 * i) ||
            gst_element_get_state(pipeline, NULL, NULL, 4 * GST_SECOND) != GST_STATE_CHANGE_SUCCESS) break;
        GstSample *other = gst_app_sink_try_pull_preroll(GST_APP_SINK(sink), GST_SECOND);
        if (picture_worth(other) > picture_worth(sample)) {
            GstSample *worse = sample;
            sample = other;
            other = worse;
        }
        if (other) gst_sample_unref(other);
    }
    GstVideoInfo info;
    GstVideoFrame frame;
    if (!sample || !gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) ||
        !gst_video_frame_map(&frame, &info, gst_sample_get_buffer(sample), GST_MAP_READ)) return 1;
    int width = GST_VIDEO_INFO_WIDTH(&info), height = GST_VIDEO_INFO_HEIGHT(&info);
    PictureHeader header = {"", width, height, (double)duration / GST_SECOND};
    snprintf(header.magic, sizeof(header.magic), "%s", picture_kinds[kind].mark);
    /* The scaler may have reduced a larger picture. Report the size of the original stream. */
    GstPad *pad = NULL;
    g_signal_emit_by_name(pipeline, "get-video-pad", 0, &pad);
    GstCaps *original = pad ? gst_pad_get_current_caps(pad) : NULL;
    if (original) {
        GstStructure *structure = gst_caps_get_structure(original, 0);
        gst_structure_get_int(structure, "width", &header.width);
        gst_structure_get_int(structure, "height", &header.height);
    }
    int bars[2];
    picture_bars(&frame, &info, bars);
    if (!picture_store(&frame, &info, &header, bars, picture_kinds[kind].width, picture_kinds[kind].height, target)) return 1;
    /* The process is about to end, which releases the pipeline faster than a teardown. */
    fflush(NULL);
    _exit(0);
#else
    (void)source;
    (void)target;
    (void)kind;
    return 1;
#endif
}

#endif
