#ifndef FOS_UI_H
#define FOS_UI_H

/* Page layout and drawing. Included by main.c after the Shell type. */

#define PAGE_X 56
#define PAGE_W 1168
#define PAGE_RIGHT (PAGE_X + PAGE_W)
#define NAV_BOTTOM 76
#define GRID_COLUMNS 6
#define POSTER_W 184
#define POSTER_H 124
#define POSTER_STEP 197
#define WIDE_W 280
#define WIDE_H 106
#define WIDE_STEP 296
#define TILE_W 132
#define TILE_H 76
#define TILE_STEP 148
#define FILE_TOP 214
#define FILE_STEP 59

static const SDL_Color white = {244, 244, 247, 255};
static const SDL_Color ink = {18, 18, 22, 255};
static const SDL_Color soft = {186, 186, 194, 255};
static const SDL_Color muted = {142, 142, 152, 255};
static const SDL_Color amber = {240, 170, 104, 255};
static const SDL_Color glass_top = {40, 40, 48, 236}, glass_bottom = {29, 29, 35, 236};
static const SDL_Color bright_top = {246, 246, 248, 255}, bright_bottom = {222, 222, 227, 255};
static const SDL_Color glow_color = {255, 255, 255, 92};

typedef struct {
    const char *name;
    Icon icon;
} Tab;

static const Tab tabs[PAGE_COUNT] = {
    {"Ana Sayfa", ICON_HOME}, {"Filmler", ICON_FILM}, {"Müzik", ICON_NOTE},
    {"Canlı TV", ICON_TV}, {"Dosyalar", ICON_FOLDER}, {"Ayarlar", ICON_GEAR},
};

typedef struct {
    const char *name;
    Icon icon;
    int page;
    int settings_tab;
    SDL_Color top;
    SDL_Color bottom;
} Shortcut;

static const Shortcut shortcuts[] = {
    {"Filmler", ICON_FILM, PAGE_FILMS, 0, {140, 40, 40, 245}, {74, 20, 26, 245}},
    {"Müzik", ICON_NOTE, PAGE_MUSIC, 0, {92, 54, 146, 245}, {46, 28, 82, 245}},
    {"Canlı TV", ICON_TV, PAGE_TV, 0, {34, 84, 140, 245}, {18, 40, 76, 245}},
    {"Dosyalar", ICON_FOLDER, PAGE_FILES, 0, {30, 104, 98, 245}, {16, 52, 54, 245}},
    {"Ağ", ICON_GLOBE, PAGE_SETTINGS, 2, {56, 62, 116, 245}, {30, 32, 64, 245}},
    {"Görüntü", ICON_DISPLAY, PAGE_SETTINGS, 3, {50, 50, 60, 245}, {30, 30, 37, 245}},
    {"Performans", ICON_GAUGE, PAGE_SETTINGS, 0, {50, 50, 60, 245}, {30, 30, 37, 245}},
    {"Güç", ICON_POWER, PAGE_SETTINGS, 4, {50, 50, 60, 245}, {30, 30, 37, 245}},
};
#define SHORTCUT_COUNT ((int)(sizeof(shortcuts) / sizeof(shortcuts[0])))

static const char *preferences[] = {"Otomatik", "Hafif", "Standart"};
static const char *settings_tabs[] = {"Performans", "Sistem", "Ağ ve Depolama", "Görüntü", "Güç"};
static const Icon settings_icons[] = {ICON_GAUGE, ICON_CHIP, ICON_GLOBE, ICON_DISPLAY, ICON_POWER};

static void fill(SDL_Renderer *renderer, int x, int y, int w, int h, SDL_Color color) {
    SDL_Rect area = {x, y, w, h};
    SDL_SetRenderDrawBlendMode(renderer, color.a < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &area);
}

/* Fonts and text */

static const int font_sizes[FONT_COUNT] = {54, 38, 24, 20, 20, 16};

static TTF_Font *open_fallback(int size) {
    const char *paths[] = {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/dejavu/DejaVuSans.ttf"};
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        TTF_Font *font = TTF_OpenFont(paths[i], size);
        if (font) return font;
    }
    return NULL;
}

static bool open_fonts(Shell *shell) {
    for (int i = 0; i < FONT_COUNT; ++i) {
        const unsigned char *data = i <= FONT_TITLE ? fos_font_display : i <= FONT_HEAD ? fos_font_strong : fos_font_text;
        int size = i <= FONT_TITLE ? fos_font_display_size : i <= FONT_HEAD ? fos_font_strong_size : fos_font_text_size;
        SDL_RWops *stream = SDL_RWFromConstMem(data, size);
        if (!stream) return false;
        shell->fonts[i] = TTF_OpenFontRW(stream, 1, (int)lroundf(font_sizes[i] * shell->art.scale));
        if (!shell->fonts[i]) return false;
        TTF_SetFontHinting(shell->fonts[i], TTF_HINTING_LIGHT_SUBPIXEL);
    }
    return true;
}

/* Inter covers Latin, Greek and Cyrillic. File names may need the wider DejaVu set. */
static TTF_Font *font_for(Shell *shell, int font, const char *value) {
    for (const unsigned char *c = (const unsigned char *)value; *c;) {
        Uint32 code = *c++;
        int extra = code >= 0xf0 ? 3 : code >= 0xe0 ? 2 : code >= 0xc0 ? 1 : 0;
        if (extra) code &= 0x3fu >> extra;
        while (extra-- > 0 && (*c & 0xc0) == 0x80) code = code << 6 | (*c++ & 0x3f);
        if (code < 0x80 || TTF_GlyphIsProvided32(shell->fonts[font], code)) continue;
        if (!shell->fallbacks[font])
            shell->fallbacks[font] = open_fallback((int)lroundf(font_sizes[font] * 0.93f * shell->art.scale));
        return shell->fallbacks[font] ? shell->fallbacks[font] : shell->fonts[font];
    }
    return shell->fonts[font];
}

