#ifndef FOS_PHOTOS_H
#define FOS_PHOTOS_H

#include <fcntl.h>
#include "catalog.h"
#include "heic.h"

/*
 * The photos of the viewer: which files count, and the folders they are in as albums. The archive thread
 * finds them on its way through the media directory, a separate process makes the pictures.
 */

#define PHOTO_LIMIT 20000
#define PHOTO_SMALLEST 20000 /* Bytes. Anything below is a sign or a button. */

typedef struct {
    char *path;
    uint64_t key;
    long long modified;
    bool artwork;
} Photo;

typedef struct {
    const char *path; /* Of the first photo. The folder is what comes before `name_end`. */
    int folder;       /* Length of the folder in it. */
    uint64_t key;
    int first, count;
    long long newest;
} Album;

typedef struct {
    Photo *photos;
    int count;
    int capacity;
    Album *albums;
    int album_count;
} Gallery;

static void gallery_free(Gallery *gallery) {
    if (!gallery) return;
    for (int i = 0; i < gallery->count; ++i) free(gallery->photos[i].path);
    free(gallery->photos);
    free(gallery->albums);
    memset(gallery, 0, sizeof(*gallery));
}

/* The format of iPhones. */
static bool photo_apple(const char *name) {
    const char *extension = strrchr(name, '.');
    return extension && (strcasecmp(extension, ".heic") == 0 || strcasecmp(extension, ".heif") == 0);
}

static bool photo_file(const char *name) {
    const char *extension = strrchr(name, '.');
    return extension && (strcasecmp(extension, ".jpg") == 0 || strcasecmp(extension, ".jpeg") == 0 || strcasecmp(extension, ".png") == 0 ||
                         photo_apple(name));
}

/* Posters and covers belong to films and music, not to the viewer's photos. */
static bool photo_artwork(const char *name) {
    static const char *const names[] = {"poster", "folder", "cover", "front", "back", "fanart", "backdrop", "banner", "logo", "clearlogo", "clearart", "landscape", "thumb",
                                        "disc", "discart", "cdart", "keyart", "characterart", "albumartsmall"};
    static const char *const endings[] = {"-poster", "-fanart", "-backdrop", "-banner", "-logo", "-clearlogo", "-clearart", "-landscape", "-thumb", "-disc", "-discart", "-keyart"};
    size_t length = (size_t)(strrchr(name, '.') - name);
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) if (strlen(names[i]) == length && strncasecmp(name, names[i], length) == 0) return true;
    for (size_t i = 0; i < sizeof(endings) / sizeof(endings[0]); ++i) {
        size_t end = strlen(endings[i]);
        if (length > end && strncasecmp(name + length - end, endings[i], end) == 0) return true;
    }
    return strncasecmp(name, "albumart_", 9) == 0;
}

/* Folders that hold deleted files, or small copies made by other devices. */
static bool folder_ignored(const char *name) {
    static const char *const names[] = {"@eaDir", "$RECYCLE.BIN", "RECYCLER", "System Volume Information", "lost+found", "extrafanart", "extrathumbs", "#recycle"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) if (strcasecmp(name, names[i]) == 0) return true;
    return false;
}

static bool gallery_add(Gallery *gallery, const char *path, long long modified, uint64_t key) {
    if (gallery->count >= PHOTO_LIMIT) return false;
    if (gallery->count == gallery->capacity) {
        int capacity = gallery->capacity ? gallery->capacity * 2 : 256;
        Photo *grown = realloc(gallery->photos, sizeof(*grown) * (size_t)capacity);
        if (!grown) return false;
        gallery->photos = grown;
        gallery->capacity = capacity;
    }
    char *kept = strdup(path);
    if (!kept) return false;
    gallery->photos[gallery->count++] = (Photo){kept, key, modified, false};
    return true;
}

static int photo_folder(const char *path) {
    return (int)(strrchr(path, '/') - path);
}

/* By folder and then by name, with numbers in their order: 2 comes before 10. */
static int photo_compare(const void *left, const void *right) {
    const char *a = ((const Photo *)left)->path, *b = ((const Photo *)right)->path;
    int one = photo_folder(a), two = photo_folder(b), folders = strncmp(a, b, (size_t)(one < two ? one : two));
    if (folders || one != two) return folders ? folders : one - two;
    const char *from = a + one, *other = b + two;
    while (*from && *other) {
        if (isdigit((unsigned char)*from) && isdigit((unsigned char)*other)) {
            while (*from == '0') ++from;
            while (*other == '0') ++other;
            size_t first = strspn(from, "0123456789"), second = strspn(other, "0123456789");
            if (first != second) return first < second ? -1 : 1;
            int numbers = strncmp(from, other, first);
            if (numbers) return numbers;
            from += first;
            other += second;
            continue;
        }
        int letters = tolower((unsigned char)*from) - tolower((unsigned char)*other);
        if (letters) return letters;
        ++from;
        ++other;
    }
    return *from ? 1 : *other ? -1 : strcmp(a, b);
}

