#ifndef FOS_INTRO_H
#define FOS_INTRO_H

/*
 * What the episodes of a series begin with. While nobody watches anything, a process of its own listens to
 * the first minutes of the episodes that the viewer is interested in, and keeps a print of the sound: 32 bits
 * for every 64 ms, each saying whether the difference between two bands of tones grows or shrinks. Two
 * episodes share their opening where their prints agree. Nothing leaves the device.
 */

#define INTRO_RATE 5512
#define INTRO_WINDOW 2048
#define INTRO_HOP 352
#define INTRO_BACK 4            /* Prints between the two moments that are compared. */
#define INTRO_BANDS 33
#define INTRO_LISTEN 600        /* Seconds from the start of an episode. */
#define INTRO_SHORTEST 15
#define INTRO_LONGEST 150
#define INTRO_PRINTS (INTRO_LISTEN * INTRO_RATE / INTRO_HOP)
#define INTRO_BYTES 1500000000.0 /* The most to read from one file. */
#define INTRO_NEIGHBOURS 4
#define INTRO_CACHE 600
#define INTRO_SEASONS 3
#define INTRO_TIMEOUT 180000
#define INTRO_MAGIC "FOSINT1"

typedef struct {
    int count;
    float base; /* The moment of the first sample. */
    uint32_t prints[INTRO_PRINTS]; /* 0 where it is silent. */
} IntroPrint;

typedef struct {
    float from;
    float to;
} IntroSpan;

typedef struct {
    int count;
    int next;
    struct { uint64_t key; char *path; } files[];
} IntroSeason;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *condition;
    SDL_Thread *thread;
    SDL_atomic_t stopping;
    SDL_atomic_t *paused; /* Set while something plays. */
    Uint64 settle_at;
    IntroSeason *seasons[INTRO_SEASONS]; /* The newest wish first. */
    IntroSeason *playing;
    int playing_index;
    uint64_t found_key; /* The episode that the answer is for. */
    IntroSpan found;
} Intros;

static float intro_time(const IntroPrint *print, int index) {
    return print->base + ((float)index * INTRO_HOP + INTRO_WINDOW / 2.0f) / INTRO_RATE;
}

/* Prints */

/* A transform of INTRO_WINDOW complex numbers in place. */
static void intro_transform(float *re, float *im) {
    static float wave_re[INTRO_WINDOW / 2], wave_im[INTRO_WINDOW / 2];
    if (wave_re[0] == 0)
        for (int i = 0; i < INTRO_WINDOW / 2; ++i) {
            wave_re[i] = cosf(-2 * (float)M_PI * (float)i / INTRO_WINDOW);
            wave_im[i] = sinf(-2 * (float)M_PI * (float)i / INTRO_WINDOW);
        }
    for (int i = 1, j = 0; i < INTRO_WINDOW; ++i) {
        int bit = INTRO_WINDOW >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float swap = re[i]; re[i] = re[j]; re[j] = swap;
            swap = im[i]; im[i] = im[j]; im[j] = swap;
        }
    }
    for (int half = 1; half < INTRO_WINDOW; half <<= 1)
        for (int start = 0; start < INTRO_WINDOW; start += half * 2)
            for (int i = 0; i < half; ++i) {
                int a = start + i, b = a + half, w = i * (INTRO_WINDOW / 2 / half);
                float x = re[b] * wave_re[w] - im[b] * wave_im[w], y = re[b] * wave_im[w] + im[b] * wave_re[w];
                re[b] = re[a] - x; im[b] = im[a] - y;
                re[a] += x; im[a] += y;
            }
}

