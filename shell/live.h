#ifndef FOS_LIVE_H
#define FOS_LIVE_H

/*
 * Live TV data: channel lists (M3U), the programme guide (XMLTV), channel logos and
 * the choice of a stream quality. Everything that waits for the network runs on its
 * own thread. The shell takes finished results over with live_take.
 */

#include <ctype.h>
#include <dirent.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <zlib.h>

#define LIVE_SOURCES 6
#define LIVE_CHANNELS 20000
#define LIVE_GROUPS 256
#define LIVE_LIST_BYTES (24u << 20)
#define LIVE_GUIDE_BYTES (80u << 20)
#define LIVE_PROGRAMMES 150000
#define LIVE_LIST_AGE (12 * 3600)
#define LIVE_WORLD_AGE (24 * 3600)
#define LIVE_WORLD "https://raw.githubusercontent.com/ferdisahin/fos-tv/main/system/channels.m3u"
#define LIVE_WORLD_FILE "/usr/lib/fos/streaming/channels.m3u"
#define LIVE_WORLD_NAME "Dünya Kanalları"
#define LIVE_GUIDE_AGE (6 * 3600)
#define LOGO_W 96
#define LOGO_H 56
#define LOGO_QUEUE 24
#define LIVE_AGENT "FOS-TV/" FOS_VERSION

/* SOURCE_BUILTIN is the list of free channels of the world that belongs to the system. */
typedef enum { SOURCE_BUILTIN, SOURCE_WEB, SOURCE_FILE } SourceKind;

typedef struct {
    SourceKind kind;
    char name[64];
    char location[1024];
} LiveSource;

typedef struct {
    const char *name;
    const char *group;
    const char *logo;
    const char *url;
    const char *guide;
    const char *agent;
    uint64_t key;
    int group_index;
} Channel;

typedef struct {
    Channel *channels;
    int count;
    int capacity;
    const char *groups[LIVE_GROUPS];
    int group_count;
    char *buffers[LIVE_SOURCES];
    char guides[4][1024];
    int guide_count;
    bool failed; /* At least one list could not be read. */
} LiveList;

typedef struct {
    uint64_t channel;
    int64_t start;
    int64_t stop;
    uint32_t title;
    uint32_t detail;
} Programme;

typedef struct {
    Programme *items;
    int count;
    char *text;
    size_t length;
    uint64_t *keys; /* One entry per channel of the list it was made for. */
    int key_count;
} Guide;

typedef enum { TUNE_IDLE, TUNE_WORKING, TUNE_READY, TUNE_FAILED } TuneState;

typedef struct {
    uint64_t key;
    char url[1024];
} LogoRequest;

typedef struct {
    uint64_t key;
    SDL_Surface *surface; /* NULL when there is no usable picture. */
} LogoResult;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *condition;
    SDL_Thread *threads[3];
    SDL_atomic_t stopping;
    SDL_atomic_t version;
    SDL_atomic_t reload; /* Counts requests to read the sources again. */
    SDL_atomic_t playing;
    bool refresh;
    bool loading;
    char home[3]; /* The country whose channels come first. */
    LiveList *list;
    Guide *guide;
    /* Tuning */
    SDL_atomic_t tune_serial;
    char tune_url[4096];
    char tune_agent[256];
    int tune_height;
    TuneState tune_state;
    unsigned tune_bitrate;
    char tune_message[128];
    /* Logos */
    LogoRequest wanted[LOGO_QUEUE];
    int wanted_count;
    LogoResult logos[LOGO_QUEUE];
    int logo_count;
} Live;

/* Only for the case that the list of the system is missing. */
static const char live_builtin[] =
    "#EXTM3U\n"
    "#EXTINF:-1 group-title=\"TR\",TRT 1\nhttps://tv-trt1.medya.trt.com.tr/master.m3u8\n"
    "#EXTINF:-1 group-title=\"TR\",TRT 2\nhttps://tv-trt2.medya.trt.com.tr/master.m3u8\n"
    "#EXTINF:-1 group-title=\"TR\",TRT Haber\nhttps://tv-trthaber.medya.trt.com.tr/master.m3u8\n"
    "#EXTINF:-1 group-title=\"TR\",TRT Spor\nhttps://tv-trtspor1.medya.trt.com.tr/master.m3u8\n"
    "#EXTINF:-1 group-title=\"TR\",TRT Belgesel\nhttps://tv-trtbelgesel.medya.trt.com.tr/master.m3u8\n"
    "#EXTINF:-1 group-title=\"TR\",TRT Çocuk\nhttps://tv-trtcocuk.medya.trt.com.tr/master.m3u8\n"
    "#EXTINF:-1 group-title=\"TR\",TRT Müzik\nhttps://tv-trtmuzik.medya.trt.com.tr/master.m3u8\n"
    "#EXTINF:-1 group-title=\"TR\",TRT Türk\nhttps://tv-trtturk.medya.trt.com.tr/master.m3u8\n"
    "#EXTINF:-1 group-title=\"TR\",TRT Avaz\nhttps://tv-trtavaz.medya.trt.com.tr/master.m3u8\n"
    "#EXTINF:-1 group-title=\"Dünya\",TRT World\nhttps://tv-trtworld.medya.trt.com.tr/master.m3u8\n"
    "#EXTINF:-1 group-title=\"Dünya\",DW English\nhttps://dwamdstream102.akamaized.net/hls/live/2015525/dwstream102/index.m3u8\n"
    "#EXTINF:-1 group-title=\"Dünya\",France 24 English\nhttps://live.france24.com/hls/live/2037218-b/F24_EN_HI_HLS/master_5000.m3u8\n"
    "#EXTINF:-1 group-title=\"Dünya\",Al Jazeera English\nhttps://live-hls-apps-aje-fa.getaj.net/AJE/index.m3u8\n"
    "#EXTINF:-1 group-title=\"Dünya\",France 24 Français\nhttps://live.france24.com/hls/live/2037179/F24_FR_HI_HLS/master_5000.m3u8\n"
    "#EXTINF:-1 group-title=\"Radyo\",TRT Radyo 1\nhttps://rd-trtradyo1.medya.trt.com.tr/master_128.m3u8\n"
    "#EXTINF:-1 group-title=\"Test\",Test Yayını\nhttps://demo.unified-streaming.com/k8s/live/stable/live.isml/.m3u8\n";

/* Text */

static uint64_t live_hash(const char *value) {
    uint64_t hash = 14695981039346656037ull;
    for (; *value; ++value) hash = (hash ^ (unsigned char)tolower((unsigned char)*value)) * 1099511628211ull;
    return hash;
}

/* Hash of a channel name without case, spacing and quality marks, to match guide names. */
static uint64_t live_name_hash(const char *name) {
    char word[64], all[256];
    size_t length = 0, used = 0;
    for (;; ++name) {
        unsigned char c = (unsigned char)*name;
        if (c && (c >= 0x80 || isalnum(c)) && length + 1 < sizeof(word)) {
            word[length++] = (char)tolower(c);
            continue;
        }
        word[length] = '\0';
        static const char *marks[] = {"hd", "fhd", "uhd", "sd", "4k", "hevc", "1080p", "720p", "tr"};
        bool mark = false;
        for (size_t i = 0; i < sizeof(marks) / sizeof(marks[0]); ++i) mark = mark || strcmp(word, marks[i]) == 0;
        if (!mark && used + length + 1 < sizeof(all)) {
            memcpy(all + used, word, length);
            used += length;
        }
        length = 0;
        if (!c) break;
    }
    all[used] = '\0';
    return used ? live_hash(all) : 0;
}