/* Shorten text to a width, ending in an ellipsis. */
static void shorten(TTF_Font *font, char *value, size_t size, int limit) {
    int width = 0, extent = 0, count = 0;
    if (TTF_SizeUTF8(font, value, &width, NULL) != 0 || width <= limit) return;
    int dots = 0;
    TTF_SizeUTF8(font, "…", &dots, NULL);
    if (TTF_MeasureUTF8(font, value, limit - dots, &extent, &count) != 0) return;
    char *end = value;
    while (*end && count > 0) {
        ++end;
        while ((*end & 0xc0) == 0x80) ++end;
        --count;
    }
    while (end > value && end[-1] == ' ') --end;
    if ((size_t)(end - value) + 4 <= size) memcpy(end, "…", 4);
}

static TextSprite *text_sprite(Shell *shell, int font, const char *value, int limit, SDL_Color color) {
    if (!value[0]) return NULL;
    TextSprite *oldest = &shell->cache[0];
    for (int i = 0; i < TEXT_CACHE_SIZE; ++i) {
        TextSprite *item = &shell->cache[i];
        if (item->texture && item->font == font && item->limit == limit &&
            memcmp(&item->color, &color, sizeof(color)) == 0 && strcmp(item->value, value) == 0) {
            item->used = ++shell->cache_order;
            return item;
        }
        if (item->used < oldest->used) oldest = item;
    }
    TTF_Font *face = font_for(shell, font, value);
    char shown[264];
    snprintf(shown, sizeof(shown), "%.255s", value);
    if (limit > 0) shorten(face, shown, sizeof(shown), (int)(limit * shell->art.scale));
    SDL_Surface *surface = TTF_RenderUTF8_Blended(face, shown, color);
    if (!surface) return NULL;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(shell->renderer, surface);
    if (texture) {
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
        if (oldest->texture) SDL_DestroyTexture(oldest->texture);
        oldest->texture = texture;
        oldest->font = font;
        oldest->limit = limit;
        oldest->color = color;
        oldest->width = surface->w / shell->art.scale;
        oldest->height = surface->h / shell->art.scale;
        oldest->used = ++shell->cache_order;
        snprintf(oldest->value, sizeof(oldest->value), "%.255s", value);
    }
    SDL_FreeSurface(surface);
    return texture ? oldest : NULL;
}

static float text_width(Shell *shell, int font, const char *value) {
    TextSprite *sprite = text_sprite(shell, font, value, 0, white);
    return sprite ? sprite->width : 0;
}

/* Centre text vertically on y. Anchor 0 aligns left, 0.5 centres and 1 aligns right. */
static float text(Shell *shell, int font, const char *value, float x, float y, float anchor,
                  int limit, SDL_Color color, float alpha) {
    if (alpha <= 0.004f || y < -60 || y > UI_HEIGHT + 60) return 0;
    TextSprite *sprite = text_sprite(shell, font, value, limit, color);
    if (!sprite) return 0;
    SDL_FRect target = {roundf(x - sprite->width * anchor), roundf(y - sprite->height / 2), sprite->width, sprite->height};
    SDL_SetTextureAlphaMod(sprite->texture, (Uint8)((alpha > 1 ? 1 : alpha) * 255));
    SDL_RenderCopyF(shell->renderer, sprite->texture, NULL, &target);
    return sprite->width;
}

static void format_span(double seconds, char *output, size_t size) {
    int minutes = (int)((seconds > 0 ? seconds : 0) / 60 + 0.5);
    if (minutes >= 60) snprintf(output, size, "%d sa %d dk", minutes / 60, minutes % 60);
    else snprintf(output, size, "%d dk", minutes > 0 ? minutes : 1);
}

/* Layout: every page is a list of focusable rows below the navigation bar. */

static void add_row(Shell *shell, RowKind kind, int count, int y, int height, int first) {
    if (count > 0 && shell->row_count < ROW_LIMIT)
        shell->rows[shell->row_count++] = (Row){kind, count, y, height, first};
}

static bool is_library_page(int page) {
    return page == PAGE_MUSIC || page == PAGE_FILES;
}

static void layout(Shell *shell) {
    shell->row_count = 0;
    add_row(shell, ROW_NAV, PAGE_COUNT, 20, 42, 0);
    int films = shell->film_count;
    switch (shell->page) {
        case PAGE_HOME: {
            add_row(shell, ROW_HERO, 2, 246, 44, 0);
            add_row(shell, ROW_APPS, SHORTCUT_COUNT, 352, TILE_H, 0);
            int y = 490;
            if (shell->continue_count) {
                add_row(shell, ROW_CONTINUE, shell->continue_count, y, WIDE_H, 0);
                y += WIDE_H + 62;
            }
            if (films) add_row(shell, ROW_RECENT, films > 12 ? 12 : films, y, WIDE_H, 0);
            else add_row(shell, ROW_EMPTY, 1, y, WIDE_H, 0);
            break;
        }
        case PAGE_FILMS:
            if (!films) {
                add_row(shell, ROW_EMPTY, 1, 352, WIDE_H, 0);
                break;
            }
            add_row(shell, ROW_HERO, 1, 246, 44, 0);
            int y = 384;
            if (films > GRID_COLUMNS) {
                add_row(shell, ROW_RECENT, films > 12 ? 12 : films, y, POSTER_H, 0);
                y += POSTER_H + 72;
            }
            for (int first = 0; first < films; first += GRID_COLUMNS, y += POSTER_H + 18)
                add_row(shell, ROW_GRID, films - first > GRID_COLUMNS ? GRID_COLUMNS : films - first, y, POSTER_H, first);
            break;
        case PAGE_MUSIC:
        case PAGE_FILES:
            add_row(shell, ROW_LIST, 1, FILE_TOP, 0, 0);
            break;
        case PAGE_SETTINGS:
            add_row(shell, ROW_SETTINGS, 1, 236, 0, 0);
            break;
        default:
            break;
    }
    if (shell->row >= shell->row_count) shell->row = shell->row_count - 1;
    for (int i = 0; i < shell->row_count; ++i)
        if (shell->columns[i] >= shell->rows[i].count) shell->columns[i] = shell->rows[i].count - 1;
}

static float scroll_target(const Shell *shell) {
    const Row *row = &shell->rows[shell->row];
    int bottom = row->y + row->height + 34;
    return bottom > UI_HEIGHT ? (float)(bottom - UI_HEIGHT) : 0;
}

static int card_step(const Shell *shell) {
    return shell->page == PAGE_FILMS ? POSTER_STEP : WIDE_STEP;
}

