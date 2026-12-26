#ifndef FOS_LAUNCH_H
#define FOS_LAUNCH_H

/*
 * How an app opens: its tile grows until it fills the screen, the app is opened behind it,
 * and then the plate fades away. Without animations the app opens at once.
 */

#define LAUNCH_GROW 300
#define LAUNCH_HOLD 160
#define LAUNCH_FADE 260
#define LAUNCH_MARK 150

static void app_run_open(Shell *shell, const char *id);

static void launch_go(Shell *shell, const Tile *tile) {
    if (tile->page == PAGE_APP) app_run_open(shell, tile->id);
    else page_open(shell, tile->page, 1);
}

/* From is where the tile stands now. Without it the plate comes from the middle. */
static void launch_open(Shell *shell, const Tile *tile, const SDL_FRect *from) {
    const Tile chosen = *tile; /* Opening it may collect the tiles again. */
    if (shell->lite || shell->self_test || (chosen.page != PAGE_APP && chosen.page != PAGE_MUSIC)) {
        launch_go(shell, &chosen);
        return;
    }
    shell->launch.tile = chosen;
    shell->launch.from = from ? *from : (SDL_FRect){(UI_WIDTH - TILE_W) / 2.0f, (UI_HEIGHT - TILE_H) / 2.0f, TILE_W, TILE_H};
    shell->launch.at = SDL_GetTicks64();
    shell->launch.waiting = true;
    shell->launch.covers = false;
    shell->animating = true;
}

/* Until the app is open, no key goes to the page below. Back and Home call it off. */
static bool launch_key(Shell *shell, SDL_Keycode key) {
    if (!shell->launch.waiting) return false;
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE || key == SDLK_HOME || key == SDLK_AC_HOME) {
        shell->launch.waiting = false;
        shell->launch.at = 0;
        motion_start(shell);
    }
    return true;
}

/* Opening may take a moment, so it waits until a picture with the full plate has been shown. */
static void launch_step(Shell *shell) {
    if (!shell->launch.waiting) return;
    if (shell->player.active || shell->saver || shell->who.open || shell->quick.open || shell->setup || shell->dialog.kind) {
        shell->launch.waiting = false; /* Something else came in between. */
        shell->launch.at = 0;
    } else if (shell->launch.covers) {
        shell->launch.waiting = false;
        launch_go(shell, &shell->launch.tile);
        shell->launch.at = SDL_GetTicks64();
    }
}

/* A rounded plate of any size. The sprites would have to be made anew for every step. */
static void launch_plate(Shell *shell, SDL_FRect area, float radius, SDL_Color top, SDL_Color bottom, float alpha) {
    enum { STEPS = 8, POINTS = 4 * (STEPS + 1) };
    SDL_Vertex points[POINTS + 1];
    int order[POINTS * 3];
    for (int i = 0; i <= POINTS; ++i) {
        float x = area.x + area.w / 2, y = area.y + area.h / 2;
        if (i < POINTS) {
            int corner = i / (STEPS + 1);
            float angle = ((float)corner + (float)(i % (STEPS + 1)) / STEPS) * 1.5708f;
            x = (corner == 0 || corner == 3 ? area.x + area.w - radius : area.x + radius) + radius * cosf(angle);
            y = (corner < 2 ? area.y + area.h - radius : area.y + radius) + radius * sinf(angle);
            order[i * 3] = POINTS;
            order[i * 3 + 1] = i;
            order[i * 3 + 2] = (i + 1) % POINTS;
        }
        float down = SDL_clamp((y - area.y) / area.h, 0, 1);
        points[i] = (SDL_Vertex){{x, y}, {(Uint8)(top.r + (bottom.r - top.r) * down), (Uint8)(top.g + (bottom.g - top.g) * down),
                                          (Uint8)(top.b + (bottom.b - top.b) * down), (Uint8)(255 * alpha)}, {0, 0}};
    }
    SDL_SetRenderDrawBlendMode(shell->renderer, alpha < 1 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_RenderGeometry(shell->renderer, NULL, points, POINTS + 1, order, POINTS * 3);
}

static SDL_Color launch_shade(SDL_Color color, float light) {
    return (SDL_Color){(Uint8)(color.r * light), (Uint8)(color.g * light), (Uint8)(color.b * light), 255};
}

/* Over everything else, once per picture. */
static void launch_draw(Shell *shell) {
    if (!shell->launch.at) return;
    const Tile *tile = &shell->launch.tile;
    const SDL_FRect *from = &shell->launch.from;
    float age = (float)(SDL_GetTicks64() - shell->launch.at), grown = 1, alpha = 1;
    if (shell->launch.waiting) {
        float left = 1 - fminf(1, age / LAUNCH_GROW);
        grown = 1 - left * left * left;
        shell->launch.covers = left <= 0;
    } else if (age >= LAUNCH_HOLD + LAUNCH_FADE || shell->player.active || shell->saver || shell->who.open || shell->quick.open) {
        shell->launch.at = 0;
        return;
    } else if (age > LAUNCH_HOLD) {
        alpha = 1 - (age - LAUNCH_HOLD) / LAUNCH_FADE;
        alpha = alpha * alpha * (3 - 2 * alpha);
    }
    /* A whole screen in the colour of a tile is too bright in a dark room. A pale plate stays, for the sake of its logo. */
    SDL_Color mark = plate_ink(tile->top);
    bool dark = mark.r > 128;
    SDL_FRect area = {from->x * (1 - grown), from->y * (1 - grown), from->w + (UI_WIDTH - from->w) * grown, from->h + (UI_HEIGHT - from->h) * grown};
    launch_plate(shell, area, 22 * (1 - grown), launch_shade(tile->top, dark ? 1 - 0.35f * grown : 1), launch_shade(tile->bottom, dark ? 1 - 0.62f * grown : 1), alpha);
    float first = from->w * 0.4f, size = (first + (LAUNCH_MARK - first) * grown) * (1 + 0.08f * (1 - alpha));
    float x = area.x + area.w / 2, y = area.y + area.h / 2;
    if (tile->logo) draw_logo(shell, tile->logo, tile->icon, x - size / 2, y - size / 2, size, mark, alpha * alpha);
    else art_glyph_icon(&shell->art, tile->icon, x, y, LAUNCH_MARK, size / LAUNCH_MARK - 1, mark, alpha * alpha);
    shell->animating = true;
}

#endif
