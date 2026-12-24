#ifndef FOS_PLAYER_H
#define FOS_PLAYER_H

#include "../sdk/json.h"
#include <SDL.h>
#include <pthread.h>
#include <stdbool.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>

#ifdef FOS_HAVE_GSTREAMER
#include <gst/gst.h>
#include <gst/app/gstappsink.h>
#include <gst/app/gstappsrc.h>
#include <gst/video/video.h>
#include <gst/video/videooverlay.h>
#endif
#include "screen_video.h"
#include "picture_subtitles.h"
#include "disc_subtitles.h"
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#define PLAYER_TRACKS 16
#define PLAYER_CUES 768

/* A sound or subtitle stream inside the file. */
typedef struct {
    char language[12];
    char title[64];
    bool usable;
    bool pictures; /* Subtitles of discs. */
    const void *stream;
} PlayerTrack;

typedef struct {
    const void *stream;
    double start;
    double end;
    char text[512];
} PlayerCue;

/*
 * A title of a disc. An app reads the disc and sends the title as one stream from any moment on, so to go to
 * another place it is started again there. The path of a title is "disc:film|sound:NUMBER:MILLISECONDS:FILE".
 */
#define PLAYER_DISC "disc:"
#define PLAYER_DISC_WAIT 350 /* Several steps in a row are one jump. */

typedef struct {
    pid_t child;
    int stream;
    int notes;
} PlayerFeed;

static bool (*player_feed_open)(const char *path, double from, PlayerFeed *feed);
static double player_feed_from; /* Where the next start begins. */

typedef struct {
    bool active;
    bool paused;
    bool finished;
    bool failed;
    bool surround; /* The sound leaves in Dolby Digital. */
    bool silent;
    bool seeking;
    Uint64 seek_at;
    bool software_only;
    bool hardware_candidates;
    bool hardware_decoder;
    bool direct;
    Uint64 hold_until; /* The TV is dark while it changes its mode. */
    bool layered;    /* The film has a layer of the display for itself, below the interface. */
    bool network;
    bool live;      /* The source sets the pace, so it must not be paused to fill a buffer. */
    bool buffering;
    int drm_fd;
    int connector_id;
    bool has_video; /* The network stream announced a picture. */
    char decoder[96];
    char path[PATH_MAX];
    char title[256];
    char song[200];   /* What the stream says is playing. */
    char artist[120];
    char error[256];
    SDL_Texture *texture;
    int width;
    int height;
    int frames;
    int max_width;
    int max_height;
    Uint32 pixel_format;
    double aspect;
    double position;
    double duration;
    double clock;    /* The moment of the picture on the screen. */
    bool tracks_known;
    PlayerTrack sounds[PLAYER_TRACKS];
    PlayerTrack texts[PLAYER_TRACKS];
    int sound_count;
    int text_count;
    int sound;
    int text;        /* The subtitle stream that is shown, or -1. */
    PlayerCue cues[PLAYER_CUES];
    int cue_next;
    PictureStore pictures;
    bool fed;        /* A title of a disc. */
    PlayerFeed feed;
    char feed_note[64];
    double base;     /* The moment of the title at which the stream began. */
    double feed_target;
    Uint64 feed_due;
    int sound_wanted; /* From the start before a jump. */
    bool sound_only;
    bool smooth;     /* Pictures of two halves are put together. */
    int volume;
    bool muted;
    Uint64 last_query;
    bool ticked;     /* Only the position changed. */
    double last_moment;
    double opening_from; /* What a chapter of the file calls the opening. */
    double opening_to;
    double pace;     /* Seconds between two pictures. */
    int skipped;
    double upload_ms;
#ifdef FOS_HAVE_GSTREAMER
    GstElement *pipeline;
    GstElement *sink;
    GstElement *text_sink;
    GstSample *arrived; /* A picture that is due now. */
    GstSample *shown;   /* The graphics chip may still read it. */
    bool uncopied;
    bool retry_copy;
    bool offered;       /* The decoder may hand over pictures without a copy. */
    int transfer;       /* 1 HDR10, 2 HLG. */
    GstVideoColorimetry colours; /* What the file says. The decoder does not pass it on. */
    GstBus *bus;
#endif
} Player;

/* ALSA device chosen in the settings. Empty means the television. */
static char player_audio_device[96];

/* Options for the next network stream: the highest bitrate to choose, and a browser name. */
static unsigned player_stream_bitrate;
static char player_stream_agent[256];

/* Films may go to a sound system in Dolby Digital. */
static bool player_surround;

/* The next start must not use pictures without a copy, because that failed for this file. */
static bool player_plain;

/* The next start is for listening, so a picture inside the file is left alone. */
static bool player_sound_only;

/* Let the TV run at the pace of the film. */
static bool player_match;

static void player_feed_close(PlayerFeed *feed) {
    if (feed->child > 0) {
        kill(feed->child, SIGKILL);
        while (waitpid(feed->child, NULL, 0) < 0 && errno == EINTR);
        close(feed->stream);
        close(feed->notes);
    }
    memset(feed, 0, sizeof(*feed));
}

/* The length of a title in seconds, or 0. */
static double player_feed_length(const char *path) {
    long long length = 0;
    return sscanf(path, PLAYER_DISC "%*[a-z]:%*d:%lld:", &length) == 1 && length > 0 ? (double)length / 1000 : 0;
}

static void player_stop(Player *player) {
#ifdef FOS_HAVE_GSTREAMER
    if (player->frames > 0)
        fprintf(stderr, "FOS_PLAYBACK pictures=%d skipped=%d fps=%.3f size=%dx%d upload_ms=%.1f copied=%s layer=%s hdr=%d\n", player->frames, player->skipped,
                player->pace > 0 ? 1 / player->pace : 0, player->width, player->height, player->upload_ms / player->frames,
                player->uncopied ? "no" : "yes", player->layered ? "yes" : "no", player->transfer);
    if (player->arrived) gst_sample_unref(player->arrived);
    if (player->layered) screen_video_hide();
    if (player->shown) gst_sample_unref(player->shown);
    if (player->pipeline) gst_element_set_state(player->pipeline, GST_STATE_NULL);
    if (player->bus) gst_object_unref(player->bus);
    if (player->sink) gst_object_unref(player->sink);
    if (player->text_sink) gst_object_unref(player->text_sink);
    if (player->pipeline) gst_object_unref(player->pipeline);
    picture_clear(&player->pictures);
#endif
    player_feed_close(&player->feed);
    if (player->texture) SDL_DestroyTexture(player->texture);
    memset(player, 0, sizeof(*player));
}

#ifdef FOS_HAVE_GSTREAMER
static void player_registry(void) {
    if (getenv("GST_REGISTRY")) return;
    const char *cache = getenv("FOS_CACHE_DIR");
    const char *home = getenv("HOME");
    char parent[PATH_MAX], directory[PATH_MAX], path[PATH_MAX];
    if (cache && *cache) {
        if (snprintf(directory, sizeof(directory), "%s", cache) >= (int)sizeof(directory)) return;
    } else {
        if (!home || !*home) home = "/root";
        if (snprintf(parent, sizeof(parent), "%s/.cache", home) >= (int)sizeof(parent)) return;
        mkdir(parent, 0700);
        if (snprintf(directory, sizeof(directory), "%s/fos-tv", parent) >= (int)sizeof(directory)) return;
    }
    mkdir(directory, 0700);
    if (snprintf(path, sizeof(path), "%s/gst-registry.bin", directory) >= (int)sizeof(path)) return;
    SDL_setenv("GST_REGISTRY", path, 0);
}

static bool player_ready;
static char player_ready_error[256];

static void (*player_http_constructed)(GObject *object);

static void player_http_setup(GObject *object) {
    if (player_http_constructed) player_http_constructed(object);
    g_object_set(object, "timeout", 12, NULL);
}

/*
 * HTTP sources with default options share one session between threads, and it can be
 * freed twice when a stream stops. Every source with a timeout of its own gets its own
 * session. The HLS reader creates its sources itself, so this changes the class.
 */
static void player_http_sessions(void) {
    GstElementFactory *factory = gst_element_factory_find("souphttpsrc");
    GstPluginFeature *loaded = factory ? gst_plugin_feature_load(GST_PLUGIN_FEATURE(factory)) : NULL;
    if (loaded) {
        GObjectClass *class = g_type_class_ref(gst_element_factory_get_element_type(GST_ELEMENT_FACTORY(loaded)));
        player_http_constructed = class->constructed;
        class->constructed = player_http_setup;
        gst_object_unref(loaded);
    }
    if (factory) gst_object_unref(factory);
}

