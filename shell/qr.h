#ifndef FOS_QR_H
#define FOS_QR_H

/*
 * A QR code of one fixed kind: version 4 (33 modules a side), error correction M, bytes. It holds up to 62
 * characters, enough for the address that a phone opens.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define QR_SIDE 33
#define QR_BYTES 62
#define QR_BLOCKS 2
#define QR_DATA 32  /* In each block */
#define QR_CHECK 18

typedef struct {
    bool dark[QR_SIDE][QR_SIDE];
} QrCode;

static uint8_t qr_multiply(uint8_t a, uint8_t b) {
    unsigned result = 0, x = a;
    for (; b; b >>= 1, x = x << 1 ^ (x & 0x80 ? 0x11d : 0)) if (b & 1) result ^= x;
    return (uint8_t)result;
}

static void qr_check(const uint8_t *data, uint8_t *check) {
    uint8_t generator[QR_CHECK] = {0}, root = 1;
    generator[QR_CHECK - 1] = 1;
    for (int i = 0; i < QR_CHECK; ++i) {
        for (int j = 0; j < QR_CHECK; ++j)
            generator[j] = (uint8_t)(qr_multiply(generator[j], root) ^ (j + 1 < QR_CHECK ? generator[j + 1] : 0));
        root = qr_multiply(root, 2);
    }
    memset(check, 0, QR_CHECK);
    for (int i = 0; i < QR_DATA; ++i) {
        uint8_t factor = data[i] ^ check[0];
        memmove(check, check + 1, QR_CHECK - 1);
        check[QR_CHECK - 1] = 0;
        for (int j = 0; j < QR_CHECK; ++j) check[j] ^= qr_multiply(generator[j], factor);
    }
}

static void qr_square(QrCode *code, bool fixed[QR_SIDE][QR_SIDE], int row, int column, int radius) {
    /* Rings around the middle. The outermost ring of a corner (radius 4) is light. */
    for (int y = -radius; y <= radius; ++y)
        for (int x = -radius; x <= radius; ++x) {
            int r = row + y, c = column + x, ring = abs(x) > abs(y) ? abs(x) : abs(y);
            if (r < 0 || c < 0 || r >= QR_SIDE || c >= QR_SIDE) continue;
            code->dark[r][c] = radius == 4 ? ring != 2 && ring != 4 : ring != 1;
            fixed[r][c] = true;
        }
}

static void qr_format(QrCode *code, bool fixed[QR_SIDE][QR_SIDE], int mask) {
    unsigned data = (unsigned)mask, rest = data; /* Level M is 00. */
    for (int i = 0; i < 10; ++i) rest = rest << 1 ^ (rest >> 9) * 0x537;
    unsigned bits = (data << 10 | rest) ^ 0x5412;
    for (int i = 0; i < 15; ++i) {
        bool dark = bits >> i & 1;
        /* Around the corner at the top left, past the timing lines, and again along the other two corners. */
        int row = i < 6 ? i : i < 8 ? i + 1 : 8, column = i < 8 ? 8 : i == 8 ? 7 : 14 - i;
        int second_row = i < 8 ? 8 : QR_SIDE - 15 + i, second_column = i < 8 ? QR_SIDE - 1 - i : 8;
        code->dark[row][column] = code->dark[second_row][second_column] = dark;
        fixed[row][column] = fixed[second_row][second_column] = true;
    }
    code->dark[QR_SIDE - 8][8] = fixed[QR_SIDE - 8][8] = true;
}

static bool qr_mask(int mask, int r, int c) {
    switch (mask) {
        case 0: return (r + c) % 2 == 0;
        case 1: return r % 2 == 0;
        case 2: return c % 3 == 0;
        case 3: return (r + c) % 3 == 0;
        case 4: return (r / 2 + c / 3) % 2 == 0;
        case 5: return r * c % 2 + r * c % 3 == 0;
        case 6: return (r * c % 2 + r * c % 3) % 2 == 0;
        default: return ((r + c) % 2 + r * c % 3) % 2 == 0;
    }
}

