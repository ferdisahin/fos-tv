#ifndef FOS_SCREEN_VIDEO_H
#define FOS_SCREEN_VIDEO_H

/*
 * 4K pictures go straight from the decoder to the display, which makes them smaller while it shows them.
 * The graphics chip is too slow for that: 45 ms for a picture with 10 bits, while a film has 41 ms.
 * The display then has three layers: a black menu, the film, and the interface above it.
 */

#include "gpu_video.h"

#ifdef FOS_HAVE_GSTREAMER
#include <SDL_syswm.h>
#include <fcntl.h>
#include <math.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

typedef struct {
    uint32_t handle;
    uint32_t frame;
    uint32_t pitch;
    int fd;
} ScreenBuffer;

#define SCREEN_BUFFERS 3 /* On the screen, on its way, and free to draw. */
#define LAYER_SAME -2
#define LAYER_NONE -1

typedef struct {
    bool ready;
    bool shown;
    bool hdr10;     /* The TV can show HDR10. */
    int transfer;   /* What the TV is set to. */
    int fd;         /* Belongs to SDL. Only this one may change the display. */
    int own;        /* For buffers, so that nothing of SDL is released by accident. */
    uint32_t crtc;
    uint32_t connector;
    uint32_t planes[2];
    uint32_t frame;
    int width;
    int height;
    uint32_t properties[2][10];
    ScreenBuffer buffers[SCREEN_BUFFERS];
    int layer_wanted;  /* A buffer, or one of the two below. */
    int layer_busy;
    int layer_visible;
    uint32_t metadata;
    drmModeModeInfo usual; /* The mode of the menus. */
    bool margins;          /* The driver can leave the edge of the TV free. */
    bool matched;          /* The TV runs at the pace of a film. */
    /* Showing a picture waits for the TV, up to 42 ms at 24 Hz, so a thread does it. */
    SDL_Thread *thread;
    SDL_mutex *lock;
    SDL_cond *changed;
    GstSample *waiting[2];
    GstSample *visible;
    GstVideoColorimetry colours;
    double aspect;
    int film_transfer;
    int missed;
    bool busy;
    bool stopping;
} ScreenVideo;

static ScreenVideo screen_video = {.fd = -1, .own = -1};

static bool screen_property(uint32_t object, uint32_t type, const char *name, const char *choice, uint64_t value) {
    ScreenVideo *screen = &screen_video;
    drmModeObjectProperties *all = drmModeObjectGetProperties(screen->fd, object, type);
    bool ok = false;
    for (uint32_t i = 0; all && i < all->count_props; ++i) {
        drmModePropertyRes *property = drmModeGetProperty(screen->fd, all->props[i]);
        if (property && strcmp(property->name, name) == 0) {
            bool known = !choice;
            for (int k = 0; choice && k < property->count_enums; ++k)
                if (strcmp(property->enums[k].name, choice) == 0) {
                    value = property->enums[k].value;
                    known = true;
                }
            ok = known && (all->prop_values[i] == value || drmModeObjectSetProperty(screen->fd, object, type, property->prop_id, value) == 0);
        }
        drmModeFreeProperty(property);
    }
    drmModeFreeObjectProperties(all);
    return ok;
}

/* Whether the TV announces HDR10 in its description. */
static bool screen_edid_hdr10(const uint8_t *edid, size_t size) {
    for (size_t block = 128; block + 128 <= size; block += 128) {
        const uint8_t *data = edid + block;
        if (data[0] != 2 || data[2] > 127) continue;
        for (int i = 4; i < data[2];) {
            int length = data[i] & 31;
            if (i + length >= data[2]) break;
            if (data[i] >> 5 == 7 && length >= 2 && data[i + 1] == 6) return data[i + 2] & 4;
            i += length + 1;
        }
    }
    return false;
}