/* Lists are mostly UTF-8. Older Turkish ones use Windows-1254. Takes over the buffer. */
static char *live_utf8(char *data, size_t length) {
    bool valid = true;
    for (size_t i = 0; i < length && valid;) {
        unsigned char c = (unsigned char)data[i++];
        int extra = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : -1;
        if (extra < 0) valid = false;
        for (; extra > 0 && valid; --extra, ++i) valid = i < length && ((unsigned char)data[i] & 0xc0) == 0x80;
    }
    if (valid) return data;
    char *text = malloc(length * 2 + 1);
    size_t used = 0;
    for (size_t i = 0; text && i < length; ++i) {
        unsigned code = (unsigned char)data[i];
        static const unsigned short turkish[][2] = {{0xd0, 0x11e}, {0xdd, 0x130}, {0xde, 0x15e}, {0xf0, 0x11f}, {0xfd, 0x131}, {0xfe, 0x15f}};
        for (size_t j = 0; j < 6; ++j) if (code == turkish[j][0]) code = turkish[j][1];
        if (code >= 0x80 && code < 0xa0) code = '?';
        if (code < 0x80) text[used++] = (char)code;
        else {
            text[used++] = (char)(0xc0 | code >> 6);
            text[used++] = (char)(0x80 | (code & 0x3f));
        }
    }
    if (text) text[used] = '\0';
    free(data);
    return text;
}

static bool live_web(const char *url) {
    return strncasecmp(url, "http://", 7) == 0 || strncasecmp(url, "https://", 8) == 0;
}

/* Find name="value" and end the value in place. */
static char *live_attribute(char *line, const char *name) {
    size_t length = strlen(name);
    for (char *at = line; (at = strcasestr(at, name)); at += length) {
        if ((at > line && !isspace((unsigned char)at[-1]) && at[-1] != ':') || at[length] != '=' || at[length + 1] != '"') continue;
        char *value = at + length + 2, *end = strchr(value, '"');
        if (!end) return NULL;
        *end = '\0';
        value = strdup(value);
        *end = '"';
        return value;
    }
    return NULL;
}

/* Channel lists */

static void live_list_free(LiveList *list) {
    if (!list) return;
    for (int i = 0; i < LIVE_SOURCES; ++i) free(list->buffers[i]);
    free(list->channels);
    free(list);
}

static int live_group(LiveList *list, const char *name) {
    for (int i = 0; i < list->group_count; ++i) if (strcmp(list->groups[i], name) == 0) return i;
    if (list->group_count == LIVE_GROUPS) return LIVE_GROUPS - 1;
    list->groups[list->group_count] = name;
    return list->group_count++;
}

/* Values of one attribute move to the front of the line, which always has room for them. */
static const char *live_keep(char **store, char *value) {
    if (!value) return "";
    size_t length = strlen(value) + 1;
    char *kept = *store;
    memcpy(kept, value, length);
    *store += length;
    free(value);
    return kept;
}

/* Split a list in place. The channels point into the buffer, which the list keeps. */
static void live_parse(LiveList *list, int slot, char *data, const char *source, const char *origin, const char *home) {
    list->buffers[slot] = data;
    char *at = data;
    if (strncmp(at, "\xef\xbb\xbf", 3) == 0) at += 3;
    Channel next = {0};
    bool described = false, elsewhere = false;
    if (strstr(at, "#EXT-X-STREAM-INF") || strstr(at, "#EXT-X-TARGETDURATION")) {
        /* This is not a list but one stream. Use its address as the only channel. */
        if (!origin || strlen(origin) > strlen(at)) return;
        strcpy(at, origin);
        next = (Channel){.name = source, .group = source, .logo = "", .url = at, .guide = "", .agent = ""};
        described = true;
        origin = NULL;
    }
    while (*at || described) {
        char *line = at, *end = at + strcspn(at, "\r\n");
        at = *end ? end + 1 : end;
        *end = '\0';
        while (isspace((unsigned char)*line)) ++line;
        while (end > line && isspace((unsigned char)end[-1])) *--end = '\0';
        if (strncmp(line, "#EXTM3U", 7) == 0) {
            const char *names[] = {"x-tvg-url", "url-tvg", "tvg-url"};
            for (int i = 0; i < 3; ++i) {
                char *value = live_attribute(line, names[i]);
                for (char *save = NULL, *part = value ? strtok_r(value, ",", &save) : NULL; part; part = strtok_r(NULL, ",", &save))
                    if (list->guide_count < 4 && live_web(part) && strlen(part) < sizeof(list->guides[0]))
                        strcpy(list->guides[list->guide_count++], part);
                free(value);
                if (value) break;
            }
        } else if (strncmp(line, "#EXTINF:", 8) == 0) {
            bool quoted = false;
            char *name = NULL;
            for (char *c = line; *c && !name; ++c) {
                if (*c == '"') quoted = !quoted;
                else if (*c == ',' && !quoted) name = c + 1;
            }
            if (!name) name = strrchr(line, ',') ? strrchr(line, ',') + 1 : end;
            while (isspace((unsigned char)*name)) ++name;
            char *group = live_attribute(line, "group-title"), *logo = live_attribute(line, "tvg-logo");
            char *guide = live_attribute(line, "tvg-id"), *title = *name ? strdup(name) : live_attribute(line, "tvg-name");
            if (group) group[strcspn(group, ";")] = '\0';
            /* Some channels can only be watched in their own country. */
            char *local = live_attribute(line, "fos-home");
            elsewhere = local && group && strcmp(group, home) != 0;
            free(local);
            char *store = line;
            next = (Channel){0};
            next.name = live_keep(&store, title);
            next.group = live_keep(&store, group);
            next.logo = live_keep(&store, logo);
            next.guide = live_keep(&store, guide);
            next.agent = "";
            described = true;
        } else if (strncmp(line, "#EXTGRP:", 8) == 0 && described) {
            if (!next.group[0]) next.group = line + 8;
        } else if (strncasecmp(line, "#EXTVLCOPT:http-user-agent=", 27) == 0 && described) {
            next.agent = line + 27;
        } else if (*line && *line != '#') {
            char *options = strchr(line, '|');
            if (options) {
                *options++ = '\0';
                char *agent = strcasestr(options, "user-agent=");
                if (agent && described) {
                    next.agent = agent + 11;
                    agent[11 + strcspn(agent + 11, "&")] = '\0';
                }
            }
            /* Only web streams: a list must not be able to open files on this device. */
            if (live_web(line) && !elsewhere && list->count < LIVE_CHANNELS) {
                if (!described) next = (Channel){.name = line, .group = "", .logo = "", .guide = "", .agent = ""};
                next.url = line;
                if (!next.name[0]) next.name = line;
                if (!next.group[0]) next.group = source;
                if (list->count == list->capacity) {
                    int capacity = list->capacity ? list->capacity * 2 : 64;
                    Channel *grown = realloc(list->channels, (size_t)capacity * sizeof(*grown));
                    if (!grown) return;
                    list->channels = grown;
                    list->capacity = capacity;
                }
                next.key = catalog_key(next.name, live_hash(next.group));
                next.group_index = live_group(list, next.group);
                list->channels[list->count++] = next;
            }
            described = elsewhere = false;
        }
        if (!*at && !*line) break;
    }
}