static void player_library_open(void) {
    GError *error = NULL;
    player_registry();
    player_ready = gst_init_check(NULL, NULL, &error);
    if (error) snprintf(player_ready_error, sizeof(player_ready_error), "%.255s", error->message);
    g_clear_error(&error);
    if (player_ready) player_http_sessions();
}

/* Prepare GStreamer once, from whichever thread needs it first. */
static bool player_library(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, player_library_open);
    return player_ready;
}

static void player_source_setup(GstElement *pipeline, GstElement *source, gpointer context) {
    (void)pipeline;
    (void)context;
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(source), "user-agent"))
        g_object_set(source, "user-agent", player_stream_agent[0] ? player_stream_agent : "FOS-TV", NULL);
}

/* An HLS master playlist on its way to the reader. */
typedef struct {
    GString *text;
    unsigned bitrate; /* The highest to keep. 0 keeps all. */
    bool passing;
} PlayerPlaylist;

static unsigned long player_variant_bitrate(const char *line) {
    const char *found = strstr(line, "BANDWIDTH=");
    while (found && found[-1] != ':' && found[-1] != ',') found = strstr(found + 1, "BANDWIDTH=");
    return found ? strtoul(found + 10, NULL, 10) : 0;
}

/*
 * Edit an HLS master playlist before it is read. Variants above the bitrate are left out,
 * so that the reader only adapts between sizes that the decoder and the screen handle.
 * Subtitles are left out as well: the reader waits for them, and with some broadcasters
 * the picture then never starts. Lines keep their length and become unknown tags.
 * With sound in a stream of its own, changing the variant can stall the picture, so
 * only the best one remains.
 */
static void player_edit_playlist(char *text, unsigned bitrate) {
    static const char stream[] = "#EXT-X-STREAM-INF:", subtitles[] = "#EXT-X-MEDIA:TYPE=SUBTITLES", attribute[] = "SUBTITLES=\"",
                      sound[] = "#EXT-X-MEDIA:TYPE=AUDIO";
    unsigned long best = 0;
    bool separate = false;
    for (int pass = 0; pass < 2; ++pass) {
        for (char *line = text; *line;) {
            char *end = line + strcspn(line, "\r\n"), last = *end;
            *end = '\0';
            if (strncmp(line, stream, sizeof(stream) - 1) == 0) {
                unsigned long value = player_variant_bitrate(line);
                bool fits = !bitrate || value <= bitrate;
                char *found = strstr(line, attribute);
                if (found) *found = 'X';
                if (!pass && fits && value > best) best = value;
                if (pass && value && (!fits || (separate && best && value != best))) line[1] = '-';
            } else if (strncmp(line, subtitles, sizeof(subtitles) - 1) == 0) line[1] = '-';
            else if (strncmp(line, sound, sizeof(sound) - 1) == 0 && strstr(line, "URI=")) separate = true;
            *end = last;
            line = end + (last != '\0');
        }
    }
}

static void player_playlist_free(gpointer data) {
    PlayerPlaylist *playlist = data;
    g_string_free(playlist->text, TRUE);
    g_free(playlist);
}

/* Hold the playlist back until it is complete, then pass on the edited one. */
static GstPadProbeReturn player_playlist_probe(GstPad *pad, GstPadProbeInfo *info, gpointer data) {
    PlayerPlaylist *playlist = data;
    if (playlist->passing) return GST_PAD_PROBE_OK;
    if (GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER) {
        GstMapInfo map;
        if (playlist->text->len < (4 << 20) && gst_buffer_map(GST_PAD_PROBE_INFO_BUFFER(info), &map, GST_MAP_READ)) {
            g_string_append_len(playlist->text, (const char *)map.data, (gssize)map.size);
            gst_buffer_unmap(GST_PAD_PROBE_INFO_BUFFER(info), &map);
        }
        return GST_PAD_PROBE_DROP;
    }
    if (GST_EVENT_TYPE(GST_PAD_PROBE_INFO_EVENT(info)) == GST_EVENT_EOS && playlist->text->len) {
        player_edit_playlist(playlist->text->str, playlist->bitrate);
        playlist->passing = true;
        gst_pad_chain(pad, gst_buffer_new_memdup(playlist->text->str, playlist->text->len));
        playlist->passing = false;
        g_string_truncate(playlist->text, 0);
    }
    return GST_PAD_PROBE_OK;
}

static void player_element_setup(GstElement *pipeline, GstElement *element, gpointer context) {
    (void)pipeline;
    GstElementFactory *factory = gst_element_get_factory(element);
    if (!factory || strcmp(gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory)), "hlsdemux") != 0) return;
    GstPad *pad = gst_element_get_static_pad(element, "sink");
    if (!pad) return;
    PlayerPlaylist *playlist = g_new0(PlayerPlaylist, 1);
    playlist->text = g_string_new(NULL);
    playlist->bitrate = GPOINTER_TO_UINT(context);
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, player_playlist_probe,
                      playlist, player_playlist_free);
    gst_object_unref(pad);
}

/* Tell the decoder that pictures may have a layout of their own in memory. */
static GstPadProbeReturn player_layout(GstPad *pad, GstPadProbeInfo *info, gpointer context) {
    (void)pad;
    (void)context;
    GstQuery *query = GST_PAD_PROBE_INFO_QUERY(info);
    if (GST_QUERY_TYPE(query) != GST_QUERY_ALLOCATION) return GST_PAD_PROBE_OK;
    gst_query_add_allocation_meta(query, GST_VIDEO_META_API_TYPE, NULL);
    return GST_PAD_PROBE_HANDLED;
}

/* Some files only say a part about the colours, which hides what the film itself says. */
static GstPadProbeReturn player_colours(GstPad *pad, GstPadProbeInfo *info, gpointer context) {
    (void)pad;
    (void)context;
    GstEvent *event = GST_PAD_PROBE_INFO_EVENT(info);
    if (GST_EVENT_TYPE(event) != GST_EVENT_CAPS) return GST_PAD_PROBE_OK;
    GstCaps *caps;
    GstVideoColorimetry colours;
    gst_event_parse_caps(event, &caps);
    const char *value = gst_structure_get_string(gst_caps_get_structure(caps, 0), "colorimetry");
    if (!value || (gst_video_colorimetry_from_string(&colours, value) && colours.transfer != GST_VIDEO_TRANSFER_UNKNOWN)) return GST_PAD_PROBE_OK;
    caps = gst_caps_copy(caps);
    gst_structure_remove_field(gst_caps_get_structure(caps, 0), "colorimetry");
    GstEvent *changed = gst_event_new_caps(caps);
    gst_event_set_seqnum(changed, gst_event_get_seqnum(event));
    gst_caps_unref(caps);
    gst_event_unref(event);
    GST_PAD_PROBE_INFO_DATA(info) = changed;
    return GST_PAD_PROBE_OK;
}

#ifdef FOS_HAVE_GSTREAMER
/*
 * After a seek the first pictures of many films lean on ones that were never read. The decoder would show
 * them as grey or coloured blocks, so it has to wait for the first whole one.
 */
static void player_whole_pictures(GstElement *pipeline, GstElement *element, gpointer data) {
    (void)pipeline; (void)data;
    GstElementFactory *factory = gst_element_get_factory(element);
    if (factory && g_str_has_prefix(GST_OBJECT_NAME(factory), "avdec_") && g_object_class_find_property(G_OBJECT_GET_CLASS(element), "output-corrupt"))
        g_object_set(element, "output-corrupt", FALSE, NULL);
}
#endif

static bool player_decoder_policy(bool software_only) {
    const char *names[] = {"v4l2h264dec", "v4l2slh264dec", "v4l2slh265dec", "v4l2h265dec"};
    bool found = false;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        GstElementFactory *factory = gst_element_factory_find(names[i]);
        if (!factory) continue;
        found = true;
        gst_plugin_feature_set_rank(GST_PLUGIN_FEATURE(factory), software_only ? GST_RANK_NONE : GST_RANK_PRIMARY + 100);
        gst_object_unref(factory);
    }
    return found && !software_only;
}