static bool screen_tv_hdr10(void) {
    ScreenVideo *screen = &screen_video;
    drmModeObjectProperties *all = drmModeObjectGetProperties(screen->fd, screen->connector, DRM_MODE_OBJECT_CONNECTOR);
    bool found = false;
    for (uint32_t i = 0; all && i < all->count_props; ++i) {
        drmModePropertyRes *property = drmModeGetProperty(screen->fd, all->props[i]);
        if (property && strcmp(property->name, "EDID") == 0 && all->prop_values[i]) {
            drmModePropertyBlobRes *blob = drmModeGetPropertyBlob(screen->fd, (uint32_t)all->prop_values[i]);
            found = blob && screen_edid_hdr10(blob->data, blob->length);
            drmModeFreePropertyBlob(blob);
        }
        drmModeFreeProperty(property);
    }
    drmModeFreeObjectProperties(all);
    return found;
}

/* Switch the TV between its normal and its HDR10 mode. */
static bool screen_mode(int transfer) {
    ScreenVideo *screen = &screen_video;
    uint32_t metadata = 0;
    if (transfer == screen->transfer) return true;
    if (transfer) {
        struct hdr_output_metadata data = {0};
        struct hdr_metadata_infoframe *frame = &data.hdmi_metadata_type1;
        frame->eotf = 2;
        frame->display_primaries[0].x = 35400;
        frame->display_primaries[0].y = 14600;
        frame->display_primaries[1].x = 8500;
        frame->display_primaries[1].y = 39850;
        frame->display_primaries[2].x = 6550;
        frame->display_primaries[2].y = 2300;
        frame->white_point.x = 15635;
        frame->white_point.y = 16450;
        frame->max_display_mastering_luminance = 1000;
        frame->min_display_mastering_luminance = 50;
        if (drmModeCreatePropertyBlob(screen->fd, &data, sizeof(data), &metadata) != 0) return false;
    }
    screen_property(screen->connector, DRM_MODE_OBJECT_CONNECTOR, "max bpc", NULL, transfer ? 10 : 8);
    screen_property(screen->connector, DRM_MODE_OBJECT_CONNECTOR, "Colorspace", transfer ? "BT2020_RGB" : "Default", 0);
    bool ok = screen_property(screen->connector, DRM_MODE_OBJECT_CONNECTOR, "HDR_OUTPUT_METADATA", NULL, metadata);
    if (screen->metadata) drmModeDestroyPropertyBlob(screen->fd, screen->metadata);
    screen->metadata = metadata;
    screen->transfer = ok ? transfer : 0;
    fprintf(stderr, "FOS_SCREEN_HDR mode=%s ok=%s\n", transfer ? "hdr10" : "normal", ok ? "yes" : "no");
    return ok;
}

