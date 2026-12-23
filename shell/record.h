#ifndef FOS_RECORD_H
#define FOS_RECORD_H

/*
 * A copy of a live channel on the disk, for recordings and for going on after a pause.
 * Nearly all channels are HLS: a playlist that names short files. A thread stores those
 * files as they are and writes a playlist of its own beside them, which the player reads
 * like any other channel, also while it still grows. Nothing is decoded or converted.
 */

#include "live.h"

#define RECORDINGS 100
#define RECORD_ROOM 1000000000.0   /* Bytes that always stay free. */
#define RECORD_SHIFT_KEEP 5400     /* Seconds behind the viewer that a pause keeps. */
#define RECORD_SHIFT_MOST 14400    /* Seconds that a pause may last. */
#define RECORD_ITEMS 40000

typedef struct {
    const char *url;
    const char *map; /* The head of fragmented MP4 files. */
    double seconds;
    bool broken; /* The clock of the stream starts anew here. */
} RecordItem;

typedef struct {
    RecordItem *items; /* These point into the text of the playlist. */
    int count;
    int64_t sequence; /* The number of the first item. */
    double target;
    bool ended;
    bool locked;  /* Encrypted. The publisher does not want copies. */
    bool unknown; /* Parts of one large file, or no playlist at all. */
} RecordList;

typedef struct {
    char file[24];
    char map[24];
    double seconds;
    bool broken;
} RecordPart;

typedef struct {
    char url[4096];
    char letter;
    char map_url[1024], map[24];
    int64_t last; /* The number of the newest file that was taken, or -1. */
    int number, maps, lost;
    bool broken;
    RecordPart *parts;
    int count, capacity;
    int64_t dropped;
    double seconds; /* Of everything that was ever taken. */
    double dropped_seconds;
} RecordTrack;

typedef enum { RECORD_IDLE, RECORD_OPENING, RECORD_RUNNING, RECORD_DONE, RECORD_FAILED } RecordState;

typedef struct {
    SDL_Thread *thread;
    SDL_mutex *mutex;
    SDL_atomic_t stop;
    SDL_atomic_t *news; /* Counted up when the state changes. */
    /* The order */
    char folder[PATH_MAX];
    char url[4096];
    char agent[256];
    uint64_t channel;
    int height;
    double back;   /* Seconds before now that are wanted too. */
    bool keep;     /* A recording. Otherwise old parts are thrown away. */
    int64_t until; /* 0 goes on until it is stopped. */
    /* The result, under the mutex */
    RecordState state;
    double seconds;
    double first;  /* What was there at the start. */
    double target;
    double watched; /* Where the viewer is. */
    char message[160];
} Recorder;

typedef struct {
    char folder[PATH_MAX];
    char channel[128];
    char title[256];
    uint64_t key;
    int64_t at;
    double seconds;
    double bytes;
} Recording;

static bool record_directory(char *path, size_t size) {
    const char *set = getenv("FOS_RECORDINGS_DIR");
    if (snprintf(path, size, "%s", set && *set ? set : "/var/lib/fos/recordings") >= (int)size) return false;
    return mkdir(path, 0700) == 0 || errno == EEXIST;
}

/* Remove a folder with nothing but files in it. */
static bool record_remove(const char *folder) {
    DIR *directory = opendir(folder);
    if (!directory) return errno == ENOENT;
    struct dirent *entry;
    while ((entry = readdir(directory)))
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0) unlinkat(dirfd(directory), entry->d_name, 0);
    closedir(directory);
    return rmdir(folder) == 0;
}

/* The value of an attribute, without quotes. */
static bool record_attribute(const char *line, const char *name, char *value, size_t size) {
    size_t length = strlen(name);
    for (const char *at = strchr(line, ':'); at && *at;) {
        ++at;
        bool match = strncmp(at, name, length) == 0 && at[length] == '=';
        const char *start = at + strcspn(at, "="), *end;
        if (!*start) return false;
        ++start;
        if (*start == '"') {
            ++start;
            end = start + strcspn(start, "\"");
        } else end = start + strcspn(start, ",");
        if (match) return snprintf(value, size, "%.*s", (int)(end - start), start) < (int)size;
        at = end + strcspn(end, ",");
    }
    return false;
}