/* Files */

static bool live_directory(char *path, size_t size) {
    char settings[PATH_MAX];
    if (!settings_directory(settings, sizeof(settings), true) || snprintf(path, size, "%s/live", settings) >= (int)size) return false;
    mkdir(path, 0700);
    return true;
}

/* Addresses can hold a password, so everything here is readable by the owner only. */
static bool live_path(char *path, size_t size, const char *name) {
    char directory[PATH_MAX - 64];
    return live_directory(directory, sizeof(directory)) && snprintf(path, size, "%s/%s", directory, name) < (int)size;
}

static bool live_source_path(char *path, size_t size, const LiveSource *source) {
    char name[40];
    snprintf(name, sizeof(name), "%016llx.m3u", (unsigned long long)catalog_key(source->location, 0));
    return live_path(path, size, name);
}

static char *live_read(const char *path, size_t limit, size_t *length) {
    FILE *file = fopen(path, "rb");
    struct stat status;
    if (!file) return NULL;
    char *data = NULL;
    if (fstat(fileno(file), &status) == 0 && S_ISREG(status.st_mode) && status.st_size > 0 && (size_t)status.st_size <= limit &&
        (data = malloc((size_t)status.st_size + 1))) {
        size_t count = fread(data, 1, (size_t)status.st_size, file);
        for (size_t i = 0; i < count; ++i) if (!data[i]) data[i] = ' ';
        data[count] = '\0';
        if (length) *length = count;
    }
    fclose(file);
    return data;
}

static bool live_write(const char *path, const void *data, size_t length) {
    char temporary[PATH_MAX];
    if (snprintf(temporary, sizeof(temporary), "%s.new", path) >= (int)sizeof(temporary)) return false;
    int descriptor = open(temporary, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    FILE *file = descriptor >= 0 ? fdopen(descriptor, "wb") : NULL;
    if (!file) return false;
    bool ok = fwrite(data, 1, length, file) == length;
    ok = fclose(file) == 0 && ok;
    if (ok && rename(temporary, path) == 0) return true;
    unlink(temporary);
    return false;
}

static int live_sources_load(LiveSource *sources) {
    char path[PATH_MAX], line[1200];
    int count = 0;
    FILE *file = live_path(path, sizeof(path), "sources") ? fopen(path, "r") : NULL;
    if (!file) {
        sources[0] = (LiveSource){SOURCE_BUILTIN, LIVE_WORLD_NAME, "builtin"};
        return 1;
    }
    while (count < LIVE_SOURCES && fgets(line, sizeof(line), file)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *name = strchr(line, '\t'), *location = name ? strchr(name + 1, '\t') : NULL;
        if (!location || line[0] < '0' || line[0] > '2') continue;
        *location++ = '\0';
        LiveSource *source = &sources[count++];
        source->kind = (SourceKind)(line[0] - '0');
        snprintf(source->name, sizeof(source->name), "%.63s", source->kind == SOURCE_BUILTIN ? LIVE_WORLD_NAME : name + 1);
        snprintf(source->location, sizeof(source->location), "%.1023s", location);
    }
    fclose(file);
    return count;
}

static bool live_sources_save(const LiveSource *sources, int count) {
    char path[PATH_MAX], text[LIVE_SOURCES * 1200];
    int length = 0;
    for (int i = 0; i < count; ++i)
        length += snprintf(text + length, sizeof(text) - (size_t)length, "%d\t%s\t%s\n", sources[i].kind, sources[i].name, sources[i].location);
    return live_path(path, sizeof(path), "sources") && live_write(path, text, (size_t)length);
}

#include "../sdk/request.h"

/* Fetch into memory, or into a file when a path is given. Ends early once the serial moves on. */
static Download live_fetch(SDL_atomic_t *stopping, const char *url, const char *agent, size_t limit, int patience,
                           const char *path, SDL_atomic_t *serial, int expected) {
    Download result = {0};
    snprintf(result.address, sizeof(result.address), "%s", url);
#ifdef FOS_HAVE_GSTREAMER
    if (!player_library()) return result;
    GstElement *pipeline = gst_pipeline_new(NULL), *source = gst_element_factory_make("souphttpsrc", NULL);
    GstElement *sink = gst_element_factory_make("appsink", NULL);
    if (!source || !sink) {
        if (source) gst_object_unref(source);
        if (sink) gst_object_unref(sink);
        gst_object_unref(pipeline);
        return result;
    }
    g_object_set(source, "location", url, "user-agent", agent && *agent ? agent : LIVE_AGENT, "timeout", 10, "retries", 1, NULL);
    g_object_set(sink, "sync", FALSE, "max-buffers", 64, NULL);
    gst_bin_add_many(GST_BIN(pipeline), source, sink, NULL);
    gst_element_link(source, sink);
    GstBus *bus = gst_element_get_bus(pipeline);
    FILE *file = path ? fopen(path, "wb") : NULL;
    bool ok = !path || file, ended = false;
    size_t capacity = 0;
    Uint64 deadline = SDL_GetTicks64() + (Uint64)patience * 1000;
    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    while (ok && !ended && SDL_GetTicks64() < deadline && !SDL_AtomicGet(stopping) &&
           (!serial || SDL_AtomicGet(serial) == expected)) {
        GstSample *sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink), 100 * GST_MSECOND);
        GstMapInfo map;
        if (sample && gst_buffer_map(gst_sample_get_buffer(sample), &map, GST_MAP_READ)) {
            if (result.length + map.size > limit) {
                ok = false;
                result.status = DOWNLOAD_LARGE;
            }
            else if (file) ok = fwrite(map.data, 1, map.size, file) == map.size;
            else {
                if (result.length + map.size + 1 > capacity) {
                    capacity = (result.length + map.size) * 2 + 4096;
                    char *grown = realloc(result.data, capacity);
                    if (grown) result.data = grown;
                    else ok = false;
                }
                if (ok) memcpy(result.data + result.length, map.data, map.size);
            }
            if (ok) result.length += map.size;
            gst_buffer_unmap(gst_sample_get_buffer(sample), &map);
        }
        if (sample) gst_sample_unref(sample);
        else if (gst_app_sink_is_eos(GST_APP_SINK(sink))) ended = true;
        GstMessage *message = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR);
        if (message) {
            const GstStructure *details = NULL;
            guint status = 0;
            gst_message_parse_error_details(message, &details);
            if (details && gst_structure_get_uint(details, "http-status-code", &status)) result.status = (int)status;
            gst_message_unref(message);
            ok = false;
        }
    }
    if (ok && ended) {
        result.status = 200;
        GstQuery *query = gst_query_new_uri();
        gchar *address = NULL;
        if (gst_element_query(source, query)) {
            gst_query_parse_uri_redirection(query, &address);
            if (address) snprintf(result.address, sizeof(result.address), "%s", address);
            g_free(address);
        }
        gst_query_unref(query);
    }
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(bus);
    gst_object_unref(pipeline);
    if (file && fclose(file) != 0) result.status = 0;
    if (result.status != 200 || !ok) {
        if (result.status == 200) result.status = 0;
        free(result.data);
        result.data = NULL;
        if (path) unlink(path);
    } else if (result.data) result.data[result.length] = '\0';
