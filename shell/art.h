#ifndef FOS_ART_H
#define FOS_ART_H

#include <SDL.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/*
 * Artwork and motion. Everything is embedded in the executable, so an update
 * or a rollback always moves code and artwork together.
 */

#include "theme.h"

#define ASSET(symbol, file) \
    __asm__(".pushsection .rodata\n.balign 16\n.global fos_" #symbol "\nfos_" #symbol ":\n.incbin \"assets/" file "\"\n" \
            "1:\n.balign 4\n.global fos_" #symbol "_size\nfos_" #symbol "_size:\n.int 1b - fos_" #symbol "\n.popsection\n"); \
    extern const unsigned char fos_##symbol[]; \
    extern const int fos_##symbol##_size
ASSET(wallpaper, "wallpaper.qoi");
ASSET(logo, "logo.qoi"); /* Also shown by fos-splash while the system starts. */
ASSET(phone_page, "phone.html"); /* See phone.h */
ASSET(phone_icon, "phone.png");
ASSET(font_text, "text.otf");
ASSET(font_wide, "wide.otf");
ASSET(font_strong, "strong.otf");
ASSET(font_display, "display.otf");

#define ART_WIDTH 1280
#define ART_HEIGHT 720
#define ART_SPRITES 192
#define ART_GLOW 26

typedef enum {
    ICON_HOME, ICON_FILM, ICON_NOTE, ICON_TV, ICON_FOLDER, ICON_GEAR, ICON_PLAY, ICON_INFO, ICON_POWER,
    ICON_RESTART, ICON_GLOBE, ICON_DISPLAY, ICON_GAUGE, ICON_CHIP, ICON_CLOCK, ICON_CHEVRON, ICON_DISK,
    ICON_HEAT, ICON_BOLT, ICON_FILE, ICON_LEAF, ICON_WIFI, ICON_WIFI_FAIR, ICON_WIFI_WEAK, ICON_BLUETOOTH,
    ICON_SPEAKER, ICON_LOCK, ICON_CHECK, ICON_KEYBOARD, ICON_MOON, ICON_STAR, ICON_SEARCH, ICON_LIST,
    ICON_RADIO, ICON_PAUSE, ICON_NEXT, ICON_PREVIOUS, ICON_STORE, ICON_DOWNLOAD, ICON_TRASH, ICON_BACK, ICON_CAST, ICON_PHOTO, ICON_PERSON, ICON_KIDS,
    ICON_SUN, ICON_CLOUD, ICON_SUN_CLOUD, ICON_MOON_CLOUD, ICON_RAIN, ICON_SNOW, ICON_STORM, ICON_FOG, ICON_DISC, ICON_SHUFFLE, ICON_LYRICS,
    ICON_HEART, ICON_REPEAT, ICON_REPEAT_ONE, ICON_PLUS, ICON_GAMEPAD,
    ICON_SHIFT, ICON_ERASE, ICON_SPACE
} Icon;

typedef enum { SPRITE_PANEL, SPRITE_RING, SPRITE_GLOW, SPRITE_ICON, SPRITE_GLYPH } SpriteKind;

typedef struct {
    int kind;
    int icon;
    int width;
    int height;
    int radius;
    SDL_Color top;
    SDL_Color bottom;
} SpriteKey;

typedef struct {
    SpriteKey key;
    SDL_Texture *texture;
    Uint64 used;
} Sprite;

typedef struct {
    SDL_Renderer *renderer;
    SDL_Surface *canvas; /* Software output, composited directly when set. */
    SDL_Surface *wallpaper;
    SDL_Texture *backdrop;
    SDL_Surface *quiet_picture; /* A plain dark one for the pages without films. */
    SDL_Texture *quiet;
    SDL_Surface *day_wallpaper, *day_quiet_picture; /* The same two for light pages, made when first needed. */
    SDL_Texture *day_backdrop, *day_quiet;
    Sprite sprites[ART_SPRITES];
    Uint64 order;
    float scale;
} Art;

typedef struct {
    float value;
    float velocity;
} Spring;

/* Signed distance helpers. Icons are described in a 48 unit box around the origin. */

static float sd_box(float x, float y, float half_w, float half_h, float radius) {
    float dx = fabsf(x) - half_w + radius, dy = fabsf(y) - half_h + radius;
    float ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0;
    float inside = dx > dy ? dx : dy;
    return sqrtf(ox * ox + oy * oy) + (inside < 0 ? inside : 0) - radius;
}

static float sd_line(float x, float y, float ax, float ay, float bx, float by) {
    float px = x - ax, py = y - ay, dx = bx - ax, dy = by - ay;
    float t = (px * dx + py * dy) / (dx * dx + dy * dy);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    px -= dx * t;
    py -= dy * t;
    return sqrtf(px * px + py * py);
}

static float sd_circle(float x, float y, float radius) {
    return sqrtf(x * x + y * y) - radius;
}

static float sd_path(float x, float y, const float *points, int count) {
    float distance = 1e6f;
    for (int i = 0; i + 1 < count; ++i)
        distance = fminf(distance, sd_line(x, y, points[i * 2], points[i * 2 + 1], points[i * 2 + 2], points[i * 2 + 3]));
    return distance;
}
#define PATH(x, y, ...) sd_path(x, y, (const float[]){__VA_ARGS__}, (int)(sizeof((const float[]){__VA_ARGS__}) / sizeof(float) / 2))

/* Distance to an arc that opens half an angle to both sides of the direction given by along and across. */
static float sd_arc(float along, float across, float radius, float half) {
    across = fabsf(across);
    if (atan2f(across, along) <= half) return fabsf(hypotf(along, across) - radius);
    return hypotf(along - radius * cosf(half), across - radius * sinf(half));
}

/* A filled cloud, 38 wide and 25 high. */
static float sd_cloud(float x, float y) {
    float d = fminf(sd_circle(x + 9.5f, y - 3, 9.5f), sd_circle(x - 11, y - 4.5f, 8));
    d = fminf(d, sd_circle(x - 1.5f, y + 2.5f, 12));
    return fminf(d, sd_box(x - 0.5f, y - 7, 11, 5.5f, 0));
}

static float sd_icon(int icon, float x, float y) {
    const float s = 1.9f; /* Half of the stroke width. */
    float r = sqrtf(x * x + y * y), d;
    switch (icon) {
        case ICON_HOME:
            d = PATH(x, y, -20, -1, 0, -18, 20, -1);
            d = fminf(d, PATH(x, y, -15, -4, -15, 18, 15, 18, 15, -4));
            return fminf(d, PATH(x, y, -5, 18, -5, 6, 5, 6, 5, 18)) - s;
        case ICON_FILM:
            d = fabsf(sd_box(x, y - 5, 19, 13, 3));
            d = fminf(d, fminf(PATH(x, y, -19, -8, 17, -18), sd_line(x, y, -19, -8, -20, -13)));
            d = fminf(d, sd_line(x, y, -20, -13, 15, -23));
            d = fminf(d, fminf(sd_line(x, y, 15, -23, 17, -18), sd_line(x, y, -19, -1, 19, -1)));
            return fminf(d, fminf(sd_line(x, y, -8, -8, -4, -1), sd_line(x, y, 5, -8, 9, -1))) - s;
        case ICON_NOTE:
            d = fminf(PATH(x, y, -8, 14, -8, -15, 16, -20, 16, 9), sd_line(x, y, -8, -7, 16, -12)) - s;
            return fminf(d, fminf(fabsf(sd_circle(x + 13, y - 14, 5)) - s, fabsf(sd_circle(x - 11, y - 9, 5)) - s));
        case ICON_TV:
            d = fabsf(sd_box(x, y - 5, 20, 14, 4));
            return fminf(d, PATH(x, y, -9, -20, 0, -10, 9, -20)) - s;
        case ICON_CAST: {
            /* A screen, and waves from its lower left corner. */
            float px = x + 20, py = 15 - y;
            d = fmaxf(fabsf(sd_box(x, y, 20, 15, 4)), 18.5f - hypotf(px, py));
            for (int i = 0; i < 2; ++i) d = fminf(d, px >= 0 && py >= 0 ? fabsf(hypotf(px, py) - 7 - 6 * (float)i) : fminf(hypotf(px - 7 - 6 * (float)i, py), hypotf(px, py - 7 - 6 * (float)i)));
            return fminf(d - s, sd_circle(px, py, 2));
        }
        case ICON_DISC:
            d = fminf(fabsf(r - 20), fabsf(r - 5.5f));
            /* The light on it runs from one corner to the other. */
            return fminf(d, fminf(sd_arc((x - y) * 0.7071f, (x + y) * 0.7071f, 12.8f, 0.4f), sd_arc((y - x) * 0.7071f, (x + y) * 0.7071f, 12.8f, 0.4f))) - s;
        case ICON_GAMEPAD:
            d = fminf(fabsf(sd_box(x, y, 21, 12.5f, 12)), PATH(x, y, -14, 0, -5, 0));
            d = fminf(d, PATH(x, y, -9.5f, -4.5f, -9.5f, 4.5f));
            return fminf(d, fminf(sd_circle(x - 7, y - 3, 0.9f), sd_circle(x - 13, y + 3, 0.9f))) - s;
        case ICON_PHOTO:
            /* Mountains under the sun, in a frame. */
            d = fminf(fabsf(sd_box(x, y, 20, 16, 4)), PATH(x, y, -19, 9, -8, -2, 3, 9, 9, 3, 19, 12));
            return fminf(d, fabsf(sd_circle(x - 9, y + 6, 3.2f))) - s;
        case ICON_FOLDER:
            return PATH(x, y, -20, 15, -20, -15, -6, -15, -1, -9, 20, -9, 20, 15, -20, 15) - s;
        case ICON_GEAR: {
            float step = (float)M_PI / 4.0f, angle = atan2f(y, x);
            angle -= step * roundf(angle / step);
            float tooth = sd_box(r * cosf(angle) - 16, r * sinf(angle), 5, 4, 1.5f);
            return fminf(fabsf(fminf(r - 14.5f, tooth)), fabsf(r - 6)) - s;
        }
        case ICON_PLAY: {
            float edge = fmaxf(0.5f * (x + 5) + 0.8660254f * fabsf(y) - 11.5f, -(x + 9));
            if (edge <= 0) return edge - 3;
            return PATH(x, y, -9, -15.6f, 18, 0, -9, 15.6f, -9, -15.6f) - 3;
        }
        case ICON_INFO:
            d = fminf(fabsf(r - 19) - s, sd_line(x, y, 0, -1, 0, 9) - s);
            return fminf(d, sd_circle(x, y + 8.5f, 2.5f));
        case ICON_POWER:
        case ICON_RESTART: {
            bool power = icon == ICON_POWER;
            float gap = power ? 0.62f : 0.5f, tilt = power ? 0 : 0.75f;
            float angle = fabsf(remainderf(atan2f(x, -y) - tilt, 2 * (float)M_PI));
            float ax = 17 * sinf(gap), ay = -17 * cosf(gap);
            float rx = x * cosf(tilt) + y * sinf(tilt), ry = -x * sinf(tilt) + y * cosf(tilt);
            d = angle > gap ? fabsf(r - 17) : hypotf(fabsf(rx) - ax, ry - ay);
            if (power) return fminf(d, sd_line(x, y, 0, -20, 0, -3)) - s;
            return fminf(d, PATH(x, y, 17, -16, 17, -5, 6, -5)) - s;
        }
        case ICON_LYRICS: /* Words that are said. */
            d = fminf(fmaxf(fabsf(sd_box(x, y + 3, 19, 14, 5)) - s, -fmaxf(fabsf(x + 6) - 5, 8 - y)), PATH(x, y, -11, 11, -11, 19, -1, 11) - s);
            return fminf(d, fminf(sd_line(x, y, -9, -2, 9, -2), sd_line(x, y, -9, 4 - 0.5f, 3, 4 - 0.5f)) - s);
        case ICON_HEART: {
            float px = fabsf(x) / 34, py = (18.5f - y) / 34;
            if (px + py > 1) return (hypotf(px - 0.25f, py - 0.75f) - 0.35355f) * 34;
            float along = 0.5f * fmaxf(px + py, 0);
            return fminf(hypotf(px, py - 1), hypotf(px - along, py - along)) * (px > py ? 34 : -34);
        }
        case ICON_REPEAT:
        case ICON_REPEAT_ONE:
            /* Around, and on from the start. */
            d = fminf(PATH(x, y, -19, 1, -19, -5, -14, -11, 17, -11), PATH(x, y, 12, -17, 18, -11, 12, -5));
            d = fminf(d, fminf(PATH(x, y, 19, -1, 19, 5, 14, 11, -17, 11), PATH(x, y, -12, 17, -18, 11, -12, 5)));
            if (icon == ICON_REPEAT_ONE) d = fminf(d, PATH(x, y, -2.5f, -3, 0.5f, -4.5f, 0.5f, 4.5f));
            return d - s;
        case ICON_PLUS:
            return fminf(sd_line(x, y, -14, 0, 14, 0), sd_line(x, y, 0, -14, 0, 14)) - s - 0.4f;
        case ICON_SHIFT:
            return PATH(x, y, 0, -17, 17, 1, 8, 1, 8, 15, -8, 15, -8, 1, -17, 1, 0, -17) - s;
        case ICON_ERASE:
            d = PATH(x, y, -20, 0, -9, -13, 19, -13, 19, 13, -9, 13, -20, 0);
            return fminf(d, fminf(sd_line(x, y, 0, -5.5f, 10, 5.5f), sd_line(x, y, 0, 5.5f, 10, -5.5f))) - s;
        case ICON_SPACE:
            return PATH(x, y, -18, 0, -18, 8, 18, 8, 18, 0) - s;
        case ICON_SHUFFLE:
            /* Two ways that cross, the lower one behind the other. */
            d = fminf(PATH(x, y, -19, 11, -11, 11, 9, -11, 18, -11), PATH(x, y, 13, -16, 18, -11, 13, -6));
            d = fminf(d, fminf(PATH(x, y, -19, -11, -11, -11, -5, -4.4f), PATH(x, y, 3, 4.4f, 9, 11, 18, 11)));
            return fminf(d, PATH(x, y, 13, 6, 18, 11, 13, 16)) - s;
        case ICON_GLOBE:
            d = fminf(fabsf(r - 19), fminf(sd_line(x, y, -18, -6, 18, -6), sd_line(x, y, -18, 7, 18, 7)));
            return fminf(d, fmaxf(fabsf(hypotf(x * 2.1f, y) - 19) / 1.5f, r - 20)) - s;
        case ICON_DISPLAY:
            d = fabsf(sd_box(x, y + 4, 21, 14, 3));
            return fminf(d, sd_line(x, y, -9, 18, 9, 18)) - s;
        case ICON_GAUGE:
            d = y < 8 ? fabsf(r - 19) : fminf(hypotf(x - 17.2f, y - 8), hypotf(x + 17.2f, y - 8));
            return fminf(d, sd_line(x, y, 0, 3, 9, -8)) - s;
        case ICON_CHIP:
            d = fminf(fabsf(sd_box(x, y, 14, 14, 3)), fabsf(sd_box(x, y, 6, 6, 1)));
            for (int i = -1; i <= 1; i += 2) {
                d = fminf(d, sd_line(fabsf(x), y, 14, i * 6.0f, 20, i * 6.0f));
                d = fminf(d, sd_line(x, fabsf(y), i * 6.0f, 14, i * 6.0f, 20));
            }
            return d - s;
        case ICON_CLOCK:
            return fminf(fabsf(r - 19), PATH(x, y, 0, -10, 0, 1, 7, 6)) - s;
        case ICON_CHEVRON:
            return PATH(x, y, -6, -12, 6, 0, -6, 12) - s - 0.3f;
        case ICON_DISK:
            d = fabsf(sd_box(x, y, 19, 14, 4));
            d = fminf(d, sd_line(x, y, -18, 4, 18, 4)) - s;
            return fminf(d, sd_circle(x - 11, y - 9, 2));
        case ICON_HEAT:
            d = fabsf(fminf(sd_line(x, y, 0, -14, 0, 6) - 6, sd_circle(x, y - 11, 9)));
            return fminf(d - s, fminf(sd_circle(x, y - 11, 4), sd_line(x, y, 0, -6, 0, 10) - s));
        case ICON_BOLT:
            return PATH(x, y, 4, -20, -12, 4, 0, 4, -4, 20, 12, -4, 0, -4, 4, -20) - s;
        case ICON_LEAF:
            d = fabsf(fmaxf(sd_circle(x + 5, y + 5, 21), sd_circle(x - 5, y - 5, 21)));
            return fminf(d, sd_line(x, y, -18, 18, 7, -7)) - s;
        case ICON_WIFI:
        case ICON_WIFI_FAIR:
        case ICON_WIFI_WEAK:
            d = fminf(sd_circle(x, y - 15, 1.5f), sd_arc(15 - y, x, 11, 0.8f));
            if (icon != ICON_WIFI_WEAK) d = fminf(d, sd_arc(15 - y, x, 20, 0.8f));
            if (icon == ICON_WIFI) d = fminf(d, sd_arc(15 - y, x, 29, 0.8f));
            return d - s;
        case ICON_BLUETOOTH:
            return PATH(x, y, -11, -10, 10, 10, 0, 20, 0, -20, 10, -10, -11, 10) - s;
        case ICON_SPEAKER:
            d = PATH(x, y, -20, -7, -11, -7, 1, -17, 1, 17, -11, 7, -20, 7, -20, -7);
            return fminf(d, fminf(sd_arc(x - 1, y, 9, 0.75f), sd_arc(x - 1, y, 18, 0.75f))) - s;
        case ICON_LOCK:
            d = fabsf(sd_box(x, y - 8, 15, 12, 3));
            return fminf(d, fmaxf(fabsf(sd_box(x, y + 6, 9, 14, 9)), y + 4)) - s;
        case ICON_CHECK:
            return PATH(x, y, -15, 1, -5, 11, 16, -11) - s - 0.6f;
        case ICON_KEYBOARD:
            d = fminf(fabsf(sd_box(x, y, 21, 14, 3)), sd_line(x, y, -8, 7, 8, 7));
            for (int i = -1; i <= 1; ++i) d = fminf(d, sd_circle(x - 10.0f * i, y + 4, 0.4f));
            return d - s;
        case ICON_STAR: {
            /* Fold the plane into one tenth of the star. */
            float angle = fabsf(remainderf(atan2f(x, -y), 1.2566371f));
            float px = r * cosf(angle), py = r * sinf(angle);
            float ax = 20, bx = 9 * cosf(0.6283185f), by = 9 * sinf(0.6283185f);
            d = sd_line(px, py, ax, 0, bx, by);
            bool inside = (bx - ax) * py - by * (px - ax) > 0;
            return inside ? -d - 0.5f : d - s;
        }
        case ICON_SEARCH:
            return fminf(fabsf(hypotf(x + 4, y + 4) - 13), sd_line(x, y, 6, 6, 18, 18)) - s;
        case ICON_LIST:
            d = fminf(sd_line(x, y, -8, -12, 19, -12), fminf(sd_line(x, y, -8, 0, 19, 0), sd_line(x, y, -8, 12, 19, 12)));
            for (int i = -1; i <= 1; ++i) d = fminf(d, sd_circle(x + 17, y - 12.0f * i, 0.6f));
            return d - s;
        case ICON_RADIO:
            d = fminf(fabsf(sd_box(x, y - 5, 20, 13, 4)), sd_line(x, y, -14, -8, 12, -20));
            d = fminf(d, fabsf(sd_circle(x + 9, y - 5, 5)));
            return fminf(d, fminf(sd_line(x, y, 4, 1, 13, 1), sd_line(x, y, 4, 9, 13, 9))) - s;
        case ICON_PAUSE:
            return fminf(sd_box(x + 8, y, 4, 16, 2.5f), sd_box(x - 8, y, 4, 16, 2.5f));
        case ICON_NEXT:
        case ICON_PREVIOUS: {
            float side = icon == ICON_NEXT ? x : -x;
            d = fmaxf(0.55f * (side + 3) + 0.835f * fabsf(y) - 10.5f, -(side + 13));
            return fminf(d - 1.5f, sd_box(side - 15, y, 2.2f, 14, 1.5f));
        }
        case ICON_STORE:
            for (int i = 0; i < 3; ++i) {
                float corner = fabsf(sd_box(x - (i == 1 ? 10.5f : -10.5f), y - (i == 2 ? 10.5f : -10.5f), 7.5f, 7.5f, 2.5f));
                d = i ? fminf(d, corner) : corner;
            }
            return fminf(d, fminf(sd_line(x, y, 10.5f, 3.5f, 10.5f, 17.5f), sd_line(x, y, 3.5f, 10.5f, 17.5f, 10.5f))) - s;
        case ICON_DOWNLOAD:
            d = fminf(sd_line(x, y, 0, -18, 0, 7), PATH(x, y, -9, -2, 0, 7, 9, -2));
            return fminf(d, PATH(x, y, -17, 9, -17, 17, 17, 17, 17, 9)) - s;
        case ICON_BACK: return PATH(x, y, 8, -15, -8, 0, 8, 15) - s;
        case ICON_TRASH:
            d = fminf(sd_line(x, y, -16, -12, 16, -12), PATH(x, y, -6, -12, -5, -18, 5, -18, 6, -12));
            d = fminf(d, PATH(x, y, -12, -12, -10, 18, 10, 18, 12, -12));
            return fminf(d, fminf(sd_line(x, y, -3.5f, -4, -3, 10), sd_line(x, y, 3.5f, -4, 3, 10))) - s;
        case ICON_PERSON:
            /* A head above shoulders. */
            d = fabsf(sd_circle(x, y + 9, 8.5f));
            return fminf(d, fmaxf(fabsf(hypotf(x * 0.92f, y - 20) - 15.5f), y - 18)) - s;
        case ICON_KIDS:
            /* A smile. */
            d = fminf(fabsf(r - 19), sd_arc(y - 1, x, 10, 1.05f)) - s;
            return fminf(d, sd_circle(fabsf(x) - 7, y + 5, 2.6f));
        case ICON_SUN: {
            float ray = (float)M_PI / 4, angle = atan2f(y, x);
            angle -= ray * roundf(angle / ray);
            return fminf(fabsf(r - 8.5f), sd_line(r * cosf(angle), r * sinf(angle), 15, 0, 20, 0)) - s;
        }
        case ICON_CLOUD:
            return fabsf(sd_cloud(x, y - 1)) - s;
        case ICON_SUN_CLOUD:
        case ICON_MOON_CLOUD: {
            /* What lies behind the cloud ends before it. */
            float px = x - 8, py = y + 9, cloud = sd_cloud(x * 1.12f + 4, y * 1.12f - 6) / 1.12f, behind;
            if (icon == ICON_SUN_CLOUD) {
                float ray = (float)M_PI / 4, away = hypotf(px, py), angle = atan2f(py, px);
                angle -= ray * roundf(angle / ray);
                behind = fminf(fabsf(away - 6), sd_line(away * cosf(angle), away * sinf(angle), 10.5f, 0, 13, 0)) - s;
            } else behind = fabsf(fmaxf(hypotf(px, py) - 10.5f, 8.5f - hypotf(px - 5.5f, py + 4))) - s;
            return fminf(fabsf(cloud) - s, fmaxf(behind, 4 - cloud));
        }
        case ICON_RAIN:
        case ICON_SNOW:
        case ICON_STORM:
        case ICON_FOG:
            d = fabsf(sd_cloud(x, y + 6)) - s;
            if (icon == ICON_STORM) return fminf(fmaxf(d, 3.5f - fabsf(sd_line(x, y, 0, 8, 0, 9))), PATH(x, y, 3, 4, -4, 13, 3, 13, -3, 21) - s);
            for (int i = -1; i <= 1; ++i) {
                float at = 9.0f * (float)i;
                if (icon == ICON_RAIN) d = fminf(d, sd_line(x, y, at + 1.5f, 13.5f, at - 2, 20) - s);
                else if (icon == ICON_SNOW) d = fminf(d, sd_circle(x - at, y - (i ? 15 : 19), 2.4f));
            }
            return icon == ICON_FOG ? fminf(d, fminf(sd_line(x, y, -15, 14, 15, 14), sd_line(x, y, -9, 20, 9, 20)) - s) : d;
        case ICON_MOON:
            return fabsf(fmaxf(r - 18, 15 - hypotf(x - 9, y + 7))) - s;
        default:
            d = PATH(x, y, 5, -20, -14, -20, -14, 20, 14, 20, 14, -11, 5, -20);
            return fminf(d, PATH(x, y, 5, -20, 5, -11, 14, -11)) - s;
    }
}

#include "glyphs.h"

static float art_coverage(float distance, float scale) {
    float alpha = 0.5f - distance * scale;
    return alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
}

static Uint32 art_pixel(float r, float g, float b, float a) {
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    g = g < 0 ? 0 : g > 255 ? 255 : g;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
    return (Uint32)(a * 255.0f + 0.5f) << 24 | (Uint32)(r + 0.5f) << 16 | (Uint32)(g + 0.5f) << 8 | (Uint32)(b + 0.5f);
}

/* How solid a sign is at one point. Each layer throws a thin shade on those behind it. */
static float art_glyph(int icon, float x, float y, float unit, float scale) {
    GlyphLayer layers[GLYPH_LAYERS];
    int count = glyph_layers(icon, x * unit, y * unit, layers);
    float alpha = 0, down = SDL_clamp(y * unit / 40 + 0.5f, 0, 1);
    for (int i = 0; i < count; ++i) {
        float distance = layers[i].distance / unit;
        float cover = art_coverage(distance, scale) * (layers[i].top + (layers[i].bottom - layers[i].top) * down);
        float shade = i ? 1 - 0.42f * SDL_clamp(1 - distance * unit / 3.2f, 0, 1) : 1;
        alpha = cover + alpha * shade * (1 - cover);
    }
    return alpha;
}

static SDL_Texture *art_texture(SDL_Renderer *renderer, SDL_Surface *surface) {
    if (!surface) return NULL;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture) {
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    }
    return texture;
}