static float slide_target(const Shell *shell, RowKind kind) {
    for (int i = 0; i < shell->row_count; ++i) {
        if (shell->rows[i].kind != kind) continue;
        int visible = PAGE_W / card_step(shell), past = shell->columns[i] - visible + 1;
        return past > 0 ? (float)(past * card_step(shell)) : 0;
    }
    return 0;
}

static void nav_place(Shell *shell, int index, float *x, float *width) {
    float widths[PAGE_COUNT], total = 0;
    for (int i = 0; i < PAGE_COUNT; ++i) total += widths[i] = text_width(shell, FONT_SMALL, tabs[i].name) + 66;
    *x = (UI_WIDTH - total) / 2;
    for (int i = 0; i < index; ++i) *x += widths[i];
    *width = widths[index];
}

static float dim_target(const Shell *shell) {
    bool scenic = shell->page == PAGE_HOME || shell->page == PAGE_FILMS;
    return !scenic ? 0.62f : scroll_target(shell) > 0 ? 0.55f : 0;
}

static float list_target(const Shell *shell) {
    return shell->page == PAGE_SETTINGS ? 236.0f + 58 * shell->settings_tab :
           FILE_TOP + (float)FILE_STEP * (shell->library.selected - shell->library.scroll);
}

/* Advance all motion by one frame, or jump to the end when animations are off. */
static void motion_step(Shell *shell, bool jump) {
    float nav_x, nav_w;
    nav_place(shell, shell->page, &nav_x, &nav_w);
    struct { Spring *spring; float target; float rest; } moves[] = {
        {&shell->nav_x, nav_x, 0.2f}, {&shell->nav_w, nav_w, 0.2f},
        {&shell->scroll, scroll_target(shell), 0.2f}, {&shell->dim, dim_target(shell), 0.004f},
        {&shell->list_y, list_target(shell), 0.2f},
        {&shell->continue_x, slide_target(shell, ROW_CONTINUE), 0.2f},
        {&shell->recent_x, slide_target(shell, ROW_RECENT), 0.2f},
    };
    Uint64 now = SDL_GetTicks64();
    float seconds = shell->animating ? (float)(now - shell->last_step) / 1000.0f : 0.016f;
    if (seconds > 0.05f) seconds = 0.05f;
    shell->last_step = now;
    bool moving = false;
    for (size_t i = 0; i < sizeof(moves) / sizeof(moves[0]); ++i) {
        if (jump) *moves[i].spring = (Spring){moves[i].target, 0};
        else moving = spring_step(moves[i].spring, moves[i].target, seconds, moves[i].rest) || moving;
    }
    shell->focus_ease = jump ? 1.0f : art_ease(shell->focus_changed, 170.0f);
    shell->page_ease = jump ? 1.0f : art_ease(shell->page_changed, 220.0f);
    shell->animating = moving || shell->focus_ease < 1 || shell->page_ease < 1;
}

static float focus_of(const Shell *shell, int row, int column) {
    if (shell->row == row && shell->columns[row] == column) return shell->focus_ease;
    if (shell->old_row == row && shell->old_column == column && shell->page_ease >= 1) return 1 - shell->focus_ease;
    return 0;
}

/* Shared pieces */

static void panel(Shell *shell, float x, float y, int w, int h, int radius, float focus, float grow, float alpha) {
    if (focus > 0.01f)
        art_shape(&shell->art, SPRITE_GLOW, x, y, w, h, radius, glow_color, glow_color, grow * focus, focus * alpha);
    if (focus < 0.99f)
        art_shape(&shell->art, SPRITE_PANEL, x, y, w, h, radius, glass_top, glass_bottom, grow * focus, alpha);
    if (focus > 0.01f)
        art_shape(&shell->art, SPRITE_PANEL, x, y, w, h, radius, bright_top, bright_bottom, grow * focus, focus * alpha);
}

static float button(Shell *shell, Icon icon, const char *name, float x, float y, float focus, float alpha) {
    int width = (int)text_width(shell, FONT_HEAD, name) + 76;
    SDL_Color color = focus > 0.5f ? ink : white;
    panel(shell, x, y, width, 44, 22, focus, 0.03f, alpha);
    art_icon(&shell->art, icon, x + 22, y + 11, 22, color, alpha);
    text(shell, FONT_HEAD, name, x + 54, y + 22, 0, 0, color, alpha);
    return width;
}

static void heading(Shell *shell, Icon icon, const char *name, float y) {
    art_icon(&shell->art, icon, PAGE_X, y - 11, 22, amber, 1);
    text(shell, FONT_HEAD, name, PAGE_X + 32, y, 0, 0, white, 1);
}

static void progress(Shell *shell, float x, float y, int width, double ratio) {
    ratio = ratio < 0 ? 0 : ratio > 1 ? 1 : ratio;
    fill(shell->renderer, (int)x, (int)y, width, 3, (SDL_Color){255, 255, 255, 64});
    fill(shell->renderer, (int)x, (int)y, (int)(width * ratio), 3, white);
}