/* Read a playlist of files. The text is cut into lines and has to stay as long as the list. */
static RecordList record_parse(char *text) {
    RecordList list = {.target = 6};
    int capacity = 0;
    double seconds = 0;
    bool broken = false, headed = false;
    const char *map = NULL;
    char *rest = text + (strncmp(text, "\xef\xbb\xbf", 3) == 0 ? 3 : 0), *line;
    while ((line = strsep(&rest, "\n"))) {
        line[strcspn(line, "\r")] = '\0';
        char value[1100];
        if (!headed) {
            if (strncmp(line, "#EXTM3U", 7) != 0) break;
            headed = true;
        } else if (strncmp(line, "#EXTINF:", 8) == 0) seconds = g_ascii_strtod(line + 8, NULL);
        else if (strncmp(line, "#EXT-X-TARGETDURATION:", 22) == 0) list.target = SDL_clamp(g_ascii_strtod(line + 22, NULL), 1, 60);
        else if (strncmp(line, "#EXT-X-MEDIA-SEQUENCE:", 22) == 0) list.sequence = strtoll(line + 22, NULL, 10);
        else if (strcmp(line, "#EXT-X-ENDLIST") == 0) list.ended = true;
        else if (strcmp(line, "#EXT-X-DISCONTINUITY") == 0) broken = true;
        else if (strncmp(line, "#EXT-X-KEY:", 11) == 0) {
            if (!record_attribute(line, "METHOD", value, sizeof(value)) || strcmp(value, "NONE") != 0) list.locked = true;
        } else if (strncmp(line, "#EXT-X-BYTERANGE", 16) == 0) list.unknown = true;
        else if (strncmp(line, "#EXT-X-MAP:", 11) == 0) {
            if (strstr(line, "BYTERANGE=")) list.unknown = true;
            char *start = strstr(line, "URI=\"");
            if (!start) continue;
            start[5 + strcspn(start + 5, "\"")] = '\0';
            map = start + 5;
        } else if (*line && *line != '#') {
            if (!(seconds > 0 && seconds < 120)) seconds = list.target;
            if (list.count == capacity) {
                int wanted = capacity ? capacity * 2 : 64;
                RecordItem *grown = wanted > RECORD_ITEMS * 2 ? NULL : realloc(list.items, (size_t)wanted * sizeof(*grown));
                if (!grown) break;
                list.items = grown;
                capacity = wanted;
            }
            list.items[list.count++] = (RecordItem){line, map, seconds, broken};
            seconds = 0;
            broken = false;
        }
    }
    if (!headed) list.unknown = true;
    return list;
}

#ifdef FOS_HAVE_GSTREAMER
static bool record_join(const char *base, const char *address, char *url, size_t size) {
    char *joined = gst_uri_join_strings(base, address);
    bool ok = joined && live_web(joined) && snprintf(url, size, "%s", joined) < (int)size;
    g_free(joined);
    return ok;
}