static int album_compare(const void *left, const void *right) {
    const Album *a = left, *b = right;
    return a->newest != b->newest ? (a->newest < b->newest ? 1 : -1) : a->first - b->first;
}

/* Leave out the artwork, and put the rest into albums, the newest first. */
static void gallery_build(Gallery *gallery) {
    int count = 0;
    for (int i = 0; i < gallery->count; ++i) {
        if (gallery->photos[i].artwork) free(gallery->photos[i].path);
        else gallery->photos[count++] = gallery->photos[i];
    }
    gallery->count = count;
    if (!count) return;
    qsort(gallery->photos, (size_t)count, sizeof(Photo), photo_compare);
    gallery->albums = calloc((size_t)count, sizeof(Album));
    Photo *sorted = calloc((size_t)count, sizeof(Photo));
    for (int i = 0; gallery->albums && i < count; ++i) {
        const Photo *photo = &gallery->photos[i];
        int folder = photo_folder(photo->path);
        Album *album = gallery->album_count ? &gallery->albums[gallery->album_count - 1] : NULL;
        if (!album || album->folder != folder || strncmp(album->path, photo->path, (size_t)folder) != 0) {
            album = &gallery->albums[gallery->album_count++];
            *album = (Album){photo->path, folder, UINT64_C(1469598103934665603), i, 0, 0};
            for (int c = 0; c < folder; ++c) album->key = (album->key ^ (unsigned char)photo->path[c]) * UINT64_C(1099511628211);
        }
        ++album->count;
        if (photo->modified > album->newest) album->newest = photo->modified;
    }
    if (!sorted || !gallery->albums) {
        free(sorted);
        return;
    }
    qsort(gallery->albums, (size_t)gallery->album_count, sizeof(Album), album_compare);
    int next = 0;
    for (int i = 0; i < gallery->album_count; ++i) {
        Album *album = &gallery->albums[i];
        memcpy(sorted + next, gallery->photos + album->first, (size_t)album->count * sizeof(Photo));
        album->first = next;
        next += album->count;
    }
    free(gallery->photos);
    gallery->photos = sorted;
    gallery->capacity = count;
}

static int gallery_find(const Gallery *gallery, uint64_t key) {
    for (int i = 0; gallery && i < gallery->count; ++i) if (gallery->photos[i].key == key) return i;
    return -1;
}

/* Which way the camera was held, from 1 to 8 as in Exif. 1 when nothing is said. */
static int photo_orientation(const unsigned char *data, size_t size) {
    if (size < 4 || data[0] != 0xff || data[1] != 0xd8) return 1;
    for (size_t at = 2; at + 4 <= size && data[at] == 0xff;) {
        size_t length = (size_t)data[at + 2] << 8 | data[at + 3];
        if (data[at + 1] == 0xda || length < 2) return 1;
        const unsigned char *part = data + at + 4;
        size_t left = length - 2 < size - at - 4 ? length - 2 : size - at - 4;
        at += 2 + length;
        if (part[-3] != 0xe1 || left < 14 || memcmp(part, "Exif\0", 6) != 0) continue;
        const unsigned char *head = part + 6;
        left -= 6;
        bool little = head[0] == 'I';
        #define PHOTO_16(p) ((unsigned)(little ? (p)[0] | (p)[1] << 8 : (p)[0] << 8 | (p)[1]))
        #define PHOTO_32(p) (little ? PHOTO_16(p) | PHOTO_16((p) + 2) << 16 : PHOTO_16(p) << 16 | PHOTO_16((p) + 2))
        size_t table = PHOTO_32(head + 4);
        if (table > left || left - table < 2) return 1;
        unsigned entries = PHOTO_16(head + table);
        for (unsigned i = 0; i < entries && table + 2 + (i + 1) * 12 <= left; ++i) {
            const unsigned char *entry = head + table + 2 + i * 12;
            if (PHOTO_16(entry) != 0x0112) continue;
            unsigned value = PHOTO_16(entry + 8);
            return value >= 1 && value <= 8 ? (int)value : 1;
        }
        #undef PHOTO_16
        #undef PHOTO_32
        return 1;
    }
    return 1;
}