static void film_card(Shell *shell, int index, float x, float y, int w, int h, float focus, bool wide) {
    if (y > UI_HEIGHT + 30 || y + h < 0 || x > UI_WIDTH + 30 || x + w < -30) return;
    Film *film = &shell->films[index];
    float grow = 0.045f * focus;
    SDL_FRect target = {x - w * grow / 2, y - h * grow / 2, w * (1 + grow), h * (1 + grow)};
    if (focus > 0.01f)
        art_shape(&shell->art, SPRITE_GLOW, x, y, w, h, 14, glow_color, glow_color, grow, focus);
    SDL_Texture **card = &film->cards[wide];
    if (!*card && film->picture) *card = art_picture(&shell->art, film->picture, w, h, 14);
    if (*card) {
        SDL_RenderCopyF(shell->renderer, *card, NULL, &target);
    } else {
        static const SDL_Color shades[][2] = {
            {{96, 62, 44, 255}, {32, 24, 24, 255}}, {{48, 62, 92, 255}, {22, 24, 34, 255}},
            {{82, 44, 60, 255}, {30, 20, 28, 255}}, {{44, 78, 76, 255}, {20, 28, 30, 255}},
        };
        const SDL_Color *shade = shades[film->item.key % 4];
        art_shape(&shell->art, SPRITE_PANEL, x, y, w, h, 14, shade[0], shade[1], grow, 1);
        art_icon(&shell->art, ICON_FILM, x + w - 46, y + 14, 30, white, 0.4f);
    }
    if (focus > 0.01f)
        art_shape(&shell->art, SPRITE_RING, x, y, w, h, 14, white, white, grow, focus);

    const ResumePoint *resume = resume_find(&shell->resume, film->item.key);
    char detail[64] = "";
    if (resume) {
        char span[32];
        format_span(resume->duration - resume->position, span, sizeof(span));
        snprintf(detail, sizeof(detail), "%s kaldı", span);
    } else if (film->item.duration > 0) {
        format_span(film->item.duration, detail, sizeof(detail));
    }
    int room = wide ? w - 76 : w - 28;
    if (wide) {
        text(shell, FONT_BODY, film->item.title, x + 15, y + h - (resume ? 49 : 40), 0, room, white, 1);
        text(shell, FONT_SMALL, detail, x + 15, y + h - (resume ? 27 : 18), 0, room, soft, 1);
        art_shape(&shell->art, SPRITE_PANEL, x + w - 49, y + h - 49, 36, 36, 18,
                  (SDL_Color){20, 20, 24, 190}, (SDL_Color){20, 20, 24, 190}, 0, 1);
        art_icon(&shell->art, ICON_PLAY, x + w - 40, y + h - 40, 18, white, 1);
    } else {
        text(shell, FONT_SMALL, film->item.title, x + 14, y + h - (resume ? 24 : 18), 0, room, white, 1);
    }
    if (resume) progress(shell, x + 15, y + h - 12, room, resume->position / resume->duration);
}

/* Navigation bar */

static void draw_nav(Shell *shell) {
    Art *art = &shell->art;
    art_icon(art, ICON_PLAY, PAGE_X - 4, 27, 28, amber, 1);
    float x = PAGE_X + 28;
    x += text(shell, FONT_CLOCK, "fos", x, 41, 0, 0, white, 1);
    text(shell, FONT_BODY, "TV", x + 6, 42, 0, 0, soft, 1);

    float focus = focus_of(shell, 0, shell->page);
    if (shell->row == 0) focus = shell->focus_ease > 0.5f || shell->old_row == 0 ? 1 : shell->focus_ease;
    const int pill = (int)lroundf(shell->nav_w.value);
    float width;
    nav_place(shell, shell->page, &x, &width);
    /* Stretch the resting pill while it slides, so only one sprite per tab is needed. */
    int base = (int)width;
    float stretch = (float)pill / base;
    SDL_Color idle = {70, 70, 80, 220};
    SpriteKey key;
    memset(&key, 0, sizeof(key));
    key.kind = SPRITE_PANEL;
    key.width = base;
    key.height = 42;
    key.radius = 21;
    key.top = key.bottom = idle;
    if (focus < 0.99f) art_draw(art, &key, shell->nav_x.value, 20, base * stretch, 42, 1);
    key.top = bright_top;
    key.bottom = bright_bottom;
    art_draw(art, &key, shell->nav_x.value, 20, base * stretch, 42, focus);
    for (int i = 0; i < PAGE_COUNT; ++i) {
        nav_place(shell, i, &x, &width);
        bool covered = focus > 0.5f && fabsf(x - shell->nav_x.value) < width * 0.45f;
        SDL_Color color = covered ? ink : i == shell->page ? white : soft;
        art_icon(art, tabs[i].icon, x + 19, 31, 20, color, 1);
        text(shell, FONT_SMALL, tabs[i].name, x + 47, 41, 0, 0, color, 1);
    }

    char clock[32] = "--:--";
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    if (local) strftime(clock, sizeof(clock), "%H:%M", local);
    x = PAGE_RIGHT - text(shell, FONT_CLOCK, clock, PAGE_RIGHT, 41, 1, 0, white, 1) - 18;
    if (shell->muted || shell->volume < 100) {
        if (shell->muted) snprintf(clock, sizeof(clock), "Sessiz");
        else snprintf(clock, sizeof(clock), "Ses %%%d", shell->volume);
        x -= text(shell, FONT_SMALL, clock, x, 42, 1, 0, soft, 1) + 14;
    }
    if (shell->last_system_check && !shell->system.interface_name[0])
        text(shell, FONT_SMALL, "Ağ yok", x, 42, 1, 0, amber, 1);
}

/* Home and films */

static int featured_film(const Shell *shell) {
    return shell->continue_count ? shell->continued[0] : 0;
}

static void draw_hero(Shell *shell, int row, float alpha) {
    if (alpha <= 0.01f) return;
    float y = -shell->scroll.value;
    const char *eyebrow, *title, *first, *second = NULL;
    char detail[128] = "";
    Icon first_icon = ICON_PLAY, second_icon = ICON_FILM;
    if (shell->film_count) {
        const Film *film = &shell->films[featured_film(shell)];
        const ResumePoint *resume = resume_find(&shell->resume, film->item.key);
        eyebrow = resume ? "KALDIĞIN YERDEN" : "SON EKLENEN";
        title = film->item.title;
        first = resume ? "Devam Et" : "Hemen İzle";
        if (shell->page == PAGE_HOME) second = "Tüm Filmler";
        char span[32] = "";
        if (film->item.duration > 0) format_span(film->item.duration, span, sizeof(span));
        const char *quality = film->item.width >= 3000 ? "4K" : film->item.width >= 1800 ? "Full HD" :
                              film->item.width >= 1200 ? "HD" : "";
        snprintf(detail, sizeof(detail), "%s%s%s", quality, quality[0] && span[0] ? "  ·  " : "", span);
    } else {
        time_t now = time(NULL);
        struct tm *local = localtime(&now);
        int hour = local ? local->tm_hour : 12;
        eyebrow = "FOS TV";
        title = hour < 5 ? "İyi geceler" : hour < 12 ? "Günaydın" : hour < 18 ? "İyi günler" : hour < 22 ? "İyi akşamlar" : "İyi geceler";
        snprintf(detail, sizeof(detail), "Keyifli bir seans için her şey hazır.");
        first = "Dosyalara Göz At";
        first_icon = ICON_FOLDER;
        second = "Ayarlar";
        second_icon = ICON_GEAR;
    }
    text(shell, FONT_SMALL, eyebrow, PAGE_X + 3, y + 118, 0, 0, soft, alpha);
    bool large = text_width(shell, FONT_HERO, title) <= 660;
    text(shell, large ? FONT_HERO : FONT_TITLE, title, PAGE_X, y + 164, 0, 660, white, alpha);
    text(shell, FONT_BODY, detail, PAGE_X + 3, y + 214, 0, 620, soft, alpha);
    float x = PAGE_X;
    x += button(shell, first_icon, first, x, y + 246, focus_of(shell, row, 0), alpha) + 14;
    if (second) button(shell, second_icon, second, x, y + 246, focus_of(shell, row, 1), alpha);
}