/* The strength of every band at two moments at once, because one transform takes two rows of real numbers. */
static void intro_bands(const int16_t *first, const int16_t *second, float bands[2][INTRO_BANDS], float loud[2]) {
    static float re[INTRO_WINDOW], im[INTRO_WINDOW], shape[INTRO_WINDOW];
    static int edges[INTRO_BANDS + 1];
    if (!edges[0]) {
        for (int i = 0; i < INTRO_WINDOW; ++i) shape[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * (float)i / INTRO_WINDOW);
        for (int i = 0; i <= INTRO_BANDS; ++i) edges[i] = (int)lroundf(300 * powf(2000 / 300.0f, (float)i / INTRO_BANDS) * INTRO_WINDOW / INTRO_RATE);
    }
    loud[0] = loud[1] = 0;
    for (int i = 0; i < INTRO_WINDOW; ++i) {
        re[i] = (float)first[i] * shape[i];
        im[i] = (float)second[i] * shape[i];
        loud[0] += (float)first[i] * (float)first[i] / INTRO_WINDOW;
        loud[1] += (float)second[i] * (float)second[i] / INTRO_WINDOW;
    }
    intro_transform(re, im);
    for (int band = 0; band < INTRO_BANDS; ++band) {
        bands[0][band] = bands[1][band] = 0;
        for (int i = edges[band]; i < edges[band + 1]; ++i) {
            int j = INTRO_WINDOW - i;
            float ar = re[i] + re[j], ai = im[i] - im[j], br = im[i] + im[j], bi = re[j] - re[i];
            bands[0][band] += ar * ar + ai * ai;
            bands[1][band] += br * br + bi * bi;
        }
    }
}

static void intro_listen(const int16_t *samples, int length, IntroPrint *print) {
    float ring[INTRO_BACK + 2][INTRO_BANDS] = {{0}};
    int total = length < INTRO_WINDOW ? 0 : (length - INTRO_WINDOW) / INTRO_HOP + 1;
    if (total > INTRO_PRINTS) total = INTRO_PRINTS;
    print->count = total;
    for (int at = 0; at < total; at += 2) {
        float bands[2][INTRO_BANDS], loud[2];
        bool both = at + 1 < total;
        intro_bands(samples + at * INTRO_HOP, samples + (both ? at + 1 : at) * INTRO_HOP, bands, loud);
        for (int k = 0; k < 1 + both; ++k) {
            int index = at + k;
            float *now = ring[index % (INTRO_BACK + 2)], *before = ring[(index + 2) % (INTRO_BACK + 2)]; /* INTRO_BACK earlier. */
            memcpy(now, bands[k], sizeof(bands[k]));
            uint32_t value = 0;
            for (int band = 0; band < 32 && index >= INTRO_BACK; ++band)
                value |= (uint32_t)(now[band] - now[band + 1] - before[band] + before[band + 1] > 0) << band;
            print->prints[index] = loud[k] < 30 * 30 ? 0 : value; /* About -60 dB. */
        }
    }
}

/* The longest stretch that two episodes share, as a place in the first one. */
static bool intro_match(const IntroPrint *a, const IntroPrint *b, IntroSpan *span) {
    const int least = INTRO_SHORTEST * INTRO_RATE / INTRO_HOP;
    int best = 0, best_from = 0, best_to = 0;
    for (int shift = least - b->count; shift <= a->count - least; ++shift) {
        int from = SDL_max(shift, 0), to = SDL_min(a->count, b->count + shift);
        int sum = 0, peak = 0, begin = from, end = from, heard = 0, heard_peak = 0;
        for (int i = from; i < to; ++i) {
            uint32_t x = a->prints[i], y = b->prints[i - shift];
            if (x && y) {
                sum += 11 - __builtin_popcount(x ^ y); /* Of 32 bits, 16 differ by chance. */
                ++heard;
            } else if (x || y) sum -= 5;
            if (sum > peak) peak = sum, end = i, heard_peak = heard;
            /* Lost for three seconds, or never there. */
            if (sum <= 0 || sum < peak - 240) {
                if (peak > best && heard_peak >= least) best = peak, best_from = begin, best_to = end;
                sum = peak = heard = heard_peak = 0;
                begin = end = i + 1;
            }
        }
        if (peak > best && heard_peak >= least) best = peak, best_from = begin, best_to = end;
    }
    if (!best) return false;
    span->from = intro_time(a, best_from);
    span->to = intro_time(a, best_to);
    return span->to - span->from >= INTRO_SHORTEST && span->to - span->from <= INTRO_LONGEST;
}

