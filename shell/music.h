#ifndef FOS_MUSIC_H
#define FOS_MUSIC_H

/*
 * The music of the viewer: tracks, albums and artists. The archive thread finds the files, a separate process
 * reads their tags, and a thread puts the albums together. An album that was copied from a CD without names is
 * looked up at MusicBrainz by the lengths of its tracks, which are different for every disc. Only these lengths
 * are sent. Included by archive.h.
 */

#define MUSIC_BATCH 24
#define MUSIC_NAMED 99       /* A CD has no more tracks. */
#define MUSIC_CHOICES 12     /* Albums among which the viewer chooses. */
#define MUSIC_WIKIDATA "https://www.wikidata.org/w/api.php?format=json&"
#define MUSIC_WIKIDATA_PAUSE 4000 /* It turns away who asks quickly. */
#define MUSIC_WEB_PAUSE 1300 /* MusicBrainz allows one request a second. */
#define MUSIC_WEB_AGE (7 * 86400)
#define MUSIC_PHOTO_AGE (30 * 86400)
#define MUSIC_NEAR 4.0       /* Seconds that a track may differ from the one that was found. */
#define MUSIC_SITE "https://musicbrainz.org/ws/2/"
#define MUSIC_COVERS "https://coverartarchive.org/release/"
#define MUSIC_VARIOUS "\1"   /* The artist of an album by many. */

typedef struct {
    const char *path, *title, *artist;
    uint64_t key;
    double seconds;
    int album, disc, number;
} MusicTrack;

typedef struct {
    const char *title, *artist, *picture; /* The title is empty for files that lie about. */
    uint64_t key;
    int year, first, count, performer;
    long long newest;
    double seconds;
    bool unnamed;
} MusicAlbum;

typedef struct {
    const char *name, *picture, *photo; /* A cover, and what they look like if that is known. */
    int first, count, tracks; /* Its albums, which are beside each other. */
} MusicArtist;

typedef struct {
    Archive words;
    MusicTrack *tracks;
    MusicAlbum *albums;
    MusicArtist *artists;
    int *songs, *titles, *latest; /* Tracks by title, albums by title and the newest albums first. */
    int track_count, album_count, artist_count;
} MusicData;

/* What a file says about itself. */
typedef struct {
    uint64_t key, cover;
    double seconds;
    int disc, number, year;
    bool lost; /* It could not be read, which is only remembered until the next start. */
    char *line, *title, *artist, *album, *band;
} MusicTags;

/* Names that were found or typed for an album. */
typedef enum { MUSIC_UNKNOWN, MUSIC_MISSING, MUSIC_FOUND, MUSIC_TYPED } MusicState;

typedef struct {
    MusicState state;
    long long when;
    int year, count;
    char artist[160], album[200], cover[200];
    struct { char title[200], artist[160]; } tracks[MUSIC_NAMED];
} MusicNames;

typedef enum { MUSIC_NO_ANSWER, MUSIC_ANSWER_FOUND, MUSIC_ANSWER_PART, MUSIC_ANSWER_TYPED, MUSIC_ANSWER_OFFLINE, MUSIC_ANSWER_FAILED, MUSIC_ANSWER_CHOOSE } MusicAnswer;

/* What the web has for the words that were typed for an album. */
typedef struct {
    char id[48], artist[160], album[200];
    int year, tracks;
} MusicHit;

typedef struct {
    uint64_t key; /* The album that it is for. */
    char typed[200];
    bool reached, busy;
    int count;
    MusicHit list[MUSIC_CHOICES];
} MusicHits;

typedef enum { MUSIC_WANT_SEARCH, MUSIC_WANT_RELEASE, MUSIC_WANT_TYPED } MusicWant;

/* A song whose words are wanted. */
typedef struct {
    uint64_t key;
    double seconds;
    char artist[200], title[200], path[PATH_MAX];
} LyricsSong;

typedef struct Music {
    SDL_Thread *thread, *singer;
    /* Between the threads, under the lock of Films */
    Gallery *files;
    MusicData *ready;
    uint64_t wanted;
    MusicWant want;
    char typed[200]; /* Or the release that was chosen. */
    MusicAnswer answer;
    MusicHits hits;
    LyricsSong song;
    struct Lyrics *lyrics;
    /* Only for the thread */
    MusicTags *tags;
    int tag_count, tag_capacity;
    Uint64 web_next, offline_until;
    bool patient; /* The viewer waits. */
    int refused, status, turn; /* With whom to begin, so that one who cannot be found out does not hold up the others. */
} Music;

static void films_wait(Films *films, int milliseconds);

static bool music_file(const char *name) {
    return library_matches(name, LIBRARY_AUDIO);
}

static void music_free(MusicData *data) {
    if (!data) return;
    for (ArchiveText *block = data->words.text, *next; block; block = next) {
        next = block->next;
        free(block);
    }
    free(data->tracks);
    free(data->albums);
    free(data->artists);
    free(data->songs);
    free(data->titles);
    free(data->latest);
    free(data);
}

/* Tags */

static uint64_t music_tag_key(const Photo *file) {
    return (file->key ^ (uint64_t)file->modified) * UINT64_C(1099511628211);
}

static int music_tag_compare(const void *left, const void *right) {
    const MusicTags *a = left, *b = right;
    return a->key < b->key ? -1 : a->key > b->key;
}

static const MusicTags *music_tags(const Music *music, const Photo *file) {
    MusicTags wanted = {.key = music_tag_key(file)};
    return music->tag_count ? bsearch(&wanted, music->tags, (size_t)music->tag_count, sizeof(wanted), music_tag_compare) : NULL;
}

/* "key seconds disc number year cover title artist album band", with tabs between them. */
static bool music_tag_take(Music *music, const char *text) {
    MusicTags tags = {.line = strdup(text)};
    char *fields[10], *at = tags.line;
    int count = 0;
    while (at && count < 10) {
        fields[count++] = at;
        if ((at = strchr(at, '\t'))) *at++ = '\0';
    }
    if (count < 10) {
        free(tags.line);
        return false;
    }
    if (music->tag_count == music->tag_capacity) {
        int capacity = music->tag_capacity ? music->tag_capacity * 2 : 256;
        MusicTags *grown = realloc(music->tags, sizeof(*grown) * (size_t)capacity);
        if (!grown) {
            free(tags.line);
            return false;
        }
        music->tags = grown;
        music->tag_capacity = capacity;
    }
    tags.key = strtoull(fields[0], NULL, 16);
    tags.seconds = SDL_strtod(fields[1], NULL);
    if (!(tags.seconds > 0 && tags.seconds < 1e6)) tags.seconds = 0;
    tags.disc = atoi(fields[2]);
    tags.number = atoi(fields[3]);
    tags.year = atoi(fields[4]);
    tags.cover = strtoull(fields[5], NULL, 16);
    tags.title = fields[6];
    tags.artist = fields[7];
    tags.album = fields[8];
    tags.band = fields[9];
    music->tags[music->tag_count++] = tags;
    return true;
}

static bool music_cache(char *path, size_t size, const char *name) {
    char directory[PATH_MAX - 64];
    return live_cache(directory, sizeof(directory), "music") && snprintf(path, size, "%s/%s", directory, name) < (int)size;
}

static void music_tags_load(Music *music) {
    char path[PATH_MAX], *state = NULL;
    char *text = music_cache(path, sizeof(path), "tags") ? live_read(path, 32 << 20, NULL) : NULL;
    for (char *line = text ? strtok_r(text, "\n", &state) : NULL; line; line = strtok_r(NULL, "\n", &state)) music_tag_take(music, line);
    free(text);
    if (music->tag_count) qsort(music->tags, (size_t)music->tag_count, sizeof(*music->tags), music_tag_compare);
}

