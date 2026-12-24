#ifndef FOS_PICTURE_SUBTITLES_H
#define FOS_PICTURE_SUBTITLES_H

/*
 * Subtitles of Blu-ray discs (PGS). They are small pictures with a palette. A packet may use parts of the packets
 * before it, so the packets are kept as they are and only drawn for the language and moment that is shown.
 */

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PICTURE_PACKETS 512
#define PICTURE_BYTES (32u << 20)
#define PICTURE_PARTS 4
#define PICTURE_OBJECTS 64

typedef struct {
    const void *stream;
    double start;
    uint8_t *data;
    size_t size;
    unsigned order;
} PicturePacket;

typedef struct {
    PicturePacket packets[PICTURE_PACKETS];
    unsigned next;
    size_t bytes;
} PictureStore;

typedef struct {
    int canvas_width;
    int canvas_height;
    float stretch; /* How much wider than high a dot is, or 0. */
    int count;
    struct {
        SDL_Surface *surface;
        int x;
        int y;
    } parts[PICTURE_PARTS];
} PictureSubtitle;

static unsigned picture_u16(const uint8_t *at) {
    return (unsigned)at[0] << 8 | at[1];
}

/* The next part of a packet: its kind, and where its content is. */
static bool picture_segment(const uint8_t **at, const uint8_t *end, int *kind, const uint8_t **data, size_t *size) {
    if (end - *at < 3) return false;
    *kind = (*at)[0];
    *size = picture_u16(*at + 1);
    *data = *at + 3;
    if ((size_t)(end - *data) < *size) return false;
    *at = *data + *size;
    return true;
}

/* -1 without a composition, else whether it stands alone (bit 0) and shows something (bit 1). */
static int picture_kind(const PicturePacket *packet) {
    const uint8_t *at = packet->data, *end = at + packet->size, *data;
    size_t size;
    int kind;
    while (at && picture_segment(&at, end, &kind, &data, &size))
        if (kind == 0x16 && size >= 11) return (data[7] & 0xc0 ? 1 : 0) | (data[10] ? 2 : 0);
    return -1;
}

static void picture_drop(PictureStore *store, PicturePacket *packet) {
    store->bytes -= packet->size;
    free(packet->data);
    memset(packet, 0, sizeof(*packet));
}

static void picture_clear(PictureStore *store) {
    for (int i = 0; i < PICTURE_PACKETS; ++i) picture_drop(store, &store->packets[i]);
}

static void picture_add(PictureStore *store, const void *stream, double start, const uint8_t *data, size_t size) {
    if (!size || size > PICTURE_BYTES / 4) return;
    /* Some files send the parts one by one. They belong to the last packet. */
    if (data[0] != 0x16) {
        PicturePacket *last = NULL;
        for (int i = 0; i < PICTURE_PACKETS; ++i) {
            PicturePacket *packet = &store->packets[i];
            if (packet->data && packet->stream == stream && (!last || packet->order > last->order)) last = packet;
        }
        if (!last || last->size + size > PICTURE_BYTES / 4) return;
        uint8_t *grown = realloc(last->data, last->size + size);
        if (!grown) return;
        memcpy(grown + last->size, data, size);
        last->data = grown;
        last->size += size;
        store->bytes += size;
        return;
    }
    uint8_t *copy = malloc(size);
    if (!copy) return;
    memcpy(copy, data, size);
    PicturePacket *packet = &store->packets[store->next % PICTURE_PACKETS];
    picture_drop(store, packet);
    *packet = (PicturePacket){.stream = stream, .start = start, .data = copy, .size = size, .order = ++store->next};
    store->bytes += size;
    for (unsigned i = 0; store->bytes > PICTURE_BYTES && i < PICTURE_PACKETS - 1; ++i) picture_drop(store, &store->packets[(store->next + i) % PICTURE_PACKETS]);
}

/* The packet for a moment, or NULL when nothing is shown. */
static const PicturePacket *picture_at(const PictureStore *store, const void *stream, double moment) {
    const PicturePacket *found = NULL;
    for (int i = 0; i < PICTURE_PACKETS; ++i) {
        const PicturePacket *packet = &store->packets[i];
        if (packet->data && packet->stream == stream && packet->start <= moment &&
            (!found || packet->start > found->start || (packet->start == found->start && packet->order > found->order))) found = packet;
    }
    return found && moment - found->start < 60 && picture_kind(found) >= 2 ? found : NULL;
}

typedef struct {
    int id;
    int width;
    int height;
    uint8_t *data;
    size_t size;
} PictureObject;

typedef struct {
    PictureObject objects[PICTURE_OBJECTS];
    int count;
    uint32_t palettes[8][256];
    const uint8_t *composition;
    size_t composition_size;
} PictureState;

static uint32_t picture_colour(const uint8_t *entry, bool large) {
    float y = 1.164f * ((float)entry[1] - 16), cr = (float)entry[2] - 128, cb = (float)entry[3] - 128;
    float r = y + (large ? 1.793f : 1.596f) * cr, g = y - (large ? 0.533f : 0.813f) * cr - (large ? 0.213f : 0.391f) * cb, b = y + (large ? 2.112f : 2.018f) * cb;
#define PART(value) ((uint32_t)((value) < 0 ? 0 : (value) > 255 ? 255 : (value)))
    return (uint32_t)entry[4] << 24 | PART(r) << 16 | PART(g) << 8 | PART(b);
#undef PART
}

