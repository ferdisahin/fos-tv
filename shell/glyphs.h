#ifndef FOS_GLYPHS_H
#define FOS_GLYPHS_H

/*
 * The large signs of the app tiles and of the settings: filled shapes in up to three layers of frosted glass,
 * where the ones behind shine through. The thin icons of art.h are for buttons and lists.
 * Included by art.h after the distance helpers.
 */

#define GLYPH_LAYERS 4

typedef struct {
    float distance;
    float top, bottom; /* How solid the layer is at its upper and lower end. */
} GlyphLayer;

/* Distance to a filled shape with straight edges. */
static float sd_polygon(float x, float y, const float *points, int count) {
    float nearest = 1e6f;
    bool inside = false;
    for (int i = 0, j = count - 1; i < count; j = i++) {
        float ax = points[i * 2], ay = points[i * 2 + 1], bx = points[j * 2], by = points[j * 2 + 1];
        nearest = fminf(nearest, sd_line(x, y, ax, ay, bx, by));
        if ((ay > y) != (by > y) && x < (bx - ax) * (y - ay) / (by - ay) + ax) inside = !inside;
    }
    return inside ? -nearest : nearest;
}
#define POLYGON(x, y, ...) sd_polygon(x, y, (const float[]){__VA_ARGS__}, (int)(sizeof((const float[]){__VA_ARGS__}) / sizeof(float) / 2))

static float sd_play(float x, float y, float size) {
    return POLYGON(x, y, -0.62f * size, -0.86f * size, 0.86f * size, 0, -0.62f * size, 0.86f * size) - size * 0.2f;
}