static SDL_Surface *art_render(const SpriteKey *key, float scale) {
    int margin = key->kind == SPRITE_GLOW ? ART_GLOW : key->kind == SPRITE_RING ? 4 : 0;
    float full_w = key->width + margin * 2.0f, full_h = key->height + margin * 2.0f;
    int width = (int)lroundf(full_w * scale), height = (int)lroundf(full_h * scale);
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return NULL;
    float half_w = key->width / 2.0f, half_h = key->height / 2.0f, unit = 48.0f / key->width;
    for (int py = 0; py < height; ++py) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + py * surface->pitch);
        float y = (py + 0.5f) / scale - full_h / 2, down = y / key->height + 0.5f;
        down = down < 0 ? 0 : down > 1 ? 1 : down;
        float r = key->top.r + (key->bottom.r - key->top.r) * down;
        float g = key->top.g + (key->bottom.g - key->top.g) * down;
        float b = key->top.b + (key->bottom.b - key->top.b) * down;
        float a = (key->top.a + (key->bottom.a - key->top.a) * down) / 255.0f;
        for (int px = 0; px < width; ++px) {
            float x = (px + 0.5f) / scale - full_w / 2;
            if (key->kind == SPRITE_ICON) {
                row[px] = art_pixel(r, g, b, a * art_coverage(sd_icon(key->icon, x * unit, y * unit) / unit, scale));
                continue;
            }
            if (key->kind == SPRITE_GLYPH) {
                row[px] = art_pixel(r, g, b, a * art_glyph(key->icon, x, y, unit, scale));
                continue;
            }
            float distance = sd_box(x, y, half_w, half_h, (float)key->radius);
            if (key->kind == SPRITE_GLOW) {
                float fade = 1.0f - (distance < 0 ? 0 : distance) / (ART_GLOW - 1);
                row[px] = art_pixel(r, g, b, fade > 0 ? a * fade * fade * fade : 0);
            } else if (key->kind == SPRITE_RING) {
                row[px] = art_pixel(r, g, b, a * art_coverage(fabsf(distance - 1.5f) - 1.5f, scale));
            } else {
                /* A hairline of light along the edge separates dark panels from the dark page. */
                float rim = art_coverage(fabsf(distance + 0.5f) - 0.5f, scale) * (24.0f - 12.0f * down);
                row[px] = art_pixel(r + rim, g + rim, b + rim, a * art_coverage(distance, scale));
            }
        }
    }
    return surface;
}