static void music_tags_save(const Music *music) {
    char path[PATH_MAX];
    size_t size = 1, used = 0;
    for (int i = 0; i < music->tag_count; ++i) {
        const MusicTags *tags = &music->tags[i];
        size += 120 + strlen(tags->title) + strlen(tags->artist) + strlen(tags->album) + strlen(tags->band);
    }
    char *text = malloc(size);
    for (int i = 0; text && i < music->tag_count; ++i) {
        const MusicTags *tags = &music->tags[i];
        if (!tags->lost) used += (size_t)snprintf(text + used, size - used, "%016llx\t%.9f\t%d\t%d\t%d\t%016llx\t%s\t%s\t%s\t%s\n", (unsigned long long)tags->key, tags->seconds,
                                                  tags->disc, tags->number, tags->year, (unsigned long long)tags->cover, tags->title, tags->artist, tags->album, tags->band);
    }
    if (text && music_cache(path, sizeof(path), "tags")) live_write(path, text, used);
    free(text);
}

#ifdef FOS_HAVE_GSTREAMER
static void music_word(const GstTagList *tags, const char *name, char *output, size_t size) {
    gchar *value = NULL;
    output[0] = '\0';
    if (!tags || !gst_tag_list_get_string(tags, name, &value) || !value) return;
    SDL_utf8strlcpy(output, g_strstrip(value), size);
    for (char *c = output; *c; ++c) if ((unsigned char)*c < ' ') *c = ' ';
    g_free(value);
}

/* The cover inside of a file, once for each album. */
static uint64_t music_cover(const GstTagList *tags, const char *path, const char *album) {
    char identity[PATH_MAX + 256], name[40], target[PATH_MAX];
    GstSample *sample = NULL;
    GstMapInfo map;
    snprintf(identity, sizeof(identity), "%.*s\n%s", photo_folder(path), path, album);
    uint64_t key = catalog_key(identity, 0);
    snprintf(name, sizeof(name), "%016llx.cover", (unsigned long long)key);
    if (!tags || !music_cache(target, sizeof(target), name)) return 0;
    if (!gst_tag_list_get_sample(tags, GST_TAG_IMAGE, &sample) || !sample) return 0;
    bool ok = access(target, R_OK) == 0;
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    if (!ok && buffer && gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        ok = map.size > 100 && map.size < (16 << 20) && live_write(target, map.data, map.size);
        gst_buffer_unmap(buffer, &map);
    }
    gst_sample_unref(sample);
    return ok ? key : 0;
}
#endif

/* Child process: read the files of a list, "key<TAB>path" in each line, and write a line for each. */
static int music_main(const char *list, const char *target) {
#ifdef FOS_HAVE_GSTREAMER
    static char line[PATH_MAX + 32];
    if (nice(10) < 0) errno = 0;
    FILE *input = fopen(list, "r"), *output = fopen(target, "w");
    if (!input || !output || !player_library()) return 1;
    player_decoder_policy(true);
    while (fgets(line, sizeof(line), input)) {
        line[strcspn(line, "\n")] = '\0';
        char *path = strchr(line, '\t');
        if (!path) continue;
        *path++ = '\0';
        GstElement *pipeline = gst_parse_launch("filesrc name=in ! decodebin ! fakesink", NULL);
        if (!pipeline) return 1;
        GstElement *source = gst_bin_get_by_name(GST_BIN(pipeline), "in");
        g_object_set(source, "location", path, NULL);
        gst_object_unref(source);
        GstBus *bus = gst_element_get_bus(pipeline);
        GstTagList *tags = NULL;
        bool done = false, failed = false;
        gst_element_set_state(pipeline, GST_STATE_PAUSED);
        while (!done && !failed) {
            GstMessage *message = gst_bus_timed_pop_filtered(bus, 6 * GST_SECOND, GST_MESSAGE_TAG | GST_MESSAGE_ERROR | GST_MESSAGE_ASYNC_DONE);
            if (!message) failed = true;
            else if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_TAG) {
                GstTagList *more = NULL, *both;
                gst_message_parse_tag(message, &more);
                both = gst_tag_list_merge(tags, more, GST_TAG_MERGE_KEEP);
                if (tags) gst_tag_list_unref(tags);
                if (more) gst_tag_list_unref(more);
                tags = both;
            } else if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) failed = true;
            else done = true;
            if (message) gst_message_unref(message);
        }
        char title[200], artist[160], album[200], band[160];
        gint64 duration = 0;
        guint disc = 0, number = 0;
        int year = 0;
        GstDateTime *date = NULL;
        music_word(tags, GST_TAG_TITLE, title, sizeof(title));
        music_word(tags, GST_TAG_ARTIST, artist, sizeof(artist));
        music_word(tags, GST_TAG_ALBUM, album, sizeof(album));
        music_word(tags, GST_TAG_ALBUM_ARTIST, band, sizeof(band));
        if (tags) {
            gst_tag_list_get_uint(tags, GST_TAG_ALBUM_VOLUME_NUMBER, &disc);
            gst_tag_list_get_uint(tags, GST_TAG_TRACK_NUMBER, &number);
            if (gst_tag_list_get_date_time(tags, GST_TAG_DATE_TIME, &date) && date) {
                year = gst_date_time_get_year(date);
                gst_date_time_unref(date);
            }
        }
        if (done) gst_element_query_duration(pipeline, GST_FORMAT_TIME, &duration);
        if (done) fprintf(output, "%s\t%lld.%09lld\t%u\t%u\t%d\t%016llx\t%s\t%s\t%s\t%s\n", line, (long long)(duration / GST_SECOND), (long long)(duration % GST_SECOND),
                          disc, number, year, (unsigned long long)music_cover(tags, path, album), title, artist, album, band);
        else fprintf(output, "%s\tlost\n", line);
        fflush(output);
        gst_element_set_state(pipeline, GST_STATE_NULL);
        if (tags) gst_tag_list_unref(tags);
        gst_object_unref(bus);
        gst_object_unref(pipeline);
    }
    fflush(NULL);
    _exit(0);
#else
    (void)list;
    (void)target;
    return 1;
#endif
}

static void music_lost(Music *music, uint64_t key) {
    char line[80];
    snprintf(line, sizeof(line), "%016llx\t0\t0\t0\t0\t0\t\t\t\t", (unsigned long long)key);
    if (music_tag_take(music, line)) music->tags[music->tag_count - 1].lost = true;
}