/* From a list of qualities choose what the player would show. False if it is no such list. */
static bool record_choose(char *text, const char *base, int height, char *picture, char *sound, size_t size) {
    if (!strstr(text, "#EXT-X-STREAM-INF:")) return false;
    player_edit_playlist(text, live_quality(text, height));
    unsigned long best = 0;
    bool next = false, found = false;
    char group[128] = "", value[2048], *copy = strdup(text), *rest = copy, *line;
    *sound = '\0';
    while (copy && (line = strsep(&rest, "\n"))) {
        line[strcspn(line, "\r")] = '\0';
        if (strncmp(line, "#EXT-X-STREAM-INF:", 18) == 0) {
            unsigned long rate = player_variant_bitrate(line);
            next = !found || rate > best;
            if (!next) continue;
            best = rate;
            if (!record_attribute(line, "AUDIO", group, sizeof(group))) group[0] = '\0';
        } else if (next && *line && *line != '#') {
            found = record_join(base, line, picture, size);
            next = false;
        }
    }
    free(copy);
    bool usual = false;
    for (rest = text; group[0] && found && (line = strsep(&rest, "\n"));) {
        line[strcspn(line, "\r")] = '\0';
        if (strncmp(line, "#EXT-X-MEDIA:", 13) != 0 || !record_attribute(line, "TYPE", value, sizeof(value)) || strcmp(value, "AUDIO") != 0 ||
            !record_attribute(line, "GROUP-ID", value, sizeof(value)) || strcmp(value, group) != 0) continue;
        bool first = record_attribute(line, "DEFAULT", value, sizeof(value)) && strcmp(value, "YES") == 0;
        if ((*sound && (usual || !first)) || !record_attribute(line, "URI", value, sizeof(value)) || !record_join(base, value, sound, size)) continue;
        usual = first;
    }
    return found;
}

static bool record_write(const Recorder *recorder, const RecordTrack *track, bool ended) {
    GString *text = g_string_new("#EXTM3U\n#EXT-X-VERSION:7\n");
    double target = 1;
    const char *map = "";
    for (int i = 0; i < track->count; ++i) if (track->parts[i].seconds > target) target = track->parts[i].seconds;
    g_string_append_printf(text, "#EXT-X-TARGETDURATION:%d\n#EXT-X-MEDIA-SEQUENCE:%lld\n", (int)ceil(target), (long long)track->dropped);
    for (int i = 0; i < track->count; ++i) {
        const RecordPart *part = &track->parts[i];
        char seconds[G_ASCII_DTOSTR_BUF_SIZE];
        if (part->broken && i) g_string_append(text, "#EXT-X-DISCONTINUITY\n");
        if (strcmp(part->map, map) != 0) g_string_append_printf(text, "#EXT-X-MAP:URI=\"%s\"\n", map = part->map);
        g_string_append_printf(text, "#EXTINF:%s,\n%s\n", g_ascii_formatd(seconds, sizeof(seconds), "%.3f", part->seconds), part->file);
    }
    if (ended) g_string_append(text, "#EXT-X-ENDLIST\n");
    char path[PATH_MAX + 32];
    snprintf(path, sizeof(path), "%s/%c.m3u8", recorder->folder, track->letter);
    bool ok = live_write(path, text->str, text->len);
    g_string_free(text, TRUE);
    return ok;
}

static void record_say(Recorder *recorder, RecordState state, const char *message) {
    SDL_LockMutex(recorder->mutex);
    recorder->state = state;
    if (message) snprintf(recorder->message, sizeof(recorder->message), "%s", message);
    SDL_UnlockMutex(recorder->mutex);
    if (recorder->news) SDL_AtomicAdd(recorder->news, 1);
}

static bool record_full(const Recorder *recorder) {
    struct statvfs space;
    return statvfs(recorder->folder, &space) == 0 && (double)space.f_bavail * (double)space.f_frsize < RECORD_ROOM;
}

/* Fetch one file of the channel. Returns the status of the server. */
static int record_fetch(Recorder *recorder, const char *base, const char *address, const char *name) {
    char url[4096], path[PATH_MAX + 32];
    if (!record_join(base, address, url, sizeof(url))) return 404;
    snprintf(path, sizeof(path), "%s/%s", recorder->folder, name);
    Download file = live_fetch(&recorder->stop, url, recorder->agent, 96 << 20, 25, path, NULL, 0);
    free(file.data);
    return file.status;
}