/* Of what was found with several neighbours, the one that most of them agree on, then the longest. */
static bool intro_choose(const IntroSpan *spans, int count, IntroSpan *best) {
    float top = 0;
    for (int i = 0; i < count; ++i) {
        float length = spans[i].to - spans[i].from, score = length;
        for (int j = 0; j < count; ++j) {
            float shared = fminf(spans[i].to, spans[j].to) - fmaxf(spans[i].from, spans[j].from);
            if (j != i && shared > 0.8f * fmaxf(length, spans[j].to - spans[j].from)) score += 1000;
        }
        if (score > top) top = score, *best = spans[i];
    }
    return top > 0;
}

/* Files */

static bool intro_path(char *path, size_t size, uint64_t key) {
    char directory[PATH_MAX];
    return live_cache(directory, sizeof(directory), "intros") && snprintf(path, size, "%s/%016llx", directory, (unsigned long long)key) < (int)size;
}

static bool intro_store(const char *path, const IntroPrint *print) {
    char temporary[PATH_MAX + 8];
    snprintf(temporary, sizeof(temporary), "%s.new", path);
    FILE *file = fopen(temporary, "wb");
    if (!file) return false;
    int32_t head[2] = {print->count, (int32_t)lroundf(print->base * 1000)};
    bool ok = fwrite(INTRO_MAGIC, 8, 1, file) == 1 && fwrite(head, sizeof(head), 1, file) == 1 &&
              fwrite(print->prints, sizeof(uint32_t), (size_t)print->count, file) == (size_t)print->count;
    ok = fclose(file) == 0 && ok && rename(temporary, path) == 0;
    if (!ok) unlink(temporary);
    return ok;
}

static bool intro_load(const char *path, IntroPrint *print) {
    char magic[8];
    int32_t head[2];
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    bool ok = fread(magic, 8, 1, file) == 1 && memcmp(magic, INTRO_MAGIC, 8) == 0 && fread(head, sizeof(head), 1, file) == 1 &&
              head[0] > 0 && head[0] <= INTRO_PRINTS && fread(print->prints, sizeof(uint32_t), (size_t)head[0], file) == (size_t)head[0];
    fclose(file);
    print->count = ok ? head[0] : 0;
    print->base = ok ? (float)head[1] / 1000 : 0;
    return ok;
}

#ifdef FOS_HAVE_GSTREAMER
typedef struct {
    GstElement *pipeline;
    GstElement *input; /* Where the sound goes. */
    char stream[256];  /* The first sound of the file. */
} IntroSource;

/* Only the first sound is decoded. Pictures and the rest are read and thrown away. */
static int intro_plug(GstElement *bin, GstPad *pad, GstCaps *caps, GstElementFactory *factory, gpointer data) {
    (void)bin; (void)caps;
    enum { TRY = 0, EXPOSE = 1 }; /* GstAutoplugSelectResult is not in a header. */
    IntroSource *from = data;
    const char *kind = gst_element_factory_get_metadata(factory, GST_ELEMENT_METADATA_KLASS);
    if (!kind || (!strstr(kind, "Decoder") && !strstr(kind, "Parser"))) return TRY;
    if (strstr(kind, "Video") || strstr(kind, "Image") || strstr(kind, "Subtitle")) return EXPOSE;
    if (!strstr(kind, "Audio")) return TRY;
    char *stream = gst_pad_get_stream_id(pad);
    if (stream && !from->stream[0]) snprintf(from->stream, sizeof(from->stream), "%s", stream);
    bool other = stream && strncmp(stream, from->stream, sizeof(from->stream) - 1) != 0;
    g_free(stream);
    return other ? EXPOSE : TRY;
}