/* Read the tags of the next files that are new. Returns how many files were done. */
static int music_read(Films *films, Music *music, const Gallery *files) {
    extern char **environ;
    char list[PATH_MAX], target[PATH_MAX];
    uint64_t keys[MUSIC_BATCH];
    int count = 0;
    if (!music_cache(list, sizeof(list), "wanted") || !music_cache(target, sizeof(target), "read")) return 0;
    FILE *file = fopen(list, "w");
    if (!file) return 0;
    for (int i = 0; i < files->count && count < MUSIC_BATCH; ++i) {
        if (music_tags(music, &files->photos[i])) continue;
        keys[count] = music_tag_key(&files->photos[i]);
        fprintf(file, "%016llx\t%s\n", (unsigned long long)keys[count++], files->photos[i].path);
    }
    bool ok = fclose(file) == 0 && count;
    unlink(target);
    char *arguments[] = {"fos-shell", "--tags", list, target, NULL};
    pid_t child = -1;
    if (ok && posix_spawn(&child, "/proc/self/exe", NULL, NULL, arguments, environ) == 0) {
        Uint64 deadline = SDL_GetTicks64() + 60000;
        int status;
        for (;;) {
            pid_t result = waitpid(child, &status, WNOHANG);
            if (result == child || (result < 0 && errno != EINTR)) break;
            if (SDL_GetTicks64() > deadline || SDL_AtomicGet(&films->stopping) || SDL_AtomicGet(&films->paused)) {
                bool late = SDL_GetTicks64() > deadline;
                kill(child, SIGKILL);
                waitpid(child, &status, 0);
                if (!late) count = 0; /* The rest is read later. */
                break;
            }
            SDL_Delay(20);
        }
    }
    char *text = live_read(target, 4 << 20, NULL), *state = NULL;
    int from = music->tag_count, read = 0;
    for (char *line = text ? strtok_r(text, "\n", &state) : NULL; line; line = strtok_r(NULL, "\n", &state)) {
        if (!music_tag_take(music, line)) music_lost(music, strtoull(line, NULL, 16));
        ++read;
    }
    free(text);
    /* The one at which the process ended is not tried again. */
    if (read < count) music_lost(music, keys[read]);
    if (music->tag_count > from) qsort(music->tags, (size_t)music->tag_count, sizeof(*music->tags), music_tag_compare);
    unlink(list);
    unlink(target);
    return music->tag_count - from;
}

/* Names that were found or typed */

static bool music_names_path(char *path, size_t size, uint64_t key, bool create) {
    char directory[PATH_MAX - 64], folder[PATH_MAX - 32];
    if (!settings_directory(directory, sizeof(directory), create) || snprintf(folder, sizeof(folder), "%s/music", directory) >= (int)sizeof(folder)) return false;
    if (create) mkdir(folder, 0700);
    return snprintf(path, size, "%s/%016llx", folder, (unsigned long long)key) < (int)size;
}

static bool music_names_load(uint64_t key, MusicNames *names) {
    char path[PATH_MAX], *state = NULL;
    memset(names, 0, sizeof(*names));
    char *text = music_names_path(path, sizeof(path), key, false) ? live_read(path, 1 << 20, NULL) : NULL;
    for (char *line = text ? strtok_r(text, "\n", &state) : NULL; line; line = strtok_r(NULL, "\n", &state)) {
        char *value = strchr(line, '\t');
        if (!value) continue;
        *value++ = '\0';
        if (strcmp(line, "state") == 0) names->state = (MusicState)SDL_clamp(atoi(value), MUSIC_UNKNOWN, MUSIC_TYPED);
        else if (strcmp(line, "when") == 0) names->when = atoll(value);
        else if (strcmp(line, "year") == 0) names->year = atoi(value);
        else if (strcmp(line, "artist") == 0) SDL_utf8strlcpy(names->artist, value, sizeof(names->artist));
        else if (strcmp(line, "album") == 0) SDL_utf8strlcpy(names->album, value, sizeof(names->album));
        else if (strcmp(line, "cover") == 0) SDL_strlcpy(names->cover, value, sizeof(names->cover));
        else if (strcmp(line, "track") == 0 && names->count < MUSIC_NAMED) {
            char *artist = strchr(value, '\t');
            if (artist) *artist++ = '\0';
            SDL_utf8strlcpy(names->tracks[names->count].title, value, sizeof(names->tracks[0].title));
            SDL_utf8strlcpy(names->tracks[names->count++].artist, artist ? artist : "", sizeof(names->tracks[0].artist));
        }
    }
    free(text);
    return names->state != MUSIC_UNKNOWN;
}

static bool music_names_save(uint64_t key, const MusicNames *names) {
    char path[PATH_MAX];
    size_t size = 1024 + (size_t)names->count * 380;
    char *text = malloc(size);
    if (!text || !music_names_path(path, sizeof(path), key, true)) {
        free(text);
        return false;
    }
    size_t used = (size_t)snprintf(text, size, "state\t%d\nwhen\t%lld\nyear\t%d\nartist\t%s\nalbum\t%s\ncover\t%s\n", names->state, names->when, names->year, names->artist, names->album, names->cover);
    for (int i = 0; i < names->count; ++i) used += (size_t)snprintf(text + used, size - used, "track\t%s\t%s\n", names->tracks[i].title, names->tracks[i].artist);
    bool ok = live_write(path, text, used);
    free(text);
    return ok;
}

/* What an artist looks like: the address of a photo in a file, or an empty one when there is none. */

static bool music_photo_path(const char *artist, char *path, size_t size) {
    char folded[256], name[40];
    text_fold(artist, folded, sizeof(folded));
    snprintf(name, sizeof(name), "%016llx.artist", (unsigned long long)catalog_key(folded, 0));
    return folded[0] && music_cache(path, size, name);
}

/* Returns 1 with an address, 0 when there is none and -1 when it is not known. */
static int music_photo_load(const char *artist, char *address, size_t size) {
    char path[PATH_MAX];
    struct stat status;
    char *text = artist[0] && artist[0] != MUSIC_VARIOUS[0] && music_photo_path(artist, path, sizeof(path)) ? live_read(path, 2048, NULL) : NULL;
    if (!text) return -1;
    SDL_strlcpy(address, text, size);
    free(text);
    if (live_web(address)) return 1;
    long long age = stat(path, &status) == 0 ? (long long)time(NULL) - (long long)status.st_mtime : -1;
    return age < 0 || age > MUSIC_PHOTO_AGE ? -1 : 0;
}

/* Putting the albums together */

typedef struct {
    int file, disc, number;
    uint64_t album;
    const MusicTags *tags;
} MusicItem;

static int music_item_compare(const void *left, const void *right) {
    const MusicItem *a = left, *b = right;
    if (a->album != b->album) return a->album < b->album ? -1 : 1;
    if (a->disc != b->disc) return a->disc - b->disc;
    return a->number != b->number ? a->number - b->number : a->file - b->file;
}

static const MusicData *music_sorting;

/* Turkish and other letters at their place, not behind the Z. */
static int music_words_compare(const char *left, const char *right) {
    char a[200], b[200];
    if (!left[0] != !right[0]) return left[0] ? -1 : 1; /* What has no name comes last. */
    text_fold(left, a, sizeof(a));
    text_fold(right, b, sizeof(b));
    /* A number counts as one letter: "Parça 10" comes after "Parça 9". */
    for (const char *one = a, *two = b; *one || *two; ++one, ++two) {
        if (isdigit((unsigned char)*one) && isdigit((unsigned char)*two)) {
            char *ends[2];
            unsigned long long values[] = {strtoull(one, &ends[0], 10), strtoull(two, &ends[1], 10)};
            if (values[0] != values[1]) return values[0] < values[1] ? -1 : 1;
            one = ends[0] - 1;
            two = ends[1] - 1;
        } else if (*one != *two) return (unsigned char)*one < (unsigned char)*two ? -1 : 1;
    }
    return strcmp(left, right);
}

static int music_album_compare(const void *left, const void *right) {
    const MusicAlbum *a = left, *b = right;
    int order = music_words_compare(a->artist, b->artist);
    if (!order) order = a->year - b->year;
    if (!order) order = music_words_compare(a->title, b->title);
    return order ? order : a->key < b->key ? -1 : a->key > b->key;
}

static int music_title_compare(const void *left, const void *right) {
    int a = *(const int *)left, b = *(const int *)right, order = music_words_compare(music_sorting->albums[a].title, music_sorting->albums[b].title);
    return order ? order : a - b;
}