static void draw_scenic(Shell *shell) {
    float hero = 1 - shell->scroll.value / 70;
    bool films_page = shell->page == PAGE_FILMS;
    if (films_page && !shell->film_count) {
        text(shell, FONT_HERO, "Filmler", PAGE_X - 2, 164, 0, 0, white, 1);
        text(shell, FONT_BODY, "Videoların burada toplanacak.", PAGE_X + 3, 214, 0, 0, soft, 1);
    }
    /* The focused row comes last, so its glow lies over its neighbours. */
    for (int pass = 0; pass < 2; ++pass) {
        for (int r = 1; r < shell->row_count; ++r) {
            if ((r == shell->row) != (pass == 1)) continue;
            const Row *row = &shell->rows[r];
            float y = row->y - shell->scroll.value;
            if (row->kind == ROW_HERO) {
                draw_hero(shell, r, hero);
            } else if (row->kind == ROW_APPS) {
                float alpha = 1 - (shell->scroll.value - 230) / 40;
                alpha = alpha > 1 ? 1 : alpha;
                text(shell, FONT_HEAD, "Uygulamaların", PAGE_X, y - 22, 0, 0, white, alpha);
                for (int i = 0; i < SHORTCUT_COUNT; ++i) {
                    const Shortcut *item = &shortcuts[i];
                    float x = PAGE_X + (float)TILE_STEP * i, focus = focus_of(shell, r, i), grow = 0.05f * focus;
                    if (focus > 0.01f)
                        art_shape(&shell->art, SPRITE_GLOW, x, y, TILE_W, TILE_H, 16, glow_color, glow_color, grow, focus * alpha);
                    art_shape(&shell->art, SPRITE_PANEL, x, y, TILE_W, TILE_H, 16, item->top, item->bottom, grow, alpha);
                    if (focus > 0.01f)
                        art_shape(&shell->art, SPRITE_PANEL, x, y, TILE_W, TILE_H, 16, bright_top, bright_bottom, grow, focus * alpha);
                    SDL_Color color = focus > 0.5f ? ink : white;
                    art_icon(&shell->art, item->icon, x + TILE_W / 2.0f - 14, y + 13, 28, color, alpha);
                    text(shell, FONT_SMALL, item->name, x + TILE_W / 2.0f, y + 57, 0.5f, 0, color, alpha);
                }
            } else if (row->kind == ROW_EMPTY) {
                if (!films_page) heading(shell, ICON_FILM, "Filmlerin", y - 24);
                float focus = focus_of(shell, r, 0);
                SDL_Color color = focus > 0.5f ? ink : white;
                panel(shell, PAGE_X, y, PAGE_W, WIDE_H, 18, focus, 0.008f, 1);
                art_icon(&shell->art, ICON_DISK, PAGE_X + 32, y + 33, 40, color, 1);
                text(shell, FONT_HEAD, shell->catalog_ready ? "USB belleğini tak, filmlerin burada görünsün" :
                     "Medya taranıyor", PAGE_X + 100, y + 40, 0, 0, color, 1);
                text(shell, FONT_SMALL, "Eklediğin videolar küçük resimleriyle otomatik olarak listelenir.",
                     PAGE_X + 100, y + 68, 0, 0, focus > 0.5f ? (SDL_Color){80, 80, 88, 255} : muted, 1);
            } else {
                bool grid = row->kind == ROW_GRID, wide = !films_page;
                float slide = row->kind == ROW_CONTINUE ? shell->continue_x.value : grid ? 0 : shell->recent_x.value;
                if (row->kind == ROW_CONTINUE) heading(shell, ICON_CLOCK, "Kaldığın yerden devam et", y - 24);
                else if (!grid) heading(shell, ICON_BOLT, "Son eklenenler", y - 24);
                else if (!row->first) heading(shell, ICON_FILM, "Tüm videolar", y - 24);
                int step = card_step(shell);
                for (int order = 0; order <= row->count; ++order) {
                    /* Draw the focused card after the others. */
                    int i = order < row->count ? order : shell->columns[r];
                    if (order < row->count && r == shell->row && i == shell->columns[r]) continue;
                    if (order == row->count && r != shell->row) continue;
                    int film = row->kind == ROW_CONTINUE ? shell->continued[i] : grid ? shell->sorted[row->first + i] : i;
                    film_card(shell, film, PAGE_X + (float)step * i - slide, y, wide ? WIDE_W : POSTER_W,
                              wide ? WIDE_H : POSTER_H, focus_of(shell, r, i), wide);
                }
            }
        }
    }
}

/* Library */