static void player_refresh_decoder(Player *player) {
    if (!player->pipeline) return;
    GstIterator *iterator = gst_bin_iterate_recurse(GST_BIN(player->pipeline));
    GValue value = G_VALUE_INIT;
    for (int i = 0; i < 64; ++i) {
        GstIteratorResult result = gst_iterator_next(iterator, &value);
        if (result == GST_ITERATOR_RESYNC) {
            gst_iterator_resync(iterator);
            continue;
        }
        if (result != GST_ITERATOR_OK) break;
        GstElement *element = g_value_get_object(&value);
        GstElementFactory *factory = gst_element_get_factory(element);
        const char *klass = factory ? gst_element_factory_get_metadata(factory, GST_ELEMENT_METADATA_KLASS) : NULL;
        if (klass && strstr(klass, "Decoder") && strstr(klass, "Video")) {
            const char *name = gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory));
            if (name && strcmp(player->decoder, name) != 0) {
                snprintf(player->decoder, sizeof(player->decoder), "%.95s", name);
                GstPad *pad = gst_element_get_static_pad(element, "sink");
                GstCaps *caps = pad ? gst_pad_get_current_caps(pad) : NULL;
                const char *colours = caps ? gst_structure_get_string(gst_caps_get_structure(caps, 0), "colorimetry") : NULL;
                if (colours) gst_video_colorimetry_from_string(&player->colours, colours);
                if (caps) gst_caps_unref(caps);
                if (pad) gst_object_unref(pad);
                player->hardware_decoder = strncmp(name, "v4l2", 4) == 0;
                fprintf(stderr, "FOS_VIDEO_DECODER factory=%s hardware=%s\n",
                        player->decoder, player->hardware_decoder ? "yes" : "no");
            }
            break;
        }
        g_value_reset(&value);
    }
    if (G_VALUE_TYPE(&value)) g_value_unset(&value);
    gst_iterator_free(iterator);
}

static void player_error(Player *player, const char *error) {
    player->failed = true;
    snprintf(player->error, sizeof(player->error), "%.255s", error ? error : T("Oynatma hatası."));
}
#endif

#ifdef FOS_HAVE_GSTREAMER
/*
 * Every subtitle stream is collected while the file plays, so that another language can be
 * chosen at once. Runs on the threads of the pipeline.
 */
static GMutex player_cue_lock;

/* The colours of the subtitles of a DVD come with an event before the first one. */
static bool player_disc_colours(GstPad *pad, uint32_t colours[16]) {
    bool found = false;
    for (guint i = 0; !found; ++i) {
        GstEvent *event = gst_pad_get_sticky_event(pad, GST_EVENT_CUSTOM_DOWNSTREAM_STICKY, i);
        if (!event) break;
        const GstStructure *facts = gst_event_get_structure(event);
        const char *kind = facts ? gst_structure_get_string(facts, "event") : NULL;
        found = kind && strcmp(kind, "dvd-spu-clut-change") == 0;
        for (int c = 0; found && c < 16; ++c) {
            char name[12];
            int value = 0;
            snprintf(name, sizeof(name), "clut%02d", c);
            gst_structure_get_int(facts, name, &value);
            colours[c] = (uint32_t)value;
        }
        gst_event_unref(event);
    }
    return found;
}

/* Keep it as the two pictures of a Blu-ray disc: one that shows, and one that hides it. */
static void player_disc_cue(Player *player, GstPad *pad, double start, const uint8_t *data, size_t size) {
    uint32_t colours[16];
    SpuFacts facts;
    size_t length = 0;
    for (int i = 0; i < 16; ++i) colours[i] = i % 4 == 1 ? 0xeb8080 : 0x108080; /* White on black. */
    player_disc_colours(pad, colours);
    uint8_t *packet = spu_convert(data, size, colours, &length, &facts), nothing[16];
    if (!packet) return;
    picture_add(&player->pictures, pad, start + facts.start, packet, length);
    if (facts.stop > facts.start) picture_add(&player->pictures, pad, start + facts.stop, nothing, spu_nothing(nothing));
    free(packet);
}

static GstPadProbeReturn player_cue_arrived(GstPad *pad, GstPadProbeInfo *probe, gpointer data) {
    Player *player = data;
    GstBuffer *buffer = GST_PAD_PROBE_INFO_BUFFER(probe);
    GstCaps *caps = gst_pad_get_current_caps(pad);
    bool plain = caps && gst_structure_has_name(gst_caps_get_structure(caps, 0), "text/x-raw");
    bool pictures = caps && gst_structure_has_name(gst_caps_get_structure(caps, 0), "subpicture/x-pgs");
    bool disc = caps && gst_structure_has_name(gst_caps_get_structure(caps, 0), "subpicture/x-dvd");
    if (caps) gst_caps_unref(caps);
    GstMapInfo map;
    if ((!plain && !pictures && !disc) || !buffer || !GST_BUFFER_PTS_IS_VALID(buffer) || !gst_buffer_map(buffer, &map, GST_MAP_READ)) return GST_PAD_PROBE_OK;
    GstClockTime start = GST_BUFFER_PTS(buffer);
    GstEvent *event = gst_pad_get_sticky_event(pad, GST_EVENT_SEGMENT, 0);
    if (event) {
        const GstSegment *segment;
        gst_event_parse_segment(event, &segment);
        GstClockTime moment = segment->format == GST_FORMAT_TIME ? gst_segment_to_stream_time(segment, GST_FORMAT_TIME, start) : GST_CLOCK_TIME_NONE;
        if (GST_CLOCK_TIME_IS_VALID(moment)) start = moment;
        gst_event_unref(event);
    }
    g_mutex_lock(&player_cue_lock);
    if (pictures || disc) {
        if (disc) player_disc_cue(player, pad, (double)start / GST_SECOND, map.data, map.size);
        else picture_add(&player->pictures, pad, (double)start / GST_SECOND, map.data, map.size);
        g_mutex_unlock(&player_cue_lock);
        gst_buffer_unmap(buffer, &map);
        return GST_PAD_PROBE_OK;
    }
    PlayerCue *cue = &player->cues[player->cue_next];
    cue->stream = pad;
    cue->start = (double)start / GST_SECOND;
    cue->end = cue->start + (GST_BUFFER_DURATION_IS_VALID(buffer) ? (double)GST_BUFFER_DURATION(buffer) / GST_SECOND : 4);
    snprintf(cue->text, sizeof(cue->text), "%.*s", (int)map.size, (const char *)map.data);
    player->cue_next = (player->cue_next + 1) % PLAYER_CUES;
    g_mutex_unlock(&player_cue_lock);
    gst_buffer_unmap(buffer, &map);
    return GST_PAD_PROBE_OK;
}

static void player_stream_added(GstElement *selector, GstPad *pad, gpointer data) {
    (void)selector;
    if (GST_PAD_IS_SINK(pad)) gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, player_cue_arrived, data, NULL);
}

static void player_element_added(GstBin *bin, GstBin *parent, GstElement *element, gpointer data) {
    (void)bin;
    (void)parent;
    GstElementFactory *factory = gst_element_get_factory(element);
    if (factory && strcmp(GST_OBJECT_NAME(factory), "input-selector") == 0)
        g_signal_connect(element, "pad-added", G_CALLBACK(player_stream_added), data);
    if (factory && (strcmp(GST_OBJECT_NAME(factory), "h265parse") == 0 || strcmp(GST_OBJECT_NAME(factory), "h264parse") == 0)) {
        GstPad *pad = gst_element_get_static_pad(element, "sink");
        gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, player_colours, NULL, NULL);
        gst_object_unref(pad);
    }
}
#endif

/* The next start puts pictures together that consist of two halves. */
static bool player_halves;

static bool player_start_mode(Player *player, const char *path, const char *title, bool silent,
                              int max_width, int max_height, bool software_only, int drm_fd, int connector_id);
static void player_set_volume(Player *player, int volume, bool muted);
static bool player_seek_to(Player *player, double target);

#ifdef FOS_HAVE_GSTREAMER
/* After a jump on a disc the same language goes on. */
static void player_sound_again(GstElement *pipeline, gpointer data) {
    const Player *player = data;
    gint count = 0;
    g_object_get(pipeline, "n-audio", &count, NULL);
    if (player->sound_wanted > 0 && count > player->sound_wanted) g_object_set(pipeline, "current-audio", player->sound_wanted, NULL);
}

/*
 * The way of the sound to the speakers. A TV takes two channels, and it must be us who mix them: ALSA would
 * leave out the voices in the middle.
 */