static int music_latest_compare(const void *left, const void *right) {
    int a = *(const int *)left, b = *(const int *)right;
    long long one = music_sorting->albums[a].newest, two = music_sorting->albums[b].newest;
    return one != two ? (one < two ? 1 : -1) : a - b;
}

static int music_song_compare(const void *left, const void *right) {
    int a = *(const int *)left, b = *(const int *)right, order = music_words_compare(music_sorting->tracks[a].title, music_sorting->tracks[b].title);
    return order ? order : a - b;
}

/* "Parça 3" and the like, which a program wrote because it did not know better. */
static bool music_placeholder(const char *title) {
    static const char *const names[] = {"parça", "Parça", "parca", "track", "audio track", "audiotrack", "titel", "曲目", "piste", "pista", "unknown", "bilinmeyen"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        size_t length = strlen(names[i]);
        if (strncasecmp(title, names[i], length) == 0 && !title[length + strspn(title + length, " _-0123456789")]) return true;
    }
    return !title[strspn(title, " _-0123456789")];
}

/* The name of a file without its number: "01 - Name.mp3". */
static void music_file_title(const char *path, char *title, size_t size) {
    char name[256];
    catalog_title(name, sizeof(name), strrchr(path, '/') + 1);
    size_t digits = strspn(name, "0123456789"), skip = digits + strspn(name + digits, " .-_)");
    SDL_utf8strlcpy(title, digits && digits <= 3 && skip > digits && name[skip] ? name + skip : name, size);
}

/* The folder as the name of an album. Empty for the folders in which music of all kinds lies. */
static void music_folder_name(const char *path, char *name, size_t size) {
    static const char *const common[] = {"Müzik", "Music", "Musik", "音乐", "mp3", "Downloads", "İndirilenler"};
    char root[PATH_MAX];
    int end = photo_folder(path), from = end;
    library_root(root, sizeof(root));
    while (from > 0 && path[from - 1] != '/') --from;
    snprintf(name, size, "%.*s", end - from, path + from);
    bool drive = from >= 5 && strncmp(path + from - 5, "/USB/", 5) == 0, share = from > (int)strlen(LIBRARY_SHARES) && strncmp(path + from - strlen(LIBRARY_SHARES) - 1, LIBRARY_SHARES "/", strlen(LIBRARY_SHARES) + 1) == 0;
    if ((size_t)end <= strlen(root) || drive || share) name[0] = '\0';
    for (size_t i = 0; i < sizeof(common) / sizeof(common[0]); ++i) if (strcasecmp(name, common[i]) == 0) name[0] = '\0';
}

static bool music_folder_picture(const char *path, char *picture, size_t size) {
    static const char *const names[] = {"cover", "folder", "front", "Cover", "Folder"}, *const endings[] = {"jpg", "jpeg", "png"};
    for (int i = 0; i < 15; ++i)
        if (snprintf(picture, size, "%.*s/%s.%s", photo_folder(path), path, names[i / 3], endings[i % 3]) < (int)size && access(picture, R_OK) == 0) return true;
    picture[0] = '\0';
    return false;
}

static MusicData *music_build(const Music *music, const Gallery *files) {
    static MusicNames names;
    MusicData *data = calloc(1, sizeof(*data));
    size_t room = (size_t)files->count + 1;
    MusicItem *items = calloc(room, sizeof(*items));
    MusicTrack *tracks = calloc(room, sizeof(*tracks));
    if (data) {
        data->tracks = calloc(room, sizeof(*data->tracks));
        data->albums = calloc(room, sizeof(*data->albums));
        data->artists = calloc(room, sizeof(*data->artists));
        data->songs = calloc(room, sizeof(int));
        data->titles = calloc(room, sizeof(int));
        data->latest = calloc(room, sizeof(int));
    }
    if (!data || !items || !tracks || !data->tracks || !data->albums || !data->artists || !data->songs || !data->titles || !data->latest) {
        free(items);
        free(tracks);
        music_free(data);
        return NULL;
    }
    int count = 0;
    for (int i = 0; i < files->count; ++i) {
        const Photo *file = &files->photos[i];
        const MusicTags *tags = music_tags(music, file);
        char identity[PATH_MAX + 256];
        snprintf(identity, sizeof(identity), "%.*s\n%s", photo_folder(file->path), file->path, tags ? tags->album : "");
        items[count++] = (MusicItem){i, tags ? tags->disc : 0, tags ? tags->number : 0, catalog_key(identity, 0), tags};
    }
    qsort(items, (size_t)count, sizeof(*items), music_item_compare);
    for (int from = 0, to; from < count; from = to) {
        const MusicItem *head = &items[from];
        const char *path = files->photos[head->file].path;
        MusicAlbum *album = &data->albums[data->album_count++];
        char title[256], artist[256] = "", picture[PATH_MAX] = "";
        int plain = 0, silent = 0;
        bool various = false;
        for (to = from; to < count && items[to].album == head->album; ++to) {
            const MusicTags *tags = items[to].tags;
            const char *name = tags ? tags->band[0] ? tags->band : tags->artist : "";
            if (!name[0]) ++silent;
            else if (!artist[0]) SDL_utf8strlcpy(artist, name, sizeof(artist));
            else if (strcasecmp(artist, name) != 0) various = true;
            plain += !tags || !tags->title[0] || music_placeholder(tags->title);
            if (tags && tags->year && !album->year) album->year = tags->year;
            if (tags && tags->cover && !picture[0]) {
                char file[40];
                snprintf(file, sizeof(file), "%016llx.cover", (unsigned long long)tags->cover);
                if (!music_cache(picture, sizeof(picture), file) || access(picture, R_OK) != 0) picture[0] = '\0';
            }
        }
        album->key = head->album;
        album->first = from;
        album->count = to - from;
        if (head->tags && head->tags->album[0]) SDL_utf8strlcpy(title, head->tags->album, sizeof(title));
        else {
            music_folder_name(path, title, sizeof(title));
            char *dash = strstr(title, " - ");
            if (dash && !artist[0]) {
                *dash = '\0';
                SDL_utf8strlcpy(artist, title, sizeof(artist));
                memmove(title, dash + 3, strlen(dash + 3) + 1);
            }
        }
        if (various) strcpy(artist, MUSIC_VARIOUS);
        bool named = music_names_load(album->key, &names) && names.state >= MUSIC_FOUND, all = named && names.count == album->count;
        if (named) {
            if (names.artist[0]) SDL_utf8strlcpy(artist, names.artist, sizeof(artist));
            if (names.album[0]) SDL_utf8strlcpy(title, names.album, sizeof(title));
            if (names.year) album->year = names.year;
            if (names.cover[0] && !picture[0]) SDL_strlcpy(picture, names.cover, sizeof(picture));
        }
        if (!picture[0] || live_web(picture)) {
            char beside[PATH_MAX];
            if (music_folder_picture(path, beside, sizeof(beside))) strcpy(picture, beside);
        }
        album->unnamed = title[0] && !(named && all) && (plain * 2 > album->count || silent == album->count);
        album->title = archive_keep(&data->words, title);
        album->artist = archive_keep(&data->words, artist);
        album->picture = archive_keep(&data->words, picture);
        for (int i = from; i < to; ++i) {
            const Photo *file = &files->photos[items[i].file];
            const MusicTags *tags = items[i].tags;
            const char *own = tags && tags->artist[0] ? tags->artist : artist[0] == MUSIC_VARIOUS[0] ? "" : album->artist;
            char name[256] = "";
            if (all) {
                strcpy(name, names.tracks[i - from].title);
                if (names.tracks[i - from].artist[0]) own = names.tracks[i - from].artist;
            } else if (named && names.artist[0]) own = album->artist;
            if (!name[0] && tags && tags->title[0]) SDL_utf8strlcpy(name, tags->title, sizeof(name));
            if (!name[0]) music_file_title(file->path, name, sizeof(name));
            tracks[i] = (MusicTrack){archive_keep(&data->words, file->path), archive_keep(&data->words, name), own == album->artist ? own : archive_keep(&data->words, own),
                                     file->key, tags ? tags->seconds : 0, 0, items[i].disc, items[i].number ? items[i].number : i - from + 1};
            album->seconds += tracks[i].seconds;
            if (file->modified > album->newest) album->newest = file->modified;
        }
    }
    qsort(data->albums, (size_t)data->album_count, sizeof(*data->albums), music_album_compare);
    for (int a = 0; a < data->album_count; ++a) {
        MusicAlbum *album = &data->albums[a];
        memcpy(data->tracks + data->track_count, tracks + album->first, (size_t)album->count * sizeof(*tracks));
        album->first = data->track_count;
        data->track_count += album->count;
        for (int i = album->first; i < data->track_count; ++i) data->tracks[i].album = a;
        MusicArtist *artist = data->artist_count ? &data->artists[data->artist_count - 1] : NULL;
        if (!artist || strcasecmp(artist->name, album->artist) != 0) {
            artist = &data->artists[data->artist_count++];
            char photo[1024];
            *artist = (MusicArtist){.name = album->artist, .picture = "", .photo = music_photo_load(album->artist, photo, sizeof(photo)) > 0 ? archive_keep(&data->words, photo) : "", .first = a};
        }
        if (!artist->picture[0]) artist->picture = album->picture;
        ++artist->count;
        artist->tracks += album->count;
        album->performer = data->artist_count - 1;
        data->titles[a] = data->latest[a] = a;
    }
    for (int i = 0; i < data->track_count; ++i) data->songs[i] = i;
    music_sorting = data;
    qsort(data->titles, (size_t)data->album_count, sizeof(int), music_title_compare);
    qsort(data->latest, (size_t)data->album_count, sizeof(int), music_latest_compare);
    qsort(data->songs, (size_t)data->track_count, sizeof(int), music_song_compare);
    free(items);
    free(tracks);
    return data;
}