/* Take what is new. Returns false when nothing could be reached. */
static bool record_take(Recorder *recorder, RecordTrack *track, const RecordTrack *leader, double *wait, bool *ended, const char **refused) {
    Download page = live_fetch(&recorder->stop, track->url, recorder->agent, 8 << 20, 12, NULL, NULL, 0);
    if (page.status != 200 || !page.data) {
        free(page.data);
        return false;
    }
    RecordList list = record_parse(page.data);
    bool ok = true;
    if (list.locked) *refused = T("Yayıncı bu kanalı şifreli gönderiyor, kopyası tutulamaz.");
    else if (list.unknown) *refused = T("Bu kanalın yayın türü kaydedilemiyor.");
    int64_t end = list.sequence + list.count;
    if (*refused || !list.count) goto out;
    *wait = list.target / 2;
    if (track->last < 0) {
        int start = list.count;
        double back = recorder->back + list.target * 5;
        while (start > 0 && back > 0) back -= list.items[--start].seconds;
        /* Sound in files of its own has to start with the same file as the picture. */
        if (leader && leader->last >= 0) {
            int64_t first = leader->last - leader->number + 1;
            if (first >= list.sequence && first < end) start = (int)(first - list.sequence);
        }
        track->last = list.sequence + start - 1;
        if (!leader) {
            double first = 0;
            for (int i = start; i < list.count; ++i) first += list.items[i].seconds;
            SDL_LockMutex(recorder->mutex);
            recorder->first = first;
            recorder->target = list.target;
            SDL_UnlockMutex(recorder->mutex);
        }
    } else if (end - 1 < track->last) {
        /* The publisher counts from the start again. An old copy of the list may also do this for a moment. */
        if (++track->lost < 4) goto out;
        track->last = end - 2;
        track->broken = true;
    }
    track->lost = 0;
    for (int64_t number = track->last + 1 > list.sequence ? track->last + 1 : list.sequence; number < end && !SDL_AtomicGet(&recorder->stop); ++number) {
        const RecordItem *item = &list.items[number - list.sequence];
        if (number != track->last + 1) track->broken = true; /* Some files are gone already. */
        RecordPart part = {.seconds = item->seconds, .broken = item->broken || track->broken};
        if (item->map) {
            if (strcmp(item->map, track->map_url) != 0) {
                snprintf(track->map, sizeof(track->map), "%c-head%d.mp4", track->letter, track->maps++);
                if (record_fetch(recorder, page.address, item->map, track->map) != 200) {
                    track->map_url[0] = '\0';
                    ok = false;
                    break;
                }
                snprintf(track->map_url, sizeof(track->map_url), "%s", item->map);
            }
            snprintf(part.map, sizeof(part.map), "%s", track->map);
        }
        snprintf(part.file, sizeof(part.file), "%c%06d.%s", track->letter, track->number, item->map ? "m4s" : "ts");
        int status = record_fetch(recorder, page.address, item->url, part.file);
        if (SDL_AtomicGet(&recorder->stop) && status != 200) break;
        if (status == 404 || status == 410) {
            track->last = number;
            track->broken = true;
            ++track->number;
            continue;
        }
        if (status != 200) {
            ok = false;
            break;
        }
        if (track->count == track->capacity) {
            int wanted = track->capacity ? track->capacity * 2 : 256;
            RecordPart *grown = realloc(track->parts, (size_t)wanted * sizeof(*grown));
            if (!grown) {
                ok = false;
                break;
            }
            track->parts = grown;
            track->capacity = wanted;
        }
        track->parts[track->count++] = part;
        track->seconds += part.seconds;
        track->last = number;
        track->broken = false;
        ++track->number;
        if (!record_write(recorder, track, false)) {
            ok = false;
            break;
        }
        if (!leader) {
            SDL_LockMutex(recorder->mutex);
            recorder->seconds = track->seconds;
            SDL_UnlockMutex(recorder->mutex);
        }
        if (record_full(recorder)) break;
    }
    if (list.ended && track->last >= end - 1) *ended = true;
out:
    free(list.items);
    free(page.data);
    return ok;
}