static GstElement *player_sound_sink(const char *device, bool surround) {
    GError *error = NULL;
    GstElement *sink = gst_parse_bin_from_description(surround ?
        "audioconvert ! audioresample ! audio/x-raw,rate=(int)48000,channels=(int){6,2} ! avenc_ac3 bitrate=640000 ! ac3parse ! alsasink name=out" :
        "capsfilter caps=\"audio/x-raw,channels=(int)[1,2]\" ! alsasink name=out", TRUE, &error);
    if (error) fprintf(stderr, "FOS_AUDIO_SINK_FAILED %s\n", error->message);
    if (error && sink) {
        gst_object_unref(gst_object_ref_sink(sink));
        sink = NULL;
    }
    g_clear_error(&error);
    if (!sink) return NULL;
    GstElement *out = gst_bin_get_by_name(GST_BIN(sink), "out");
    g_object_set(out, "device", surround ? surround_device() : device, "sync", TRUE, NULL);
    gst_object_unref(out);
    fprintf(stderr, "FOS_AUDIO_SINK device=%s\n", surround ? surround_device() : device);
    return sink;
}
/* Again with sound for two speakers, because the TV or its sound system did not take the other. */
static bool player_start_plain(Player *player, bool software_only) {
    char path[PATH_MAX], title[256];
    snprintf(path, sizeof(path), "%s", player->path);
    snprintf(title, sizeof(title), "%s", player->title);
    int volume = player->volume;
    bool muted = player->muted, wanted = player_surround;
    player_surround = false;
    player_feed_from = player->base;
    bool started = player_start_mode(player, path, title, player->silent, player->max_width, player->max_height, software_only, player->drm_fd, player->connector_id);
    player_surround = wanted;
    player_set_volume(player, volume, muted);
    return started;
}

/* Whether a message comes from the way of the sound to the speakers. */
static bool player_sound_element(GstElement *element) {
    GstElementFactory *factory = gst_element_get_factory(element);
    const char *name = factory ? GST_OBJECT_NAME(factory) : "";
    return strcmp(name, "alsasink") == 0 || strcmp(name, "avenc_ac3") == 0 || strcmp(name, "ac3parse") == 0;
}
#endif

static bool player_start_mode(Player *player, const char *path, const char *title, bool silent,
                              int max_width, int max_height, bool software_only, int drm_fd, int connector_id) {
    double from = player_feed_from;
    player_feed_from = 0;
    player_stop(player);
    player->active = true;
    player->volume = 100;
    player->silent = silent;
    player->software_only = software_only;
    player->drm_fd = drm_fd;
    player->connector_id = connector_id;
    player->max_width = max_width > 0 ? max_width : 1920;
    player->max_height = max_height > 0 ? max_height : 1080;
    player->text = -1;
    snprintf(player->title, sizeof(player->title), "%.255s", title);
    if (snprintf(player->path, sizeof(player->path), "%s", path) >= (int)sizeof(player->path)) {
        player->failed = true;
        snprintf(player->error, sizeof(player->error), T("Dosya yolu çok uzun."));
        return false;
    }
#ifdef FOS_HAVE_GSTREAMER
    if (!player_library()) {
        player_error(player, player_ready_error[0] ? player_ready_error : T("GStreamer başlatılamadı."));
        return false;
    }
    player->network = strstr(path, "://") != NULL;
    player->fed = strncmp(path, PLAYER_DISC, sizeof(PLAYER_DISC) - 1) == 0;
    player->network = player->network && !player->fed;
    player->hardware_candidates = player_decoder_policy(software_only);
    player->sound_only = player_sound_only;
    if (player->fed) {
        player->base = player->position = player->clock = from;
        player->duration = player_feed_length(path);
        if (!player_feed_open || !player_feed_open(path, from, &player->feed)) {
            player_error(player, T("Disk okunamadı."));
            return false;
        }
    }

    GError *uri_error = NULL;
    char *uri = player->fed ? g_strdup_printf("fd://%d", player->feed.stream) : player->network ? g_strdup(path) : gst_filename_to_uri(path, &uri_error);
    if (!uri) {
        player_error(player, uri_error ? uri_error->message : T("Dosya yolu açılamadı."));
        g_clear_error(&uri_error);
        return false;
    }
    /* Not playbin3: its HLS reader can crash and leaks when a channel is left while it opens. */
    player->pipeline = gst_element_factory_make("playbin", NULL);
    player->sink = drm_fd >= 0 ? gst_element_factory_make("kmssink", NULL) : NULL;
    player->direct = player->sink != NULL;
    if (!player->sink) player->sink = gst_element_factory_make("appsink", NULL);
    if (!player->pipeline || !player->sink) {
        player_error(player, T("Gerekli GStreamer oynatma eklentileri yüklü değil."));
        g_free(uri);
        return false;
    }
    gst_object_ref_sink(player->pipeline);
    gst_object_ref_sink(player->sink);

    if (player->direct) {
        g_object_set(player->sink, "fd", drm_fd, "force-modesetting", FALSE,
                     "sync", TRUE, "enable-last-sample", FALSE, NULL);
        if (connector_id >= 0) g_object_set(player->sink, "connector-id", connector_id, NULL);
        gst_video_overlay_set_render_rectangle(GST_VIDEO_OVERLAY(player->sink), 0, 0,
                                               player->max_width, player->max_height * 5 / 6);
        fprintf(stderr, "FOS_VIDEO_OUTPUT kmssink fd=%d connector=%d\n", drm_fd, connector_id);
    } else {
        char cap_string[320];
        player->offered = gpu_video.ready && !software_only && !player_plain;
        snprintf(cap_string, sizeof(cap_string), "%svideo/x-raw,format=(string){NV12,I420},width=(int)[1,%d],height=(int)[1,%d]",
                 player->offered ? "video/x-raw(memory:DMABuf),format=(string)DMA_DRM,width=(int)[1,4096],height=(int)[1,2304];" : "",
                 player->max_width, player->max_height);
        GstCaps *caps = gst_caps_from_string(cap_string);
        gst_app_sink_set_caps(GST_APP_SINK(player->sink), caps);
        gst_caps_unref(caps);
        GstPad *pad = gst_element_get_static_pad(player->sink, "sink");
        gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_QUERY_DOWNSTREAM | GST_PAD_PROBE_TYPE_PUSH, player_layout, NULL, NULL);
        gst_object_unref(pad);
        gst_app_sink_set_max_buffers(GST_APP_SINK(player->sink), 2);
        gst_app_sink_set_drop(GST_APP_SINK(player->sink), TRUE);
        g_object_set(player->sink, "sync", TRUE, "enable-last-sample", FALSE, NULL);
    }
    g_object_set(player->pipeline, "uri", uri, "video-sink", player->sink, NULL);
    g_free(uri);
    if (player->network) {
        /* Live channels are shown without subtitles. */
        gst_util_set_object_arg(G_OBJECT(player->pipeline), "flags", player_sound_only ? "soft-volume+audio" : "soft-volume+audio+video");
        g_signal_connect(player->pipeline, "source-setup", G_CALLBACK(player_source_setup), NULL);
        g_signal_connect(player->pipeline, "element-setup", G_CALLBACK(player_element_setup),
                         GUINT_TO_POINTER(player_stream_bitrate));
    } else if (player_sound_only) gst_util_set_object_arg(G_OBJECT(player->pipeline), "flags", "soft-volume+audio");
    else {
        g_signal_connect(player->pipeline, "element-setup", G_CALLBACK(player_whole_pictures), NULL);
        if (player->fed) g_signal_connect(player->pipeline, "audio-changed", G_CALLBACK(player_sound_again), player);
        /*
         * Subtitles arrive as text and are drawn by the interface. The stream is always read,
         * because adding it to a file that plays stops the picture. Pictures are ignored.
         */
        player->text_sink = gst_element_factory_make("appsink", NULL);
        if (player->text_sink) {
            gst_object_ref_sink(player->text_sink);
            g_object_set(player->text_sink, "sync", FALSE, "async", FALSE, "max-buffers", 1, "drop", TRUE, NULL);
            g_object_set(player->pipeline, "text-sink", player->text_sink, NULL);
            g_signal_connect(player->pipeline, "deep-element-added", G_CALLBACK(player_element_added), player);
        }
        gst_util_set_object_arg(G_OBJECT(player->pipeline), "flags",
                                player->text_sink ? "soft-volume+audio+video+text" : "soft-volume+audio+video");
        if (player_halves) {
            /* DVDs and old recordings were made of half pictures. */
            GstElement *filter = gst_element_factory_make("deinterlace", NULL);
            if (filter) g_object_set(player->pipeline, "video-filter", filter, NULL);
            player->smooth = true;
        }
    }

    // A virtual display transports video only. A physical TV uses the system audio sink.
    const char *audio_device = player_audio_device[0] ? player_audio_device : getenv("FOS_ALSA_DEVICE");
    if (silent || (audio_device && *audio_device)) {
        player->surround = player_surround && surround_ready && !silent && !player->network && !player_sound_only && !player_audio_device[0];
        GstElement *audio = silent ? gst_element_factory_make("fakesink", NULL) : player_sound_sink(audio_device, player->surround);
        if (!audio && player->surround) {
            player->surround = false;
            audio = player_sound_sink(audio_device, false);
        }
        if (!audio) {
            player_error(player, T("Ses çıkışı eklentisi yüklü değil."));
            return false;
        }
        gst_object_ref_sink(audio);
        if (silent) g_object_set(audio, "sync", TRUE, NULL);
        g_object_set(player->pipeline, "audio-sink", audio, NULL);
        gst_object_unref(audio);
    }
    player->bus = gst_element_get_bus(player->pipeline);
    GstStateChangeReturn started = gst_element_set_state(player->pipeline, GST_STATE_PLAYING);
    player->live = started == GST_STATE_CHANGE_NO_PREROLL;
    if (started == GST_STATE_CHANGE_FAILURE) {
        if (player->direct) {
            fprintf(stderr, "FOS_VIDEO_FALLBACK kmssink state change failed\n");
            player_feed_from = player->base;
            return player_start_mode(player, path, title, silent, max_width > 1920 ? 1920 : max_width,
                                     max_height > 1080 ? 1080 : max_height, software_only, -1, -1);
        }
        if (player->surround) return player_start_plain(player, software_only);
        player_error(player, T("Oynatma başlatılamadı."));
        return false;
    }
    return true;
