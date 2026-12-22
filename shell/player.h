#ifndef FOS_PLAYER_H
#define FOS_PLAYER_H

#include <SDL.h>
#include <stdbool.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>

#ifdef FOS_HAVE_GSTREAMER
#include <gst/gst.h>
#include <gst/app/gstappsink.h>
#include <gst/video/video.h>
#include <gst/video/videooverlay.h>
#endif

typedef struct {
    bool active;
    bool paused;
    bool finished;
    bool failed;
    bool silent;
    bool seeking;
    bool software_only;
    bool hardware_candidates;
    bool hardware_decoder;
    bool direct;
    int drm_fd;
    int connector_id;
    char decoder[96];
    char path[PATH_MAX];
    char title[256];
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
    int volume;
    bool muted;
    Uint64 last_query;
#ifdef FOS_HAVE_GSTREAMER
    GstElement *pipeline;
    GstElement *sink;
    GstBus *bus;
#endif
} Player;

/* ALSA device chosen in the settings. Empty means the television. */
static char player_audio_device[96];

static void player_stop(Player *player) {
#ifdef FOS_HAVE_GSTREAMER
    if (player->pipeline) gst_element_set_state(player->pipeline, GST_STATE_NULL);
    if (player->bus) gst_object_unref(player->bus);
    if (player->sink) gst_object_unref(player->sink);
    if (player->pipeline) gst_object_unref(player->pipeline);
#endif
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
    snprintf(player->error, sizeof(player->error), "%.255s", error ? error : "Oynatma hatası.");
}
#endif