#else
    (void)stopping; (void)agent; (void)limit; (void)patience; (void)path; (void)serial; (void)expected;
#endif
    return result;
}

static bool live_stale(const char *path, int age) {
    struct stat status;
    time_t now = time(NULL);
    return stat(path, &status) != 0 || status.st_mtime > now || now - status.st_mtime > age;
}

/* Programme guide */

static void live_guide_free(Guide *guide) {
    if (!guide) return;
    free(guide->items);
    free(guide->text);
    free(guide->keys);
    free(guide);
}

static int64_t live_time(const char *value) {
    struct tm parts = {0};
    int year, month, day, hour, minute, second = 0, zone = 0;
    char sign = '+';
    if (sscanf(value, "%4d%2d%2d%2d%2d%2d", &year, &month, &day, &hour, &minute, &second) < 5) return 0;
    const char *space = strchr(value, ' ');
    if (space && sscanf(space + 1, "%c%4d", &sign, &zone) != 2) zone = 0;
    parts.tm_year = year - 1900;
    parts.tm_mon = month - 1;
    parts.tm_mday = day;
    parts.tm_hour = hour;
    parts.tm_min = minute;
    parts.tm_sec = second;
    int64_t offset = (zone / 100 * 60 + zone % 100) * 60;
    return (int64_t)timegm(&parts) - (sign == '-' ? -offset : offset);
}

/* Store the text of the first element with this name, or the one in the language of the interface if it is marked. */
static uint32_t live_element(Guide *guide, size_t *capacity, char *block, const char *name, size_t longest) {
    char open[24], close[24], mark[16];
    snprintf(mark, sizeof(mark), "lang=\"%s", language_code_now());
    char *start = NULL, *end = NULL;
    snprintf(open, sizeof(open), "<%s", name);
    snprintf(close, sizeof(close), "</%s>", name);
    for (char *at = block; (at = strstr(at, open)); ++at) {
        char *body = strchr(at, '>'), *finish = strstr(at, close);
        if (!body || !finish || body > finish) break;
        char *marked = strstr(at, mark);
        bool preferred = marked && marked < body;
        if (!start || preferred) {
            start = body + 1;
            end = finish;
        }
        if (preferred) break;
        at = finish;
    }
    if (!start || guide->length + longest + 8 > (48u << 20)) return 0;
    if (guide->length + longest + 8 > *capacity) {
        size_t grown = *capacity * 2 + longest + 8;
        char *text = realloc(guide->text, grown);
        if (!text) return 0;
        guide->text = text;
        *capacity = grown;
    }
    uint32_t offset = (uint32_t)guide->length;
    char *out = guide->text + offset;
    size_t used = 0;
    bool space = true;
    while (start < end && used < longest) {
        unsigned code = 0;
        static const struct { const char *name; char value; } entities[] = {
            {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}
        };
        char c = *start;
        int width = 1;
        if (c == '&') {
            for (size_t i = 0; i < 5; ++i)
                if (strncmp(start, entities[i].name, strlen(entities[i].name)) == 0) {
                    c = entities[i].value;
                    width = (int)strlen(entities[i].name);
                }
            if (width == 1 && start[1] == '#') {
                char *finish = NULL;
                code = (unsigned)strtoul(start + (start[2] == 'x' ? 3 : 2), &finish, start[2] == 'x' ? 16 : 10);
                if (finish && *finish == ';' && code >= 0xa0 && code < 0x800) {
                    out[used++] = (char)(0xc0 | code >> 6);
                    out[used++] = (char)(0x80 | (code & 0x3f));
                    start = finish + 1;
                    space = false;
                    continue;
                }
                if (finish && *finish == ';') {
                    c = code >= 32 && code < 127 ? (char)code : code >= 0x2018 && code <= 0x201b ? '\'' : ' ';
                    width = (int)(finish + 1 - start);
                }
            }
        }
        start += width;
        bool blank = isspace((unsigned char)c);
        if (blank && space) continue;
        out[used++] = blank ? ' ' : c;
        space = blank;
    }
    /* Never end inside a character. */
    while (used && start < end && ((unsigned char)*start & 0xc0) == 0x80) {
        bool lead = ((unsigned char)out[used - 1] & 0xc0) != 0x80;
        --used;
        if (lead) break;
    }
    while (used && out[used - 1] == ' ') --used;
    out[used] = '\0';
    guide->length += used + 1;
    return used ? offset : 0;
}

typedef struct {
    uint64_t name;
    int channel;
} LiveName;

static int live_name_compare(const void *left, const void *right) {
    const LiveName *a = left, *b = right;
    return a->name < b->name ? -1 : a->name > b->name ? 1 : a->channel - b->channel;
}

static int live_key_compare(const void *left, const void *right) {
    uint64_t a = *(const uint64_t *)left, b = *(const uint64_t *)right;
    return a < b ? -1 : a > b;
}

static int live_programme_compare(const void *left, const void *right) {
    const Programme *a = left, *b = right;
    if (a->channel != b->channel) return a->channel < b->channel ? -1 : 1;
    return a->start < b->start ? -1 : a->start > b->start;
}