static void intro_pad(GstElement *bin, GstPad *pad, gpointer data) {
    (void)bin;
    IntroSource *from = data;
    GstCaps *caps = gst_pad_get_current_caps(pad);
    GstPad *target = gst_element_get_static_pad(from->input, "sink");
    bool sound = caps && gst_structure_has_name(gst_caps_get_structure(caps, 0), "audio/x-raw") && !gst_pad_is_linked(target);
    if (!sound) {
        GstElement *away = gst_element_factory_make("fakesink", NULL);
        gst_object_unref(target);
        g_object_set(away, "sync", FALSE, "async", FALSE, "enable-last-sample", FALSE, NULL);
        gst_bin_add(GST_BIN(from->pipeline), away);
        gst_element_sync_state_with_parent(away);
        target = gst_element_get_static_pad(away, "sink");
    }
    gst_pad_link(pad, target);
    gst_object_unref(target);
    if (caps) gst_caps_unref(caps);
}
#endif

/* The process "fos-shell --intro": listen to the start of one file and store its print. */
static int intro_main(const char *source, const char *target) {
#ifdef FOS_HAVE_GSTREAMER
    static IntroPrint print;
    const int most = INTRO_LISTEN * INTRO_RATE;
    int16_t *samples = malloc(sizeof(int16_t) * (size_t)most);
    struct stat status;
    if (nice(19) < 0) errno = 0;
    if (!samples || stat(source, &status) != 0 || !player_library()) return 1;
    GstElement *pipeline = gst_parse_launch("filesrc name=in ! decodebin name=open audioconvert name=sound ! audioresample ! "
        "audio/x-raw,format=(string)S16LE,layout=(string)interleaved,channels=(int)1,rate=(int)5512 ! appsink name=out sync=false max-buffers=16 enable-last-sample=false", NULL);
    if (!pipeline) return 1;
    GstElement *input = gst_bin_get_by_name(GST_BIN(pipeline), "in"), *open = gst_bin_get_by_name(GST_BIN(pipeline), "open"), *sink = gst_bin_get_by_name(GST_BIN(pipeline), "out");
    IntroSource from = {.pipeline = pipeline, .input = gst_bin_get_by_name(GST_BIN(pipeline), "sound")};
    if (!input || !open || !sink || !from.input) return 1;
    g_object_set(input, "location", source, NULL);
    g_signal_connect(open, "autoplug-select", G_CALLBACK(intro_plug), &from);
    g_signal_connect(open, "pad-added", G_CALLBACK(intro_pad), &from);
    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    GstBus *bus = gst_element_get_bus(pipeline);
    int length = 0, wanted = most, quiet = 0;
    bool measured = false;
    while (length < wanted && quiet < 200) {
        GstSample *sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink), GST_SECOND / 10);
        if (!sample) {
            GstMessage *problem = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR);
            if (problem || gst_app_sink_is_eos(GST_APP_SINK(sink))) break;
            ++quiet;
            continue;
        }
        GstBuffer *buffer = gst_sample_get_buffer(sample);
        const GstSegment *segment = gst_sample_get_segment(sample);
        GstMapInfo map;
        gint64 duration = 0;
        if (!length && segment && segment->format == GST_FORMAT_TIME && GST_BUFFER_PTS_IS_VALID(buffer)) {
            GstClockTime moment = gst_segment_to_stream_time(segment, GST_FORMAT_TIME, GST_BUFFER_PTS(buffer));
            if (GST_CLOCK_TIME_IS_VALID(moment) && moment < 600 * GST_SECOND) print.base = (float)((double)moment / GST_SECOND);
        }
        if (!measured && gst_element_query_duration(pipeline, GST_FORMAT_TIME, &duration) && duration > 0) {
            /* A very large file is only listened to for as long as it is worth. */
            double seconds = INTRO_BYTES / ((double)status.st_size * GST_SECOND / (double)duration);
            if (seconds < INTRO_LISTEN) wanted = (int)(fmax(seconds, 240) * INTRO_RATE);
            measured = true;
        }
        if (gst_buffer_map(buffer, &map, GST_MAP_READ)) {
            int count = SDL_min((int)(map.size / sizeof(int16_t)), wanted - length);
            memcpy(samples + length, map.data, (size_t)count * sizeof(int16_t));
            length += count;
            gst_buffer_unmap(buffer, &map);
        }
        gst_sample_unref(sample);
        quiet = 0;
    }
    intro_listen(samples, length, &print);
    bool ok = print.count > 0 && intro_store(target, &print);
    fflush(NULL);
    _exit(ok ? 0 : 1);