static void draw_library(Shell *shell) {
    Library *library = &shell->library;
    bool music = shell->page == PAGE_MUSIC, focused = shell->row > 0;
    text(shell, FONT_HERO, tabs[shell->page].name, PAGE_X - 2, 132, 0, 0, white, 1);
    const char *inside = library->path + strlen(library->root);
    text(shell, FONT_BODY, *inside == '/' ? inside + 1 : music ? "Cihazındaki tüm parçalar" : "Cihazındaki tüm dosyalar",
         PAGE_X + 3, 180, 0, 900, soft, 1);
    if (library->failed || !library->count) {
        panel(shell, PAGE_X, FILE_TOP, PAGE_W, 120, 18, 0, 0, 1);
        art_icon(&shell->art, music ? ICON_NOTE : ICON_FOLDER, PAGE_X + 32, FILE_TOP + 40, 40, soft, 1);
        text(shell, FONT_HEAD, library->failed ? "Klasör okunamadı" : music ? "Henüz müzik yok" : "Bu klasör boş",
             PAGE_X + 100, FILE_TOP + 47, 0, 0, white, 1);
        text(shell, FONT_SMALL, "USB bellek taktığında içindekiler burada görünür.", PAGE_X + 100, FILE_TOP + 75, 0, 0, muted, 1);
        return;
    }
    if (library->detail) {
        LibraryEntry *item = &library->entries[library->selected];
        char size[64];
        snprintf(size, sizeof(size), "%.2f MB", item->size / 1e6);
        panel(shell, PAGE_X, FILE_TOP, PAGE_W, 150, 18, 0, 0, 1);
        art_icon(&shell->art, ICON_FILE, PAGE_X + 32, FILE_TOP + 52, 44, soft, 1);
        text(shell, FONT_HEAD, item->name, PAGE_X + 104, FILE_TOP + 60, 0, 1020, white, 1);
        text(shell, FONT_BODY, size, PAGE_X + 104, FILE_TOP + 92, 0, 0, soft, 1);
        return;
    }
    char count[64];
    snprintf(count, sizeof(count), "%d / %d%s", library->selected + 1, library->count, library->truncated ? "+" : "");
    text(shell, FONT_BODY, count, PAGE_RIGHT, 180, 1, 0, muted, 1);
    for (int i = 0; i < FILE_ROWS && library->scroll + i < library->count; ++i)
        panel(shell, PAGE_X, FILE_TOP + (float)FILE_STEP * i, PAGE_W, 52, 14, 0, 0, 0.72f);
    float marker = shell->list_y.value;
    if (focused) panel(shell, PAGE_X, marker, PAGE_W, 52, 14, 1, 0, shell->old_row > 0 ? 1 : shell->focus_ease);
    for (int i = 0; i < FILE_ROWS && library->scroll + i < library->count; ++i) {
        LibraryEntry *item = &library->entries[library->scroll + i];
        float y = FILE_TOP + (float)FILE_STEP * i;
        bool covered = focused && fabsf(marker - y) < 26;
        SDL_Color color = covered ? ink : white, quiet = covered ? (SDL_Color){88, 88, 96, 255} : muted;
        Icon icon = item->directory ? ICON_FOLDER : library_matches(item->name, LIBRARY_VIDEO) ? ICON_FILM :
                    library_matches(item->name, LIBRARY_AUDIO) ? ICON_NOTE : ICON_FILE;
        art_icon(&shell->art, icon, PAGE_X + 20, y + 14, 24, color, 1);
        text(shell, FONT_BODY, item->name, PAGE_X + 62, y + 26, 0, 900, color, 1);
        char size[48];
        if (item->directory) snprintf(size, sizeof(size), "Klasör");
        else snprintf(size, sizeof(size), "%.1f MB", item->size / 1e6);
        text(shell, FONT_SMALL, size, PAGE_RIGHT - 22, y + 26, 1, 0, quiet, 1);
    }
}

static void draw_tv(Shell *shell) {
    text(shell, FONT_HERO, "Canlı TV", PAGE_X - 2, 132, 0, 0, white, 1);
    text(shell, FONT_BODY, "Kanalların burada listelenecek", PAGE_X + 3, 180, 0, 0, soft, 1);
    panel(shell, PAGE_X, FILE_TOP, PAGE_W, 120, 18, 0, 0, 1);
    art_icon(&shell->art, ICON_TV, PAGE_X + 32, FILE_TOP + 40, 40, soft, 1);
    text(shell, FONT_HEAD, "Henüz yayın kaynağı eklenmedi", PAGE_X + 100, FILE_TOP + 47, 0, 0, white, 1);
    text(shell, FONT_SMALL, "Canlı yayın desteği sonraki sürümlerde gelecek.", PAGE_X + 100, FILE_TOP + 75, 0, 0, muted, 1);
}

/* Settings */

#define SIDE_X 372
#define SIDE_W 852

static void info_card(Shell *shell, int slot, float y, Icon icon, const char *title, const char *value) {
    float x = SIDE_X + 434.0f * (slot % 2);
    y += 88.0f * (float)(slot / 2);
    panel(shell, x, y, 418, 76, 16, 0, 0, 1);
    art_icon(&shell->art, icon, x + 24, y + 23, 30, white, 1);
    text(shell, FONT_BODY, title, x + 76, y + 26, 0, 320, white, 1);
    text(shell, FONT_SMALL, value, x + 76, y + 52, 0, 320, soft, 1);
}

static void draw_performance(Shell *shell) {
    static const char *notes[] = {"Donanıma göre ayarlar", "Animasyonlar kapalı", "Tüm animasyonlar"};
    static const Icon icons[] = {ICON_GAUGE, ICON_LEAF, ICON_BOLT};
    text(shell, FONT_CLOCK, "Performans Modu", SIDE_X, 140, 0, 0, white, 1);
    for (int i = 0; i < PERFORMANCE_COUNT; ++i) {
        float x = SIDE_X + 289.0f * i;
        bool active = i == (int)shell->preference;
        panel(shell, x, 172, 274, 150, 18, 0, 0, 1);
        if (active) art_shape(&shell->art, SPRITE_RING, x, 172, 274, 150, 18, white, white, 0, shell->row ? 1 : 0.5f);
        art_icon(&shell->art, icons[i], x + 26, 196, 36, active ? amber : soft, 1);
        text(shell, FONT_HEAD, preferences[i], x + 26, 260, 0, 0, active ? white : soft, 1);
        text(shell, FONT_SMALL, notes[i], x + 26, 289, 0, 230, muted, 1);
    }
    text(shell, FONT_CLOCK, "Durum", SIDE_X, 366, 0, 0, white, 1);
    info_card(shell, 0, 394, ICON_GAUGE, "Etkin Profil", shell->lite ? "Hafif" : "Standart");
    info_card(shell, 1, 394, ICON_BOLT, "Animasyonlar", shell->lite ? "Kapalı" : "Açık");
    text(shell, FONT_SMALL, SDL_AtomicGet(&shell->writer.failed) ? "Ayar kaydedilemedi." :
         "Modu değiştirmek için sol ve sağ tuşlarını kullan.", SIDE_X, 502, 0, 0, muted, 1);
}