/* Read an XMLTV file, plain or compressed, one element at a time. */
static bool live_guide_read(Live *live, Guide *guide, size_t *capacity, const LiveList *list, const LiveName *names,
                            const char *path, int64_t now) {
    gzFile file = gzopen(path, "rb");
    if (!file) return false;
    const size_t window = 1 << 20;
    char *data = malloc(window + 1);
    size_t length = 0;
    bool more = true;
    int room = 0;
    uint64_t *wanted = malloc((size_t)list->count * sizeof(*wanted) + 1);
    bool ordered = false;
    for (int i = guide->count; i > room; room = room ? room * 2 : 4096) continue;
    while (data && wanted && more && !SDL_AtomicGet(&live->stopping)) {
        int got = gzread(file, data + length, (unsigned)(window - length));
        if (got <= 0) more = false;
        else length += (size_t)got;
        for (size_t i = length - (got > 0 ? (size_t)got : 0); i < length; ++i) if (!data[i]) data[i] = ' ';
        data[length] = '\0';
        char *at = data;
        for (;;) {
            char *block = at;
            while ((block = strchr(block, '<')) && strncmp(block, "<channel ", 9) != 0 && strncmp(block, "<programme ", 11) != 0) ++block;
            bool describes = block && block[1] == 'c';
            if (!block) {
                /* Keep a tail in case a tag was cut in half. */
                size_t rest = strlen(at);
                if (rest > 16) at += rest - 16;
                break;
            }
            char *end = strstr(block, describes ? "</channel>" : "</programme>");
            if (!end) {
                at = block;
                break;
            }
            *end = '\0';
            char *head = strchr(block, '>');
            if (head && describes) {
                char *id = live_attribute(block, "id");
                uint64_t key = id ? live_hash(id) : 0;
                free(id);
                for (char *name = head; (name = strstr(name, "<display-name")); ++name) {
                    char *body = strchr(name, '>'), *close = body ? strchr(body, '<') : NULL;
                    if (!close) break;
                    *close = '\0';
                    uint64_t hash = live_name_hash(body + 1);
                    int low = 0, high = list->count;
                    while (low < high) {
                        int middle = (low + high) / 2;
                        if (names[middle].name < hash) low = middle + 1;
                        else high = middle;
                    }
                    for (; hash && low < list->count && names[low].name == hash; ++low)
                        if (!list->channels[names[low].channel].guide[0]) guide->keys[names[low].channel] = key;
                    name = close;
                }
            } else if (head) {
                if (!ordered) {
                    memcpy(wanted, guide->keys, (size_t)list->count * sizeof(*wanted));
                    qsort(wanted, (size_t)list->count, sizeof(*wanted), live_key_compare);
                    ordered = true;
                }
                char keep = head[1];
                head[1] = '\0';
                char *id = live_attribute(block, "channel"), *from = live_attribute(block, "start"), *to = live_attribute(block, "stop");
                head[1] = keep;
                Programme next = {id ? live_hash(id) : 0, from ? live_time(from) : 0, to ? live_time(to) : 0, 0, 0};
                free(id);
                free(from);
                free(to);
                bool useful = next.stop > now - 3600 && next.start < now + 36 * 3600 && next.stop > next.start &&
                              guide->count < LIVE_PROGRAMMES &&
                              bsearch(&next.channel, wanted, (size_t)list->count, sizeof(*wanted), live_key_compare);
                if (useful && guide->count == room) {
                    int grown = room ? room * 2 : 4096;
                    Programme *items = realloc(guide->items, (size_t)grown * sizeof(*items));
                    if (items) {
                        guide->items = items;
                        room = grown;
                    } else useful = false;
                }
                if (useful && (next.title = live_element(guide, capacity, head, "title", 160))) {
                    next.detail = live_element(guide, capacity, head, "desc", 400);
                    guide->items[guide->count++] = next;
                }
            }
            at = end + 1;
        }
        size_t rest = length - (size_t)(at - data);
        /* One element larger than the whole window cannot be real. Skip it. */
        if (rest == window) rest = 0;
        memmove(data, at, rest);
        length = rest;
    }
    free(data);
    free(wanted);
    gzclose(file);
    return true;
}

static Guide *live_guide_build(Live *live, const LiveList *list, char paths[][PATH_MAX], int count, int64_t now) {
    Guide *guide = calloc(1, sizeof(*guide));
    LiveName *names = malloc((size_t)list->count * sizeof(*names) + 1);
    if (!guide || !names) {
        free(names);
        free(guide);
        return NULL;
    }
    guide->keys = calloc((size_t)list->count + 1, sizeof(*guide->keys));
    guide->key_count = list->count;
    size_t capacity = 65536;
    guide->text = calloc(1, capacity);
    guide->length = 1; /* Offset 0 means there is no text. */
    if (guide->keys && guide->text) {
        for (int i = 0; i < list->count; ++i) {
            guide->keys[i] = list->channels[i].guide[0] ? live_hash(list->channels[i].guide) : 0;
            names[i] = (LiveName){live_name_hash(list->channels[i].name), i};
        }
        qsort(names, (size_t)list->count, sizeof(*names), live_name_compare);
        for (int i = 0; i < count; ++i) live_guide_read(live, guide, &capacity, list, names, paths[i], now);
        if (guide->count) qsort(guide->items, (size_t)guide->count, sizeof(*guide->items), live_programme_compare);
    }
    free(names);
    return guide;
}

/* The programme on air at a moment, or the first one after it. Returns NULL if unknown. */
static const Programme *live_programme(const Guide *guide, int channel, int64_t moment, const Programme **following) {
    if (following) *following = NULL;
    if (!guide || !guide->count || channel < 0 || channel >= guide->key_count || !guide->keys[channel]) return NULL;
    uint64_t key = guide->keys[channel];
    int low = 0, high = guide->count;
    while (low < high) {
        int middle = (low + high) / 2;
        const Programme *item = &guide->items[middle];
        if (item->channel < key || (item->channel == key && item->start <= moment)) low = middle + 1;
        else high = middle;
    }
    const Programme *before = low > 0 ? &guide->items[low - 1] : NULL;
    if (following && low < guide->count && guide->items[low].channel == key) *following = &guide->items[low];
    return before && before->channel == key && before->stop > moment ? before : NULL;
}

/* Loading thread */

/* Tests put something else in the place of the usual one. */
static const char *live_setting(const char *name, const char *usual) {
    const char *value = getenv(name);
    return value && *value ? value : usual;
}

/* The day a list was made, which stands in its second line. */
static const char *live_day(const char *data) {
    const char *line = data ? strchr(data, '\n') : NULL;
    return line && strncmp(line, "\n# 20", 5) == 0 ? line + 3 : "";
}

/* The list of the system, or a newer one from the internet. A failure is no news: there is always one to show. */
static char *live_world(Live *live, bool refresh, size_t *length, bool *changed) {
    static const LiveSource source = {SOURCE_BUILTIN, "", "builtin"};
    char path[PATH_MAX], *fresh = NULL;
    size_t count = 0;
    if (live_source_path(path, sizeof(path), &source)) {
        if (refresh) {
            Download download = live_fetch(&live->stopping, live_setting("FOS_CHANNELS_URL", LIVE_WORLD), NULL, LIVE_LIST_BYTES, 60, NULL, NULL, 0);
            if (download.status == 200 && live_day(download.data)[0] && live_write(path, download.data, download.length)) *changed = true;
            free(download.data);
        }
        fresh = live_read(path, LIVE_LIST_BYTES, &count);
    }
    char *data = live_read(live_setting("FOS_CHANNELS", LIVE_WORLD_FILE), LIVE_LIST_BYTES, length);
    if (fresh && (!data || strncmp(live_day(fresh), live_day(data), 10) >= 0)) {
        free(data);
        *length = count;
        return fresh;
    }
    free(fresh);
    if (!data && (data = strdup(live_builtin))) *length = strlen(data);
    return data;
}

typedef struct {
    int group, rank;
    char name[96];
} LiveOrder;

static int live_order_compare(const void *left, const void *right) {
    const LiveOrder *a = left, *b = right;
    int order = a->rank != b->rank ? a->rank - b->rank : a->rank == 2 ? strcmp(a->name, b->name) : 0;
    return order ? order : a->group - b->group;
}