/* Long runs, blocks, shapes like a corner and too much of one colour are hard to read. */
static int qr_penalty(const QrCode *code) {
    int penalty = 0, dark = 0;
    for (int turned = 0; turned < 2; ++turned)
        for (int a = 0; a < QR_SIDE; ++a) {
            int run = 0;
            unsigned last = 0;
            for (int b = 0; b < QR_SIDE; ++b) {
                bool now = turned ? code->dark[b][a] : code->dark[a][b];
                bool before = b && (turned ? code->dark[b - 1][a] : code->dark[a][b - 1]);
                run = b && now == before ? run + 1 : 1;
                penalty += run == 5 ? 3 : run > 5;
                last = (last << 1 | now) & 0x7ff;
                if (b >= 10 && (last == 0x5d0 || last == 0x05d)) penalty += 40;
                if (!turned) dark += now;
            }
        }
    for (int r = 1; r < QR_SIDE; ++r)
        for (int c = 1; c < QR_SIDE; ++c) {
            bool now = code->dark[r][c];
            if (now == code->dark[r - 1][c] && now == code->dark[r][c - 1] && now == code->dark[r - 1][c - 1]) penalty += 3;
        }
    return penalty + abs(dark * 20 / (QR_SIDE * QR_SIDE) - 10) * 10;
}

static bool qr_make(QrCode *code, const char *text) {
    size_t length = strlen(text);
    uint8_t data[QR_BLOCKS * QR_DATA], check[QR_BLOCKS][QR_CHECK], stream[QR_BLOCKS * (QR_DATA + QR_CHECK)];
    bool fixed[QR_SIDE][QR_SIDE] = {{false}};
    memset(code, 0, sizeof(*code));
    if (length > QR_BYTES) return false;
    /* Four bits say "bytes", eight give their number, and the text follows half a byte later. */
    memset(data, 0, sizeof(data));
    data[0] = (uint8_t)(0x40 | length >> 4);
    data[1] = (uint8_t)(length << 4);
    for (size_t i = 0; i < length; ++i) {
        data[i + 1] |= (uint8_t)text[i] >> 4;
        data[i + 2] = (uint8_t)((uint8_t)text[i] << 4);
    }
    for (size_t i = length + 2, even = 0; i < sizeof(data); ++i, ++even) data[i] = even % 2 ? 0x11 : 0xec;
    for (int i = 0; i < QR_BLOCKS; ++i) qr_check(data + i * QR_DATA, check[i]);
    int size = 0;
    for (int i = 0; i < QR_DATA; ++i) for (int j = 0; j < QR_BLOCKS; ++j) stream[size++] = data[j * QR_DATA + i];
    for (int i = 0; i < QR_CHECK; ++i) for (int j = 0; j < QR_BLOCKS; ++j) stream[size++] = check[j][i];

    for (int i = 0; i < QR_SIDE; ++i) {
        code->dark[6][i] = code->dark[i][6] = i % 2 == 0;
        fixed[6][i] = fixed[i][6] = true;
    }
    qr_square(code, fixed, 3, 3, 4);
    qr_square(code, fixed, 3, QR_SIDE - 4, 4);
    qr_square(code, fixed, QR_SIDE - 4, 3, 4);
    qr_square(code, fixed, QR_SIDE - 7, QR_SIDE - 7, 2);
    qr_format(code, fixed, 0);
    /* Up and down in strips of two, from the right. The column of the timing line is left out. */
    int bit = 0;
    for (int right = QR_SIDE - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int i = 0; i < QR_SIDE; ++i)
            for (int j = 0; j < 2; ++j) {
                int c = right - j, r = ((right + 1) & 2) == 0 ? QR_SIDE - 1 - i : i;
                if (fixed[r][c]) continue;
                if (bit < size * 8) code->dark[r][c] = stream[bit / 8] >> (7 - bit % 8) & 1;
                ++bit;
            }
    }
    QrCode best = *code;
    int lowest = -1;
    for (int mask = 0; mask < 8; ++mask) {
        QrCode trial = *code;
        for (int r = 0; r < QR_SIDE; ++r)
            for (int c = 0; c < QR_SIDE; ++c) if (!fixed[r][c] && qr_mask(mask, r, c)) trial.dark[r][c] = !trial.dark[r][c];
        qr_format(&trial, fixed, mask);
        int penalty = qr_penalty(&trial);
        if (lowest >= 0 && penalty >= lowest) continue;
        lowest = penalty;
        best = trial;
    }
    *code = best;
    return true;
}

#endif