/* A pause does not need what the viewer has left far behind. */
static void record_trim(Recorder *recorder, RecordTrack *track, double watched) {
    int count = 0;
    while (count < track->count - 8 && track->dropped_seconds + track->parts[count].seconds < watched - RECORD_SHIFT_KEEP) {
        char path[PATH_MAX + 32];
        snprintf(path, sizeof(path), "%s/%s", recorder->folder, track->parts[count].file);
        unlink(path);
        track->dropped_seconds += track->parts[count++].seconds;
    }
    if (!count) return;
    memmove(track->parts, track->parts + count, (size_t)(track->count - count) * sizeof(*track->parts));
    track->count -= count;
    track->dropped += count;
    record_write(recorder, track, false);
}

static int record_thread(void *context) {
    Recorder *recorder = context;
    RecordTrack *tracks = calloc(2, sizeof(*tracks));
    const char *refused = NULL;
    char path[PATH_MAX + 32];
    int count = 0, failures = 0;
    bool ended = false;
    if (!tracks) refused = T("Kayıt başlatılamadı.");
    else {
        tracks[0].letter = 'v';
        tracks[1].letter = 'a';
        tracks[0].last = tracks[1].last = -1;
        if (!strcasestr(recorder->url, "m3u")) refused = T("Bu kanalın yayın türü kaydedilemiyor.");
    }
    while (!refused && !ended && !SDL_AtomicGet(&recorder->stop)) {
        double wait = 2;
        bool ok = true;
        if (!count) {
            Download page = live_fetch(&recorder->stop, recorder->url, recorder->agent, 8 << 20, 12, NULL, NULL, 0);
            ok = page.status == 200 && page.data;
            if (page.status == DOWNLOAD_LARGE) refused = T("Bu kanalın yayın türü kaydedilemiyor.");
            if (ok) {
                bool chosen = record_choose(page.data, page.address, recorder->height, tracks[0].url, tracks[1].url, sizeof(tracks[0].url));
                if (!chosen) snprintf(tracks[0].url, sizeof(tracks[0].url), "%s", page.address);
                count = chosen && tracks[1].url[0] ? 2 : 1;
                if (count == 2) {
                    static const char master[] = "#EXTM3U\n#EXT-X-VERSION:7\n"
                        "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"a\",NAME=\"a\",DEFAULT=YES,AUTOSELECT=YES,URI=\"a.m3u8\"\n"
                        "#EXT-X-STREAM-INF:BANDWIDTH=5000000,AUDIO=\"a\"\nv.m3u8\n";
                    snprintf(path, sizeof(path), "%s/both.m3u8", recorder->folder);
                    ok = live_write(path, master, sizeof(master) - 1);
                }
            }
            free(page.data);
        }
        bool over[2] = {false, count < 2};
        for (int i = 0; i < count && ok && !refused; ++i) ok = record_take(recorder, &tracks[i], i ? &tracks[0] : NULL, &wait, &over[i], &refused);
        ended = over[0] && over[1];
        if (ok && recorder->state == RECORD_OPENING && tracks[0].count && (count < 2 || tracks[1].count)) record_say(recorder, RECORD_RUNNING, NULL);
        failures = ok ? 0 : failures + 1;
        /* Addresses with a limited life are asked for again. Later files continue the same recording. */
        if (failures && failures % 4 == 0 && count == 1 && tracks[0].count) {
            count = 0;
            tracks[0].last = tracks[0].last > 0 ? tracks[0].last : -1;
        }
        if (failures >= (tracks[0].count ? 60 : 4)) refused = T("Yayına ulaşılamadığı için kayıt durdu.");
        if (record_full(recorder)) refused = T("Disk dolduğu için kayıt durdu.");
        if (recorder->until && (int64_t)time(NULL) >= recorder->until) ended = true;
        if (!recorder->keep) {
            SDL_LockMutex(recorder->mutex);
            double watched = recorder->watched;
            SDL_UnlockMutex(recorder->mutex);
            for (int i = 0; i < count; ++i) record_trim(recorder, &tracks[i], watched);
            if (tracks[0].seconds - watched > RECORD_SHIFT_MOST) ended = true;
        }
        Uint64 next = SDL_GetTicks64() + (Uint64)(SDL_clamp(failures ? 3 : wait, 1, 5) * 1000);
        while (!refused && !ended && !SDL_AtomicGet(&recorder->stop) && SDL_GetTicks64() < next) SDL_Delay(50);
    }
    bool any = tracks && tracks[0].count;
    for (int i = 0; any && i < (tracks[1].count ? 2 : 1); ++i) record_write(recorder, &tracks[i], true);
    if (tracks) {
        fprintf(stderr, "FOS_RECORD %s seconds=%.0f files=%d keep=%d\n", any ? "done" : "empty", tracks[0].seconds, tracks[0].number, recorder->keep);
        free(tracks[0].parts);
        free(tracks[1].parts);
        free(tracks);
    }
    record_say(recorder, any ? RECORD_DONE : RECORD_FAILED, refused ? refused : "");
    return 0;
}
#endif