#ifdef FOS_HAVE_GSTREAMER
/* The pixels of a photo as it is in its file: three planes, or BGRx in one. */
typedef struct {
    const unsigned char *planes[3];
    int strides[3];
    int width, height;
    bool planar;
    bool narrow;      /* Light from 16 to 235 */
    float red, blue;  /* How much of the light is red and blue. */
} PhotoPixels;

static PhotoPixels photo_pixels(const GstVideoFrame *frame) {
    const GstVideoInfo *info = &frame->info;
    gdouble red = 0.299, blue = 0.114;
    GstVideoColorMatrix matrix = info->colorimetry.matrix;
    if (matrix == GST_VIDEO_COLOR_MATRIX_BT709 || matrix == GST_VIDEO_COLOR_MATRIX_BT2020) gst_video_color_matrix_get_Kr_Kb(matrix, &red, &blue);
    PhotoPixels pixels = {.width = GST_VIDEO_INFO_WIDTH(info), .height = GST_VIDEO_INFO_HEIGHT(info), .planar = GST_VIDEO_INFO_FORMAT(info) == GST_VIDEO_FORMAT_I420,
                          .narrow = info->colorimetry.range == GST_VIDEO_COLOR_RANGE_16_235, .red = (float)red, .blue = (float)blue};
    for (int i = 0; i < (pixels.planar ? 3 : 1); ++i) {
        pixels.planes[i] = GST_VIDEO_FRAME_PLANE_DATA(frame, i);
        pixels.strides[i] = GST_VIDEO_FRAME_PLANE_STRIDE(frame, i);
    }
    return pixels;
}

/*
 * Turn and scale a photo, averaging blocks of pixels. A thumbnail fills its frame, a large picture keeps
 * its shape and is never made larger than it was.
 */
static bool photo_store(const PhotoPixels *pixels, int turn, int kind, const char *target) {
    int width = pixels->width, height = pixels->height;
    bool planar = pixels->planar, aside = turn > 4;
    int seen_w = aside ? height : width, seen_h = aside ? width : height, out_w = picture_kinds[kind].width, out_h = picture_kinds[kind].height;
    double step, left = 0, top = 0;
    if (kind == PICTURE_PHOTO) {
        step = fmax(1, fmax((double)seen_w / out_w, (double)seen_h / out_h));
        out_w = SDL_clamp((int)(seen_w / step + 0.5), 1, out_w);
        out_h = SDL_clamp((int)(seen_h / step + 0.5), 1, out_h);
    } else {
        step = fmin((double)seen_w / out_w, (double)seen_h / out_h);
        left = (seen_w - step * out_w) / 2;
        top = (seen_h - step * out_h) * (seen_h > seen_w ? 0.3 : 0.5); /* Faces are in the upper half of tall ones. */
    }
    PictureHeader header = {"", out_w, out_h, 0};
    snprintf(header.magic, sizeof(header.magic), "%s", picture_kinds[kind].mark);
    char temporary[PATH_MAX];
    if (snprintf(temporary, sizeof(temporary), "%s.new", target) >= (int)sizeof(temporary)) return false;
    unlink(temporary);
    int descriptor = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    FILE *file = descriptor >= 0 ? fdopen(descriptor, "wb") : NULL;
    if (!file) return false;
    const unsigned char *const *planes = pixels->planes;
    const int *strides = pixels->strides;
    float green = 1 - pixels->red - pixels->blue, from_red = 2 * (1 - pixels->red), from_blue = 2 * (1 - pixels->blue);
    bool ok = fwrite(&header, sizeof(header), 1, file) == 1;
    for (int y = 0; ok && y < out_h; ++y) {
        unsigned char row[PHOTO_W * 3];
        for (int x = 0; x < out_w; ++x) {
            int x0 = SDL_clamp((int)(left + x * step), 0, seen_w - 1), x1 = SDL_clamp((int)(left + (x + 1) * step), x0 + 1, seen_w);
            int y0 = SDL_clamp((int)(top + y * step), 0, seen_h - 1), y1 = SDL_clamp((int)(top + (y + 1) * step), y0 + 1, seen_h);
            /* Back to where these pixels are in the file. */
            int a0 = aside ? y0 : x0, a1 = aside ? y1 : x1, b0 = aside ? x0 : y0, b1 = aside ? x1 : y1, swap;
            if (turn == 2 || turn == 3 || turn == 7 || turn == 8) swap = a0, a0 = width - a1, a1 = width - swap;
            if (turn == 3 || turn == 4 || turn == 6 || turn == 7) swap = b0, b0 = height - b1, b1 = height - swap;
            unsigned sum[3] = {0}, count = (unsigned)((a1 - a0) * (b1 - b0));
            float color[3];
            if (planar) {
                unsigned small = 0;
                for (int b = b0; b < b1; ++b) for (int a = a0; a < a1; ++a) sum[0] += planes[0][(size_t)b * (size_t)strides[0] + (size_t)a];
                for (int b = b0 / 2; b <= (b1 - 1) / 2; ++b)
                    for (int a = a0 / 2; a <= (a1 - 1) / 2; ++a, ++small)
                        for (int c = 1; c < 3; ++c) sum[c] += planes[c][(size_t)b * (size_t)strides[c] + (size_t)a];
                float light = (float)sum[0] / (float)count, blue = (float)sum[1] / (float)small - 128, red = (float)sum[2] / (float)small - 128;
                if (pixels->narrow) light = (light - 16) * 1.164f, blue *= 1.138f, red *= 1.138f;
                color[0] = light + from_red * red;
                color[1] = light - (from_blue * pixels->blue * blue + from_red * pixels->red * red) / green;
                color[2] = light + from_blue * blue;
            } else {
                for (int b = b0; b < b1; ++b)
                    for (int a = a0; a < a1; ++a) {
                        const unsigned char *p = planes[0] + (size_t)b * (size_t)strides[0] + (size_t)a * 4;
                        for (int c = 0; c < 3; ++c) sum[c] += p[2 - c];
                    }
                for (int c = 0; c < 3; ++c) color[c] = (float)sum[c] / (float)count;
            }
            for (int c = 0; c < 3; ++c) row[x * 3 + c] = (unsigned char)(color[c] < 0 ? 0 : color[c] > 255 ? 255 : color[c] + 0.5f);
        }
        ok = fwrite(row, (size_t)out_w * 3, 1, file) == 1;
    }
    ok = fclose(file) == 0 && ok;
    if (ok && rename(temporary, target) == 0) return true;
    unlink(temporary);
    return false;
}
#endif