#else
    (void)source;
    (void)target;
    return 1;
#endif
}

/* The thread */

static IntroSeason *intro_season(int count) {
    IntroSeason *season = calloc(1, sizeof(IntroSeason) + sizeof(season->files[0]) * (size_t)count);
    if (season) season->count = count;
    return season;
}

static void intro_season_free(IntroSeason *season) {
    for (int i = 0; season && i < season->count; ++i) free(season->files[i].path);
    free(season);
}

static bool intro_run(Intros *intros, const char *source, const char *target) {
    char *arguments[] = {"fos-shell", "--intro", (char *)source, (char *)target, NULL};
    pid_t child;
    int status = 0;
    if (posix_spawn(&child, "/proc/self/exe", NULL, NULL, arguments, environ) != 0) return false;
    Uint64 deadline = SDL_GetTicks64() + INTRO_TIMEOUT;
    for (;;) {
        pid_t result = waitpid(child, &status, WNOHANG);
        if (result == child) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (result < 0 && errno != EINTR) return false;
        if (SDL_GetTicks64() > deadline || SDL_AtomicGet(&intros->stopping) || SDL_AtomicGet(intros->paused)) {
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            return false;
        }
        SDL_Delay(50);
    }
}

/* Take the print of one file, unless it is there. Returns false when it has to be tried again. */
static bool intro_take(Intros *intros, uint64_t key, const char *source) {
    char path[PATH_MAX];
    if (!intro_path(path, sizeof(path), key) || access(path, F_OK) == 0 || access(source, R_OK) != 0) return true;
    if (intro_run(intros, source, path)) return true;
    if (SDL_AtomicGet(&intros->stopping) || SDL_AtomicGet(intros->paused)) return false;
    /* A file that cannot be listened to is not tried every day. When its folder went away it is. */
    static const IntroPrint nothing;
    if (access(source, R_OK) == 0) intro_store(path, &nothing);
    return true;
}

/* Compare an episode with those around it. */
static bool intro_find(const IntroSeason *season, int index, IntroSpan *span) {
    static IntroPrint own, other;
    IntroSpan spans[INTRO_NEIGHBOURS];
    char path[PATH_MAX];
    int count = 0, compared = 0;
    if (!intro_path(path, sizeof(path), season->files[index].key) || !intro_load(path, &own)) return false;
    for (int step = 1; step < season->count && compared < INTRO_NEIGHBOURS; ++step)
        for (int side = 1; side >= -1 && compared < INTRO_NEIGHBOURS; side -= 2) {
            int at = index + side * step;
            if (at < 0 || at >= season->count || !intro_path(path, sizeof(path), season->files[at].key) || !intro_load(path, &other)) continue;
            ++compared;
            count += intro_match(&own, &other, &spans[count]);
        }
    return intro_choose(spans, count, span);
}

static int intros_thread(void *context) {
    Intros *intros = context;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    SDL_LockMutex(intros->mutex);
    while (!SDL_AtomicGet(&intros->stopping)) {
        if (intros->playing) {
            IntroSeason *season = intros->playing;
            int index = intros->playing_index;
            IntroSpan span = {0, 0};
            intros->playing = NULL;
            SDL_UnlockMutex(intros->mutex);
            bool found = intro_find(season, index, &span);
            SDL_LockMutex(intros->mutex);
            if (found) {
                intros->found_key = season->files[index].key;
                intros->found = span;
                fprintf(stderr, "FOS_INTRO from=%.1f to=%.1f\n", (double)span.from, (double)span.to);
            }
            intro_season_free(season);
            continue;
        }
        IntroSeason *season = intros->seasons[0];
        if (!season) {
            SDL_CondWait(intros->condition, intros->mutex);
            continue;
        }
        if (SDL_AtomicGet(intros->paused) || SDL_GetTicks64() < intros->settle_at) {
            SDL_CondWaitTimeout(intros->condition, intros->mutex, 1000);
            continue;
        }
        /* It is out of the list meanwhile, so that nobody frees it. */
        memmove(intros->seasons, intros->seasons + 1, sizeof(season) * (INTRO_SEASONS - 1));
        intros->seasons[INTRO_SEASONS - 1] = NULL;
        SDL_UnlockMutex(intros->mutex);
        season->next += intro_take(intros, season->files[season->next].key, season->files[season->next].path);
        char directory[PATH_MAX];
        bool done = season->next >= season->count;
        if (done && live_cache(directory, sizeof(directory), "intros")) picture_trim(directory, INTRO_CACHE);
        SDL_LockMutex(intros->mutex);
        int at = 0;
        while (at < INTRO_SEASONS && intros->seasons[at] && intros->seasons[at]->files[0].key != season->files[0].key) ++at;
        /* Newer wishes come first. A wish for the same season has replaced this one. */
        if (done || at == INTRO_SEASONS || intros->seasons[at]) intro_season_free(season);
        else intros->seasons[at] = season;
    }
    SDL_UnlockMutex(intros->mutex);
    return 0;
}