#else
    (void)path;
    player->failed = true;
    snprintf(player->error, sizeof(player->error), T("Medya motoru bu derlemeye henüz eklenmedi."));
    return false;
#endif
}

static bool player_start(Player *player, const char *path, const char *title, bool silent,
                         int max_width, int max_height, int drm_fd, int connector_id) {
    const char *policy = getenv("FOS_VIDEO_DECODER");
    bool software_only = policy && strcmp(policy, "software") == 0;
    return player_start_mode(player, path, title, silent, max_width, max_height, software_only, drm_fd, connector_id);
}

static void player_set_volume(Player *player, int volume, bool muted) {
    player->volume = volume;
    player->muted = muted;
#ifdef FOS_HAVE_GSTREAMER
    if (player->pipeline)
        g_object_set(player->pipeline, "volume", volume / 100.0, "mute", muted, NULL);
#endif
}

#ifdef FOS_HAVE_GSTREAMER
static void player_track_read(Player *player, bool text, int index, PlayerTrack *track) {
    GstTagList *tags = NULL;
    memset(track, 0, sizeof(*track));
    track->usable = !text;
    g_signal_emit_by_name(player->pipeline, text ? "get-text-tags" : "get-audio-tags", index, &tags);
    if (tags) {
        gchar *value = NULL;
        if (gst_tag_list_get_string(tags, GST_TAG_LANGUAGE_CODE, &value)) snprintf(track->language, sizeof(track->language), "%s", value);
        g_free(value);
        value = NULL;
        if (gst_tag_list_get_string(tags, GST_TAG_TITLE, &value)) snprintf(track->title, sizeof(track->title), "%.60s", value);
        g_free(value);
        gst_tag_list_unref(tags);
    }
    GstPad *pad = NULL;
    if (text) g_signal_emit_by_name(player->pipeline, "get-text-pad", index, &pad);
    if (pad) {
        track->stream = pad; /* Only compared, never used. */
        GstCaps *caps = gst_pad_get_current_caps(pad);
        if (caps) {
            const char *kind = gst_structure_get_name(gst_caps_get_structure(caps, 0));
            track->pictures = strcmp(kind, "subpicture/x-pgs") == 0 || strcmp(kind, "subpicture/x-dvd") == 0;
            track->usable = track->pictures || strncmp(kind, "text/", 5) == 0 || strncmp(kind, "application/x-ass", 17) == 0 || strncmp(kind, "application/x-ssa", 17) == 0;
            gst_caps_unref(caps);
        }
        gst_object_unref(pad);
    }
}

static void player_tracks_read(Player *player) {
    gint sounds = 0, texts = 0, sound = 0;
    g_object_get(player->pipeline, "n-audio", &sounds, "n-text", &texts, "current-audio", &sound, NULL);
    player->sound_count = sounds > PLAYER_TRACKS ? PLAYER_TRACKS : sounds;
    player->text_count = texts > PLAYER_TRACKS ? PLAYER_TRACKS : texts;
    player->sound = sound < 0 ? 0 : sound;
    for (int i = 0; i < player->sound_count; ++i) player_track_read(player, false, i, &player->sounds[i]);
    for (int i = 0; i < player->text_count; ++i) player_track_read(player, true, i, &player->texts[i]);
    player->tracks_known = true;
}

#endif

/* The newest embedded subtitle at a moment, or an empty text. */
/* A picture is named by a mark and its number, so that it can be compared like a text. */
#define PLAYER_PICTURE '\001'

static void player_cue(Player *player, double moment, char *value, size_t size) {
    value[0] = '\0';
    if (player->text < 0 || player->text >= player->text_count) return;
    moment -= player->base;
#ifdef FOS_HAVE_GSTREAMER
    const PlayerCue *found = NULL;
    g_mutex_lock(&player_cue_lock);
    if (player->texts[player->text].pictures) {
        const PicturePacket *packet = picture_at(&player->pictures, player->texts[player->text].stream, moment);
        if (packet) snprintf(value, size, "%c%u", PLAYER_PICTURE, packet->order);
        g_mutex_unlock(&player_cue_lock);
        return;
    }
    for (int i = 0; i < PLAYER_CUES; ++i) {
        const PlayerCue *cue = &player->cues[i];
        if (cue->stream == player->texts[player->text].stream && cue->start <= moment && cue->end > moment && (!found || cue->start >= found->start)) found = cue;
    }
    if (found) snprintf(value, size, "%s", found->text);
    g_mutex_unlock(&player_cue_lock);
#else
    (void)moment;
    (void)size;
#endif
}

/* Draw the picture that player_cue named. */
static bool player_cue_picture(Player *player, const char *value, PictureSubtitle *picture) {
    bool ok = false;
#ifdef FOS_HAVE_GSTREAMER
    unsigned order = (unsigned)strtoul(value + 1, NULL, 10);
    g_mutex_lock(&player_cue_lock);
    for (int i = 0; i < PICTURE_PACKETS && !ok; ++i)
        if (player->pictures.packets[i].data && player->pictures.packets[i].order == order)
            ok = picture_decode(&player->pictures, &player->pictures.packets[i], picture);
    /* A DVD is stretched to the shape of the film. */
    if (ok && picture->canvas_height == 1) {
        picture->canvas_height = player->height > 480 ? 576 : 480;
        if (player->aspect > 0) picture->stretch = (float)(player->aspect * picture->canvas_height / picture->canvas_width);
    }
    g_mutex_unlock(&player_cue_lock);
#else
    (void)player;
    (void)value;
    (void)picture;
#endif
    return ok;
}

static bool player_toggle(Player *player) {
    if (player->feed_due) {
        player->paused = !player->paused;
        return true;
    }
#ifdef FOS_HAVE_GSTREAMER
    if (!player->pipeline || player->failed) return false;
    if (player->finished && player->fed) {
        player->paused = false;
        return player_seek_to(player, 0);
    }
    if (player->finished) {
        if (!gst_element_seek_simple(player->pipeline, GST_FORMAT_TIME,
                                     GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, 0)) return false;
        player->finished = false;
        player->paused = false;
        gst_element_set_state(player->pipeline, GST_STATE_PLAYING);
        return true;
    }
    GstState state = player->paused ? GST_STATE_PLAYING : GST_STATE_PAUSED;
    if (gst_element_set_state(player->pipeline, state) == GST_STATE_CHANGE_FAILURE) return false;
    player->paused = !player->paused;
    return true;
#else
    (void)player;
    return false;
#endif
}