static bool screen_planes_read(void) {
    static const char *names[] = {"FB_ID", "CRTC_ID", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H", "SRC_X", "SRC_Y", "SRC_W", "SRC_H"};
    ScreenVideo *screen = &screen_video;
    int found = 0;
    for (int plane = 0; plane < 2; ++plane) {
        drmModeObjectProperties *all = drmModeObjectGetProperties(screen->fd, screen->planes[plane], DRM_MODE_OBJECT_PLANE);
        for (uint32_t i = 0; all && i < all->count_props; ++i) {
            drmModePropertyRes *property = drmModeGetProperty(screen->fd, all->props[i]);
            for (int k = 0; property && k < 10; ++k)
                if (strcmp(property->name, names[k]) == 0) {
                    screen->properties[plane][k] = property->prop_id;
                    ++found;
                }
            drmModeFreeProperty(property);
        }
        drmModeFreeObjectProperties(all);
    }
    return found == 20;
}

static void screen_plane(drmModeAtomicReq *request, int plane, uint32_t frame, SDL_Rect area, uint32_t w, uint32_t h) {
    ScreenVideo *screen = &screen_video;
    const uint64_t values[] = {frame, frame ? screen->crtc : 0, (uint64_t)area.x, (uint64_t)area.y, (uint64_t)area.w, (uint64_t)area.h, 0, 0, (uint64_t)w << 16, (uint64_t)h << 16};
    for (int i = 0; i < 10; ++i) drmModeAtomicAddProperty(request, screen->planes[plane], screen->properties[plane][i], values[i]);
}

/* Change the film and the interface above it in one step. Both would else wait for the TV. */
static bool screen_commit(uint32_t frame, SDL_Rect area, uint32_t w, uint32_t h, int layer) {
    ScreenVideo *screen = &screen_video;
    drmModeAtomicReq *request = drmModeAtomicAlloc();
    if (!request) return false;
    if (frame) screen_plane(request, 0, frame, area, w, h);
    if (layer != LAYER_SAME)
        screen_plane(request, 1, layer >= 0 ? screen->buffers[layer].frame : 0, layer >= 0 ? (SDL_Rect){0, 0, screen->width, screen->height} : (SDL_Rect){0, 0, 0, 0},
                     layer >= 0 ? (uint32_t)screen->width : 0, layer >= 0 ? (uint32_t)screen->height : 0);
    bool ok = drmModeAtomicCommit(screen->fd, request, 0, NULL) == 0;
    int problem = errno;
    drmModeAtomicFree(request);
    errno = problem;
    return ok;
}

static bool screen_connected(void) {
    if (!screen_video.ready) return true;
    drmModeConnector *connector = drmModeGetConnectorCurrent(screen_video.fd, screen_video.connector);
    bool connected = !connector || connector->connection != DRM_MODE_DISCONNECTED;
    drmModeFreeConnector(connector);
    return connected;
}

/* Leave the edge free on TVs that cut it off, in percent on each side. The display hardware scales every layer. */
static bool screen_margin(int percent) {
    ScreenVideo *screen = &screen_video;
    if (!screen->ready) return false;
    static const char *const names[] = {"left margin", "right margin", "top margin", "bottom margin"};
    bool ok = true;
    for (int i = 0; i < 4; ++i) {
        int size = (i < 2 ? screen->width : screen->height) * percent / 100;
        ok = screen_property(screen->connector, DRM_MODE_OBJECT_CONNECTOR, names[i], NULL, (uint64_t)(size > 100 ? 100 : size)) && ok;
    }
    return ok;
}

static bool screen_has_property(uint32_t object, uint32_t type, const char *name) {
    drmModeObjectProperties *all = drmModeObjectGetProperties(screen_video.fd, object, type);
    bool found = false;
    for (uint32_t i = 0; all && i < all->count_props && !found; ++i) {
        drmModePropertyRes *property = drmModeGetProperty(screen_video.fd, all->props[i]);
        found = property && strcmp(property->name, name) == 0;
        drmModeFreeProperty(property);
    }
    drmModeFreeObjectProperties(all);
    return found;
}

static double screen_mode_rate(const drmModeModeInfo *mode) {
    return mode->htotal && mode->vtotal ? mode->clock * 1000.0 / ((double)mode->htotal * mode->vtotal) : 0;
}

/* How often the mode shows each picture, or 0 when the pictures would be uneven. */
static int screen_mode_fit(const drmModeModeInfo *mode, double pace) {
    double times = screen_mode_rate(mode) / pace;
    int whole = (int)(times + 0.5);
    return whole >= 1 && times > whole * 0.9995 && times < whole * 1.0005 ? whole : 0;
}

/* Run the TV at the pace of a film, or with 0 at its usual one. Returns true when the TV changes its mode, which takes a moment. */
static bool screen_match(double pace) {
    ScreenVideo *screen = &screen_video;
    if (!screen->ready || (pace <= 0 && !screen->matched)) return false;
    drmModeCrtc *now = drmModeGetCrtc(screen->fd, screen->crtc);
    if (now && now->mode_valid && !screen->matched) screen->usual = now->mode;
    drmModeConnector *connector = drmModeGetConnectorCurrent(screen->fd, screen->connector);
    const drmModeModeInfo *best = pace > 0 ? NULL : &screen->usual;
    for (int i = 0; pace > 0 && connector && i < connector->count_modes; ++i) {
        const drmModeModeInfo *mode = &connector->modes[i];
        if (mode->hdisplay != screen->width || mode->vdisplay != screen->height || mode->flags & (DRM_MODE_FLAG_INTERLACE | DRM_MODE_FLAG_DBLSCAN) ||
            screen_mode_rate(mode) > 60.5 || !screen_mode_fit(mode, pace)) continue;
        if (!best || screen_mode_rate(mode) > screen_mode_rate(best)) best = mode;
    }
    bool changed = false;
    if (now && best && now->mode_valid && fabs(screen_mode_rate(&now->mode) - screen_mode_rate(best)) > 0.005) {
        drmModeModeInfo mode = *best;
        changed = drmModeSetCrtc(screen->fd, screen->crtc, now->buffer_id, 0, 0, &screen->connector, 1, &mode) == 0;
        fprintf(stderr, "FOS_SCREEN_RATE film=%.3f tv=%.3f ok=%s\n", pace, screen_mode_rate(&mode), changed ? "yes" : strerror(errno));
        if (changed) screen->matched = pace > 0;
    }
    drmModeFreeConnector(connector);
    drmModeFreeCrtc(now);
    return changed;
}

static bool screen_buffer(ScreenBuffer *buffer) {
    ScreenVideo *screen = &screen_video;
    uint64_t size;
    uint32_t handles[4] = {0}, pitches[4] = {0}, offsets[4] = {0};
    buffer->fd = -1;
    if (drmModeCreateDumbBuffer(screen->own, (uint32_t)screen->width, (uint32_t)screen->height, 32, 0, &buffer->handle, &buffer->pitch, &size) != 0) return false;
    handles[0] = buffer->handle;
    pitches[0] = buffer->pitch;
    return drmPrimeHandleToFD(screen->own, buffer->handle, DRM_CLOEXEC | DRM_RDWR, &buffer->fd) == 0 &&
        drmModeAddFB2(screen->own, (uint32_t)screen->width, (uint32_t)screen->height, DRM_FORMAT_ABGR8888, handles, pitches, offsets, &buffer->frame, 0) == 0;
}

static int screen_thread(void *context);

static bool screen_video_open(SDL_Window *window) {
    ScreenVideo *screen = &screen_video;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    const char *off = getenv("FOS_SCREEN_VIDEO");
    if ((off && strcmp(off, "0") == 0) || !gpu_video.ready || !SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_KMSDRM) return false;
    screen->fd = info.info.kmsdrm.drm_fd;
    char path[64];
    snprintf(path, sizeof(path), "/dev/dri/card%d", info.info.kmsdrm.dev_index);
    screen->own = open(path, O_RDWR | O_CLOEXEC);
    screen->width = gpu_video.output_width;
    screen->height = gpu_video.output_height;
    drmModeRes *resources = drmModeGetResources(screen->fd);
    int index = -1;
    for (int i = 0; resources && i < resources->count_connectors && index < 0; ++i) {
        drmModeConnector *connector = drmModeGetConnectorCurrent(screen->fd, resources->connectors[i]);
        drmModeEncoder *encoder = connector && connector->encoder_id ? drmModeGetEncoder(screen->fd, connector->encoder_id) : NULL;
        for (int k = 0; encoder && encoder->crtc_id && k < resources->count_crtcs; ++k)
            if (resources->crtcs[k] == encoder->crtc_id) {
                index = k;
                screen->crtc = encoder->crtc_id;
                screen->connector = connector->connector_id;
            }
        drmModeFreeEncoder(encoder);
        drmModeFreeConnector(connector);
    }
    drmModeFreeResources(resources);
    int count = 0;
    drmModePlaneRes *planes = index >= 0 ? drmModeGetPlaneResources(screen->fd) : NULL; /* Without universal planes only layers that are free. */
    for (uint32_t i = 0; planes && i < planes->count_planes && count < 2; ++i) {
        drmModePlane *plane = drmModeGetPlane(screen->fd, planes->planes[i]);
        if (plane && plane->possible_crtcs >> index & 1 && !plane->crtc_id) screen->planes[count++] = plane->plane_id;
        drmModeFreePlane(plane);
    }
    drmModeFreePlaneResources(planes);
    screen->ready = screen->own >= 0 && count == 2 && drmSetClientCap(screen->fd, DRM_CLIENT_CAP_ATOMIC, 1) == 0 && screen_planes_read();
    for (int i = 0; i < SCREEN_BUFFERS; ++i) screen->ready = screen->ready && screen_buffer(&screen->buffers[i]);
    screen->layer_wanted = screen->layer_busy = LAYER_SAME;
    screen->layer_visible = LAYER_NONE;
    if (screen->ready) {
        screen->lock = SDL_CreateMutex();
        screen->changed = SDL_CreateCond();
        screen->thread = screen->lock && screen->changed ? SDL_CreateThread(screen_thread, "fos-screen", screen) : NULL;
        screen->ready = screen->thread != NULL;
    }
    if (screen->ready) {
        screen_property(screen->planes[0], DRM_MODE_OBJECT_PLANE, "zpos", NULL, 1);
        screen_property(screen->planes[1], DRM_MODE_OBJECT_PLANE, "zpos", NULL, 2);
        screen->margins = screen_has_property(screen->connector, DRM_MODE_OBJECT_CONNECTOR, "left margin");
        screen->hdr10 = screen_tv_hdr10();
        /* A shell that was stopped during a film may have left the TV in HDR mode. */
        screen->transfer = -1;
        screen_mode(0);
    }
    fprintf(stderr, "FOS_SCREEN_VIDEO ready=%s hdr10=%s\n", screen->ready ? "yes" : "no", screen->hdr10 ? "yes" : "no");
    return screen->ready;
}

static void screen_layer_want(int layer) {
    ScreenVideo *screen = &screen_video;
    SDL_LockMutex(screen->lock);
    screen->layer_wanted = layer;
    SDL_CondBroadcast(screen->changed);
    SDL_UnlockMutex(screen->lock);
}

static void screen_layer_hide(void) {
    ScreenVideo *screen = &screen_video;
    if (screen->ready && (screen->layer_visible >= 0 || screen->layer_busy >= 0 || screen->layer_wanted >= 0)) screen_layer_want(LAYER_NONE);
}

/* Drop what waits, and return when the thread touches nothing any more. */
static void screen_video_rest(void) {
    ScreenVideo *screen = &screen_video;
    if (!screen->thread) return;
    SDL_LockMutex(screen->lock);
    for (int i = 0; i < 2; ++i) {
        if (screen->waiting[i]) gst_sample_unref(screen->waiting[i]);
        screen->waiting[i] = NULL;
    }
    screen->layer_wanted = LAYER_SAME;
    while (screen->busy) SDL_CondWait(screen->changed, screen->lock);
    SDL_UnlockMutex(screen->lock);
}

static void screen_video_hide(void) {
    ScreenVideo *screen = &screen_video;
    if (!screen->ready) return;
    screen_video_rest();
    if (screen->layer_visible >= 0) drmModeSetPlane(screen->fd, screen->planes[1], 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    screen->layer_visible = LAYER_NONE;
    if (screen->shown) drmModeSetPlane(screen->fd, screen->planes[0], 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    if (screen->frame) drmModeRmFB(screen->own, screen->frame);
    if (screen->visible) gst_sample_unref(screen->visible);
    screen->visible = NULL;
    if (screen->missed) fprintf(stderr, "FOS_SCREEN_MISSED %d\n", screen->missed);
    screen->missed = 0;
    screen->frame = 0;
    screen->shown = false;
    screen_mode(0);
}

static void screen_video_close(void) {
    ScreenVideo *screen = &screen_video;
    screen_video_hide();
    screen_match(0);
    if (screen->thread) {
        SDL_LockMutex(screen->lock);
        screen->stopping = true;
        SDL_CondBroadcast(screen->changed);
        SDL_UnlockMutex(screen->lock);
        SDL_WaitThread(screen->thread, NULL);
    }
    if (screen->changed) SDL_DestroyCond(screen->changed);
    if (screen->lock) SDL_DestroyMutex(screen->lock);
    for (int i = 0; i < SCREEN_BUFFERS; ++i) {
        if (screen->buffers[i].frame) drmModeRmFB(screen->own, screen->buffers[i].frame);
        if (screen->buffers[i].handle && screen->buffers[i].fd >= 0) close(screen->buffers[i].fd);
        if (screen->buffers[i].handle) drmModeDestroyDumbBuffer(screen->own, screen->buffers[i].handle);
    }
    if (screen->own >= 0) close(screen->own);
    memset(screen, 0, sizeof(*screen));
    screen->fd = screen->own = -1;
}

/* Show a picture of the decoder. Returns when it is on the screen, so the one before is free again. */
static bool screen_video_show(const GstVideoInfoDmaDrm *drm, GstBuffer *buffer, double aspect, int transfer, int layer) {
    ScreenVideo *screen = &screen_video;
    const GstVideoInfo *info = &drm->vinfo;
    const GstVideoMeta *meta = gst_buffer_get_video_meta(buffer);
    uint32_t handles[4] = {0}, pitches[4] = {0}, offsets[4] = {0}, frame = 0;
    uint64_t modifiers[4] = {0};
    uint32_t w = (uint32_t)GST_VIDEO_INFO_WIDTH(info), h = (uint32_t)GST_VIDEO_INFO_HEIGHT(info);
    if (!screen->ready || !meta || meta->n_planes > 3 || (transfer && !screen->hdr10)) return false;
    bool ok = true;
    for (guint i = 0; ok && i < meta->n_planes; ++i) {
        guint at, length;
        gsize skip;
        GstMemory *memory = gst_buffer_find_memory(buffer, meta->offset[i], 1, &at, &length, &skip) ? gst_buffer_peek_memory(buffer, at) : NULL;
        ok = memory && gst_is_dmabuf_memory(memory) && drmPrimeFDToHandle(screen->own, gst_dmabuf_memory_get_fd(memory), &handles[i]) == 0;
        if (!ok) break;
        pitches[i] = (uint32_t)gpu_pitch(drm, meta, i);
        offsets[i] = (uint32_t)(memory->offset + skip);
        modifiers[i] = drm->drm_modifier;
    }
    ok = ok && drmModeAddFB2WithModifiers(screen->own, w, h, drm->drm_fourcc, handles, pitches, offsets, modifiers, &frame, DRM_MODE_FB_MODIFIERS) == 0;
    int problem = ok ? 0 : errno;
    /* The frame keeps the memory. */
    for (int i = 0; i < 4; ++i) {
        bool again = false;
        for (int k = 0; k < i; ++k) again = again || handles[k] == handles[i];
        if (handles[i] && !again) drmCloseBufferHandle(screen->own, handles[i]);
    }
    if (ok) {
        int width = screen->width, height = (int)(width / aspect + 0.5);
        if (height > screen->height) {
            height = screen->height;
            width = (int)(height * aspect + 0.5);
        }
        if (!screen->shown) {
            GstVideoColorMatrix matrix = info->colorimetry.matrix;
            screen_property(screen->planes[0], DRM_MODE_OBJECT_PLANE, "COLOR_ENCODING",
                            transfer || matrix == GST_VIDEO_COLOR_MATRIX_BT2020 ? "ITU-R BT.2020 YCbCr" : "ITU-R BT.709 YCbCr", 0);
            screen_property(screen->planes[0], DRM_MODE_OBJECT_PLANE, "COLOR_RANGE",
                            info->colorimetry.range == GST_VIDEO_COLOR_RANGE_0_255 ? "YCbCr full range" : "YCbCr limited range", 0);
            screen_mode(transfer);
        }
        ok = screen_commit(frame, (SDL_Rect){(screen->width - width) / 2, (screen->height - height) / 2, width, height}, w, h, layer);
        if (!ok) problem = errno;
    }
    if (!ok) {
        fprintf(stderr, "FOS_SCREEN_VIDEO_FAILED frame=%u %s\n", frame, strerror(problem));
        if (frame) drmModeRmFB(screen->own, frame);
        return false;
    }
    if (screen->frame) drmModeRmFB(screen->own, screen->frame);
    screen->frame = frame;
    screen->shown = true;
    return true;
}

static bool screen_sample_show(GstSample *sample, int layer) {
    ScreenVideo *screen = &screen_video;
    GstVideoInfoDmaDrm drm;
    if (!gst_video_info_dma_drm_from_caps(&drm, gst_sample_get_caps(sample))) return false;
    drm.vinfo.colorimetry = screen->colours;
    if (!screen_video_show(&drm, gst_sample_get_buffer(sample), screen->aspect, screen->film_transfer, layer)) return false;
    if (screen->visible) gst_sample_unref(screen->visible);
    screen->visible = gst_sample_ref(sample);
    return true;
}

static int screen_thread(void *context) {
    ScreenVideo *screen = context;
    SDL_LockMutex(screen->lock);
    while (!screen->stopping) {
        GstSample *sample = screen->waiting[0];
        int layer = screen->layer_wanted;
        if (!sample && layer == LAYER_SAME) {
            SDL_CondWait(screen->changed, screen->lock);
            continue;
        }
        screen->waiting[0] = screen->waiting[1];
        screen->waiting[1] = NULL;
        screen->layer_wanted = LAYER_SAME;
        screen->layer_busy = layer;
        screen->busy = true;
        SDL_UnlockMutex(screen->lock);
        bool ok = sample ? screen_sample_show(sample, layer) : screen_commit(0, (SDL_Rect){0, 0, 0, 0}, 0, 0, layer);
        if (sample) gst_sample_unref(sample);
        SDL_LockMutex(screen->lock);
        if (!ok) ++screen->missed;
        if (ok && layer != LAYER_SAME) screen->layer_visible = layer;
        screen->layer_busy = LAYER_SAME;
        screen->busy = false;
        SDL_CondBroadcast(screen->changed);
    }
    SDL_UnlockMutex(screen->lock);
    return 0;
}

/* The first picture is shown at once, to know whether the display takes this film. The others follow in the thread. */
static bool screen_video_push(GstSample *sample, const GstVideoInfoDmaDrm *drm, double aspect, int transfer) {
    ScreenVideo *screen = &screen_video;
    if (!screen->ready) return false;
    if (!screen->shown) {
        screen->colours = drm->vinfo.colorimetry;
        screen->aspect = aspect;
        screen->film_transfer = transfer;
        return screen_sample_show(sample, LAYER_SAME);
    }
    SDL_LockMutex(screen->lock);
    if (screen->waiting[1]) {
        gst_sample_unref(screen->waiting[0]);
        screen->waiting[0] = screen->waiting[1];
        screen->waiting[1] = NULL;
        ++screen->missed;
    }
    screen->waiting[screen->waiting[0] ? 1 : 0] = gst_sample_ref(sample);
    SDL_CondBroadcast(screen->changed);
    SDL_UnlockMutex(screen->lock);
    return true;
}

/* Show the interface, drawn into a texture of SDL, above the film. */
static bool screen_layer_show(SDL_Renderer *renderer, SDL_Texture *texture) {
    ScreenVideo *screen = &screen_video;
    if (!screen->ready) return false;
    int free = 0;
    SDL_LockMutex(screen->lock);
    if (screen->layer_wanted >= 0) screen->layer_wanted = LAYER_SAME;
    while (free < SCREEN_BUFFERS - 1 && (free == screen->layer_visible || free == screen->layer_busy)) ++free;
    SDL_UnlockMutex(screen->lock);
    const ScreenBuffer *buffer = &screen->buffers[free];
    if (!gpu_layer_draw(renderer, texture, buffer->fd, screen->width, screen->height, (int)buffer->pitch, screen->transfer > 0)) return false;
    screen_layer_want(free);
    return true;
}
#endif

#endif