static void art_draw(Art *art, const SpriteKey *key, float x, float y, float w, float h, float alpha) {
    if (alpha <= 0.004f || y > ART_HEIGHT + ART_GLOW || y + h < -ART_GLOW || x > ART_WIDTH + ART_GLOW || x + w < -ART_GLOW) return;
    Sprite *found = NULL, *oldest = &art->sprites[0];
    for (int i = 0; i < ART_SPRITES && !found; ++i) {
        Sprite *sprite = &art->sprites[i];
        if (sprite->texture && memcmp(&sprite->key, key, sizeof(*key)) == 0) found = sprite;
        else if (sprite->used < oldest->used) oldest = sprite;
    }
    if (!found) {
        SDL_Texture *texture = art_texture(art->renderer, art_render(key, art->scale));
        if (!texture) return;
        if (oldest->texture) SDL_DestroyTexture(oldest->texture);
        *oldest = (Sprite){.texture = texture};
        memcpy(&oldest->key, key, sizeof(*key));
        found = oldest;
    }
    found->used = ++art->order;
    int margin = key->kind == SPRITE_GLOW ? ART_GLOW : key->kind == SPRITE_RING ? 4 : 0;
    SDL_FRect target = {x - margin, y - margin, w + margin * 2, h + margin * 2};
    SDL_SetTextureAlphaMod(found->texture, (Uint8)((alpha > 1 ? 1 : alpha) * 255));
    SDL_RenderCopyF(art->renderer, found->texture, NULL, &target);
}