#ifdef FOS_HAVE_GSTREAMER
static bool photo_damaged(GstBus *bus) {
    GstMessage *message = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR);
    if (message) gst_message_unref(message);
    return message != NULL;
}

static unsigned char *photo_read(const char *source, size_t *size) {
    FILE *file = fopen(source, "rb");
    struct stat status;
    unsigned char *data = NULL;
    if (file && fstat(fileno(file), &status) == 0 && status.st_size > 0 && status.st_size <= HEIC_BYTES && (data = malloc((size_t)status.st_size)))
        *size = fread(data, 1, (size_t)status.st_size, file);
    if (file) fclose(file);
    return data;
}

/* Decode the pictures of a HEIC file and put them together. */
static bool photo_heic(const char *source, const char *target, int kind) {
    size_t size = 0;
    unsigned char *data = photo_read(source, &size);
    Heic *heic = data ? heic_open(data, size) : NULL;
    if (!heic) return false;
    GError *error = NULL;
    /* The processor does this. The decoder chip would have to be set up for each photo, and may be busy. */
    GstElement *pipeline = gst_parse_launch("appsrc name=in format=time max-bytes=0 ! avdec_h265 ! videoconvert ! video/x-raw,format=I420 ! "
                                            "appsink name=out sync=false max-buffers=4", &error);
    if (!pipeline || error) return false;
    GstElement *input = gst_bin_get_by_name(GST_BIN(pipeline), "in"), *output = gst_bin_get_by_name(GST_BIN(pipeline), "out");
    GstBus *bus = gst_element_get_bus(pipeline);
    GstBuffer *setup = gst_buffer_new_memdup(heic->setup.data, heic->setup.size);
    GstCaps *caps = gst_caps_new_simple("video/x-h265", "stream-format", G_TYPE_STRING, "hvc1", "alignment", G_TYPE_STRING, "au", "codec_data", GST_TYPE_BUFFER, setup,
                                        "width", G_TYPE_INT, heic->tile_w, "height", G_TYPE_INT, heic->tile_h, "framerate", GST_TYPE_FRACTION, 1, 1, NULL);
    g_object_set(input, "caps", caps, NULL);
    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    for (int i = 0; i < heic->count; ++i) {
        /* The time says which one it is. */
        GstBuffer *tile = gst_buffer_new_wrapped_full(GST_MEMORY_FLAG_READONLY, (gpointer)(uintptr_t)heic->tiles[i].data, heic->tiles[i].size, 0, heic->tiles[i].size, NULL, NULL);
        GST_BUFFER_PTS(tile) = GST_BUFFER_DTS(tile) = (GstClockTime)i * GST_SECOND;
        GST_BUFFER_DURATION(tile) = GST_SECOND;
        if (gst_app_src_push_buffer(GST_APP_SRC(input), tile) != GST_FLOW_OK) return false;
    }
    gst_app_src_end_of_stream(GST_APP_SRC(input));
    PhotoPixels pixels = {0};
    unsigned char *planes[3] = {0};
    int done = 0;
    for (int waits = 0; done < heic->count && waits < 200;) {
        GstSample *sample = gst_app_sink_try_pull_sample(GST_APP_SINK(output), GST_SECOND / 10);
        if (!sample) {
            if (photo_damaged(bus) || gst_app_sink_is_eos(GST_APP_SINK(output))) break;
            ++waits;
            continue;
        }
        GstVideoInfo info;
        GstVideoFrame frame;
        GstBuffer *buffer = gst_sample_get_buffer(sample);
        int at = (int)(GST_BUFFER_PTS(buffer) / GST_SECOND);
        if (!gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) || at < 0 || at >= heic->count || !gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) return false;
        PhotoPixels tile = photo_pixels(&frame);
        if (!done) {
            pixels = tile;
            pixels.width = heic->width;
            pixels.height = heic->height;
            for (int c = 0; c < 3; ++c) {
                pixels.strides[c] = c ? (heic->width + 1) / 2 : heic->width;
                pixels.planes[c] = planes[c] = calloc((size_t)pixels.strides[c], (size_t)(c ? (heic->height + 1) / 2 : heic->height));
                if (!planes[c]) return false;
            }
        }
        /* The last ones of a row reach past the edge of the photo. */
        int left = at % heic->columns * heic->tile_w, top = at / heic->columns * heic->tile_h;
        for (int c = 0; c < 3; ++c) {
            int half = c > 0, x = left >> half, y = top >> half, full_h = half ? (heic->height + 1) / 2 : heic->height;
            int columns = SDL_min((tile.width + half) >> half, pixels.strides[c] - x), rows = SDL_min((tile.height + half) >> half, full_h - y);
            for (int row = 0; columns > 0 && row < rows; ++row)
                memcpy(planes[c] + (size_t)(y + row) * (size_t)pixels.strides[c] + x, tile.planes[c] + (size_t)row * (size_t)tile.strides[c], (size_t)columns);
        }
        gst_video_frame_unmap(&frame);
        gst_sample_unref(sample);
        ++done;
    }
    return done == heic->count && photo_store(&pixels, heic->turn, kind, target);
}
#endif