static void draw_system(Shell *shell) {
    const SystemInfo *info = &shell->system;
    char value[160];
    text(shell, FONT_CLOCK, "Sistem", SIDE_X, 140, 0, 0, white, 1);
    info_card(shell, 0, 172, ICON_CHIP, "Cihaz", info->model);
    snprintf(value, sizeof(value), "%ld / %ld MB kullanımda", info->memory_total_mb - info->memory_available_mb, info->memory_total_mb);
    info_card(shell, 1, 172, ICON_DISK, "Bellek", value);
    if (info->temperature_c >= 0) snprintf(value, sizeof(value), "%.1f °C", info->temperature_c);
    else snprintf(value, sizeof(value), "Bilinmiyor");
    info_card(shell, 2, 172, ICON_HEAT, "İşlemci Sıcaklığı", value);
    long uptime = info->uptime_s >= 0 ? (long)info->uptime_s : 0;
    snprintf(value, sizeof(value), "%ld sa %ld dk", uptime / 3600, uptime / 60 % 60);
    info_card(shell, 3, 172, ICON_CLOCK, "Çalışma Süresi", value);
    info_card(shell, 4, 172, ICON_GEAR, "Linux Çekirdeği", info->kernel);
    info_card(shell, 5, 172, ICON_INFO, "FOS Sürümü", FOS_VERSION);
}

static void draw_network(Shell *shell) {
    const SystemInfo *info = &shell->system;
    char value[128];
    text(shell, FONT_CLOCK, "Ağ", SIDE_X, 140, 0, 0, white, 1);
    info_card(shell, 0, 172, ICON_GLOBE, "IP Adresi", info->address);
    info_card(shell, 1, 172, ICON_INFO, "Ağ Arayüzü", info->interface_name[0] ? info->interface_name : "Bağlı değil");
    text(shell, FONT_CLOCK, "Depolama", SIDE_X, 292, 0, 0, white, 1);
    panel(shell, SIDE_X, 324, SIDE_W, 104, 16, 0, 0, 1);
    art_icon(&shell->art, ICON_DISK, SIDE_X + 24, 347, 30, white, 1);
    text(shell, FONT_BODY, "Veri Depolaması", SIDE_X + 76, 350, 0, 0, white, 1);
    double ratio = 0;
    if (info->storage_available_gb < 0) {
        snprintf(value, sizeof(value), "Bilinmiyor");
    } else {
        snprintf(value, sizeof(value), "%.1f GB boş / %.1f GB", info->storage_available_gb, info->storage_total_gb);
        if (info->storage_total_gb > 0) ratio = 1 - info->storage_available_gb / info->storage_total_gb;
    }
    text(shell, FONT_SMALL, value, SIDE_X + 76, 376, 0, 0, soft, 1);
    progress(shell, SIDE_X + 76, 402, SIDE_W - 104, ratio);
}

static const char *display_driver(const Shell *shell) {
    if (shell->remote.enabled) return "FOS native";
    const char *driver = SDL_GetCurrentVideoDriver();
    return driver ? driver : "unknown";
}

static void draw_display(Shell *shell) {
    char value[128];
    int width = 0, height = 0;
    SDL_GetRendererOutputSize(shell->renderer, &width, &height);
    text(shell, FONT_CLOCK, "Görüntü", SIDE_X, 140, 0, 0, white, 1);
    snprintf(value, sizeof(value), "%d × %d", width, height);
    info_card(shell, 0, 172, ICON_DISPLAY, "Ekran Çözünürlüğü", value);
    info_card(shell, 1, 172, ICON_GEAR, "Görüntü Sürücüsü", display_driver(shell));
    info_card(shell, 2, 172, ICON_CHIP, "Grafik Motoru", shell->info.name ? shell->info.name : "Bilinmiyor");
    snprintf(value, sizeof(value), "%.1f ms", shell->last_frame_ms);
    info_card(shell, 3, 172, ICON_GAUGE, "Son Kare Çizimi", value);
    snprintf(value, sizeof(value), "%d", SDL_GetCPUCount());
    info_card(shell, 4, 172, ICON_BOLT, "İşlemci Çekirdeği", value);
}

static void draw_power(Shell *shell) {
    static const char *actions[] = {"Kapat", "Yeniden Başlat"};
    static const char *notes[] = {"Cihazı güvenle kapatır", "Cihazı yeniden başlatır"};
    static const Icon icons[] = {ICON_POWER, ICON_RESTART};
    bool confirm = shell->power_confirm;
    text(shell, FONT_CLOCK, confirm ? actions[shell->power_selection] : "Güç", SIDE_X, 140, 0, 0, white, 1);
    if (confirm) text(shell, FONT_BODY, "Bu işlemi onaylıyor musun?", SIDE_X, 176, 0, 0, soft, 1);
    for (int i = 0; i < 2; ++i) {
        float x = SIDE_X + 434.0f * i, y = confirm ? 208 : 172;
        bool active = shell->row > 0 && (confirm ? shell->power_confirm_yes == (i == 1) : shell->power_selection == i);
        SDL_Color color = active ? ink : white;
        panel(shell, x, y, 418, 92, 18, active ? 1 : 0, 0.01f, 1);
        if (confirm) {
            text(shell, FONT_HEAD, i ? "Onayla" : "Vazgeç", x + 209, y + 46, 0.5f, 0, color, 1);
        } else {
            art_icon(&shell->art, icons[i], x + 26, y + 29, 34, color, 1);
            text(shell, FONT_HEAD, actions[i], x + 84, y + 34, 0, 0, color, 1);
            text(shell, FONT_SMALL, notes[i], x + 84, y + 61, 0, 0, active ? (SDL_Color){88, 88, 96, 255} : muted, 1);
        }
    }
}