/* The viewer's own groups stay in front. Then come the home country and the other ones by name. */
static void live_arrange(LiveList *list, const char *home) {
    static const char *const accents = "ÇçĞğİıÖöŞşÜüÂâÅåÄä", *const plain = "CcGgIiOoSsUuAaAaAa";
    LiveOrder order[LIVE_GROUPS];
    const char *groups[LIVE_GROUPS];
    int places[LIVE_GROUPS], starts[LIVE_GROUPS + 1] = {0};
    Channel *sorted = list->count ? malloc((size_t)list->count * sizeof(*sorted)) : NULL;
    if (!sorted) return;
    for (int i = 0; i < list->group_count; ++i) {
        const char *name = country_name(list->groups[i]);
        order[i] = (LiveOrder){.group = i, .rank = !name ? 0 : strcmp(list->groups[i], home) == 0 ? 1 : 2};
        size_t used = 0;
        for (const char *c = name ? name : ""; *c && used + 2 < sizeof(order[i].name);) {
            const char *accent = NULL;
            if ((unsigned char)*c >= 0xc3 && (unsigned char)*c <= 0xc5 && c[1]) {
                char letter[3] = {c[0], c[1], '\0'};
                accent = strstr(accents, letter);
            }
            if (accent) {
                /* Directly after the plain letter. */
                order[i].name[used++] = plain[(accent - accents) / 2];
                c += 2;
            } else order[i].name[used++] = *c++;
        }
    }
    qsort(order, (size_t)list->group_count, sizeof(order[0]), live_order_compare);
    for (int i = 0; i < list->group_count; ++i) {
        groups[i] = list->groups[order[i].group];
        places[order[i].group] = i;
    }
    memcpy(list->groups, groups, (size_t)list->group_count * sizeof(groups[0]));
    for (int i = 0; i < list->count; ++i) {
        list->channels[i].group_index = places[list->channels[i].group_index];
        ++starts[list->channels[i].group_index + 1];
    }
    for (int i = 0; i < list->group_count; ++i) starts[i + 1] += starts[i];
    for (int i = 0; i < list->count; ++i) sorted[starts[list->channels[i].group_index]++] = list->channels[i];
    free(list->channels);
    list->channels = sorted;
    list->capacity = list->count;
}

static LiveList *live_load(Live *live, const LiveSource *sources, int count, bool refresh, bool *changed) {
    LiveList *list = calloc(1, sizeof(*list));
    char home[sizeof(live->home)];
    if (!list) return NULL;
    SDL_LockMutex(live->mutex);
    strcpy(home, live->home);
    SDL_UnlockMutex(live->mutex);
    for (int i = 0; i < count && !SDL_AtomicGet(&live->stopping); ++i) {
        char path[PATH_MAX], *data = NULL;
        size_t length = 0;
        if (sources[i].kind == SOURCE_BUILTIN) {
            data = live_world(live, refresh, &length, changed);
        } else if (live_source_path(path, sizeof(path), &sources[i])) {
            if (sources[i].kind == SOURCE_WEB && refresh) {
                Download download = live_fetch(&live->stopping, sources[i].location, NULL, LIVE_LIST_BYTES, 60, NULL, NULL, 0);
                if (download.status == 200 && download.data && strstr(download.data, "#EXT") && live_write(path, download.data, download.length))
                    *changed = true;
                else list->failed = true;
                free(download.data);
            }
            data = live_read(path, LIVE_LIST_BYTES, &length);
        }
        if (data) data = live_utf8(data, length);
        if (data) live_parse(list, i, data, sources[i].name, sources[i].kind == SOURCE_WEB ? sources[i].location : NULL, home);
        else list->failed = true;
    }
    live_arrange(list, home);
    return list;
}

static void live_publish(Live *live, LiveList *list, Guide *guide) {
    SDL_LockMutex(live->mutex);
    if (list) {
        live_list_free(live->list);
        live_guide_free(live->guide);
        live->list = list;
        live->guide = NULL;
    }
    if (guide) {
        live_guide_free(live->guide);
        live->guide = guide;
    }
    SDL_UnlockMutex(live->mutex);
    SDL_AtomicAdd(&live->version, 1);
}

static bool live_cache(char *path, size_t size, const char *kind) {
    char pictures[PATH_MAX];
    if (!catalog_cache(pictures, sizeof(pictures))) return false;
    char *slash = strrchr(pictures, '/');
    if (slash) *slash = '\0';
    if (snprintf(path, size, "%s/%s", pictures, kind) >= (int)size) return false;
    mkdir(path, 0700);
    return true;
}

static void live_pause(Live *live, int seconds, int reload) {
    Uint64 until = SDL_GetTicks64() + (Uint64)seconds * 1000;
    SDL_LockMutex(live->mutex);
    while (!SDL_AtomicGet(&live->stopping) && SDL_AtomicGet(&live->reload) == reload && SDL_GetTicks64() < until)
        SDL_CondWaitTimeout(live->condition, live->mutex, 1000);
    SDL_UnlockMutex(live->mutex);
}

/* Load again what is missing or old, without waiting for the hour. */
static void live_wake(Live *live) {
    if (!live->mutex) return;
    SDL_LockMutex(live->mutex);
    SDL_AtomicAdd(&live->reload, 1);
    SDL_CondBroadcast(live->condition);
    SDL_UnlockMutex(live->mutex);
}

static int live_thread(void *context) {
    Live *live = context;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    while (!SDL_AtomicGet(&live->stopping)) {
        static LiveSource sources[LIVE_SOURCES];
        int reload = SDL_AtomicGet(&live->reload);
        SDL_LockMutex(live->mutex);
        bool force = live->refresh;
        live->refresh = false;
        live->loading = true;
        int count = live_sources_load(sources);
        SDL_UnlockMutex(live->mutex);

        bool changed = false, stale = false;
        LiveList *own = live_load(live, sources, count, false, &changed);
        LiveList *shown = live_load(live, sources, count, false, &changed);
        for (int i = 0; i < count; ++i) {
            char path[PATH_MAX];
            if (sources[i].kind == SOURCE_WEB && live_source_path(path, sizeof(path), &sources[i]) && live_stale(path, LIVE_LIST_AGE)) stale = true;
            if (sources[i].kind == SOURCE_BUILTIN && live_source_path(path, sizeof(path), &sources[i]) && live_stale(path, LIVE_WORLD_AGE)) stale = true;
        }
        if (shown) {
            shown->failed = shown->failed && !force && !stale; /* The download may still succeed. */
            live_publish(live, shown, NULL);
        }
        if (force || stale) {
            LiveList *fresh = live_load(live, sources, count, true, &changed);
            if (fresh) {
                bool failed = fresh->failed;
                live_list_free(own);
                own = fresh;
                shown = live_load(live, sources, count, false, &changed);
                if (shown) {
                    shown->failed = failed;
                    live_publish(live, shown, NULL);
                }
            }
        }

        char cache[PATH_MAX - 64], paths[5][PATH_MAX], extra[1024];
        int guides = 0;
        if (own && own->count && live_cache(cache, sizeof(cache), "guide")) {
            bool manual = settings_text("live_guide", extra, sizeof(extra)) && live_web(extra);
            for (int i = 0; i < own->guide_count + manual && !SDL_AtomicGet(&live->stopping); ++i) {
                const char *url = i < own->guide_count ? own->guides[i] : extra;
                char *path = paths[guides], fresh[PATH_MAX + 8];
                snprintf(path, PATH_MAX, "%s/%016llx", cache, (unsigned long long)catalog_key(url, 0));
                snprintf(fresh, sizeof(fresh), "%s.new", path);
                if (force || live_stale(path, LIVE_GUIDE_AGE)) {
                    Download download = live_fetch(&live->stopping, url, NULL, LIVE_GUIDE_BYTES, 180, fresh, &live->reload, reload);
                    if (download.status == 200) rename(fresh, path);
                    free(download.data);
                }
                if (access(path, R_OK) == 0) ++guides;
            }
            Guide *guide = guides ? live_guide_build(live, own, paths, guides, (int64_t)time(NULL)) : NULL;
            if (guide) live_publish(live, NULL, guide);
        }
        live_list_free(own);
        SDL_LockMutex(live->mutex);
        live->loading = false;
        SDL_UnlockMutex(live->mutex);
        SDL_AtomicAdd(&live->version, 1);
        live_pause(live, 3600, reload);
    }
    return 0;
}

