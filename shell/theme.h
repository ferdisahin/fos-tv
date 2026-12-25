#ifndef FOS_THEME_H
#define FOS_THEME_H

/*
 * The colours of the pages, dark or light. They are variables: draw_screen() chooses a set for the page, and what lies
 * over a film picture asks for the dark set while it is drawn. Films, the browser and the first setup are always dark.
 */

enum { THEME_DARK, THEME_LIGHT, THEME_AUTO, THEME_COUNT };
#define THEME_DAY_FROM 7
#define THEME_DAY_TO 19

/* The same in both: what is on coloured tiles and pictures, and on the bright panel of the focus. */
static const SDL_Color white = {255, 255, 255, 255};
static const SDL_Color ink = {18, 18, 22, 255};
static const SDL_Color quiet_ink = {88, 88, 96, 255};
static const SDL_Color bright_top = {250, 250, 252, 255}, bright_bottom = {234, 234, 239, 255};

typedef struct {
    SDL_Color strong, soft, muted, summary, amber; /* Words, from the clearest to the faintest. */
    SDL_Color glass_top, glass_bottom; /* Rows and panels. */
    SDL_Color sheet_top, sheet_bottom; /* Dialogs. */
    SDL_Color field, chip, chosen, track; /* A text field, a small button, a row that stays chosen, an empty bar. */
    SDL_Color key, key_wide, key_popup; /* The keyboard: letters, the keys around them, and what a long press offers. */
    SDL_Color dock_top, dock_bottom;
    SDL_Color glow, veil; /* Around the focus, and over the page behind a dialog. */
} Palette;

static const Palette palettes[2] = {
    {
        .strong = {244, 244, 247, 255}, .soft = {186, 186, 194, 255}, .muted = {142, 142, 152, 255}, .summary = {222, 222, 228, 255}, .amber = {240, 170, 104, 255},
        .glass_top = {40, 40, 48, 236}, .glass_bottom = {29, 29, 35, 236}, .sheet_top = {38, 38, 46, 255}, .sheet_bottom = {26, 26, 32, 255},
        .field = {14, 14, 18, 255}, .chip = {255, 255, 255, 36}, .chosen = {64, 64, 74, 235}, .track = {76, 76, 86, 255},
        .key = {62, 62, 73, 255}, .key_wide = {44, 44, 53, 255}, .key_popup = {84, 84, 97, 255},
        .dock_top = {168, 168, 178, 128}, .dock_bottom = {132, 132, 142, 128}, .glow = {255, 255, 255, 92}, .veil = {0, 0, 0, 168},
    }, {
        .strong = {24, 25, 31, 255}, .soft = {78, 81, 92, 255}, .muted = {104, 107, 119, 255}, .summary = {48, 50, 59, 255}, .amber = {186, 88, 10, 255},
        .glass_top = {255, 255, 255, 128}, .glass_bottom = {255, 255, 255, 108}, .sheet_top = {240, 241, 245, 255}, .sheet_bottom = {226, 228, 234, 255},
        .field = {255, 255, 255, 255}, .chip = {24, 25, 31, 26}, .chosen = {255, 255, 255, 215}, .track = {182, 185, 196, 255},
        .key = {255, 255, 255, 255}, .key_wide = {208, 211, 220, 255}, .key_popup = {255, 255, 255, 255},
        .dock_top = {255, 255, 255, 190}, .dock_bottom = {250, 251, 254, 166}, .glow = {30, 34, 54, 84}, .veil = {40, 44, 58, 120},
    },
};

static Palette theme; /* The set in use. */
static bool theme_light;

static void theme_use(bool light) {
    theme_light = light;
    theme = palettes[light];
}

/* Whether the pages are light with this choice at this hour. */
static bool theme_wants_light(int choice, int hour) {
    return choice == THEME_LIGHT || (choice == THEME_AUTO && hour >= THEME_DAY_FROM && hour < THEME_DAY_TO);
}

#endif