/* Looking up */

/* "Artist & Other" from the pieces of a credit. */
static void music_credit(const char *credit, char *output, size_t size) {
    char part[160];
    output[0] = '\0';
    for (const char *piece = json_first(credit); piece; piece = json_next(piece)) {
        if (json_text(json_member(piece, "name"), part, sizeof(part))) SDL_strlcat(output, part, size);
        if (json_text(json_member(piece, "joinphrase"), part, sizeof(part))) SDL_strlcat(output, part, size);
    }
    text_trim(output);
}

/* Compare a disc with the tracks of an album. Returns the mean difference in seconds, or -1 when it is another one. */
static double music_compare(const char *medium, const double *seconds, int count) {
    const char *tracks = json_member(medium, "tracks");
    int at = 0, known = 0;
    double sum = 0;
    for (const char *track = json_first(tracks); track; track = json_next(track), ++at) {
        if (at >= count) return -1;
        const char *value = json_member(track, "length");
        if (!value || *value < '0' || *value > '9') value = json_member(json_member(track, "recording"), "length");
        if (!value || *value < '0' || *value > '9') continue;
        double away = fabs(atof(value) / 1000 - seconds[at]);
        if (away > MUSIC_NEAR) return -1;
        sum += away;
        ++known;
    }
    return at == count && known * 5 >= count * 4 && known ? sum / known : -1;
}

/* The names of a release, with those of the tracks on `medium` if there is one. */
static void music_release_names(const char *release, const char *medium, MusicNames *names) {
    char id[48], text[32];
    memset(names, 0, sizeof(*names));
    if (!json_text(json_member(release, "id"), id, sizeof(id))) return;
    names->state = MUSIC_FOUND;
    json_text(json_member(release, "title"), names->album, sizeof(names->album));
    music_credit(json_member(release, "artist-credit"), names->artist, sizeof(names->artist));
    if (json_text(json_member(release, "date"), text, sizeof(text))) names->year = atoi(text);
    if (json_true(json_member(json_member(release, "cover-art-archive"), "front"))) snprintf(names->cover, sizeof(names->cover), MUSIC_COVERS "%s/front-500", id);
    for (const char *track = medium ? json_first(json_member(medium, "tracks")) : NULL; track && names->count < MUSIC_NAMED; track = json_next(track)) {
        int at = names->count++;
        json_text(json_member(track, "title"), names->tracks[at].title, sizeof(names->tracks[0].title));
        music_credit(json_member(track, "artist-credit"), names->tracks[at].artist, sizeof(names->tracks[0].artist));
    }
}

/* Take the names from a release if one of its discs is this one and closer than `best`. */
static double music_release(const char *release, const double *seconds, int count, double best, MusicNames *names) {
    for (const char *medium = json_first(json_member(release, "media")); medium; medium = json_next(medium)) {
        double away = music_compare(medium, seconds, count);
        if (away < 0 || (best >= 0 && away >= best)) continue;
        best = away;
        music_release_names(release, medium, names);
    }
    return best;
}

/* Returns the answer, or NULL when the site was not reached. */
static char *music_ask(Films *films, Music *music, const char *url) {
    for (int attempt = 0; attempt < (music->patient ? 16 : 4) && !SDL_AtomicGet(&films->stopping); ++attempt) {
        while (SDL_GetTicks64() < music->web_next && !SDL_AtomicGet(&films->stopping)) SDL_Delay(50);
        Download download = live_fetch(&films->stopping, url, NULL, 8 << 20, 20, NULL, NULL, 0);
        music->status = download.status;
        /* It is often busy for a moment and asks for a second then. Somebody waits for what they typed. */
        music->web_next = SDL_GetTicks64() + (download.status == 503 && !music->patient ? 2500u << attempt : MUSIC_WEB_PAUSE);
        if (download.status == 200 && download.data) return download.data;
        free(download.data);
        if (download.status != 503) break;
    }
    return NULL;
}

/*
 * The table of contents of the CD from which the files were copied. A CD counts in 75ths of a second, and a file
 * that was copied from one is as long as a whole number of them. Anything else did not come from a CD.
 */
static bool music_contents(const MusicData *data, const MusicAlbum *album, char *contents, size_t size) {
    int place = 150, places[MUSIC_NAMED];
    if (album->count < 3 || album->count > MUSIC_NAMED) return false;
    for (int i = 0; i < album->count; ++i) {
        const MusicTrack *track = &data->tracks[album->first + i];
        double frames = track->seconds * 75;
        if (track->number != i + 1 || frames < 75 || fabs(frames - round(frames)) > 0.001) return false;
        places[i] = place;
        place += (int)round(frames);
    }
    size_t used = (size_t)snprintf(contents, size, "1+%d+%d", album->count, place);
    for (int i = 0; i < album->count && used < size; ++i) used += (size_t)snprintf(contents + used, size - used, "+%d", places[i]);
    return used < size;
}

static void music_seconds(const MusicData *data, const MusicAlbum *album, double *seconds) {
    for (int i = 0; i < album->count; ++i) seconds[i] = data->tracks[album->first + i].seconds;
}