/* Draw a rounded shape. Sprites keep their base size; grow stretches them around the centre. */
static void art_shape(Art *art, SpriteKind kind, float x, float y, int w, int h, int radius,
                      SDL_Color top, SDL_Color bottom, float grow, float alpha) {
    if (theme_light && kind == SPRITE_GLOW) y += 6; /* On a light page it is a shadow. */
    SpriteKey key;
    memset(&key, 0, sizeof(key));
    key.kind = kind;
    key.width = w;
    key.height = h;
    key.radius = radius;
    key.top = top;
    key.bottom = bottom;
    art_draw(art, &key, x - w * grow / 2, y - h * grow / 2, w * (1 + grow), h * (1 + grow), alpha);
}

static void art_icon(Art *art, Icon icon, float x, float y, int size, SDL_Color color, float alpha) {
    SpriteKey key;
    memset(&key, 0, sizeof(key));
    key.kind = SPRITE_ICON;
    key.icon = icon;
    key.width = key.height = size;
    key.top = key.bottom = color;
    art_draw(art, &key, x, y, (float)size, (float)size, alpha);
}

/* A large layered sign around its centre. It grows with its tile. */
static void art_glyph_icon(Art *art, Icon icon, float x, float y, int size, float grow, SDL_Color color, float alpha) {
    SpriteKey key;
    memset(&key, 0, sizeof(key));
    key.kind = SPRITE_GLYPH;
    key.icon = icon;
    key.width = key.height = size;
    key.top = key.bottom = color;
    float full = (float)size * (1 + grow);
    art_draw(art, &key, x - full / 2, y - full / 2, full, full, alpha);
}

