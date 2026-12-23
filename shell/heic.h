#ifndef FOS_HEIC_H
#define FOS_HEIC_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/*
 * The photos of iPhones: a file of boxes (ISO/IEC 23008-12) with one HEVC picture, or with a grid of
 * them that make up a large one. This finds the pictures in the file; the decoder for films does the rest.
 * Everything here comes from a file that nobody has checked, so each length is measured before it is used.
 */

#define HEIC_TILES 1024
#define HEIC_SIDE 16384
#define HEIC_BYTES (160u << 20)

typedef struct {
    const unsigned char *data;
    size_t size;
} HeicPart;

typedef struct {
    int width, height;    /* What the file holds, before it is turned. */
    int columns, rows;
    int tile_w, tile_h;
    int turn;             /* From 1 to 8, as in Exif. */
    HeicPart setup;       /* The settings of the decoder (hvcC). */
    int count;
    HeicPart tiles[HEIC_TILES]; /* Point into the file, or are the ones in `kept`. */
    unsigned char *kept[HEIC_TILES];
} Heic;

/* Reads forwards through a part. After its end it gives zeros and says so in `bad`. */
typedef struct {
    const unsigned char *at, *end;
    bool bad;
} HeicReader;

static uint64_t heic_number(HeicReader *reader, int bytes) {
    uint64_t value = 0;
    if (reader->end - reader->at < bytes) {
        reader->bad = true;
        reader->at = reader->end;
        return 0;
    }
    while (bytes--) value = value << 8 | *reader->at++;
    return value;
}

/* The next box. `kind` gets its four letters. */
static bool heic_box(HeicReader *reader, char kind[5], HeicPart *body) {
    if (reader->end - reader->at < 8) return false;
    const unsigned char *start = reader->at;
    uint64_t left = (uint64_t)(reader->end - start), size = heic_number(reader, 4), head = 8;
    memcpy(kind, reader->at, 4);
    kind[4] = '\0';
    reader->at += 4;
    if (size == 1) {
        size = heic_number(reader, 8);
        head = 16;
        if (reader->bad) return false;
    } else if (size == 0) size = left;
    if (size < head || size > left) return false;
    *body = (HeicPart){start + head, (size_t)(size - head)};
    reader->at = start + size;
    return true;
}

static HeicReader heic_read(HeicPart part) {
    return (HeicReader){part.data, part.data + part.size, false};
}

/* The first box of a kind in a part. `skip` bytes come before the boxes. */
static bool heic_find(HeicPart part, size_t skip, const char *wanted, HeicPart *found) {
    if (part.size < skip) return false;
    HeicReader reader = heic_read((HeicPart){part.data + skip, part.size - skip});
    char kind[5];
    while (heic_box(&reader, kind, found)) if (strcmp(kind, wanted) == 0) return true;
    return false;
}

/* What kind of picture an item is, such as "grid" or "hvc1". */
static bool heic_kind(HeicPart meta, uint32_t item, char kind[5]) {
    HeicPart list, entry;
    char name[5];
    if (!heic_find(meta, 4, "iinf", &list)) return false;
    HeicReader reader = heic_read(list);
    int version = (int)heic_number(&reader, 1);
    heic_number(&reader, 3);
    heic_number(&reader, version ? 4 : 2);
    while (!reader.bad && heic_box(&reader, name, &entry)) {
        HeicReader fields = heic_read(entry);
        int layout = (int)heic_number(&fields, 1);
        heic_number(&fields, 3);
        if (strcmp(name, "infe") != 0 || (layout != 2 && layout != 3)) continue;
        uint32_t id = (uint32_t)heic_number(&fields, layout == 2 ? 2 : 4);
        heic_number(&fields, 2);
        if (id != item || fields.end - fields.at < 4) continue;
        memcpy(kind, fields.at, 4);
        kind[4] = '\0';
        return true;
    }
    return false;
}