/* Returns false when the site was not reached. */
static bool music_find_disc(Films *films, Music *music, const MusicData *data, const MusicAlbum *album, const char *contents, MusicNames *names) {
    char url[1400];
    double seconds[MUSIC_NAMED], best = -1;
    snprintf(url, sizeof(url), MUSIC_SITE "discid/-?toc=%s&cdstubs=no&inc=artist-credits+recordings&fmt=json", contents);
    char *answer = music_ask(films, music, url);
    if (!answer) return music->status == 404;
    music_seconds(data, album, seconds);
    for (const char *release = json_first(json_member(answer, "releases")); release; release = json_next(release)) best = music_release(release, seconds, album->count, best, names);
    free(answer);
    return true;
}

/* What was typed as a query: every word has to be in the name of the artist or of the album. `loose` also takes similar words. */
static bool music_query(const char *typed, int count, bool loose, char *query, size_t size) {
    char words[200], *state = NULL;
    int found = 0;
    size_t used = 0;
    SDL_utf8strlcpy(words, typed, sizeof(words));
    for (char *c = words; *c; ++c) {
        if (strchr("+-&|!(){}[]^\"~*?:\\/,;", *c)) *c = ' ';
        else if (*c >= 'A' && *c <= 'Z') *c += 'a' - 'A'; /* AND, OR and NOT have a meaning there. */
    }
    query[0] = '\0';
    for (char *word = strtok_r(words, " ", &state); word && found < 10; word = strtok_r(NULL, " ", &state), ++found) {
        const char *near = loose && strlen(word) > 3 ? "~" : "";
        used += (size_t)snprintf(query + used, size - used, "%s(artist:%s%s OR release:%s%s) ", loose ? "" : "+", word, near, word, near);
        if (used >= size) return false;
    }
    /* Those with as many tracks come first. */
    return found && used + (size_t)snprintf(query + used, size - used, "tracksmedium:%d", count) < size;
}

/* Add the releases of an answer. An album that came out many times is only taken once for each number of tracks. */
static void music_hits_take(const char *answer, int count, MusicHits *hits) {
    for (int pass = 0; pass < 2; ++pass)
        for (const char *entry = json_first(json_member(answer, "releases")); entry && hits->count < MUSIC_CHOICES; entry = json_next(entry)) {
            MusicHit hit = {0};
            char text[32];
            bool same = false;
            for (const char *medium = json_first(json_member(entry, "media")); medium; medium = json_next(medium)) {
                const char *value = json_member(medium, "track-count");
                int tracks = value ? atoi(value) : 0;
                same |= tracks == count;
                hit.tracks += tracks;
            }
            if (same) hit.tracks = count;
            if (same != (pass == 0) || !json_text(json_member(entry, "id"), hit.id, sizeof(hit.id)) || !json_text(json_member(entry, "title"), hit.album, sizeof(hit.album))) continue;
            music_credit(json_member(entry, "artist-credit"), hit.artist, sizeof(hit.artist));
            if (json_text(json_member(entry, "date"), text, sizeof(text))) hit.year = atoi(text);
            bool known = false;
            for (int i = 0; i < hits->count && !known; ++i) {
                MusicHit *other = &hits->list[i];
                known = other->tracks == hit.tracks && strcasecmp(other->album, hit.album) == 0 && strcasecmp(other->artist, hit.artist) == 0;
                if (known && hit.year && (!other->year || hit.year < other->year)) other->year = hit.year; /* When it first came out. */
            }
            if (!known) hits->list[hits->count++] = hit;
        }
}

/* The albums from which the viewer can choose. Returns false when the site was not reached. */
static bool music_search_web(Films *films, Music *music, const char *typed, int count, MusicHits *hits) {
    char query[1200], escaped[3700], url[3900];
    for (int loose = 0; loose < 2 && !hits->count; ++loose) {
        if (!music_query(typed, count, loose, query, sizeof(query))) return true;
        web_escape(query, escaped, sizeof(escaped));
        snprintf(url, sizeof(url), MUSIC_SITE "release?query=%s&limit=%d&fmt=json", escaped, loose ? 12 : 60);
        char *answer = music_ask(films, music, url);
        if (!answer) return false;
        music_hits_take(answer, count, hits);
        free(answer);
    }
    return true;
}

/*
 * The names from the release that the viewer chose. The disc that is as long as the files is the best, then one with
 * as many tracks. When there is none, the songs stay without names: they would be the wrong ones.
 */
static void music_chosen_release(const char *release, const double *seconds, int count, MusicNames *names) {
    if (count <= MUSIC_NAMED && music_release(release, seconds, count, -1, names) >= 0) return;
    const char *chosen = NULL;
    for (const char *medium = json_first(json_member(release, "media")); medium && !chosen; medium = json_next(medium)) {
        int tracks = 0;
        for (const char *track = json_first(json_member(medium, "tracks")); track; track = json_next(track)) ++tracks;
        if (tracks == count && count <= MUSIC_NAMED) chosen = medium;
    }
    music_release_names(release, chosen, names);
}

static const MusicAlbum *music_album_of(const MusicData *data, uint64_t key) {
    for (int i = 0; i < data->album_count; ++i) if (data->albums[i].key == key) return &data->albums[i];
    return NULL;
}

/* Look for what was typed for an album. Nothing is changed before the viewer chooses. */
static MusicAnswer music_look(Films *films, Music *music, const MusicData *data, uint64_t key, const char *typed, MusicHits *hits) {
    const MusicAlbum *album = music_album_of(data, key);
    memset(hits, 0, sizeof(*hits));
    if (!album) return MUSIC_ANSWER_FAILED;
    hits->key = key;
    SDL_utf8strlcpy(hits->typed, typed, sizeof(hits->typed));
    hits->reached = music_search_web(films, music, typed, album->count, hits);
    hits->busy = !hits->reached && music->status == 503;
    fprintf(stderr, "FOS_MUSIC_SEARCH tracks=%d reached=%d found=%d\n", album->count, hits->reached, hits->count);
    return MUSIC_ANSWER_CHOOSE;
}

/* Take the names from the release `id`. */
static MusicAnswer music_take_release(Films *films, Music *music, const MusicData *data, uint64_t key, const char *id) {
    static MusicNames names;
    const MusicAlbum *album = music_album_of(data, key);
    char url[200];
    if (!album) return MUSIC_ANSWER_FAILED;
    snprintf(url, sizeof(url), MUSIC_SITE "release/%s?inc=artist-credits+recordings&fmt=json", id);
    char *release = music_ask(films, music, url);
    if (!release) return MUSIC_ANSWER_OFFLINE;
    double *seconds = malloc((size_t)album->count * sizeof(*seconds));
    memset(&names, 0, sizeof(names));
    if (seconds) {
        music_seconds(data, album, seconds);
        music_chosen_release(release, seconds, album->count, &names);
    }
    free(seconds);
    free(release);
    names.when = (long long)time(NULL);
    if (names.state != MUSIC_FOUND || !names.album[0] || !music_names_save(key, &names)) return MUSIC_ANSWER_FAILED;
    return names.count ? MUSIC_ANSWER_FOUND : MUSIC_ANSWER_PART;
}