static void picture_read(PictureState *state, const PicturePacket *packet) {
    const uint8_t *at = packet->data, *end = at + packet->size, *data;
    size_t size;
    int kind;
    bool large = true;
    while (picture_segment(&at, end, &kind, &data, &size)) {
        if (kind == 0x16 && size >= 11) {
            state->composition = data;
            state->composition_size = size;
            large = picture_u16(data + 2) > 576;
        } else if (kind == 0x14 && size >= 2 && data[0] < 8) {
            for (size_t i = 2; i + 5 <= size; i += 5) state->palettes[data[0]][data[i]] = picture_colour(data + i, large);
        } else if (kind == 0x15 && size >= 4) {
            int id = (int)picture_u16(data);
            PictureObject *object = NULL;
            for (int i = 0; i < state->count; ++i) if (state->objects[i].id == id) object = &state->objects[i];
            size_t skip = 4;
            if (data[3] & 0x80) {
                if (size < 11) continue;
                if (!object && state->count < PICTURE_OBJECTS) object = &state->objects[state->count++];
                if (!object) continue;
                free(object->data);
                *object = (PictureObject){.id = id, .width = (int)picture_u16(data + 7), .height = (int)picture_u16(data + 9)};
                skip = 11;
            }
            if (!object || size <= skip) continue;
            uint8_t *grown = realloc(object->data, object->size + size - skip);
            if (!grown) continue;
            memcpy(grown + object->size, data + skip, size - skip);
            object->data = grown;
            object->size += size - skip;
        }
    }
}

static SDL_Surface *picture_draw(const PictureObject *object, const uint32_t *palette) {
    if (object->width < 1 || object->height < 1 || object->width > 4096 || object->height > 2304) return NULL;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, object->width, object->height, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return NULL;
    SDL_FillRect(surface, NULL, 0);
    const uint8_t *at = object->data, *end = at + object->size;
    int x = 0, y = 0;
    while (at < end && y < object->height) {
        int length = 1, colour = *at++;
        if (!colour) {
            if (at >= end) break;
            int flags = *at++;
            length = flags & 63;
            if (flags & 64) {
                if (at >= end) break;
                length = length << 8 | *at++;
            }
            if (flags & 128) {
                if (at >= end) break;
                colour = *at++;
            }
            if (!length) {
                x = 0;
                ++y;
                continue;
            }
        }
        uint32_t *row = (uint32_t *)((uint8_t *)surface->pixels + (size_t)y * (size_t)surface->pitch);
        for (; length > 0 && x < object->width; --length) row[x++] = palette[colour];
    }
    return surface;
}

static void picture_free(PictureSubtitle *picture) {
    for (int i = 0; i < picture->count; ++i) SDL_FreeSurface(picture->parts[i].surface);
    memset(picture, 0, sizeof(*picture));
}

static bool picture_decode(const PictureStore *store, const PicturePacket *shown, PictureSubtitle *picture) {
    memset(picture, 0, sizeof(*picture));
    /* Start at the last packet that needs nothing before it. */
    const PicturePacket *chain[PICTURE_PACKETS];
    int length = 0;
    for (unsigned i = 0; i < PICTURE_PACKETS; ++i) {
        const PicturePacket *packet = &store->packets[(shown->order - 1 + PICTURE_PACKETS - i) % PICTURE_PACKETS];
        if (!packet->data || packet->stream != shown->stream || packet->order > shown->order) continue;
        chain[length++] = packet;
        if (picture_kind(packet) & 1) break;
    }
    PictureState *state = calloc(1, sizeof(*state));
    if (!state) return false;
    while (length > 0) picture_read(state, chain[--length]);
    const uint8_t *data = state->composition;
    if (data) {
        picture->canvas_width = (int)picture_u16(data);
        picture->canvas_height = (int)picture_u16(data + 2);
        const uint8_t *at = data + 11, *end = data + state->composition_size;
        for (int i = 0; i < data[10] && picture->count < PICTURE_PARTS && end - at >= 8; ++i) {
            int id = (int)picture_u16(at), flags = at[3], x = (int)picture_u16(at + 4), y = (int)picture_u16(at + 6);
            SDL_Rect crop = {0, 0, 0, 0};
            at += 8;
            if (flags & 0x80) {
                if (end - at < 8) break;
                crop = (SDL_Rect){(int)picture_u16(at), (int)picture_u16(at + 2), (int)picture_u16(at + 4), (int)picture_u16(at + 6)};
                at += 8;
            }
            for (int k = 0; k < state->count; ++k) {
                if (state->objects[k].id != id) continue;
                SDL_Surface *surface = picture_draw(&state->objects[k], state->palettes[data[9] & 7]);
                if (surface && crop.w > 0 && crop.h > 0) {
                    SDL_Surface *part = SDL_CreateRGBSurfaceWithFormat(0, crop.w, crop.h, 32, SDL_PIXELFORMAT_ARGB8888);
                    SDL_SetSurfaceBlendMode(surface, SDL_BLENDMODE_NONE);
                    if (part) SDL_BlitSurface(surface, &crop, part, NULL);
                    SDL_FreeSurface(surface);
                    surface = part;
                }
                if (surface) {
                    picture->parts[picture->count].surface = surface;
                    picture->parts[picture->count].x = x;
                    picture->parts[picture->count++].y = y;
                }
                break;
            }
        }
    }
    for (int i = 0; i < state->count; ++i) free(state->objects[i].data);
    free(state);
    return picture->count > 0 && picture->canvas_width > 0 && picture->canvas_height > 0;
}

#endif