/* The bytes of an item. Those in several pieces are put together, and `kept` is what has to be freed. */
static bool heic_item(HeicPart file, HeicPart meta, uint32_t item, HeicPart *found, unsigned char **kept) {
    HeicPart list, inside = {0};
    *kept = NULL;
    if (!heic_find(meta, 4, "iloc", &list)) return false;
    heic_find(meta, 4, "idat", &inside);
    HeicReader reader = heic_read(list);
    int version = (int)heic_number(&reader, 1);
    heic_number(&reader, 3);
    unsigned sizes = (unsigned)heic_number(&reader, 2);
    int offset_size = sizes >> 12, length_size = sizes >> 8 & 15, base_size = sizes >> 4 & 15, index_size = version ? sizes & 15 : 0;
    if (version > 2 || offset_size > 8 || length_size > 8 || base_size > 8 || index_size > 8) return false;
    uint32_t items = (uint32_t)heic_number(&reader, version < 2 ? 2 : 4);
    for (uint32_t i = 0; i < items && !reader.bad; ++i) {
        uint32_t id = (uint32_t)heic_number(&reader, version < 2 ? 2 : 4);
        int method = version ? (int)heic_number(&reader, 2) & 15 : 0;
        heic_number(&reader, 2);
        uint64_t base = heic_number(&reader, base_size);
        int extents = (int)heic_number(&reader, 2);
        if (id != item) {
            for (int e = 0; e < extents && !reader.bad; ++e) heic_number(&reader, index_size), heic_number(&reader, offset_size), heic_number(&reader, length_size);
            continue;
        }
        HeicPart from = method == 0 ? file : inside;
        if (method > 1 || !from.data || !extents) return false;
        size_t total = 0;
        for (int e = 0; e < extents; ++e) {
            heic_number(&reader, index_size);
            uint64_t start = heic_number(&reader, offset_size), length = heic_number(&reader, length_size);
            if (reader.bad || base > from.size || start > from.size - base) return false;
            uint64_t left = from.size - base - start;
            if (!length && extents == 1) length = left;
            if (!length || length > left) return false;
            const unsigned char *piece = from.data + base + start;
            if (extents == 1) {
                *found = (HeicPart){piece, (size_t)length};
                return true;
            }
            unsigned char *grown = total + length <= from.size ? realloc(*kept, total + (size_t)length) : NULL;
            if (!grown) {
                free(*kept);
                *kept = NULL;
                return false;
            }
            *kept = grown;
            memcpy(grown + total, piece, (size_t)length);
            total += (size_t)length;
            *found = (HeicPart){grown, total};
        }
        return true;
    }
    return false;
}

/* Turning and mirroring, one after the other, come down to one of the eight ways of Exif. */
static int heic_turned(int turn, int right, int down, int right2, int down2) {
    static const signed char ways[9][4] = {{0}, {1, 0, 0, 1}, {-1, 0, 0, 1}, {-1, 0, 0, -1}, {1, 0, 0, -1}, {0, 1, 1, 0}, {0, -1, 1, 0}, {0, -1, -1, 0}, {0, 1, -1, 0}};
    const signed char *old = ways[turn];
    int made[4] = {right * old[0] + down * old[2], right * old[1] + down * old[3], right2 * old[0] + down2 * old[2], right2 * old[1] + down2 * old[3]};
    for (int i = 1; i < 9; ++i) if (ways[i][0] == made[0] && ways[i][1] == made[1] && ways[i][2] == made[2] && ways[i][3] == made[3]) return i;
    return turn;
}

/* Size, turn and decoder settings of an item. Only what is asked for is written. */
static bool heic_properties(HeicPart meta, uint32_t item, int *width, int *height, int *turn, HeicPart *setup) {
    HeicPart properties, all, links, body;
    if (!heic_find(meta, 4, "iprp", &properties) || !heic_find(properties, 0, "ipco", &all) || !heic_find(properties, 0, "ipma", &links)) return false;
    HeicReader reader = heic_read(links);
    int version = (int)heic_number(&reader, 1);
    unsigned wide = (unsigned)heic_number(&reader, 3) & 1;
    uint32_t items = (uint32_t)heic_number(&reader, 4);
    for (uint32_t i = 0; i < items && !reader.bad; ++i) {
        uint32_t id = (uint32_t)heic_number(&reader, version < 1 ? 2 : 4);
        int count = (int)heic_number(&reader, 1);
        for (int p = 0; p < count && !reader.bad; ++p) {
            unsigned index = (unsigned)heic_number(&reader, wide ? 2 : 1) & (wide ? 0x7fff : 0x7f);
            if (id != item || !index) continue;
            HeicReader boxes = heic_read(all);
            char kind[5];
            bool there = true;
            while (index && there) there = heic_box(&boxes, kind, &body), --index;
            if (!there) return false;
            if (strcmp(kind, "ispe") == 0 && body.size >= 12 && width) {
                HeicReader fields = heic_read((HeicPart){body.data + 4, 8});
                uint64_t w = heic_number(&fields, 4), h = heic_number(&fields, 4);
                if (!w || !h || w > HEIC_SIDE || h > HEIC_SIDE) return false;
                *width = (int)w;
                *height = (int)h;
            } else if (strcmp(kind, "irot") == 0 && body.size && turn) {
                for (int quarter = body.data[0] & 3; quarter; --quarter) *turn = heic_turned(*turn, 0, 1, -1, 0); /* To the left */
            } else if (strcmp(kind, "imir") == 0 && body.size && turn) {
                *turn = body.data[0] & 1 ? heic_turned(*turn, -1, 0, 0, 1) : heic_turned(*turn, 1, 0, 0, -1);
            } else if (strcmp(kind, "hvcC") == 0 && setup) *setup = body;
        }
        if (id == item) return !reader.bad;
    }
    return false;
}