/* Keep what the viewer typed, "Artist - Album". The names of the tracks stay if they were known. */
static MusicAnswer music_typed(const MusicData *data, uint64_t key, const char *typed) {
    static MusicNames names;
    if (!music_album_of(data, key)) return MUSIC_ANSWER_FAILED;
    if (!music_names_load(key, &names) || names.state < MUSIC_FOUND) memset(&names, 0, sizeof(names));
    names.state = MUSIC_TYPED;
    names.cover[0] = '\0';
    const char *dash = strstr(typed, " - ");
    if (dash) {
        snprintf(names.artist, sizeof(names.artist), "%.*s", (int)(dash - typed), typed);
        SDL_utf8strlcpy(names.album, dash + 3, sizeof(names.album));
    } else SDL_utf8strlcpy(names.album, typed, sizeof(names.album));
    names.when = (long long)time(NULL);
    return music_names_save(key, &names) ? MUSIC_ANSWER_TYPED : MUSIC_ANSWER_FAILED;
}

/* Look up the next album without names. Returns 1 when its names were found, 0 when there is none left. */
static int music_lookup(Films *films, Music *music, const MusicData *data) {
    static MusicNames names;
    char contents[900];
    long long now = (long long)time(NULL);
    for (int i = 0; i < data->album_count; ++i) {
        const MusicAlbum *album = &data->albums[i];
        if (!album->unnamed || !music_contents(data, album, contents, sizeof(contents))) continue;
        if (music_names_load(album->key, &names) && (names.state != MUSIC_MISSING || (now >= names.when && now - names.when < MUSIC_WEB_AGE))) continue;
        memset(&names, 0, sizeof(names));
        if (!music_find_disc(films, music, data, album, contents, &names)) {
            if (!SDL_AtomicGet(&films->stopping)) fprintf(stderr, "FOS_MUSIC_WEB_FAILED status=%d\n", music->status);
            music->refused = SDL_min(music->refused + 1, 5);
            music->offline_until = SDL_GetTicks64() + (30000u << music->refused);
            return 0;
        }
        music->refused = 0;
        if (names.state != MUSIC_FOUND) names.state = MUSIC_MISSING;
        names.when = now;
        fprintf(stderr, "FOS_MUSIC_DISC tracks=%d found=%s\n", album->count, names.state == MUSIC_FOUND ? "yes" : "no");
        if (!music_names_save(album->key, &names)) return 0;
        return names.state == MUSIC_FOUND ? 1 : -1;
    }
    return 0;
}

/* Artists */

/* Words for a search, without what has a meaning there. */
static void music_plain(const char *value, char *output, size_t size) {
    SDL_utf8strlcpy(output, value, size);
    for (char *c = output; *c; ++c) if (strchr("+-&|!(){}[]^\"~*?:\\/", *c)) *c = ' ';
}

static bool music_called(const char *artist, const char *name) {
    char value[256], a[256], b[256];
    if (!json_text(json_member(artist, "name"), value, sizeof(value))) return false;
    text_fold(value, a, sizeof(a));
    text_fold(name, b, sizeof(b));
    return a[0] && strcmp(a, b) == 0;
}

/* A page of Wikidata with this name. */
static bool music_labelled(const char *page, const char *name) {
    char value[256], a[256], b[256];
    if (!json_text(json_first(json_member(json_member(page, "entityterms"), "label")), value, sizeof(value))) return false;
    text_fold(value, a, sizeof(a));
    text_fold(name, b, sizeof(b));
    return a[0] && strcmp(a, b) == 0;
}

static char *music_wikidata(Films *films, Music *music, const char *question) {
    char url[1500];
    snprintf(url, sizeof(url), MUSIC_WIKIDATA "%s", question);
    char *answer = music_ask(films, music, url);
    music->web_next = SDL_GetTicks64() + MUSIC_WIKIDATA_PAUSE;
    return answer;
}

/* The only musician of this name at Wikidata: P434 is the number of an artist at MusicBrainz. Returns false when it was not reached. */
static bool music_artist_entity(Films *films, Music *music, const char *name, char *entity, size_t size) {
    char plain[200], query[260], escaped[800], question[1100];
    int same = 0;
    music_plain(name, plain, sizeof(plain));
    snprintf(query, sizeof(query), "\"%s\" haswbstatement:P434", plain);
    web_escape(query, escaped, sizeof(escaped));
    snprintf(question, sizeof(question), "action=query&formatversion=2&generator=search&gsrnamespace=0&gsrlimit=20&prop=entityterms&wbetterms=label&wbetlanguage=en&gsrsearch=%s", escaped);
    char *answer = music_wikidata(films, music, question);
    if (!answer) return false;
    for (const char *page = json_first(json_member(json_member(answer, "query"), "pages")); page; page = json_next(page))
        if (music_labelled(page, name) && ++same == 1) json_text(json_member(page, "title"), entity, size);
    if (same != 1 || entity[0] != 'Q') entity[0] = '\0';
    free(answer);
    return true;
}

/* Who made this album. The name alone will do if only one artist has it: a wrong face is worse than none. */
static bool music_artist_id(Films *films, Music *music, const char *name, const char *album, char *id, size_t size) {
    char artist[200], title[200], query[500], escaped[1500], url[1700];
    id[0] = '\0';
    music_plain(name, artist, sizeof(artist));
    music_plain(album, title, sizeof(title));
    if (title[strspn(title, " ")]) {
        snprintf(query, sizeof(query), "artist:(%s) AND release:(%s)", artist, title);
        web_escape(query, escaped, sizeof(escaped));
        snprintf(url, sizeof(url), MUSIC_SITE "release?query=%s&limit=5&fmt=json", escaped);
        char *answer = music_ask(films, music, url);
        if (!answer) return false;
        for (const char *release = json_first(json_member(answer, "releases")); release && !id[0]; release = json_next(release)) {
            const char *who = json_member(json_first(json_member(release, "artist-credit")), "artist");
            if (music_called(who, name)) json_text(json_member(who, "id"), id, size);
        }
        free(answer);
        if (id[0]) return true;
    }
    snprintf(query, sizeof(query), "artist:\"%s\"", artist);
    web_escape(query, escaped, sizeof(escaped));
    snprintf(url, sizeof(url), MUSIC_SITE "artist?query=%s&limit=10&fmt=json", escaped);
    char *answer = music_ask(films, music, url);
    if (!answer) return false;
    int same = 0;
    for (const char *who = json_first(json_member(answer, "artists")); who; who = json_next(who))
        if (music_called(who, name) && ++same == 1) json_text(json_member(who, "id"), id, size);
    if (same != 1) id[0] = '\0';
    free(answer);
    return true;
}

/* The page of Wikidata for an artist of MusicBrainz. */
static bool music_artist_link(Films *films, Music *music, const char *id, char *entity, size_t size) {
    char url[300];
    snprintf(url, sizeof(url), MUSIC_SITE "artist/%s?inc=url-rels&fmt=json", id);
    char *answer = music_ask(films, music, url);
    if (!answer) return music->status == 404;
    for (const char *relation = json_first(json_member(answer, "relations")); relation && !entity[0]; relation = json_next(relation)) {
        char kind[40], link[200];
        if (!json_text(json_member(relation, "type"), kind, sizeof(kind)) || strcmp(kind, "wikidata") != 0 || !json_text(json_member(json_member(relation, "url"), "resource"), link, sizeof(link))) continue;
        const char *slash = strrchr(link, '/');
        if (slash && slash[1] == 'Q' && !slash[2 + strspn(slash + 2, "0123456789")]) SDL_strlcpy(entity, slash + 1, size);
    }
    free(answer);
    return true;
}