/* Fit a picture into a rounded card, cropping its edges and shading the lower part for text. */
static SDL_Texture *art_picture(Art *art, const SDL_Surface *picture, int w, int h, int radius, bool shaded) {
    int width = (int)lroundf(w * art->scale), height = (int)lroundf(h * art->scale);
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return NULL;
    float ratio = fminf((float)picture->w / width, (float)picture->h / height);
    float left = (picture->w - width * ratio) / 2, top = (picture->h - height * ratio) / 2;
    for (int py = 0; py < height; ++py) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + py * surface->pitch);
        float sy = top + (py + 0.5f) * ratio - 0.5f, down = (py + 0.5f) / height;
        sy = sy < 0 ? 0 : sy > picture->h - 1.001f ? picture->h - 1.001f : sy;
        int y0 = (int)sy;
        float fy = sy - y0, shade = !shaded || down < 0.35f ? 1.0f : 1.0f - (down - 0.35f) * 1.18f;
        const Uint32 *a = (const Uint32 *)((Uint8 *)picture->pixels + y0 * picture->pitch);
        const Uint32 *b = (const Uint32 *)((Uint8 *)picture->pixels + (y0 + 1) * picture->pitch);
        for (int px = 0; px < width; ++px) {
            float sx = left + (px + 0.5f) * ratio - 0.5f;
            sx = sx < 0 ? 0 : sx > picture->w - 1.001f ? picture->w - 1.001f : sx;
            int x0 = (int)sx;
            float fx = sx - x0, channel[3];
            for (int c = 0; c < 3; ++c) {
                int shift = 16 - c * 8;
                float upper = (a[x0] >> shift & 255) * (1 - fx) + (a[x0 + 1] >> shift & 255) * fx;
                float lower = (b[x0] >> shift & 255) * (1 - fx) + (b[x0 + 1] >> shift & 255) * fx;
                channel[c] = (upper * (1 - fy) + lower * fy) * shade + 9 * (1 - shade);
            }
            float distance = sd_box((px + 0.5f) / art->scale - w / 2.0f, (py + 0.5f) / art->scale - h / 2.0f,
                                    w / 2.0f, h / 2.0f, (float)radius);
            row[px] = art_pixel(channel[0], channel[1], channel[2], art_coverage(distance, art->scale));
        }
    }
    return art_texture(art->renderer, surface);
}