static RecordState record_state(Recorder *recorder) {
    if (!recorder->thread) return RECORD_IDLE;
    SDL_LockMutex(recorder->mutex);
    RecordState state = recorder->state;
    SDL_UnlockMutex(recorder->mutex);
    return state;
}

static bool record_active(Recorder *recorder) {
    RecordState state = record_state(recorder);
    return state == RECORD_OPENING || state == RECORD_RUNNING;
}

/* End the thread. The files stay. Waits at most for the time that a download needs to notice. */
static void record_end(Recorder *recorder) {
    if (!recorder->thread) return;
    SDL_AtomicSet(&recorder->stop, 1);
    SDL_WaitThread(recorder->thread, NULL);
    recorder->thread = NULL;
}

/* The folder, the channel and the wishes have to be set before. */
static bool record_begin(Recorder *recorder) {
    if (recorder->thread) return false;
    if (!recorder->mutex) recorder->mutex = SDL_CreateMutex();
    if (!recorder->mutex || (mkdir(recorder->folder, 0700) != 0 && errno != EEXIST)) return false;
    SDL_AtomicSet(&recorder->stop, 0);
    recorder->state = RECORD_OPENING;
    recorder->seconds = recorder->first = recorder->watched = 0;
    recorder->target = 6;
    recorder->message[0] = '\0';
#ifdef FOS_HAVE_GSTREAMER
    recorder->thread = SDL_CreateThread(record_thread, "record", recorder);
#endif
    return recorder->thread != NULL;
}

/* Close a copy of the lists of a recording that still grows, so that it plays from its start. */
static bool record_snapshot(const char *folder) {
    static const char *const names[] = {"v.m3u8", "a.m3u8", "both.m3u8"};
    bool ok = false;
    for (int i = 0; i < 3; ++i) {
        char path[PATH_MAX + 32];
        snprintf(path, sizeof(path), "%s/%s", folder, names[i]);
        size_t length = 0;
        char *text = live_read(path, 8 << 20, &length);
        if (!text) continue;
        GString *copy = g_string_new(NULL);
        if (i < 2) g_string_append_printf(copy, "%s#EXT-X-ENDLIST\n", text);
        else {
            char *sound = strstr(text, "\"a.m3u8\""), *picture = strstr(text, "\nv.m3u8");
            if (sound && picture) g_string_append_printf(copy, "%.*s\"now-a.m3u8\"%.*s\nnow-v.m3u8\n", (int)(sound - text), text, (int)(picture - sound - 8), sound + 8);
        }
        snprintf(path, sizeof(path), "%s/now-%s", folder, names[i]);
        ok = live_write(path, copy->str, copy->len) && (i || true);
        g_string_free(copy, TRUE);
        free(text);
        if (!ok) return false;
    }
    return ok;
}