/* Quality: the best variant that the decoder and the screen can show. 0 leaves the choice open. */
static unsigned live_quality(const char *text, int height) {
    unsigned best = 0, smallest = 0, highest = 0;
    for (const char *at = text; (at = strstr(at, "#EXT-X-STREAM-INF:")); ++at) {
        const char *end = at + strcspn(at, "\r\n"), *rate = at, *size = strstr(at, "RESOLUTION=");
        do rate = strstr(rate + 1, "BANDWIDTH="); while (rate && rate < end && rate[-1] != ':' && rate[-1] != ',');
        if (!rate || rate > end) continue;
        unsigned value = (unsigned)strtoul(rate + 10, NULL, 10);
        int w = 0, h = 0;
        if (size && size < end) sscanf(size, "RESOLUTION=%dx%d", &w, &h);
        if (h <= height && value > best) best = value;
        if (!smallest || value < smallest) smallest = value;
        if (value > highest) highest = value;
    }
    if (!best) best = smallest;
    return best == highest ? 0 : best;
}

static int tune_thread(void *context) {
    Live *live = context;
    int done = SDL_AtomicGet(&live->tune_serial);
    while (!SDL_AtomicGet(&live->stopping)) {
        SDL_LockMutex(live->mutex);
        int serial = SDL_AtomicGet(&live->tune_serial);
        if (serial == done || live->tune_state != TUNE_WORKING) {
            done = serial;
            SDL_CondWaitTimeout(live->condition, live->mutex, 1000);
            SDL_UnlockMutex(live->mutex);
            continue;
        }
        char url[4096], agent[256];
        snprintf(url, sizeof(url), "%s", live->tune_url);
        snprintf(agent, sizeof(agent), "%s", live->tune_agent);
        int height = live->tune_height;
        SDL_UnlockMutex(live->mutex);
        done = serial;

        /* Anything that is not a playlist is a continuous stream and goes to the player as it is. */
        const char *playlist = strcasestr(url, "m3u");
        Download download = {.status = 200};
        snprintf(download.address, sizeof(download.address), "%s", url);
        if (playlist) download = live_fetch(&live->stopping, url, agent, 512 << 10, 12, NULL, &live->tune_serial, serial);
        SDL_LockMutex(live->mutex);
        if (SDL_AtomicGet(&live->tune_serial) == serial) {
            /* More data than any playlist holds means that the server sends the video itself. */
            if (download.status == 200 || download.status == DOWNLOAD_LARGE) {
                live->tune_state = TUNE_READY;
                live->tune_bitrate = download.data ? live_quality(download.data, height) : 0;
            } else {
                live->tune_state = TUNE_FAILED;
                snprintf(live->tune_message, sizeof(live->tune_message), "%s",
                         download.status == 401 || download.status == 403 ? T("Yayıncı bu yayına izin vermiyor.") :
                         download.status == 404 || download.status == 410 ? T("Bu kanal şu anda yayında değil.") :
                         download.status >= 500 ? T("Yayıncının sunucusu yanıt vermiyor.") : T("Yayına ulaşılamıyor. İnternet bağlantını kontrol et."));
            }
            SDL_AtomicAdd(&live->version, 1);
        }
        SDL_UnlockMutex(live->mutex);
        free(download.data);
    }
    return 0;
}

static void live_tune(Live *live, const Channel *channel, int height) {
    SDL_LockMutex(live->mutex);
    SDL_AtomicAdd(&live->tune_serial, 1);
    live->tune_state = channel ? TUNE_WORKING : TUNE_IDLE;
    if (channel) {
        snprintf(live->tune_url, sizeof(live->tune_url), "%s", channel->url);
        snprintf(live->tune_agent, sizeof(live->tune_agent), "%s", channel->agent);
        live->tune_height = height;
    }
    SDL_CondBroadcast(live->condition);
    SDL_UnlockMutex(live->mutex);
}

/* Logos */

static SDL_Surface *logo_load(const char *path) {
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, LOGO_W, LOGO_H, 32, SDL_PIXELFORMAT_ARGB8888);
    FILE *file = surface ? fopen(path, "rb") : NULL;
    bool ok = file != NULL;
    for (int y = 0; ok && y < LOGO_H; ++y)
        ok = fread((Uint8 *)surface->pixels + y * surface->pitch, 4, LOGO_W, file) == LOGO_W;
    if (file) fclose(file);
    if (ok) return surface;
    SDL_FreeSurface(surface);
    return NULL;
}

/* Pictures from the web are decoded in a short-lived process of their own. */
static bool logo_decode(Live *live, const char *source, const char *target) {
    extern char **environ;
    char *arguments[] = {"fos-shell", "--logo", (char *)source, (char *)target, NULL};
    pid_t child;
    int status = 0;
    if (posix_spawn(&child, "/proc/self/exe", NULL, NULL, arguments, environ) != 0) return false;
    for (Uint64 deadline = SDL_GetTicks64() + 8000;;) {
        pid_t result = waitpid(child, &status, WNOHANG);
        if (result == child) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (result < 0 && errno != EINTR) return false;
        if (SDL_GetTicks64() > deadline || SDL_AtomicGet(&live->stopping)) {
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            return false;
        }
        SDL_Delay(20);
    }
}

/* Forget logos that have not been drawn from the network for a month, and very large collections. */
static void logo_trim(const char *cache) {
    char path[PATH_MAX];
    struct dirent *entry;
    struct stat status;
    int count = 0;
    DIR *directory = opendir(cache);
    while (directory && (entry = readdir(directory))) {
        if (entry->d_name[0] == '.' || snprintf(path, sizeof(path), "%s/%s", cache, entry->d_name) >= (int)sizeof(path)) continue;
        if (lstat(path, &status) == 0 && (++count > 2000 || time(NULL) - status.st_mtime > 30 * 86400)) unlink(path);
    }
    if (directory) closedir(directory);
}