/* The layers of a sign at one point, from the back to the front. Returns how many. */
static int glyph_layers(int icon, float x, float y, GlyphLayer *layer) {
    float r = sqrtf(x * x + y * y), d;
    int count = 0;
    #define LAYER(value, above, below) layer[count++] = (GlyphLayer){value, above, below}
    switch (icon) {
        case ICON_FILM: {
            const float cosine = 0.9659f, sine = 0.2588f;
            float px = x + 20, py = y + 5.5f, along = px * cosine - py * sine, across = px * sine + py * cosine;
            LAYER(sd_box(x, y - 8.5f, 21, 13, 4.5f), 0.7f, 0.5f);
            float bar = sd_box(along - 19.5f, across + 4.2f, 20.5f, 4.2f, 2);
            float stripe = fabsf(remainderf(along + across * 0.8f - 2.5f, 13.2f)) - 2.1f;
            LAYER(fmaxf(bar, -stripe), 1, 0.96f);
            LAYER(sd_play(x - 0.8f, y - 8.5f, 7.2f), 1, 0.94f);
            break;
        }
        case ICON_TV:
            d = sd_box(x, y - 4.5f, 22, 14.5f, 6);
            LAYER(PATH(x, y, -9, -20, 0, -10, 9, -20) - 1.9f, 1, 1);
            LAYER(d, 0.7f, 0.5f);
            d = fminf(sd_arc(fabsf(x), y - 4.5f, 7.6f, 0.75f), sd_arc(fabsf(x), y - 4.5f, 13.6f, 0.66f)) - 1.7f;
            LAYER(fminf(d, sd_circle(x, y - 4.5f, 3.2f)), 1, 1);
            break;
        case ICON_CAST: {
            float px = x + 21, py = 16.5f - y, away = hypotf(px, py);
            LAYER(fmaxf(sd_box(x, y, 23, 17.5f, 5.5f), 22.5f - away), 0.62f, 0.42f);
            d = away - 4;
            for (int i = 0; i < 2; ++i) {
                float far = 10 + 7.6f * (float)i;
                d = fminf(d, (px >= 0 && py >= 0 ? fabsf(away - far) : fminf(hypotf(px - far, py), hypotf(px, py - far))) - 1.9f);
            }
            LAYER(d, 1, 0.96f);
            break;
        }
        case ICON_DISC: {
            float away = hypotf(x, y);
            LAYER(fmaxf(away - 23, 4 - away), 0.62f, 0.42f);
            LAYER(fminf(sd_arc((x - y) * 0.7071f, (x + y) * 0.7071f, 15.5f, 0.42f), sd_arc((y - x) * 0.7071f, (x + y) * 0.7071f, 15.5f, 0.42f)) - 1.9f, 1, 0.96f);
            LAYER(fmaxf(away - 8.5f, 4 - away), 1, 0.9f);
            break;
        }
        case ICON_GAMEPAD: {
            /* Two grips behind the body, then the cross and the buttons. */
            LAYER(fminf(sd_line(x, y, -14, -2, -18, 12), sd_line(x, y, 14, -2, 18, 12)) - 6.5f, 0.66f, 0.44f);
            LAYER(sd_box(x, y + 2, 23, 13, 12), 0.62f, 0.5f);
            float cross = fminf(sd_box(x + 10, y + 2, 6.6f, 2.3f, 1.2f), sd_box(x + 10, y + 2, 2.3f, 6.6f, 1.2f));
            LAYER(fminf(cross, fminf(sd_circle(x - 6.5f, y - 1, 3.1f), sd_circle(x - 13.5f, y + 5, 3.1f))), 1, 0.95f);
            break;
        }
        case ICON_PERSON:
            LAYER(fmaxf(hypotf(x * 0.86f, y - 22) - 18, y - 21), 0.72f, 0.5f);
            LAYER(sd_circle(x, y + 9, 10.5f), 1, 0.9f);
            break;
        case ICON_PHOTO: {
            /* A sun and two mountains in front of a frame. */
            float frame = sd_box(x, y, 23, 18.5f, 6);
            LAYER(frame, 0.62f, 0.38f);
            LAYER(sd_circle(x + 10.5f, y + 7.5f, 4.6f), 1, 1);
            LAYER(fmaxf(POLYGON(x, y, 8, -4, 28, 19, -12, 19) - 1.5f, frame), 0.72f, 0.62f);
            LAYER(fmaxf(POLYGON(x, y, -7, 2, 10, 19, -24, 19) - 1.5f, frame), 1, 0.94f);
            break;
        }
        case ICON_NOTE: {
            /* One shape: stems that end inside the heads must not shine through them. */
            const float cosine = 0.9397f, sine = 0.342f;
            d = 1e6f;
            for (int i = 0; i < 2; ++i) {
                float px = x - (i ? 10.7f : -13.6f), py = y - (i ? 11.2f : 16.2f), along = (px * cosine - py * sine) / 7.6f, across = (px * sine + py * cosine) / 5.7f;
                d = fminf(d, (hypotf(along, across) - 1) * 5.7f);
            }
            d = fminf(d, POLYGON(x, y, -9.6f, -13.4f, 17.2f, -19.4f, 17.2f, -11.2f, -9.6f, -5.2f) - 0.9f);
            d = fminf(d, fminf(POLYGON(x, y, -9.6f, -13.4f, -7, -13.4f, -7, 15.4f, -9.6f, 15.4f), POLYGON(x, y, 14.6f, -18.8f, 17.2f, -18.8f, 17.2f, 10.4f, 14.6f, 10.4f)) - 0.9f);
            LAYER(d, 1, 0.9f);
            break;
        }
        case ICON_FOLDER:
            LAYER(fminf(sd_box(x, y + 1, 20.5f, 14, 4), sd_box(x + 10.5f, y + 13.5f, 10, 5.5f, 3.5f)), 0.72f, 0.5f);
            LAYER(sd_box(x, y - 5, 22, 13, 4.5f), 0.98f, 0.82f);
            break;
        case ICON_STORE:
            d = 1e6f;
            for (int i = 0; i < 3; ++i) d = fminf(d, sd_box(x - (i == 1 ? 10.6f : -10.6f), y - (i == 2 ? 10.6f : -10.6f), 8.8f, 8.8f, 3.4f));
            LAYER(d, 1, 0.84f);
            LAYER(sd_box(x - 10.6f, y - 10.6f, 8.8f, 8.8f, 3.4f), 0.44f, 0.34f);
            LAYER(fminf(sd_line(x, y, 10.6f, 6, 10.6f, 15.2f), sd_line(x, y, 6, 10.6f, 15.2f, 10.6f)) - 1.5f, 1, 1);
            break;
        case ICON_GEAR: {
            float step = (float)M_PI / 6, angle = atan2f(y, x);
            angle -= step * roundf(angle / step);
            float px = r * cosf(angle), py = fabsf(r * sinf(angle));
            float tooth = sd_box(px - 18, py, 4.2f, 2.9f - (px - 14) * 0.12f, 1);
            LAYER(fmaxf(fminf(r - 17.8f, tooth), 12.6f - r), 1, 0.86f);
            LAYER(fmaxf(r - 13.2f, 4.6f - r), 0.5f, 0.4f);
            float spoke = (float)M_PI * 2 / 3, turn = atan2f(x, -y);
            turn -= spoke * roundf(turn / spoke);
            d = sd_box(r * cosf(turn) - 9, r * sinf(turn), 5, 1.5f, 0.6f);
            LAYER(fminf(d, fmaxf(r - 6.6f, 3.4f - r)), 1, 0.94f);
            break;
        }
        case ICON_GLOBE:
            LAYER(r - 21, 0.56f, 0.34f);
            d = fminf(fabsf(r - 19.2f), fmaxf(fminf(fabsf(y), fabsf(hypotf(x * 1.9f, y) - 19.2f) / 1.45f), r - 19.2f));
            LAYER(d - 1.7f, 1, 0.92f);
            break;
        case ICON_RADIO:
            LAYER(sd_box(x, y - 6, 22, 14, 5.5f), 0.62f, 0.42f);
            d = fminf(sd_line(x, y, -15, -10, 13, -20) - 1.6f, sd_circle(x - 13.5f, y + 20, 2.6f));
            LAYER(fminf(d, fmaxf(sd_circle(x + 9.5f, y - 6, 8), 2.6f - hypotf(x + 9.5f, y - 6))), 1, 0.92f);
            LAYER(fminf(sd_line(x, y, 5, 0.5f, 15.5f, 0.5f), fminf(sd_line(x, y, 5, 6, 15.5f, 6), sd_line(x, y, 5, 11.5f, 11, 11.5f))) - 1.5f, 1, 1);
            break;
        case ICON_WIFI:
            LAYER(sd_arc(16 - y, x, 30, 0.78f) - 2.7f, 0.5f, 0.42f);
            LAYER(sd_arc(16 - y, x, 20, 0.78f) - 2.7f, 0.8f, 0.7f);
            LAYER(fminf(sd_arc(16 - y, x, 10.2f, 0.78f) - 2.7f, sd_circle(x, y - 15.2f, 3.2f)), 1, 0.96f);
            break;
        case ICON_SPEAKER:
            LAYER(sd_arc(x, y, 19, 0.72f) - 2, 0.6f, 0.44f);
            LAYER(sd_arc(x, y, 11, 0.72f) - 2, 0.86f, 0.72f);
            LAYER(POLYGON(x, y, -20, -6, -13, -6, -2.5f, -15.5f, -2.5f, 15.5f, -13, 6, -20, 6) - 1.8f, 1, 0.88f);
            break;
        case ICON_DISPLAY:
            d = sd_box(x, y + 3.5f, 22.5f, 14.5f, 4.5f);
            LAYER(d, 0.56f, 0.34f);
            LAYER(fminf(fabsf(d + 1.7f) - 1.7f, sd_box(x, y - 18, 10, 1.8f, 1.8f)), 1, 0.9f);
            break;
        case ICON_DISK:
            LAYER(sd_box(x, y, 21, 15.5f, 5.5f), 0.62f, 0.42f);
            LAYER(fmaxf(sd_box(x, y - 7, 21, 8.5f, 5), 2.4f - hypotf(x - 13, y - 7)), 1, 0.86f);
            break;
        case ICON_CHIP: {
            float side = 1e6f;
            for (int i = -1; i <= 1; ++i)
                side = fminf(side, fminf(sd_line(fabsf(x), y, 14, i * 7.4f, 20.5f, i * 7.4f), sd_line(x, fabsf(y), i * 7.4f, 14, i * 7.4f, 20.5f)));
            LAYER(side - 1.6f, 0.95f, 0.85f);
            LAYER(sd_box(x, y, 15.5f, 15.5f, 4.5f), 0.6f, 0.42f);
            LAYER(sd_box(x, y, 7.6f, 7.6f, 2.4f), 1, 0.9f);
            break;
        }
        default:
            LAYER(sd_icon(icon, x, y) - 0.7f, 1, 0.88f);
    }
    #undef LAYER
    return count;
}

#endif
