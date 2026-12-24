#ifndef FOS_DISC_SUBTITLES_H
#define FOS_DISC_SUBTITLES_H

/*
 * Subtitles of DVDs. A packet has a picture of four colours and the moments to show and to hide it. It is written
 * down again as a packet of a Blu-ray disc, so that picture_subtitles.h can keep and draw both kinds.
 */

#include "picture_subtitles.h"

#define SPU_BYTES 65536

typedef struct {
    int x, y, width, height;
    size_t top, bottom;      /* Where the lines of the two fields begin. */
    uint8_t colours[4], solid[4];
    double start, stop;      /* Seconds after the time of the packet. No end when it is not above the start. */
} SpuFacts;

static bool spu_read(const uint8_t *data, size_t size, SpuFacts *facts) {
    memset(facts, 0, sizeof(*facts));
    if (size < 8 || picture_u16(data) > size) return false;
    size = picture_u16(data);
    size_t at = picture_u16(data + 2);
    bool placed = false, found = false;
    for (int turn = 0; turn < 64 && at + 4 <= size; ++turn) {
        double moment = picture_u16(data + at) * 1024.0 / 90000;
        size_t next = picture_u16(data + at + 2), c = at + 4;
        for (bool more = true; more && c < size;) {
            static const int lengths[] = {0, 0, 0, 2, 2, 6, 4};
            int command = data[c++];
            if (command > 6 || c + (size_t)lengths[command] > size) break;
            const uint8_t *v = data + c;
            c += (size_t)lengths[command];
            if (command <= 1) facts->start = moment;
            else if (command == 2) facts->stop = moment;
            else if (command == 3 || command == 4) {
                uint8_t *to = command == 3 ? facts->colours : facts->solid;
                /* Later changes fade a picture out. The first ones are how it looks. */
                if (!found || command == 3 || turn == 0) { to[3] = v[0] >> 4; to[2] = v[0] & 15; to[1] = v[1] >> 4; to[0] = v[1] & 15; }
            } else if (command == 5) {
                facts->x = v[0] << 4 | v[1] >> 4;
                facts->y = v[3] << 4 | v[4] >> 4;
                facts->width = ((v[1] & 15) << 8 | v[2]) - facts->x + 1;
                facts->height = ((v[4] & 15) << 8 | v[5]) - facts->y + 1;
                placed = true;
            } else {
                facts->top = picture_u16(v);
                facts->bottom = picture_u16(v + 2);
                found = true;
            }
        }
        if (next <= at) break;
        at = next;
    }
    return placed && found && facts->width > 0 && facts->height > 0 && facts->width <= 1920 && facts->height <= 1088;
}

static unsigned spu_nibble(const uint8_t *data, size_t size, size_t *at) {
    size_t place = (*at)++;
    return place / 2 >= size ? 0 : place & 1 ? data[place / 2] & 15 : data[place / 2] >> 4;
}

/* One line, as the bytes of a line of a Blu-ray subtitle. */
static size_t spu_line(const uint8_t *data, size_t size, size_t *at, int width, uint8_t *out, size_t room) {
    size_t used = 0;
    for (int x = 0; x < width;) {
        unsigned code = spu_nibble(data, size, at);
        if (code < 4) code = code << 4 | spu_nibble(data, size, at);
        if (code < 16) code = code << 4 | spu_nibble(data, size, at);
        if (code < 64) code = code << 4 | spu_nibble(data, size, at);
        int length = (int)(code >> 2), colour = (int)(code & 3) + 1;
        if (!length || length > width - x) length = width - x;
        x += length;
        if (used + 6 > room) return 0;
        out[used++] = 0;
        if (length < 64) out[used++] = (uint8_t)(0x80 | length);
        else {
            out[used++] = (uint8_t)(0xc0 | length >> 8);
            out[used++] = (uint8_t)length;
        }
        out[used++] = (uint8_t)colour;
    }
    *at = (*at + 1) & ~(size_t)1; /* Lines begin with a whole byte. */
    out[used++] = 0;
    out[used++] = 0;
    return used;
}

static uint8_t *spu_segment(uint8_t *out, int kind, size_t size) {
    out[0] = (uint8_t)kind;
    out[1] = (uint8_t)(size >> 8);
    out[2] = (uint8_t)size;
    return out + 3;
}

static uint8_t *spu_u16(uint8_t *out, int value) {
    out[0] = (uint8_t)(value >> 8);
    out[1] = (uint8_t)value;
    return out + 2;
}

/* A picture without parts, which hides the one before it. */
static size_t spu_nothing(uint8_t out[16]) {
    memset(out, 0, 16);
    uint8_t *at = spu_u16(spu_u16(spu_segment(out, 0x16, 11), 720), 1);
    at[3] = 0x80;
    return 14;
}

/*
 * The colours are 0xYYUUVV. The packet belongs to the caller. Its height is 1, which stands for that of the film,
 * because a DVD does not say it here.
 */
static uint8_t *spu_convert(const uint8_t *data, size_t size, const uint32_t colours[16], size_t *length, SpuFacts *facts) {
    if (!spu_read(data, size, facts)) return NULL;
    size_t room = 256 + (size_t)facts->height * ((size_t)facts->width * 4 + 8), used = 0;
    uint8_t *lines = malloc(room), *out = NULL;
    size_t fields[2] = {facts->top * 2, facts->bottom * 2};
    for (int y = 0; lines && y < facts->height; ++y) {
        size_t line = spu_line(data, size, &fields[y & 1], facts->width, lines + used, room - used);
        if (!line) break;
        used += line;
    }
    const size_t part = 65000;
    if (lines && used) out = malloc(used + 128 + (used / part + 1) * 16);
    if (out) {
        uint8_t *at = spu_segment(out, 0x16, 19);
        memset(at, 0, 19);
        spu_u16(at, 720);
        spu_u16(at + 2, 1);
        at[7] = 0x80;
        at[10] = 1;
        spu_u16(at + 15, facts->x);
        spu_u16(at + 17, facts->y);
        at = spu_segment(at + 19, 0x14, 22);
        *at++ = 0;
        *at++ = 0;
        for (int i = 0; i < 4; ++i) {
            uint32_t colour = colours[facts->colours[i]];
            *at++ = (uint8_t)(i + 1);
            *at++ = (uint8_t)(colour >> 16);
            *at++ = (uint8_t)colour;
            *at++ = (uint8_t)(colour >> 8);
            *at++ = (uint8_t)(facts->solid[i] * 17);
        }
        for (size_t done = 0; done < used;) {
            size_t count = used - done < part ? used - done : part;
            bool first = !done, last = done + count == used;
            at = spu_segment(at, 0x15, count + (first ? 11 : 4));
            at = spu_u16(at, 0);
            *at++ = 0;
            *at++ = (uint8_t)((first ? 0x80 : 0) | (last ? 0x40 : 0));
            if (first) {
                size_t whole = used + 4;
                *at++ = (uint8_t)(whole >> 16);
                *at++ = (uint8_t)(whole >> 8);
                *at++ = (uint8_t)whole;
                at = spu_u16(spu_u16(at, facts->width), facts->height);
            }
            memcpy(at, lines + done, count);
            at += count;
            done += count;
        }
        *length = (size_t)(at - out);
    }
    free(lines);
    return out;
}

#endif
