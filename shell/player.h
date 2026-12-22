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
#endif

typedef struct {
    bool active;
    bool paused;
    bool finished;
    bool failed;
    bool silent;
    bool seeking;
    char title[256];
    char error[256];
    SDL_Texture *texture;
    int width;
    int height;
    int frames;
    double position;
    double duration;
    Uint64 last_query;
#ifdef FOS_HAVE_GSTREAMER
    GstElement *pipeline;
    GstElement *sink;
    GstBus *bus;
#endif
} Player;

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

static void player_error(Player *player, const char *error) {
    player->failed = true;
    snprintf(player->error, sizeof(player->error), "%.255s", error ? error : "Oynatma hatası.");
}
#endif

static bool player_start(Player *player, const char *path, const char *title, bool silent) {
    player_stop(player);
    player->active = true;
    player->silent = silent;
    snprintf(player->title, sizeof(player->title), "%.255s", title);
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

    GError *uri_error = NULL;
    char *uri = gst_filename_to_uri(path, &uri_error);
    if (!uri) {
        player_error(player, uri_error ? uri_error->message : "Dosya yolu açılamadı.");
        g_clear_error(&uri_error);
        return false;
    }
    player->pipeline = gst_element_factory_make("playbin", NULL);
    player->sink = gst_element_factory_make("appsink", NULL);
    if (!player->pipeline || !player->sink) {
        player_error(player, "Gerekli GStreamer oynatma eklentileri yüklü değil.");
        g_free(uri);
        return false;
    }
    gst_object_ref_sink(player->pipeline);
    gst_object_ref_sink(player->sink);

    GstCaps *caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "I420", NULL);
    gst_app_sink_set_caps(GST_APP_SINK(player->sink), caps);
    gst_caps_unref(caps);
    gst_app_sink_set_max_buffers(GST_APP_SINK(player->sink), 2);
    gst_app_sink_set_drop(GST_APP_SINK(player->sink), TRUE);
    g_object_set(player->sink, "sync", TRUE, "enable-last-sample", FALSE, NULL);
    g_object_set(player->pipeline, "uri", uri, "video-sink", player->sink, NULL);
    g_free(uri);

    // A virtual display transports video only. A physical TV uses the system audio sink.
    if (silent) {
        GstElement *audio = gst_element_factory_make("fakesink", NULL);
        if (audio) {
            gst_object_ref_sink(audio);
            g_object_set(audio, "sync", TRUE, NULL);
            g_object_set(player->pipeline, "audio-sink", audio, NULL);
            gst_object_unref(audio);
        }
    }
    player->bus = gst_element_get_bus(player->pipeline);
    if (gst_element_set_state(player->pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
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
    if (!caps || !buffer || !gst_video_info_from_caps(&info, caps) || GST_VIDEO_INFO_FORMAT(&info) != GST_VIDEO_FORMAT_I420)
        return false;

    GstVideoFrame frame;
    if (!gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) return false;
    int width = GST_VIDEO_FRAME_WIDTH(&frame), height = GST_VIDEO_FRAME_HEIGHT(&frame);
    if (!player->texture || player->width != width || player->height != height) {
        if (player->texture) SDL_DestroyTexture(player->texture);
        player->texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, width, height);
        player->width = width;
        player->height = height;
    }
    bool ok = player->texture && SDL_UpdateYUVTexture(player->texture, NULL,
        GST_VIDEO_FRAME_PLANE_DATA(&frame, 0), GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0),
        GST_VIDEO_FRAME_PLANE_DATA(&frame, 1), GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 1),
        GST_VIDEO_FRAME_PLANE_DATA(&frame, 2), GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 2)) == 0;
    gst_video_frame_unmap(&frame);
    if (ok) ++player->frames;
    return ok;
}
#endif

static bool player_poll(Player *player, SDL_Renderer *renderer) {
    if (!player->active || player->failed) return false;
#ifdef FOS_HAVE_GSTREAMER
    bool changed = false;
    GstMessage *message;
    for (int i = 0; i < 32 && player->bus && (message = gst_bus_pop(player->bus)); ++i) {
        switch (GST_MESSAGE_TYPE(message)) {
            case GST_MESSAGE_ERROR: {
                GError *error = NULL;
                gchar *details = NULL;
                gst_message_parse_error(message, &error, &details);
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
    }

    if (!player->failed && player->sink) {
        GstSample *sample = player->paused && player->seeking ?
            gst_app_sink_try_pull_preroll(GST_APP_SINK(player->sink), 0) :
            gst_app_sink_try_pull_sample(GST_APP_SINK(player->sink), 0);
        if (sample) {
            changed = player_sample(player, renderer, sample) || changed;
            player->seeking = false;
            gst_sample_unref(sample);
        }
    }
    Uint64 now = SDL_GetTicks64();
    if (player->pipeline && !player->failed && now - player->last_query >= 250) {
        gint64 value;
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