/* The address for the player. */
static bool record_address(const char *folder, char *uri, size_t size) {
#ifdef FOS_HAVE_GSTREAMER
    char path[PATH_MAX + 32];
    snprintf(path, sizeof(path), "%s/both.m3u8", folder);
    if (access(path, R_OK) != 0) snprintf(path, sizeof(path), "%s/v.m3u8", folder);
    char *made = access(path, R_OK) == 0 ? gst_filename_to_uri(path, NULL) : NULL;
    bool ok = made && snprintf(uri, size, "%s", made) < (int)size;
    g_free(made);
    return ok;
#else
    (void)folder; (void)uri; (void)size;
    return false;
#endif
}

/* The stored recordings, newest first. */

static int record_compare(const void *left, const void *right) {
    int64_t a = ((const Recording *)left)->at, b = ((const Recording *)right)->at;
    return (a < b) - (a > b);
}

static bool record_info_save(const Recording *item) {
    char path[PATH_MAX + 32], text[512];
    snprintf(path, sizeof(path), "%s/info", item->folder);
    int length = snprintf(text, sizeof(text), "%016llx\n%lld\n%s\n%s\n", (unsigned long long)item->key, (long long)item->at, item->channel, item->title);
    return length < (int)sizeof(text) && live_write(path, text, (size_t)length);
}

/* Add up a playlist of ours. A list without an end is left from a power cut and is closed, unless it still grows. */
static double record_length(const char *folder, char letter, bool growing) {
    char path[PATH_MAX + 32];
    snprintf(path, sizeof(path), "%s/%c.m3u8", folder, letter);
    size_t length = 0;
    char *text = live_read(path, 8 << 20, &length);
    double seconds = 0;
    if (!text) return 0;
    for (const char *at = text; (at = strstr(at, "#EXTINF:")); ++at) seconds += g_ascii_strtod(at + 8, NULL);
    if (!growing && !strstr(text, "#EXT-X-ENDLIST")) {
        FILE *file = fopen(path, "a");
        if (file) {
            fputs("#EXT-X-ENDLIST\n", file);
            fclose(file);
        }
    }
    free(text);
    return seconds;
}

static int record_list(Recording *items, int most, const char *growing) {
    char root[PATH_MAX];
    DIR *directory = record_directory(root, sizeof(root)) ? opendir(root) : NULL;
    struct dirent *entry;
    int count = 0;
    while (directory && count < most && (entry = readdir(directory))) {
        if (entry->d_name[0] == '.') continue;
        Recording *item = &items[count];
        memset(item, 0, sizeof(*item));
        char path[PATH_MAX + 32];
        if (snprintf(item->folder, sizeof(item->folder), "%s/%s", root, entry->d_name) >= (int)sizeof(item->folder)) continue;
        snprintf(path, sizeof(path), "%s/info", item->folder);
        FILE *file = fopen(path, "r");
        if (!file) continue;
        unsigned long long key = 0;
        long long at = 0;
        bool ok = fscanf(file, "%llx\n%lld\n", &key, &at) == 2 && fgets(item->channel, sizeof(item->channel), file);
        if (ok && !fgets(item->title, sizeof(item->title), file)) item->title[0] = '\0';
        fclose(file);
        if (!ok) continue;
        item->channel[strcspn(item->channel, "\n")] = item->title[strcspn(item->title, "\n")] = '\0';
        item->key = key;
        item->at = at;
        bool grows = growing && strcmp(growing, item->folder) == 0;
        item->seconds = record_length(item->folder, 'v', grows);
        record_length(item->folder, 'a', grows);
        if (item->seconds <= 0 && !grows) {
            record_remove(item->folder);
            continue;
        }
        DIR *files = opendir(item->folder);
        struct dirent *part;
        struct stat status;
        while (files && (part = readdir(files)))
            if (part->d_name[0] != '.' && fstatat(dirfd(files), part->d_name, &status, 0) == 0) item->bytes += (double)status.st_size;
        if (files) closedir(files);
        ++count;
    }
    if (directory) closedir(directory);
    qsort(items, (size_t)count, sizeof(*items), record_compare);
    return count;
}

#endif