static bool player_start_mode(Player *player, const char *path, const char *title, bool silent,
                              int max_width, int max_height, bool software_only, int drm_fd, int connector_id) {
    player_stop(player);
    player->active = true;
    player->volume = 100;
    player->silent = silent;
    player->software_only = software_only;
    player->drm_fd = drm_fd;
    player->connector_id = connector_id;
    player->max_width = max_width > 0 ? max_width : 1920;
    player->max_height = max_height > 0 ? max_height : 1080;
    snprintf(player->title, sizeof(player->title), "%.255s", title);
    if (snprintf(player->path, sizeof(player->path), "%s", path) >= (int)sizeof(player->path)) {
        player->failed = true;
        snprintf(player->error, sizeof(player->error), "Dosya yolu çok uzun.");
        return false;
    }
#ifdef FOS_HAVE_GSTREAMER
    static bool initialized = false;
    if (!initialized) {
        player_registry();
        GError *error = NULL;
        if (!gst_init_check(NULL, NULL, &error)) {
            player_error(player, error ? error->message : "GStreamer başlatılamadı.");
            g_clear_error(&error);
            return false;
        }
        initialized = true;
    }
    player->hardware_candidates = player_decoder_policy(software_only);

    GError *uri_error = NULL;
    char *uri = gst_filename_to_uri(path, &uri_error);
    if (!uri) {
        player_error(player, uri_error ? uri_error->message : "Dosya yolu açılamadı.");
        g_clear_error(&uri_error);
        return false;
    }
    player->pipeline = gst_element_factory_make("playbin", NULL);
    player->sink = drm_fd >= 0 ? gst_element_factory_make("kmssink", NULL) : NULL;
    player->direct = player->sink != NULL;
    if (!player->sink) player->sink = gst_element_factory_make("appsink", NULL);
    if (!player->pipeline || !player->sink) {
        player_error(player, "Gerekli GStreamer oynatma eklentileri yüklü değil.");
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
        char cap_string[192];
        snprintf(cap_string, sizeof(cap_string), "video/x-raw,format=(string){NV12,I420},width=(int)[1,%d],height=(int)[1,%d]",
                 player->max_width, player->max_height);
        GstCaps *caps = gst_caps_from_string(cap_string);
        gst_app_sink_set_caps(GST_APP_SINK(player->sink), caps);
        gst_caps_unref(caps);
        gst_app_sink_set_max_buffers(GST_APP_SINK(player->sink), 2);
        gst_app_sink_set_drop(GST_APP_SINK(player->sink), TRUE);
        g_object_set(player->sink, "sync", TRUE, "enable-last-sample", FALSE, NULL);
    }
    g_object_set(player->pipeline, "uri", uri, "video-sink", player->sink, NULL);
    g_free(uri);

    // A virtual display transports video only. A physical TV uses the system audio sink.
    const char *audio_device = player_audio_device[0] ? player_audio_device : getenv("FOS_ALSA_DEVICE");
    if (silent || (audio_device && *audio_device)) {
        GstElement *audio = gst_element_factory_make(silent ? "fakesink" : "alsasink", NULL);
        if (!audio) {
            player_error(player, "Ses çıkışı eklentisi yüklü değil.");
            return false;
        }
        gst_object_ref_sink(audio);
        g_object_set(audio, "sync", TRUE, NULL);
        if (!silent) {
            g_object_set(audio, "device", audio_device, NULL);
            fprintf(stderr, "FOS_AUDIO_SINK device=%s\n", audio_device);
        }
        g_object_set(player->pipeline, "audio-sink", audio, NULL);
        gst_object_unref(audio);
    }
    player->bus = gst_element_get_bus(player->pipeline);
    if (gst_element_set_state(player->pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        if (player->direct) {
            fprintf(stderr, "FOS_VIDEO_FALLBACK kmssink state change failed\n");
            return player_start_mode(player, path, title, silent, max_width > 1920 ? 1920 : max_width,
                                     max_height > 1080 ? 1080 : max_height, software_only, -1, -1);
        }
        player_error(player, "Oynatma başlatılamadı.");
        return false;
    }
    return true;
#else
    (void)path;
    player->failed = true;
    snprintf(player->error, sizeof(player->error), "Medya motoru bu derlemeye henüz eklenmedi.");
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

static bool player_toggle(Player *player) {
#ifdef FOS_HAVE_GSTREAMER
    if (!player->pipeline || player->failed) return false;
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

static bool player_seek(Player *player, int seconds) {
#ifdef FOS_HAVE_GSTREAMER
    if (!player->pipeline || player->failed) return false;
    double target = player->position + seconds;
    if (target < 0) target = 0;
    if (player->duration > 0 && target >= player->duration) target = player->duration - 0.05;
    if (target < 0) target = 0;
    if (!gst_element_seek_simple(player->pipeline, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT,
                                 (gint64)(target * GST_SECOND))) return false;
    player->position = target;
    player->seeking = true;
    player->finished = false;
    return true;
#else
    (void)player;
    (void)seconds;
    return false;
#endif
}

#ifdef FOS_HAVE_GSTREAMER
static bool player_sample(Player *player, SDL_Renderer *renderer, GstSample *sample) {
    GstVideoInfo info;
    GstCaps *caps = gst_sample_get_caps(sample);
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    if (!caps || !buffer || !gst_video_info_from_caps(&info, caps)) return false;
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
    if (ok) ++player->frames;
    return ok;
}
#endif

static bool player_poll(Player *player, SDL_Renderer *renderer) {
    if (!player->active || player->failed) return false;
#ifdef FOS_HAVE_GSTREAMER
    bool changed = false, retry_software = false, retry_display = false;
    GstMessage *message;
    for (int i = 0; i < 32 && player->bus && (message = gst_bus_pop(player->bus)); ++i) {
        switch (GST_MESSAGE_TYPE(message)) {
            case GST_MESSAGE_ERROR: {
                GError *error = NULL;
                gchar *details = NULL;
                gst_message_parse_error(message, &error, &details);
                player_refresh_decoder(player);
                retry_display = player->direct && player->frames == 0;
                retry_software = !retry_display && !player->software_only && player->hardware_candidates && player->frames == 0;
                if (retry_display || retry_software)
                    fprintf(stderr, "FOS_VIDEO_FALLBACK %s\n", error ? error->message : "decoder error");
                else
                    player_error(player, error ? error->message : "Medya oynatma hatası.");
                g_clear_error(&error);
                g_free(details);
                changed = true;
                break;
            }
            case GST_MESSAGE_EOS:
                player->finished = true;
                player->paused = true;
                if (player->duration > 0) player->position = player->duration;
                changed = true;
                break;
            default:
                break;
        }
        gst_message_unref(message);
        if (retry_software || retry_display) break;
    }
    if (retry_software || retry_display) {
        char path[PATH_MAX], title[256];
        snprintf(path, sizeof(path), "%s", player->path);
        snprintf(title, sizeof(title), "%s", player->title);
        bool silent = player->silent;
        int max_width = player->max_width > 1920 ? 1920 : player->max_width;
        int max_height = player->max_height > 1080 ? 1080 : player->max_height;
        bool software = player->software_only || retry_software;
        int volume = player->volume;
        bool muted = player->muted;
        player_start_mode(player, path, title, silent, max_width, max_height, software, -1, -1);
        player_set_volume(player, volume, muted);
        return true;
    }

    if (!player->failed && player->sink && !player->direct) {
        GstSample *sample = player->paused && player->seeking ?
            gst_app_sink_try_pull_preroll(GST_APP_SINK(player->sink), 0) :
            gst_app_sink_try_pull_sample(GST_APP_SINK(player->sink), 0);
        if (sample) {
            if (!player->decoder[0]) player_refresh_decoder(player);
            changed = player_sample(player, renderer, sample) || changed;
            player->seeking = false;
            gst_sample_unref(sample);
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
        double previous_position = player->position, previous_duration = player->duration;
        if (gst_element_query_position(player->pipeline, GST_FORMAT_TIME, &value) && value >= 0)
            player->position = (double)value / GST_SECOND;
        if (gst_element_query_duration(player->pipeline, GST_FORMAT_TIME, &value) && value >= 0)
            player->duration = (double)value / GST_SECOND;
        player->last_query = now;
        changed = changed || previous_position != player->position || previous_duration != player->duration;
    }
    return changed;
#else
    (void)renderer;
    return false;
#endif
}

#endif