/* Minimal QOI decoder for the embedded, trusted RGB pictures. */
static SDL_Surface *art_embedded(const unsigned char *data, int size) {
    const unsigned char *end = data + size - 8;
    int width = data[6] << 8 | data[7], height = data[10] << 8 | data[11];
    data += 14;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return NULL;
    Uint8 table[64][3] = {{0}}, r = 0, g = 0, b = 0;
    int run = 0;
    for (int y = 0; y < height; ++y) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        for (int x = 0; x < width; ++x) {
            if (run > 0) {
                --run;
            } else if (data < end) {
                Uint8 code = *data++;
                if (code == 0xfe) {
                    r = data[0];
                    g = data[1];
                    b = data[2];
                    data += 3;
                } else if (code >> 6 == 0) {
                    r = table[code][0];
                    g = table[code][1];
                    b = table[code][2];
                } else if (code >> 6 == 1) {
                    r = (Uint8)(r + (code >> 4 & 3) - 2);
                    g = (Uint8)(g + (code >> 2 & 3) - 2);
                    b = (Uint8)(b + (code & 3) - 2);
                } else if (code >> 6 == 2) {
                    int green = (code & 63) - 32, rest = *data++;
                    r = (Uint8)(r + green - 8 + (rest >> 4));
                    g = (Uint8)(g + green);
                    b = (Uint8)(b + green - 8 + (rest & 15));
                } else {
                    run = code & 63;
                }
                Uint8 *slot = table[(r * 3 + g * 5 + b * 7 + 255 * 11) % 64];
                slot[0] = r;
                slot[1] = g;
                slot[2] = b;
            }
            row[x] = 0xff000000u | (Uint32)r << 16 | (Uint32)g << 8 | b;
        }
    }
    return surface;
}