static bool intros_start(Intros *intros, SDL_atomic_t *paused) {
    intros->paused = paused;
    intros->mutex = SDL_CreateMutex();
    intros->condition = SDL_CreateCond();
    if (intros->mutex && intros->condition) intros->thread = SDL_CreateThread(intros_thread, "fos-intros", intros);
    return intros->thread != NULL;
}

static void intros_stop(Intros *intros) {
    if (intros->thread) {
        SDL_LockMutex(intros->mutex);
        SDL_AtomicSet(&intros->stopping, 1);
        SDL_CondBroadcast(intros->condition);
        SDL_UnlockMutex(intros->mutex);
        SDL_WaitThread(intros->thread, NULL);
    }
    for (int i = 0; i < INTRO_SEASONS; ++i) intro_season_free(intros->seasons[i]);
    intro_season_free(intros->playing);
    if (intros->condition) SDL_DestroyCond(intros->condition);
    if (intros->mutex) SDL_DestroyMutex(intros->mutex);
    memset(intros, 0, sizeof(*intros));
}

/* Listen to a season soon, before the ones that were wished for earlier. Takes the season over. */
static void intros_wish(Intros *intros, IntroSeason *season) {
    if (!intros->thread || !season) {
        intro_season_free(season);
        return;
    }
    SDL_LockMutex(intros->mutex);
    int at = 0;
    while (at < INTRO_SEASONS - 1 && intros->seasons[at] && intros->seasons[at]->files[0].key != season->files[0].key) ++at;
    intro_season_free(intros->seasons[at]);
    memmove(intros->seasons + 1, intros->seasons, sizeof(season) * (size_t)at);
    intros->seasons[0] = season;
    intros->settle_at = SDL_GetTicks64() + 4000;
    SDL_CondBroadcast(intros->condition);
    SDL_UnlockMutex(intros->mutex);
}

/* Look for the opening of the episode that starts now. Takes the season over. */
static void intros_play(Intros *intros, IntroSeason *season, int index) {
    if (!intros->thread || !season) {
        intro_season_free(season);
        return;
    }
    SDL_LockMutex(intros->mutex);
    intro_season_free(intros->playing);
    intros->playing = season;
    intros->playing_index = index;
    SDL_CondBroadcast(intros->condition);
    SDL_UnlockMutex(intros->mutex);
}

/* Nothing more is listened to. */
static void intros_clear(Intros *intros) {
    if (!intros->thread) return;
    SDL_LockMutex(intros->mutex);
    for (int i = 0; i < INTRO_SEASONS; ++i) {
        intro_season_free(intros->seasons[i]);
        intros->seasons[i] = NULL;
    }
    SDL_UnlockMutex(intros->mutex);
}

static bool intros_answer(Intros *intros, uint64_t key, IntroSpan *span) {
    if (!intros->thread) return false;
    SDL_LockMutex(intros->mutex);
    bool found = key && intros->found_key == key;
    if (found) *span = intros->found;
    SDL_UnlockMutex(intros->mutex);
    return found;
}

#endif