static bool player_seek_to(Player *player, double target) {
#ifdef FOS_HAVE_GSTREAMER
    if (!player->pipeline || player->failed) return false;
    if (target < 0) target = 0;
    if (player->duration > 0 && target >= player->duration) target = player->duration - 0.05;
    if (target < 0) target = 0;
    if (player->fed) {
        if (player->finished) player->paused = false;
        gst_element_set_state(player->pipeline, GST_STATE_PAUSED);
        player->feed_target = player->position = player->clock = target;
        player->feed_due = SDL_GetTicks64() + PLAYER_DISC_WAIT;
        player->finished = false;
        return true;
    }
    /* The packet that would have hidden the last picture may never come. */
    g_mutex_lock(&player_cue_lock);
    picture_clear(&player->pictures);
    g_mutex_unlock(&player_cue_lock);
    if (!gst_element_seek_simple(player->pipeline, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT,
                                 (gint64)(target * GST_SECOND))) return false;
    player->position = player->clock = target;
    player->seeking = true;
    player->seek_at = SDL_GetTicks64();
    player->finished = false;
    return true;
#else
    (void)player;
    (void)target;
    return false;
#endif
}

/* What a live source can still reach, on the clock of the position. */
static bool player_window(Player *player, double *from, double *to) {
#ifdef FOS_HAVE_GSTREAMER
    if (!player->pipeline || player->failed) return false;
    gboolean seekable = FALSE;
    gint64 low = 0, high = 0;
    GstQuery *query = gst_query_new_seeking(GST_FORMAT_TIME);
    if (gst_element_query(player->pipeline, query)) gst_query_parse_seeking(query, NULL, &seekable, &low, &high);
    gst_query_unref(query);
    if (!seekable || low < 0 || high <= low) return false;
    *from = (double)low / GST_SECOND;
    *to = (double)high / GST_SECOND;
    return true;
#else
    (void)player; (void)from; (void)to;
    return false;
#endif
}

static bool player_seek(Player *player, int seconds) {
    return player_seek_to(player, player->position + seconds);
}

/* Changes take effect at once, because what was read ahead is thrown away. */
/* Read the languages again. True when every track has one. */
static bool player_languages(Player *player) {
#ifdef FOS_HAVE_GSTREAMER
    if (!player->pipeline || player->failed || !player->tracks_known) return false;
    int text = player->text;
    player_tracks_read(player);
    player->text = text;
#endif
    bool known = player->sound_count > 0;
    for (int i = 0; i < player->sound_count; ++i) known = known && player->sounds[i].language[0];
    for (int i = 0; i < player->text_count; ++i) known = known && player->texts[i].language[0];
    return known;
}

static bool player_choose_sound(Player *player, int index) {
#ifdef FOS_HAVE_GSTREAMER
    if (!player->pipeline || player->failed || index < 0 || index >= player->sound_count) return false;
    g_object_set(player->pipeline, "current-audio", index, NULL);
    player->sound = index;
    return player_seek(player, 0);
#else
    (void)player;
    (void)index;
    return false;
#endif
}

static bool player_choose_text(Player *player, int index) {
#ifdef FOS_HAVE_GSTREAMER
    if (!player->pipeline || player->failed || !player->text_sink || index >= player->text_count) return false;
    player->text = index;
    return true;
#else
    (void)player;
    (void)index;
    return false;
#endif
}

#ifdef FOS_HAVE_GSTREAMER
/* The picture stays in the memory of the decoder. */
static bool player_uncopied(Player *player, SDL_Renderer *renderer, const GstVideoInfoDmaDrm *drm, GstSample *sample) {
    const GstVideoInfo *info = &drm->vinfo;
    int width, height, par_n = GST_VIDEO_INFO_PAR_N(info), par_d = GST_VIDEO_INFO_PAR_D(info);
    gpu_video_size(GST_VIDEO_INFO_WIDTH(info), GST_VIDEO_INFO_HEIGHT(info), &width, &height);
    player->aspect = (double)GST_VIDEO_INFO_WIDTH(info) / GST_VIDEO_INFO_HEIGHT(info) * (par_n > 0 && par_d > 0 ? (double)par_n / par_d : 1.0);
    GstVideoTransferFunction transfer = info->colorimetry.transfer;
    player->transfer = transfer == GST_VIDEO_TRANSFER_SMPTE2084 ? 1 : transfer == GST_VIDEO_TRANSFER_ARIB_STD_B67 ? 2 : 0;
    /* HLG also looks right on a normal TV. */
    if (!player->network && (player->layered || !player->frames) && width < GST_VIDEO_INFO_WIDTH(info)) {
        player->layered = screen_video_push(sample, drm, player->aspect, player->transfer == 1);
        if (!player->layered) screen_video_hide();
        width = player->layered ? width * 2 / 3 : width;
        height = player->layered ? height * 2 / 3 : height;
    }
    if (!player->texture || player->width != width || player->height != height || player->pixel_format != SDL_PIXELFORMAT_ABGR8888) {
        if (player->texture) SDL_DestroyTexture(player->texture);
        player->texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, width, height);
        if (player->texture) SDL_SetTextureBlendMode(player->texture, SDL_BLENDMODE_NONE);
        player->width = width;
        player->height = height;
        player->pixel_format = SDL_PIXELFORMAT_ABGR8888;
    }
    if (!player->texture || (!player->layered && !gpu_video_draw(renderer, player->texture, drm, gst_sample_get_buffer(sample), player->transfer))) {
        char *format = gst_video_dma_drm_fourcc_to_string(drm->drm_fourcc, drm->drm_modifier);
        fprintf(stderr, "FOS_GPU_VIDEO_FAILED format=%s\n", format ? format : "?");
        g_free(format);
        gpu_video.ready = false;
        player->retry_copy = true;
        return false;
    }
    if (player->shown) gst_sample_unref(player->shown);
    player->shown = gst_sample_ref(sample);
    player->uncopied = true;
    return true;
}

/* A film in a layer of its own is only drawn for the remote display. */
static void player_picture(Player *player, SDL_Renderer *renderer) {
    GstVideoInfoDmaDrm drm;
    if (!player->layered || !player->shown || !player->texture || !gst_video_info_dma_drm_from_caps(&drm, gst_sample_get_caps(player->shown))) return;
    if (player->colours.transfer != GST_VIDEO_TRANSFER_UNKNOWN) drm.vinfo.colorimetry = player->colours;
    gpu_video_draw(renderer, player->texture, &drm, gst_sample_get_buffer(player->shown), player->transfer);
}

static bool player_copied(Player *player, SDL_Renderer *renderer, const GstCaps *caps, GstBuffer *buffer) {
    GstVideoInfo info;
    if (!gst_video_info_from_caps(&info, caps)) return false;
    GstVideoFormat format = GST_VIDEO_INFO_FORMAT(&info);
    if (format != GST_VIDEO_FORMAT_I420 && format != GST_VIDEO_FORMAT_NV12) return false;
    Uint32 pixel_format = format == GST_VIDEO_FORMAT_NV12 ? SDL_PIXELFORMAT_NV12 : SDL_PIXELFORMAT_IYUV;

    GstVideoFrame frame;
    if (!gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) return false;
    int width = GST_VIDEO_FRAME_WIDTH(&frame), height = GST_VIDEO_FRAME_HEIGHT(&frame);
    if (!player->texture || player->width != width || player->height != height || player->pixel_format != pixel_format) {
        if (player->texture) SDL_DestroyTexture(player->texture);
        player->texture = SDL_CreateTexture(renderer, pixel_format, SDL_TEXTUREACCESS_STREAMING, width, height);
        player->width = width;
        player->height = height;
        player->pixel_format = pixel_format;
    }
    int par_n = GST_VIDEO_INFO_PAR_N(&info), par_d = GST_VIDEO_INFO_PAR_D(&info);
    player->aspect = (double)width / height * (par_n > 0 && par_d > 0 ? (double)par_n / par_d : 1.0);
    bool ok = false;
    if (player->texture && format == GST_VIDEO_FORMAT_NV12) {
        ok = SDL_UpdateNVTexture(player->texture, NULL,
            GST_VIDEO_FRAME_PLANE_DATA(&frame, 0), GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0),
            GST_VIDEO_FRAME_PLANE_DATA(&frame, 1), GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 1)) == 0;
    } else if (player->texture) {
        ok = SDL_UpdateYUVTexture(player->texture, NULL,
            GST_VIDEO_FRAME_PLANE_DATA(&frame, 0), GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0),
            GST_VIDEO_FRAME_PLANE_DATA(&frame, 1), GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 1),
            GST_VIDEO_FRAME_PLANE_DATA(&frame, 2), GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 2)) == 0;
    }
    gst_video_frame_unmap(&frame);
    return ok;
}