/* Mix rows as pairs of channels. Keep and add run from 0 to 256 and sum to at most 256. */
static void art_mix_row(Uint32 *restrict target, const Uint32 *restrict source, int count, Uint32 keep, Uint32 add) {
    for (int x = 0; x < count; ++x) {
        Uint32 rb = ((target[x] & 0xff00ff) * keep + (source[x] & 0xff00ff) * add) >> 8 & 0xff00ff;
        Uint32 g = ((target[x] >> 8 & 0xff) * keep + (source[x] >> 8 & 0xff) * add) & 0xff00;
        target[x] = 0xff000000u | rb | g;
    }
}

/* Lay a part of a picture of the size of the screen, darkened by dim, over the same part of the screen. */
static void art_layer_part(Art *art, SDL_Texture *texture, const SDL_Surface *picture, SDL_Rect area, float dim, float alpha) {
    if (alpha <= 0.004f) return;
    if (art->canvas) {
        SDL_RenderFlush(art->renderer);
        Uint32 weight = (Uint32)(alpha * 256.0f), add = (Uint32)(alpha * (1 - dim) * 256.0f);
        if (theme_light && dim > 0) {
            Uint32 rest = weight - add, rb = 0xe800f0 * rest >> 8 & 0xff00ff, g = 0xea * rest & 0xff00;
            for (int y = area.y; y < area.y + area.h; ++y) {
                Uint32 *target = (Uint32 *)((Uint8 *)art->canvas->pixels + y * art->canvas->pitch) + area.x;
                art_mix_row(target, (const Uint32 *)((const Uint8 *)picture->pixels + y * picture->pitch) + area.x, area.w, 256 - weight, add);
                for (int x = 0; x < area.w; ++x) target[x] += rb | g;
            }
            return;
        }
        for (int y = area.y; y < area.y + area.h; ++y) {
            Uint32 *target = (Uint32 *)((Uint8 *)art->canvas->pixels + y * art->canvas->pitch) + area.x;
            const Uint32 *source = (const Uint32 *)((const Uint8 *)picture->pixels + y * picture->pitch) + area.x;
            if (add >= 256) memcpy(target, source, (size_t)area.w * 4);
            else art_mix_row(target, source, area.w, 256 - weight, add);
        }
        return;
    }
    if (theme_light && dim > 0) {
        /* Light pages fade to light: first a part of that, then the picture over it, together as solid as alpha. */
        float over = alpha * (1 - dim), under = over < 1 ? 1 - (1 - alpha) / (1 - over) : 0;
        SDL_SetRenderDrawBlendMode(art->renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(art->renderer, 232, 234, 240, (Uint8)(under * 255 + 0.5f));
        SDL_RenderFillRect(art->renderer, &area);
        alpha = over;
        dim = 0;
    }
    Uint8 light = (Uint8)((1 - dim) * 255);
    SDL_SetTextureBlendMode(texture, alpha >= 1 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    SDL_SetTextureAlphaMod(texture, (Uint8)(alpha * 255));
    SDL_SetTextureColorMod(texture, light, light, light);
    SDL_RenderCopy(art->renderer, texture, &area, &area);
}

/* The same for the area from top down. */
static void art_layer(Art *art, SDL_Texture *texture, const SDL_Surface *picture, int top, float dim, float alpha) {
    art_layer_part(art, texture, picture, (SDL_Rect){0, top, ART_WIDTH, ART_HEIGHT - top}, dim, alpha);
}

/* How far a large picture has given way to the pale grey at the bottom of a light page. */
static float picture_leave(int y) {
    float t = SDL_clamp((float)(y - 396) / 130, 0, 1);
    return t * t * (3 - 2 * t);
}

/*
 * Nearly black, with a trace of warm light at one corner and of cool light at the other. A little noise hides the steps.
 * By day it is a pale grey instead.
 */
static SDL_Surface *art_quiet_picture(bool day) {
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, ART_WIDTH, ART_HEIGHT, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return NULL;
    Uint32 noise = 2463534242u;
    for (int y = 0; y < ART_HEIGHT; ++y) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        float v = (float)y / ART_HEIGHT;
        for (int x = 0; x < ART_WIDTH; ++x) {
            float u = (float)x / ART_WIDTH;
            float warm = 1 - ((u - 0.12f) * (u - 0.12f) * 1.9f + v * v * 1.6f), cool = 1 - ((u - 0.9f) * (u - 0.9f) * 1.9f + (v - 1) * (v - 1) * 1.6f);
            warm = warm > 0 ? warm * warm : 0;
            cool = cool > 0 ? cool * cool : 0;
            noise ^= noise << 13;
            noise ^= noise >> 17;
            noise ^= noise << 5;
            float grain = (float)(noise & 255) / 256.0f, base = 17 - 5 * v;
            Uint32 red = (Uint32)(base + 17 * warm + 2 * cool + grain), green = (Uint32)(base + 0.5f + 13 * warm + 5 * cool + grain),
                   blue = (Uint32)(base + 3.5f + 12 * warm + 11 * cool + grain);
            if (day) {
                red = (Uint32)(226 - 12 * v + 14 * warm + 2 * cool + grain);
                green = (Uint32)(229 - 11 * v + 8 * warm + 6 * cool + grain);
                blue = (Uint32)(236 - 9 * v + 14 * cool + grain);
            }
            row[x] = 0xff000000u | red << 16 | green << 8 | blue;
        }
    }
    return surface;
}

/* The landscape by day: the same light and shade in other colours, which leave to the pale grey of the pages below. */
static void art_wallpaper_day(SDL_Surface *surface) {
    for (int y = 0; y < surface->h; ++y) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        float leave = picture_leave(y);
        for (int x = 0; x < surface->w; ++x) {
            float light = (float)((row[x] >> 16 & 255) * 2 + (row[x] >> 8 & 255)) / 765.0f;
            light = powf(light, 0.75f);
            float r = 56 + 200 * light, g = 76 + 142 * light, b = 114 + 70 * light;
            row[x] = art_pixel(r + (232 - r) * leave, g + (234 - g) * leave, b + (240 - b) * leave, 1);
        }
    }
}