/* Child process: make a thumbnail or a large picture of a photo. */
static int photo_main(const char *source, const char *target, int kind) {
#ifdef FOS_HAVE_GSTREAMER
    static unsigned char start[128 << 10];
    if (nice(10) < 0) errno = 0;
    FILE *file = fopen(source, "rb");
    size_t length = file ? fread(start, 1, sizeof(start), file) : 0;
    if (file) fclose(file);
    if (!length || !player_library()) return 1;
    player_decoder_policy(true);
    if (heic_file(start, length)) {
        bool made = photo_heic(source, target, kind);
        fflush(NULL);
        _exit(made ? 0 : 1);
    }
    GError *error = NULL;
    /* The planes of a JPEG are taken as they are, which saves a copy of up to 200 MB. */
    GstElement *pipeline = gst_parse_launch("filesrc name=in ! decodebin ! videoconvert ! video/x-raw,format=(string){I420,BGRx},"
        "width=(int)[1,16384],height=(int)[1,16384] ! appsink name=out sync=false max-buffers=1", &error);
    if (!pipeline || error) return 1;
    GstElement *input = gst_bin_get_by_name(GST_BIN(pipeline), "in"), *output = gst_bin_get_by_name(GST_BIN(pipeline), "out");
    g_object_set(input, "location", source, NULL);
    gst_element_set_state(pipeline, GST_STATE_PAUSED);
    GstSample *sample = NULL;
    GstBus *bus = gst_element_get_bus(pipeline);
    /* A damaged file is given up at once. */
    for (int i = 0; i < 150 && !sample && !photo_damaged(bus); ++i) sample = gst_app_sink_try_pull_preroll(GST_APP_SINK(output), GST_SECOND / 10);
    GstVideoInfo info;
    GstVideoFrame frame;
    if (!sample || !gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) ||
        !gst_video_frame_map(&frame, &info, gst_sample_get_buffer(sample), GST_MAP_READ)) return 1;
    PhotoPixels pixels = photo_pixels(&frame);
    bool ok = photo_store(&pixels, photo_orientation(start, length), kind, target);
    fflush(NULL);
    _exit(ok ? 0 : 1);
#else
    (void)source;
    (void)target;
    (void)kind;
    return 1;
#endif
}

#endif