static bool player_sample(Player *player, SDL_Renderer *renderer, GstSample *sample) {
    GstVideoInfoDmaDrm drm;
    GstCaps *caps = gst_sample_get_caps(sample);
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    if (!caps || !buffer) return false;
    if (player_match && !player->frames && !player->network) {
        int up = 0, down = 1;
        if (gst_structure_get_fraction(gst_caps_get_structure(caps, 0), "framerate", &up, &down) && up > 0 && down > 0 &&
            screen_match((double)up / down)) {
            player->hold_until = SDL_GetTicks64() + 1800;
            gst_element_set_state(player->pipeline, GST_STATE_PAUSED);
        }
    }
    Uint64 begin = SDL_GetPerformanceCounter();
    bool uncopied = gst_video_is_dma_drm_caps(caps);
    if (uncopied && !gst_video_info_dma_drm_from_caps(&drm, caps)) return false;
    if (uncopied && !player->frames && player->colours.transfer == GST_VIDEO_TRANSFER_UNKNOWN) {
        /* The decoder may have been found before it knew the film. */
        player->decoder[0] = '\0';
        player_refresh_decoder(player);
    }
    if (uncopied && player->colours.transfer != GST_VIDEO_TRANSFER_UNKNOWN) drm.vinfo.colorimetry = player->colours;
    bool ok = uncopied ?
        player_uncopied(player, renderer, &drm, sample) :
        player_copied(player, renderer, caps, buffer);
    player->upload_ms += (double)(SDL_GetPerformanceCounter() - begin) * 1000.0 / SDL_GetPerformanceFrequency();
    const GstSegment *segment = gst_sample_get_segment(sample);
    if (segment && segment->format == GST_FORMAT_TIME && GST_BUFFER_PTS_IS_VALID(buffer)) {
        GstClockTime moment = gst_segment_to_stream_time(segment, GST_FORMAT_TIME, GST_BUFFER_PTS(buffer));
        if (GST_CLOCK_TIME_IS_VALID(moment)) player->clock = player->base + (double)moment / GST_SECOND;
        /* Count the pictures that came too late to be shown. */
        double step = player->clock - player->last_moment;
        if (step > 0.004 && step < 1) {
            if (player->pace <= 0 || step < player->pace * 0.9) player->pace = step;
            else if (step < player->pace * 1.1) player->pace += (step - player->pace) * 0.05;
            else player->skipped += (int)(step / player->pace + 0.5) - 1;
        }
        player->last_moment = player->clock;
    }
    if (ok) ++player->frames;
    return ok;
}
#endif

#ifdef FOS_HAVE_GSTREAMER
/* Start again at another place, or in another way, and leave everything else as it is. */
static void player_again(Player *player, double from, bool smooth) {
    Player old = {.width = player->width, .height = player->height, .pixel_format = player->pixel_format, .aspect = player->aspect, .texture = player->texture,
                  .paused = player->paused, .volume = player->volume, .muted = player->muted, .silent = player->silent, .sound = player->sound, .text = player->text,
                  .max_width = player->max_width, .max_height = player->max_height, .software_only = player->software_only, .drm_fd = player->drm_fd,
                  .connector_id = player->connector_id, .sound_only = player->sound_only, .duration = player->duration, .tracks_known = player->tracks_known};
    char path[PATH_MAX], title[256];
    snprintf(path, sizeof(path), "%s", player->path);
    snprintf(title, sizeof(title), "%s", player->title);
    /* The last picture stays until there is a new one. */
    player->texture = NULL;
    player_feed_from = from;
    player_sound_only = old.sound_only;
    player_halves = smooth;
    player_start_mode(player, path, title, old.silent, old.max_width, old.max_height, old.software_only, old.drm_fd, old.connector_id);
    player_halves = player_sound_only = false;
    player_set_volume(player, old.volume, old.muted);
    if (!player->texture) {
        player->texture = old.texture;
        player->width = old.width;
        player->height = old.height;
        player->pixel_format = old.pixel_format;
        player->aspect = old.aspect;
    } else if (old.texture) SDL_DestroyTexture(old.texture);
    if (old.tracks_known) {
        player->sound_wanted = old.sound;
        player->text = old.text;
    }
    player->duration = old.duration;
    player->seeking = true;
    player->seek_at = SDL_GetTicks64();
    if (old.paused && !player->failed) {
        gst_element_set_state(player->pipeline, GST_STATE_PAUSED);
        player->paused = true;
    }
}

/* What the app says while it sends: where the stream begins, and why it ends. */
static bool player_feed_read(Player *player) {
    size_t used = strlen(player->feed_note);
    ssize_t count = player->feed.child > 0 && used + 1 < sizeof(player->feed_note) ? read(player->feed.notes, player->feed_note + used, sizeof(player->feed_note) - 1 - used) : 0;
    if (count <= 0) return false;
    player->feed_note[used + (size_t)count] = '\0';
    double from;
    if (sscanf(player->feed_note, "start %lf", &from) == 1 && strchr(player->feed_note, '\n')) player->base = from;
    return true;
}

static bool player_feed_broken(const Player *player) {
    return player->fed && (strstr(player->feed_note, "damaged") || strstr(player->feed_note, "protected"));
}
#endif

/* Sleep until the next picture is due, so that it is shown at once. Returns false when there is nothing to wait for. */
static bool player_wait(Player *player, int milliseconds) {
#ifdef FOS_HAVE_GSTREAMER
    if (!player->active || player->failed || player->feed_due || player->paused || player->direct || player->buffering || !player->sink || !player->frames) return false;
    if (player->arrived) return true;
    player->arrived = gst_app_sink_try_pull_sample(GST_APP_SINK(player->sink), (GstClockTime)milliseconds * GST_MSECOND);
    return player->arrived || !gst_app_sink_is_eos(GST_APP_SINK(player->sink));
#else
    (void)player;
    (void)milliseconds;
    return false;
#endif
}

#ifdef FOS_HAVE_GSTREAMER
/* Whether a chapter with this name is the opening of an episode. */
static bool player_opening_name(const char *name) {
    static const char *const names[] = {"intro", "introduction", "opening", "opening credits", "opening theme", "opening titles", "op", "title sequence", "titles",
                                        "main title", "main titles", "theme song", "jenerik", "vorspann", "片头", "片头曲"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) if (strcasecmp(name, names[i]) == 0) return true;
    return false;
}

static void player_chapters(Player *player, GList *entries, int depth) {
    for (; entries && depth < 4; entries = entries->next) {
        GstTocEntry *entry = entries->data;
        GstTagList *tags = gst_toc_entry_get_tags(entry);
        gint64 from = 0, to = 0;
        gchar *name = NULL;
        if (tags && gst_tag_list_get_string(tags, GST_TAG_TITLE, &name) && name && player_opening_name(g_strstrip(name)) &&
            gst_toc_entry_get_start_stop_times(entry, &from, &to) && to - from >= 10 * GST_SECOND && to - from <= 180 * GST_SECOND) {
            player->opening_from = (double)from / GST_SECOND;
            player->opening_to = (double)to / GST_SECOND;
        }
        g_free(name);
        player_chapters(player, gst_toc_entry_get_sub_entries(entry), depth + 1);
    }
}

/* Keep a text that came with the stream. True when it is a new one. */
static bool player_tag(const GstTagList *tags, const char *name, char *output, size_t size) {
    gchar *value = NULL;
    char text[256];
    if (!gst_tag_list_get_string(tags, name, &value) || !value) return false;
    snprintf(text, sizeof(text), "%s", value);
    g_free(value);
    text_trim(text);
    text_plain(text);
    if (strncmp(text, output, size - 1) == 0) return false;
    snprintf(output, size, "%s", text);
    text_trim(output);
    return true;
}
#endif