/* The picture that Wikidata has of an artist, which lies at Wikimedia Commons. Returns false when a site was not reached. */
static bool music_artist_photo(Films *films, Music *music, const char *entity, char *address, size_t size) {
    char question[200], file[300] = "", escaped[900];
    snprintf(question, sizeof(question), "action=wbgetclaims&property=P18&entity=%s", entity);
    char *answer = music_wikidata(films, music, question);
    if (!answer) return false;
    for (const char *claim = json_first(json_member(json_member(answer, "claims"), "P18")); claim; claim = json_next(claim)) {
        char rank[20] = "";
        json_text(json_member(claim, "rank"), rank, sizeof(rank));
        bool preferred = strcmp(rank, "preferred") == 0;
        if (strcmp(rank, "deprecated") == 0 || (file[0] && !preferred)) continue;
        json_text(json_member(json_member(json_member(claim, "mainsnak"), "datavalue"), "value"), file, sizeof(file));
        if (preferred) break;
    }
    free(answer);
    if (!file[0]) return true;
    web_escape(file, escaped, sizeof(escaped));
    snprintf(address, size, "https://commons.wikimedia.org/wiki/Special:FilePath/%s?width=500", escaped);
    return true;
}

/* Find the photo of an artist. `address` stays empty when there is none. Returns false when a site was not reached. */
static bool music_artist(Films *films, Music *music, const char *name, const char *album, char *address, size_t size) {
    char entity[32] = "", id[48] = "";
    if (!music_artist_entity(films, music, name, entity, sizeof(entity))) return false;
    /* Several of that name, or none: the album tells who is meant. */
    if (!entity[0] && (!music_artist_id(films, music, name, album, id, sizeof(id)) || (id[0] && !music_artist_link(films, music, id, entity, sizeof(entity))))) return false;
    return !entity[0] || music_artist_photo(films, music, entity, address, size);
}

/* Look up the next artist. Returns 1 when there is a photo, -1 when there is none and 0 when nobody is left. */
static int music_faces(Films *films, Music *music, const MusicData *data) {
    char address[1024] = "", path[PATH_MAX];
    for (int i = 0; i < data->artist_count; ++i) {
        int at = (i + music->turn) % data->artist_count;
        const MusicArtist *artist = &data->artists[at];
        if (!artist->name[0] || artist->name[0] == MUSIC_VARIOUS[0] || music_photo_load(artist->name, address, sizeof(address)) >= 0 || !music_photo_path(artist->name, path, sizeof(path))) continue;
        address[0] = '\0';
        if (!music_artist(films, music, artist->name, data->albums[artist->first].title, address, sizeof(address))) {
            if (!SDL_AtomicGet(&films->stopping)) fprintf(stderr, "FOS_MUSIC_WEB_FAILED status=%d\n", music->status);
            music->turn = at + 1;
            music->refused = SDL_min(music->refused + 1, 5);
            music->offline_until = SDL_GetTicks64() + (30000u << music->refused);
            return 0;
        }
        music->refused = 0;
        fprintf(stderr, "FOS_MUSIC_ARTIST photo=%s\n", address[0] ? "yes" : "no");
        /* An empty file cannot be told from a damaged one. */
        if (!address[0]) strcpy(address, "-");
        if (!live_write(path, address, strlen(address))) return 0;
        return live_web(address) ? 1 : -1;
    }
    return 0;
}

static void music_publish(Films *films, Music *music, const Gallery *files, MusicData **own) {
    MusicData *shown = music_build(music, files);
    music_free(*own);
    *own = music_build(music, files);
    SDL_LockMutex(films->mutex);
    music_free(music->ready);
    music->ready = shown;
    SDL_UnlockMutex(films->mutex);
    SDL_AtomicAdd(&films->version, 1);
}

static int music_thread(void *context) {
    Films *films = context;
    Music *music = films->music;
    Gallery files = {0};
    MusicData *own = NULL;
    int online = 0, read = 0, faces = 0;
    bool reading = false;
    Uint64 published = 0;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    music_tags_load(music);
    while (!SDL_AtomicGet(&films->stopping)) {
        SDL_LockMutex(films->mutex);
        Gallery *fresh = music->files;
        music->files = NULL;
        uint64_t wanted = own ? music->wanted : 0;
        MusicWant want = music->want;
        char typed[sizeof(music->typed)];
        strcpy(typed, music->typed);
        if (wanted) music->wanted = 0;
        SDL_UnlockMutex(films->mutex);
        if (fresh) {
            gallery_free(&files);
            files = *fresh;
            free(fresh);
            if (files.count) qsort(files.photos, (size_t)files.count, sizeof(Photo), photo_compare);
            music_publish(films, music, &files, &own);
            published = SDL_GetTicks64();
            reading = true;
        }
        if (wanted) {
            static MusicHits hits;
            music->patient = true;
            MusicAnswer answer = want == MUSIC_WANT_SEARCH ? music_look(films, music, own, wanted, typed, &hits) :
                                 want == MUSIC_WANT_RELEASE ? music_take_release(films, music, own, wanted, typed) : music_typed(own, wanted, typed);
            music->patient = false;
            SDL_LockMutex(films->mutex);
            if (answer == MUSIC_ANSWER_CHOOSE) music->hits = hits;
            music->answer = answer;
            SDL_UnlockMutex(films->mutex);
            if (answer == MUSIC_ANSWER_CHOOSE) SDL_AtomicAdd(&films->version, 1);
            else music_publish(films, music, &files, &own);
            continue;
        }
        if (reading && !SDL_AtomicGet(&films->paused)) {
            int now = music_read(films, music, &files);
            read += now;
            if (!now) reading = false;
            if (read && (!now || SDL_GetTicks64() - published > 3000)) {
                music_tags_save(music);
                music_publish(films, music, &files, &own);
                published = SDL_GetTicks64();
                read = 0;
            }
            if (now) continue;
        }
        if (online != SDL_AtomicGet(&films->online)) {
            online = SDL_AtomicGet(&films->online);
            music->offline_until = 0;
        }
        if (own && !reading && SDL_AtomicGet(&films->music_web) && !SDL_AtomicGet(&films->paused) && SDL_GetTicks64() >= music->offline_until) {
            int found = music_lookup(films, music, own);
            if (found > 0) music_publish(films, music, &files, &own);
            if (!found && SDL_GetTicks64() >= music->offline_until) {
                found = SDL_AtomicGet(&films->music_faces) ? music_faces(films, music, own) : 0;
                faces += found > 0;
                if (faces && (!found || SDL_GetTicks64() - published > 5000)) {
                    music_publish(films, music, &files, &own);
                    published = SDL_GetTicks64();
                    faces = 0;
                }
            }
            if (found) continue;
        }
        films_wait(films, 1000);
    }
    music_free(own);
    gallery_free(&files);
    for (int i = 0; i < music->tag_count; ++i) free(music->tags[i].line);
    free(music->tags);
    return 0;
}

/* The archive thread hands over what it has found. */
static void music_offer(Films *films, Gallery *found) {
    Gallery *files = films->music ? malloc(sizeof(*files)) : NULL;
    if (!files) return;
    *files = *found;
    memset(found, 0, sizeof(*found));
    SDL_LockMutex(films->mutex);
    gallery_free(films->music->files);
    free(films->music->files);
    films->music->files = files;
    SDL_CondBroadcast(films->condition);
    SDL_UnlockMutex(films->mutex);
}

/* Names for an album from the viewer: words to look for or to keep, or the release that was chosen. */
static void music_name(Films *films, uint64_t key, MusicWant want, const char *typed) {
    if (!films->music) return;
    SDL_LockMutex(films->mutex);
    films->music->wanted = key;
    films->music->want = want;
    SDL_utf8strlcpy(films->music->typed, typed, sizeof(films->music->typed));
    SDL_CondBroadcast(films->condition);
    SDL_UnlockMutex(films->mutex);
}

#endif