static void heic_free(Heic *heic) {
    if (!heic) return;
    for (int i = 0; i < HEIC_TILES; ++i) free(heic->kept[i]);
    free(heic);
}

static bool heic_file(const unsigned char *data, size_t size) {
    static const char *const brands[] = {"heic", "heix", "heim", "heis", "hevc", "hevx", "mif1", "msf1", "miaf"};
    if (size < 12 || memcmp(data + 4, "ftyp", 4) != 0) return false;
    for (size_t i = 0; i < sizeof(brands) / sizeof(brands[0]); ++i) if (memcmp(data + 8, brands[i], 4) == 0) return true;
    return false;
}

static bool heic_fill(Heic *heic, HeicPart file) {
    HeicPart meta, field, refs;
    char kind[5];
    heic->turn = 1;
    if (!heic_find(file, 0, "meta", &meta) || !heic_find(meta, 4, "pitm", &field)) return false;
    HeicReader reader = heic_read(field);
    int version = (int)heic_number(&reader, 1);
    heic_number(&reader, 3);
    uint32_t main_item = (uint32_t)heic_number(&reader, version ? 4 : 2);
    if (reader.bad || !heic_kind(meta, main_item, kind)) return false;
    if (!heic_properties(meta, main_item, &heic->width, &heic->height, &heic->turn, &heic->setup) || !heic->width) return false;
    if (strcmp(kind, "hvc1") == 0) {
        heic->columns = heic->rows = 1;
        heic->tile_w = heic->width;
        heic->tile_h = heic->height;
        heic->count = 1;
        return heic->setup.size && heic_item(file, meta, main_item, &heic->tiles[0], &heic->kept[0]);
    }
    if (strcmp(kind, "grid") != 0) return false;
    unsigned char *kept;
    HeicPart grid;
    if (!heic_item(file, meta, main_item, &grid, &kept)) {
        free(kept);
        return false;
    }
    reader = heic_read(grid);
    heic_number(&reader, 1);
    int large = (int)heic_number(&reader, 1) & 1;
    heic->rows = (int)heic_number(&reader, 1) + 1;
    heic->columns = (int)heic_number(&reader, 1) + 1;
    uint64_t width = heic_number(&reader, large ? 4 : 2), height = heic_number(&reader, large ? 4 : 2);
    bool bad = reader.bad;
    free(kept);
    if (bad || !width || !height || width > HEIC_SIDE || height > HEIC_SIDE || heic->rows * heic->columns > HEIC_TILES) return false;
    heic->width = (int)width;
    heic->height = (int)height;
    if (!heic_find(meta, 4, "iref", &refs) || refs.size < 4) return false;
    int wide = refs.data[0] ? 4 : 2;
    HeicReader lists = heic_read((HeicPart){refs.data + 4, refs.size - 4});
    while (heic_box(&lists, kind, &field)) {
        reader = heic_read(field);
        if (strcmp(kind, "dimg") != 0 || heic_number(&reader, wide) != main_item) continue;
        int count = (int)heic_number(&reader, 2);
        if (count != heic->rows * heic->columns) return false;
        for (int i = 0; i < count; ++i) {
            uint32_t tile = (uint32_t)heic_number(&reader, wide);
            if (reader.bad || !heic_kind(meta, tile, kind) || strcmp(kind, "hvc1") != 0) return false;
            if (!i && (!heic_properties(meta, tile, &heic->tile_w, &heic->tile_h, NULL, &heic->setup) || !heic->tile_w || !heic->setup.size)) return false;
            if (!heic_item(file, meta, tile, &heic->tiles[i], &heic->kept[i])) return false;
            ++heic->count;
        }
        return (int64_t)heic->tile_w * heic->columns >= heic->width && (int64_t)heic->tile_h * heic->rows >= heic->height;
    }
    return false;
}

/* Finds the pictures in a file, which has to stay in memory for as long as the result is used. */
static Heic *heic_open(const unsigned char *data, size_t size) {
    Heic *heic = heic_file(data, size) ? calloc(1, sizeof(*heic)) : NULL;
    if (!heic || heic_fill(heic, (HeicPart){data, size})) return heic;
    heic_free(heic);
    return NULL;
}

#endif