static bool art_day(Art *art) {
    if (art->day_wallpaper || art->day_backdrop) return true;
    SDL_Surface *wallpaper = art_embedded(fos_wallpaper, fos_wallpaper_size), *quiet = art_quiet_picture(true);
    if (!wallpaper || !quiet) {
        SDL_FreeSurface(wallpaper);
        SDL_FreeSurface(quiet);
        return false;
    }
    art_wallpaper_day(wallpaper);
    if (art->canvas) {
        art->day_wallpaper = wallpaper;
        art->day_quiet_picture = quiet;
        return true;
    }
    art->day_backdrop = art_texture(art->renderer, wallpaper);
    art->day_quiet = art_texture(art->renderer, quiet);
    return art->day_backdrop && art->day_quiet;
}

static void art_backdrop(Art *art, int top, float dim, float alpha) {
    if (theme_light && art_day(art)) art_layer(art, art->day_backdrop, art->day_wallpaper, top, dim, alpha);
    else art_layer(art, art->backdrop, art->wallpaper, top, dim, alpha);
}

static void art_quiet_part(Art *art, SDL_Rect area, float dim, float alpha) {
    if (theme_light && art_day(art)) art_layer_part(art, art->day_quiet, art->day_quiet_picture, area, 0, alpha);
    else art_layer_part(art, art->quiet, art->quiet_picture, area, dim, alpha);
}

static void art_quiet(Art *art, int top, float dim, float alpha) {
    art_quiet_part(art, (SDL_Rect){0, top, ART_WIDTH, ART_HEIGHT - top}, dim, alpha);
}

static bool art_open(Art *art, SDL_Renderer *renderer, SDL_Surface *canvas, float scale) {
    art->renderer = renderer;
    art->canvas = canvas;
    art->scale = scale;
    art->wallpaper = art_embedded(fos_wallpaper, fos_wallpaper_size);
    art->quiet_picture = art_quiet_picture(false);
    if (!art->wallpaper || !art->quiet_picture) return false;
    if (canvas) return true;
    art->backdrop = art_texture(renderer, art->wallpaper);
    art->quiet = art_texture(renderer, art->quiet_picture);
    art->wallpaper = art->quiet_picture = NULL;
    return art->backdrop && art->quiet;
}

static void art_close(Art *art) {
    for (int i = 0; i < ART_SPRITES; ++i)
        if (art->sprites[i].texture) SDL_DestroyTexture(art->sprites[i].texture);
    if (art->backdrop) SDL_DestroyTexture(art->backdrop);
    if (art->quiet) SDL_DestroyTexture(art->quiet);
    if (art->day_backdrop) SDL_DestroyTexture(art->day_backdrop);
    if (art->day_quiet) SDL_DestroyTexture(art->day_quiet);
    SDL_FreeSurface(art->day_wallpaper);
    SDL_FreeSurface(art->day_quiet_picture);
    SDL_FreeSurface(art->wallpaper);
    SDL_FreeSurface(art->quiet_picture);
}

/* A slightly soft spring. Returns true while it still moves. */
static bool spring_step(Spring *spring, float target, float seconds, float rest) {
    const float stiffness = 420.0f, damping = 38.0f;
    while (seconds > 0) {
        float step = seconds > 0.004f ? 0.004f : seconds;
        spring->velocity += (stiffness * (target - spring->value) - damping * spring->velocity) * step;
        spring->value += spring->velocity * step;
        seconds -= step;
    }
    if (fabsf(target - spring->value) < rest && fabsf(spring->velocity) < rest * 12) {
        spring->value = target;
        spring->velocity = 0;
        return false;
    }
    return true;
}

static float art_ease(Uint64 start, float duration) {
    float t = (float)(SDL_GetTicks64() - start) / duration;
    if (t >= 1.0f) return 1.0f;
    return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

#endif