static void draw_settings(Shell *shell) {
    text(shell, FONT_HERO, "Ayarlar", PAGE_X - 2, 142, 0, 0, white, 1);
    text(shell, FONT_BODY, "Cihazını kişiselleştir", PAGE_X + 3, 192, 0, 0, soft, 1);
    for (int i = 0; i < SETTINGS_COUNT; ++i) panel(shell, PAGE_X, 236 + 58.0f * i, 276, 50, 14, 0, 0, 0.85f);
    float marker = shell->list_y.value, focus = shell->row > 0 ? (shell->old_row > 0 ? 1 : shell->focus_ease) : 0;
    if (shell->settings_tab == 4) focus = 0; /* The power buttons carry the focus instead. */
    if (focus < 0.99f)
        art_shape(&shell->art, SPRITE_PANEL, PAGE_X, marker, 276, 50, 14, (SDL_Color){70, 70, 80, 235},
                  (SDL_Color){58, 58, 67, 235}, 0, 1);
    if (focus > 0.01f) panel(shell, PAGE_X, marker, 276, 50, 14, 1, 0, focus);
    for (int i = 0; i < SETTINGS_COUNT; ++i) {
        float y = 236 + 58.0f * i;
        bool covered = focus > 0.5f && fabsf(marker - y) < 26;
        SDL_Color color = covered ? ink : white;
        art_icon(&shell->art, settings_icons[i], PAGE_X + 20, y + 13, 24, color, 1);
        text(shell, FONT_BODY, settings_tabs[i], PAGE_X + 62, y + 25, 0, 0, color, 1);
        if (covered) art_icon(&shell->art, ICON_CHEVRON, PAGE_X + 246, y + 17, 16, color, 1);
    }
    switch (shell->settings_tab) {
        case 0: draw_performance(shell); break;
        case 1: draw_system(shell); break;
        case 2: draw_network(shell); break;
        case 3: draw_display(shell); break;
        default: draw_power(shell); break;
    }
}

/* Player */

static void format_time(double seconds, char *output, size_t size) {
    int total = seconds > 0 ? (int)seconds : 0;
    if (total >= 3600) snprintf(output, size, "%d:%02d:%02d", total / 3600, total / 60 % 60, total % 60);
    else snprintf(output, size, "%02d:%02d", total / 60, total % 60);
}

static void draw_player(Shell *shell) {
    Player *player = &shell->player;
    SDL_Renderer *renderer = shell->renderer;
    const SDL_Color black = {0, 0, 0, 255}, bar = {12, 12, 15, 255};
    fill(renderer, 0, 0, UI_WIDTH, UI_HEIGHT, black);
    if (player->texture && player->width > 0 && player->height > 0) {
        double ratio = player->aspect > 0 ? player->aspect : (double)player->width / player->height;
        int width = UI_WIDTH, height = (int)(width / ratio);
        if (height > UI_HEIGHT) {
            height = UI_HEIGHT;
            width = (int)(height * ratio);
        }
        SDL_Rect destination = {(UI_WIDTH - width) / 2, (UI_HEIGHT - height) / 2, width, height};
        SDL_RenderCopy(renderer, player->texture, NULL, &destination);
    }
    bool controls = player->direct || player->failed || player->paused || player->finished || !player->texture ||
                    SDL_GetTicks64() < shell->player_controls_until;
    if (!controls) return;
    fill(renderer, 0, 0, UI_WIDTH, 84, bar);
    text(shell, FONT_CLOCK, player->title, PAGE_X, 42, 0, 1120, white, 1);
    if (player->failed) {
        text(shell, FONT_TITLE, "Oynatma başlatılamadı", PAGE_X, 300, 0, 0, white, 1);
        text(shell, FONT_BODY, player->error, PAGE_X, 348, 0, 1120, soft, 1);
    } else if (!player->texture && !player->direct) {
        const char *status = player->position > 0 ? "Ses oynatılıyor" : "Medya açılıyor…";
        if (player->paused) status = "Duraklatıldı";
        text(shell, FONT_TITLE, status, PAGE_X, 320, 0, 0, white, 1);
    }
    fill(renderer, 0, 600, UI_WIDTH, 120, bar);
    fill(renderer, PAGE_X, 622, PAGE_W, 5, (SDL_Color){58, 58, 66, 255});
    if (player->duration > 0) {
        double ratio = player->position / player->duration;
        ratio = ratio < 0 ? 0 : ratio > 1 ? 1 : ratio;
        fill(renderer, PAGE_X, 622, (int)(PAGE_W * ratio), 5, white);
    }
    char position[32], duration[32], value[80];
    format_time(player->position, position, sizeof(position));
    format_time(player->duration, duration, sizeof(duration));
    snprintf(value, sizeof(value), "%s / %s", position, duration);
    text(shell, FONT_BODY, value, PAGE_X, 650, 0, 0, white, 1);
    if (shell->muted) snprintf(value, sizeof(value), "Sessiz");
    else snprintf(value, sizeof(value), "Ses %%%d", shell->volume);
    text(shell, FONT_BODY, value, UI_WIDTH / 2.0f, 650, 0.5f, 0, soft, 1);
    const char *state = player->failed ? "Hata" : player->finished ? "Tamamlandı" : player->paused ? "Duraklatıldı" : "Oynatılıyor";
    text(shell, FONT_BODY, state, PAGE_RIGHT, 650, 1, 0, soft, 1);
    text(shell, FONT_SMALL, "Enter  Oynat/Duraklat     ← →  10 sn     ↑ ↓  Ses     Esc  Geri", PAGE_X, 688, 0, 0, muted, 1);
    if (player->silent) text(shell, FONT_SMALL, "Sanal ekran · Ses kapalı", PAGE_RIGHT, 688, 1, 0, muted, 1);
}

static void draw_page(Shell *shell) {
    art_backdrop(&shell->art, 0, shell->dim.value, 1);
    bool scrolled = shell->scroll.value > 0.5f;
    if (scrolled) SDL_RenderSetClipRect(shell->renderer, &(SDL_Rect){0, NAV_BOTTOM, UI_WIDTH, UI_HEIGHT - NAV_BOTTOM});
    if (shell->page == PAGE_HOME || shell->page == PAGE_FILMS) draw_scenic(shell);
    else if (shell->page == PAGE_SETTINGS) draw_settings(shell);
    else if (shell->page == PAGE_TV) draw_tv(shell);
    else draw_library(shell);
    if (scrolled) SDL_RenderSetClipRect(shell->renderer, NULL);
    /* Fade new pages in by laying the backdrop over them. */
    if (shell->page_ease < 1) art_backdrop(&shell->art, NAV_BOTTOM, shell->dim.value, 1 - shell->page_ease);
    draw_nav(shell);
}

#endif
