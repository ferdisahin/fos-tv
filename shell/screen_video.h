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

typedef struct {
    bool ready;
    bool shown;
    bool layered;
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
    ScreenBuffer buffers[2];
    int next;
    uint32_t metadata;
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
    screen->ready = screen->own >= 0 && count == 2 && screen_buffer(&screen->buffers[0]) && screen_buffer(&screen->buffers[1]);
    if (screen->ready) {
        screen_property(screen->planes[0], DRM_MODE_OBJECT_PLANE, "zpos", NULL, 1);
        screen_property(screen->planes[1], DRM_MODE_OBJECT_PLANE, "zpos", NULL, 2);
        screen->hdr10 = screen_tv_hdr10();
        /* A shell that was stopped during a film may have left the TV in HDR mode. */
        screen->transfer = -1;
        screen_mode(0);
    }
    fprintf(stderr, "FOS_SCREEN_VIDEO ready=%s hdr10=%s\n", screen->ready ? "yes" : "no", screen->hdr10 ? "yes" : "no");
    return screen->ready;
}

static void screen_layer_hide(void) {
    ScreenVideo *screen = &screen_video;
    if (screen->layered) drmModeSetPlane(screen->fd, screen->planes[1], 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    screen->layered = false;
}

static void screen_video_hide(void) {
    ScreenVideo *screen = &screen_video;
    if (!screen->ready) return;
    screen_layer_hide();
    if (screen->shown) drmModeSetPlane(screen->fd, screen->planes[0], 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    if (screen->frame) drmModeRmFB(screen->own, screen->frame);
    screen->frame = 0;
    screen->shown = false;
    screen_mode(0);
}

static void screen_video_close(void) {
    ScreenVideo *screen = &screen_video;
    screen_video_hide();
    for (int i = 0; i < 2; ++i) {
        if (screen->buffers[i].frame) drmModeRmFB(screen->own, screen->buffers[i].frame);
        if (screen->buffers[i].handle && screen->buffers[i].fd >= 0) close(screen->buffers[i].fd);
        if (screen->buffers[i].handle) drmModeDestroyDumbBuffer(screen->own, screen->buffers[i].handle);
    }
    if (screen->own >= 0) close(screen->own);
    memset(screen, 0, sizeof(*screen));
    screen->fd = screen->own = -1;
}

/* Show a picture of the decoder. Returns when it is on the screen, so the one before is free again. */
static bool screen_video_show(const GstVideoInfoDmaDrm *drm, GstBuffer *buffer, double aspect, int transfer) {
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
        ok = drmModeSetPlane(screen->fd, screen->planes[0], screen->crtc, frame, 0, (screen->width - width) / 2, (screen->height - height) / 2,
                             (uint32_t)width, (uint32_t)height, 0, 0, w << 16, h << 16) == 0;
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

/* Show the interface, drawn into a texture of SDL, above the film. */
static bool screen_layer_show(SDL_Renderer *renderer, SDL_Texture *texture) {
    ScreenVideo *screen = &screen_video;
    ScreenBuffer *buffer = &screen->buffers[screen->next];
    if (!screen->ready || !gpu_layer_draw(renderer, texture, buffer->fd, screen->width, screen->height, (int)buffer->pitch, screen->transfer > 0)) return false;
    if (drmModeSetPlane(screen->fd, screen->planes[1], screen->crtc, buffer->frame, 0, 0, 0, (uint32_t)screen->width, (uint32_t)screen->height, 0, 0,
                        (uint32_t)screen->width << 16, (uint32_t)screen->height << 16) != 0) {
        fprintf(stderr, "FOS_SCREEN_LAYER_FAILED %s\n", strerror(errno));
        return false;
    }
    screen->layered = true;
    screen->next = !screen->next;
    return true;
}
#endif

#endif