static int logo_thread(void *context) {
    Live *live = context;
    char cache[PATH_MAX - 64];
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    if (!live_cache(cache, sizeof(cache), "logos")) return 0;
    logo_trim(cache);
    while (!SDL_AtomicGet(&live->stopping)) {
        SDL_LockMutex(live->mutex);
        if (!live->wanted_count || live->logo_count == LOGO_QUEUE || SDL_AtomicGet(&live->playing)) {
            SDL_CondWaitTimeout(live->condition, live->mutex, 1000);
            SDL_UnlockMutex(live->mutex);
            continue;
        }
        /* The newest request is the one on the screen now. */
        LogoRequest request = live->wanted[--live->wanted_count];
        SDL_UnlockMutex(live->mutex);
        char target[PATH_MAX], source[PATH_MAX];
        snprintf(target, sizeof(target), "%s/%016llx", cache, (unsigned long long)request.key);
        snprintf(source, sizeof(source), "%s/.download", cache);
        SDL_Surface *surface = logo_load(target);
        if (!surface) {
            Download download = live_fetch(&live->stopping, request.url, NULL, 4 << 20, 10, source, NULL, 0);
            if (download.status == 200 && logo_decode(live, source, target)) surface = logo_load(target);
            unlink(source);
        }
        SDL_LockMutex(live->mutex);
        live->logos[live->logo_count++] = (LogoResult){request.key, surface};
        SDL_UnlockMutex(live->mutex);
        SDL_AtomicAdd(&live->version, 1);
    }
    return 0;
}

static void logo_request(Live *live, uint64_t key, const char *url) {
    if (!live->mutex || strlen(url) >= sizeof(live->wanted[0].url)) return;
    SDL_LockMutex(live->mutex);
    if (live->wanted_count == LOGO_QUEUE) memmove(live->wanted, live->wanted + 1, --live->wanted_count * sizeof(live->wanted[0]));
    LogoRequest *request = &live->wanted[live->wanted_count++];
    request->key = key;
    strcpy(request->url, url);
    SDL_CondBroadcast(live->condition);
    SDL_UnlockMutex(live->mutex);
}

/* Child process: fit one picture into a small transparent canvas. */
static int logo_main(const char *source, const char *target) {
#ifdef FOS_HAVE_GSTREAMER
    if (nice(10) < 0) errno = 0;
    if (!player_library()) return 1;
    player_decoder_policy(true);
    GError *error = NULL;
    GstElement *pipeline = gst_parse_launch("filesrc name=in ! decodebin ! videoconvert ! video/x-raw,format=BGRA,"
        "width=(int)[1,4096],height=(int)[1,4096] ! appsink name=out sync=false max-buffers=1", &error);
    if (!pipeline || error) return 1;
    GstElement *input = gst_bin_get_by_name(GST_BIN(pipeline), "in"), *output = gst_bin_get_by_name(GST_BIN(pipeline), "out");
    g_object_set(input, "location", source, NULL);
    gst_element_set_state(pipeline, GST_STATE_PAUSED);
    GstSample *sample = gst_app_sink_try_pull_preroll(GST_APP_SINK(output), 6 * GST_SECOND);
    GstVideoInfo info;
    GstVideoFrame frame;
    if (!sample || !gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) ||
        !gst_video_frame_map(&frame, &info, gst_sample_get_buffer(sample), GST_MAP_READ)) return 1;
    int width = GST_VIDEO_INFO_WIDTH(&info), height = GST_VIDEO_INFO_HEIGHT(&info), stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
    const unsigned char *pixels = GST_VIDEO_FRAME_PLANE_DATA(&frame, 0);
    double step = fmax((double)width / LOGO_W, (double)height / LOGO_H);
    double left = (width - step * LOGO_W) / 2, top = (height - step * LOGO_H) / 2;
    static unsigned char canvas[LOGO_H][LOGO_W][4];
    for (int y = 0; y < LOGO_H; ++y)
        for (int x = 0; x < LOGO_W; ++x) {
            double px = left + (x + 0.5) * step, py = top + (y + 0.5) * step;
            if (px < 0 || py < 0 || px >= width || py >= height) continue;
            int x0 = (int)fmax(0, px - step / 2), x1 = (int)fmin(width - 1, px + step / 2);
            int y0 = (int)fmax(0, py - step / 2), y1 = (int)fmin(height - 1, py + step / 2);
            unsigned long sum[4] = {0}, count = 0;
            for (int sy = y0; sy <= y1; ++sy)
                for (int sx = x0; sx <= x1; ++sx, ++count) {
                    const unsigned char *p = pixels + (size_t)sy * (size_t)stride + (size_t)sx * 4;
                    for (int c = 0; c < 3; ++c) sum[c] += (unsigned long)p[c] * p[3];
                    sum[3] += p[3];
                }
            for (int c = 0; c < 3; ++c) canvas[y][x][c] = sum[3] ? (unsigned char)(sum[c] / sum[3]) : 0;
            canvas[y][x][3] = (unsigned char)(sum[3] / count);
        }
    bool ok = live_write(target, canvas, sizeof(canvas));
    fflush(NULL);
    _exit(ok ? 0 : 1);
#else
    (void)source;
    (void)target;
    return 1;
#endif
}

/* Life cycle */

static void live_reload(Live *live, bool refresh) {
    if (!live->mutex) return;
    SDL_LockMutex(live->mutex);
    live->refresh = live->refresh || refresh;
    live->loading = true;
    SDL_AtomicAdd(&live->reload, 1);
    SDL_CondBroadcast(live->condition);
    SDL_UnlockMutex(live->mutex);
}

/* Put the channels of this country first. */
static void live_home(Live *live, const char *code) {
    bool same = strcmp(live->home, code) == 0;
    if (live->mutex) SDL_LockMutex(live->mutex);
    snprintf(live->home, sizeof(live->home), "%s", code);
    if (live->mutex) SDL_UnlockMutex(live->mutex);
    if (!same) live_reload(live, false);
}

static bool live_start(Live *live) {
    live->mutex = SDL_CreateMutex();
    live->condition = SDL_CreateCond();
    if (!live->mutex || !live->condition) return false;
    live->threads[0] = SDL_CreateThread(live_thread, "fos-live", live);
    live->threads[1] = SDL_CreateThread(tune_thread, "fos-tune", live);
    live->threads[2] = SDL_CreateThread(logo_thread, "fos-logos", live);
    return live->threads[0] && live->threads[1] && live->threads[2];
}

static void live_stop(Live *live) {
    SDL_AtomicSet(&live->stopping, 1);
    if (live->mutex && live->condition) {
        SDL_LockMutex(live->mutex);
        SDL_CondBroadcast(live->condition);
        SDL_UnlockMutex(live->mutex);
    }
    for (int i = 0; i < 3; ++i) if (live->threads[i]) SDL_WaitThread(live->threads[i], NULL);
    for (int i = 0; i < live->logo_count; ++i) SDL_FreeSurface(live->logos[i].surface);
    live_list_free(live->list);
    live_guide_free(live->guide);
    if (live->condition) SDL_DestroyCond(live->condition);
    if (live->mutex) SDL_DestroyMutex(live->mutex);
    memset(live, 0, sizeof(*live));
}

#endif