#ifdef FOS_HAVE_GSTREAMER
/* Whether a small picture consists of two halves. Large ones are left alone, because that is too much work. */
static bool player_in_halves(GstSample *sample) {
    GstVideoInfo info;
    const GstCaps *caps = gst_sample_get_caps(sample);
    if (!caps || gst_video_is_dma_drm_caps(caps) || !gst_video_info_from_caps(&info, caps) || GST_VIDEO_INFO_HEIGHT(&info) > 576 || !GST_VIDEO_INFO_IS_INTERLACED(&info)) return false;
    GstElementFactory *factory = gst_element_factory_find("deinterlace");
    if (factory) gst_object_unref(factory);
    return factory != NULL;
}
#endif

static bool player_poll(Player *player, SDL_Renderer *renderer) {
    if (!player->active || player->failed) return false;
#ifdef FOS_HAVE_GSTREAMER
    if (player->feed_due && SDL_GetTicks64() >= player->feed_due) {
        player_again(player, player->feed_target, player->smooth);
        return true;
    }
    if (player->fed) player_feed_read(player);
    bool changed = false, retry_copy = player->retry_copy, retry_software = false, retry_display = false, retry_plain = false;
    GstMessage *message;
    for (int i = 0; i < 32 && player->bus && (message = gst_bus_pop(player->bus)); ++i) {
        switch (GST_MESSAGE_TYPE(message)) {
            case GST_MESSAGE_ERROR: {
                GError *error = NULL;
                gchar *details = NULL;
                gst_message_parse_error(message, &error, &details);
                if (player_feed_broken(player)) {
                    player_error(player, T("Disk okunamadı."));
                    changed = true;
                    g_clear_error(&error);
                    g_free(details);
                    break;
                }
                player_refresh_decoder(player);
                retry_display = player->direct && player->frames == 0;
                if (player->surround && GST_IS_ELEMENT(GST_MESSAGE_SRC(message)) && player_sound_element(GST_ELEMENT(GST_MESSAGE_SRC(message)))) {
                    fprintf(stderr, "FOS_SURROUND_FAILED %s\n", error ? error->message : "");
                    retry_plain = changed = true;
                    g_clear_error(&error);
                    g_free(details);
                    break;
                }
                /* A server that does not answer is no reason to change the decoder. */
                bool unreachable = player->network && error && error->domain == GST_RESOURCE_ERROR && !player->decoder[0];
                retry_display = retry_display && !unreachable;
                retry_software = !retry_display && !unreachable && !player->software_only && player->hardware_candidates && player->frames == 0;
                /* The decoder may work when its pictures are copied. */
                if (retry_software && player->offered) {
                    retry_software = false;
                    retry_copy = true;
                }
                if (retry_display || retry_software || retry_copy)
                    fprintf(stderr, "FOS_VIDEO_FALLBACK %s\n", error ? error->message : "decoder error");
                else
                    player_error(player, error ? error->message : T("Medya oynatma hatası."));
                g_clear_error(&error);
                g_free(details);
                changed = true;
                break;
            }
            case GST_MESSAGE_BUFFERING: {
                gint percent = 100;
                gst_message_parse_buffering(message, &percent);
                if (!player->network || player->live || player->paused) break;
                if (percent < 100 && !player->buffering) gst_element_set_state(player->pipeline, GST_STATE_PAUSED);
                if (percent == 100 && player->buffering) gst_element_set_state(player->pipeline, GST_STATE_PLAYING);
                changed = changed || player->buffering != (percent < 100);
                player->buffering = percent < 100;
                break;
            }
            case GST_MESSAGE_TAG: {
                GstTagList *tags = NULL;
                gst_message_parse_tag(message, &tags);
                changed = player_tag(tags, GST_TAG_TITLE, player->song, sizeof(player->song)) || changed;
                changed = player_tag(tags, GST_TAG_ARTIST, player->artist, sizeof(player->artist)) || changed;
                gst_tag_list_unref(tags);
                break;
            }
            case GST_MESSAGE_TOC: {
                GstToc *toc = NULL;
                gst_message_parse_toc(message, &toc, NULL);
                if (toc) {
                    player_chapters(player, gst_toc_get_entries(toc), 0);
                    gst_toc_unref(toc);
                }
                break;
            }
            case GST_MESSAGE_CLOCK_LOST:
                if (player->paused || player->buffering) break;
                gst_element_set_state(player->pipeline, GST_STATE_PAUSED);
                gst_element_set_state(player->pipeline, GST_STATE_PLAYING);
                break;
            case GST_MESSAGE_LATENCY:
                gst_bin_recalculate_latency(GST_BIN(player->pipeline));
                break;
            case GST_MESSAGE_EOS:
                if (player->feed_due) break;
                if (player_feed_broken(player)) {
                    player_error(player, T("Diskin bu bölümü okunamadı."));
                    changed = true;
                    break;
                }
                player->finished = true;
                player->paused = true;
                if (player->duration > 0) player->position = player->duration;
                changed = true;
                break;
            default:
                break;
        }
        gst_message_unref(message);
        if (retry_software || retry_display || retry_copy || retry_plain) break;
    }
    if (retry_plain) {
        player_start_plain(player, player->software_only);
        return true;
    }
    if (retry_software || retry_display || retry_copy) {
        char path[PATH_MAX], title[256];
        snprintf(path, sizeof(path), "%s", player->path);
        snprintf(title, sizeof(title), "%s", player->title);
        bool silent = player->silent;
        int max_width = player->max_width > 1920 ? 1920 : player->max_width;
        int max_height = player->max_height > 1080 ? 1080 : player->max_height;
        bool software = player->software_only || retry_software;
        int volume = player->volume;
        bool muted = player->muted;
        player_feed_from = player->base;
        player_plain = retry_copy;
        player_start_mode(player, path, title, silent, max_width, max_height, software, -1, -1);
        player_plain = false;
        player_set_volume(player, volume, muted);
        return true;
    }

    if (player->hold_until && SDL_GetTicks64() >= player->hold_until) {
        player->hold_until = 0;
        if (!player->paused && !player->buffering) gst_element_set_state(player->pipeline, GST_STATE_PLAYING);
    }
    if (!player->failed && player->sink && !player->direct && !player->feed_due) {
        GstSample *sample = player->arrived ? player->arrived : player->paused && player->seeking ?
            gst_app_sink_try_pull_preroll(GST_APP_SINK(player->sink), 0) :
            gst_app_sink_try_pull_sample(GST_APP_SINK(player->sink), 0);
        player->arrived = NULL;
        if (sample) {
            if (!player->decoder[0]) player_refresh_decoder(player);
            if (!player->frames && !player->smooth && !player->network && player_in_halves(sample)) {
                gst_sample_unref(sample);
                player_again(player, player->position, true);
                return true;
            }
            bool first = !player->frames || player->seeking, drawn = player_sample(player, renderer, sample);
            /* The interface stays as it is while a film runs in its own layer. */
            changed = changed || (drawn && (first || !player->layered));
            player->seeking = false;
            gst_sample_unref(sample);
        }
    }
    if (!player->network && !player->failed) {
        if (!player->tracks_known && player->frames > 0) {
            player_tracks_read(player);
            changed = true;
        }
    }
    Uint64 now = SDL_GetTicks64();
    if (player->pipeline && !player->failed && now - player->last_query >= 250) {
        gint64 value;
        if (!player->decoder[0]) player_refresh_decoder(player);
        if (player->direct) {
            GstStructure *stats = NULL;
            g_object_get(player->sink, "stats", &stats, NULL);
            if (stats) {
                guint64 rendered = 0;
                if (gst_structure_get_uint64(stats, "rendered", &rendered)) player->frames = (int)rendered;
                gst_structure_free(stats);
            }
        }
        if (player->network && !player->has_video) {
            gint pictures = 0;
            g_object_get(player->pipeline, "n-video", &pictures, NULL);
            player->has_video = pictures > 0;
        }
        double previous_position = player->position, previous_duration = player->duration;
        /* Until the picture of the new place is there the pipeline may still tell the old one. */
        bool arriving = player->seeking && player->frames > 0 && !player->direct && now - player->seek_at < 1500;
        if (!arriving && !player->feed_due && gst_element_query_position(player->pipeline, GST_FORMAT_TIME, &value) && value >= 0)
            player->position = player->base + (double)value / GST_SECOND;
        if (player->direct) player->clock = player->position;
        if (!player->fed && gst_element_query_duration(player->pipeline, GST_FORMAT_TIME, &value) && value >= 0)
            player->duration = (double)value / GST_SECOND;
        player->last_query = now;
        player->ticked = previous_position != player->position || previous_duration != player->duration;
    }
    return changed;
#else
    (void)renderer;
    return false;
#endif
}

#endif
