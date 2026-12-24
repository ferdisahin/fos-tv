#ifndef FOS_UI_H
#define FOS_UI_H

/* Page layout and drawing. Included by main.c after the Shell type. */

#define PAGE_X 56
#define PAGE_W 1168
#define PAGE_RIGHT (PAGE_X + PAGE_W)
#define NAV_BOTTOM 76
#define GRID_COLUMNS 6
#define POSTER_W 184
#define POSTER_H 276
#define VIDEO_H 104
#define POSTER_STEP 197
#define WIDE_H 106
#define TILE_COLUMNS 6
#define TILE_W 172
#define TILE_H 104
#define TILE_STEP 199.2f
#define TILE_ROW 156 /* From one row of tiles to the next, with room for the names. */
#define TILE_TOP 542
#define DOCK_EDGE 18
#define PLATE_H 104
#define FOLDER_H 84
#define FILE_TOP 214
#define HERO_BUTTONS 300
#define ACTION_H 48
#define HERO_TURN_MS 520.0f
#define HERO_SCENE_MS 700.0f
#define FILE_STEP 59

/* The bar at the top. The profile is only there when there are several, and the last one while something plays. */
enum { TAB_SEARCH, TAB_HOME, TAB_TV, TAB_LIBRARY, TAB_SETTINGS, TAB_PROFILE, TAB_LISTEN, TAB_COUNT = TAB_PROFILE };

static const struct { const char *name; Icon icon; int page; } tabs[TAB_LISTEN + 1] = {
    {"Ara", ICON_SEARCH, PAGE_SEARCH}, {"Ana Sayfa", ICON_HOME, PAGE_HOME}, {"Canlı TV", ICON_TV, PAGE_TV},
    {"Kitaplık", ICON_FILM, PAGE_FILMS}, {"Ayarlar", ICON_GEAR, PAGE_SETTINGS}, {"Profiller", ICON_PERSON, -1}, {"Şimdi Çalıyor", ICON_NOTE, -1},
};

/* The tab that a page belongs to. */
static int tab_of(int page) {
    return page == PAGE_SEARCH ? TAB_SEARCH : page == PAGE_TV ? TAB_TV : page == PAGE_SETTINGS ? TAB_SETTINGS : page == PAGE_FILMS || page == PAGE_MUSIC || page == PAGE_FILES || page == PAGE_PHOTOS ? TAB_LIBRARY : TAB_HOME;
}

static bool listening(const Shell *shell);

/* Children do not get the settings. */
static bool nav_shown(const Shell *shell, int tab) {
    return tab == TAB_SETTINGS ? !profile_child : tab == TAB_PROFILE ? shell->who.all.count > 1 : tab == TAB_LISTEN ? listening(shell) : true;
}

/* The tab at a place in the bar. Those up to the settings always have their own number as place. */
static int nav_tab(const Shell *shell, int column) {
    for (int tab = 0; tab <= TAB_LISTEN; ++tab) if (nav_shown(shell, tab) && column-- == 0) return tab;
    return TAB_HOME;
}

static int nav_count(const Shell *shell) {
    int count = 0;
    for (int tab = 0; tab <= TAB_LISTEN; ++tab) count += nav_shown(shell, tab);
    return count;
}

static bool kids_known(const Shell *shell);
static bool kids_film(const Shell *shell, uint64_t key);
static void draw_avatar(Shell *shell, const Profile *profile, float x, float y, int size, float grow, float alpha);
static const Profile *profile_now(const Shell *shell);
static void draw_settings(Shell *shell);
static void settings_build(Shell *shell);
static void film_layout(Shell *shell);
static void find_layout(Shell *shell);
static void photos_layout(Shell *shell);
static void draw_photos(Shell *shell);
static void draw_find(Shell *shell);
static int film_target(const Shell *shell, int index);
static void film_facts(Shell *shell, int index, char *value, size_t size);
static void film_episode(const ArchiveFile *file, char *value, size_t size);
static void film_card(Shell *shell, int file, float x, float y, int w, int h, float focus);
static void film_poster(Shell *shell, int index, int file, float x, float y, int w, int h, float focus, int captions);
static void usb_title(const char *name, char *title, size_t size);
static bool listening(const Shell *shell);
static void apps_layout(Shell *shell);
static void app_layout(Shell *shell);
static bool app_page_open(const Shell *shell);
static void draw_apps(Shell *shell);
static void draw_app(Shell *shell);
static void draw_app_detail(Shell *shell);
static void draw_detail(Shell *shell);
static void draw_subtitles(Shell *shell, bool raised);
static void draw_panel(Shell *shell);
static void draw_next(Shell *shell);
static void draw_intro(Shell *shell);
static float item_scroll_target(const Shell *shell);
static float music_scroll_target(const Shell *shell);
static float lyrics_scroll_target(const Shell *shell);
static bool listen_music(const Shell *shell);
static void hero_collect(Shell *shell);
static void hero_update(Shell *shell);
static void hero_backdrop(Shell *shell, int top, float alpha);
static void draw_slides(Shell *shell, int row, float alpha);
static void draw_tv(Shell *shell);
static void draw_live(Shell *shell);
static void time_text(const Shell *shell, time_t moment, char *value, size_t size);
static float draw_weather(Shell *shell, float x, float middle, SDL_Color color, float alpha);
static float weather_width(Shell *shell);
static void draw_weather_line(Shell *shell, float x, float middle, float anchor, SDL_Color color, bool shadow, float alpha);

static void fill(SDL_Renderer *renderer, int x, int y, int w, int h, SDL_Color color) {
    SDL_Rect area = {x, y, w, h};
    SDL_SetRenderDrawBlendMode(renderer, color.a < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &area);
}

/* Fonts and text */

static const int font_sizes[FONT_COUNT] = {54, 38, 28, 24, 20, 20, 16};

static TTF_Font *open_fallback(int size) {
    const char *paths[] = {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/dejavu/DejaVuSans.ttf"};
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        TTF_Font *font = TTF_OpenFont(paths[i], size);
        if (font) return font;
    }
    return NULL;
}

/* Noto Sans SC, for Chinese texts and film names. It is only opened when such a character has to be drawn. */
static TTF_Font *open_wide(int size) {
    SDL_RWops *stream = SDL_RWFromConstMem(fos_font_wide, fos_font_wide_size);
    TTF_Font *font = stream ? TTF_OpenFontRW(stream, 1, size) : NULL;
    if (font) TTF_SetFontHinting(font, TTF_HINTING_LIGHT);
    return font;
}

static bool open_fonts(Shell *shell) {
    for (int i = 0; i < FONT_COUNT; ++i) {
        const unsigned char *data = i <= FONT_LABEL ? fos_font_display : i <= FONT_HEAD ? fos_font_strong : fos_font_text;
        int size = i <= FONT_LABEL ? fos_font_display_size : i <= FONT_HEAD ? fos_font_strong_size : fos_font_text_size;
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
        if (code >= 0x2e80 && code < 0x1f000) {
            if (!shell->wide[font]) shell->wide[font] = open_wide((int)lroundf(font_sizes[font] * 0.94f * shell->art.scale));
            if (shell->wide[font]) return shell->wide[font];
        }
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
    TextSprite *sprite = text_sprite(shell, font, value, 0, theme.strong);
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
    if (minutes >= 60) snprintf(output, size, T("%d sa %d dk"), minutes / 60, minutes % 60);
    else snprintf(output, size, T("%d dk"), minutes > 0 ? minutes : 1);
}

/* Layout: every page is a list of focusable rows below the navigation bar. */

static void clock_text(const Shell *shell, char *value, size_t size);

static void add_row(Shell *shell, RowKind kind, int count, int y, int height, int first) {
    if (count > 0 && shell->row_count < ROW_LIMIT)
        shell->rows[shell->row_count++] = (Row){kind, count, y, height, first};
}

static bool is_library_page(int page) {
    return page == PAGE_FILES;
}

static void layout(Shell *shell) {
    shell->row_count = 0;
    add_row(shell, ROW_NAV, nav_count(shell), 20, 42, 0);
    int films = shell->film.recent_count;
    switch (shell->page) {
        case PAGE_HOME: {
            add_row(shell, ROW_HERO, profile_child && !films ? 1 : 2, HERO_BUTTONS, ACTION_H, 0);
            int y = TILE_TOP;
            for (int first = 0; first < shell->store.tile_count; first += TILE_COLUMNS) {
                add_row(shell, ROW_TILES, SDL_min(shell->store.tile_count - first, TILE_COLUMNS), y, TILE_H, first);
                y += TILE_ROW;
            }
            y += 30;
            if (shell->film.continue_count) {
                add_row(shell, ROW_CONTINUE, shell->film.continue_count, y, POSTER_H + 48, 0);
                y += POSTER_H + 48 + 66;
            }
            if (films) add_row(shell, ROW_RECENT, films, y, POSTER_H + 48, 0);
            else add_row(shell, ROW_EMPTY, 1, y, WIDE_H, 0);
            break;
        }
        case PAGE_FILMS: film_layout(shell); break;
        case PAGE_SEARCH: find_layout(shell); break;
        case PAGE_PHOTOS: photos_layout(shell); break;
        case PAGE_APPS: apps_layout(shell); break;
        case PAGE_APP: app_layout(shell); break;
        case PAGE_MUSIC: break; /* See music_layout. */
        case PAGE_FILES:
            add_row(shell, ROW_LIST, 1, FILE_TOP, 0, 0);
            break;
        case PAGE_SETTINGS:
            add_row(shell, ROW_SETTINGS, 1, SETTINGS_TOP, 0, 0);
            break;
        case PAGE_TV:
            add_row(shell, ROW_TV, 1, FILE_TOP, 0, 0);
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
    int bottom = row->y + row->height + (row->kind == ROW_TILES ? 48 : 34);
    /* The rows of posters stop at the same place, with the next one below. */
    if (shell->page == PAGE_HOME && (row->kind == ROW_CONTINUE || row->kind == ROW_RECENT)) {
        const Row *last = &shell->rows[shell->row_count - 1];
        int end = last->y + last->height + 34 - UI_HEIGHT;
        return (float)SDL_max(SDL_min(row->y - 62, end), bottom - UI_HEIGHT);
    }
    return bottom > UI_HEIGHT ? (float)(bottom - UI_HEIGHT) : 0;
}

static float slide_target(const Shell *shell, RowKind kind) {
    for (int i = 0; i < shell->row_count; ++i) {
        if (shell->rows[i].kind != kind) continue;
        int visible = PAGE_W / POSTER_STEP, past = shell->columns[i] - visible + 1;
        return past > 0 ? (float)(past * POSTER_STEP) : 0;
    }
    return 0;
}

/* Search and the pages are in the middle, the settings beside the clock. */
static void nav_place(Shell *shell, int index, float *x, float *width) {
    float widths[TAB_LISTEN + 1], total = 0;
    char clock[32];
    for (int i = TAB_HOME; i <= TAB_LIBRARY; ++i) widths[i] = text_width(shell, FONT_HEAD, T(tabs[i].name)) + 44;
    widths[TAB_SEARCH] = widths[TAB_SETTINGS] = widths[TAB_PROFILE] = widths[TAB_LISTEN] = 42;
    for (int i = 0; i <= TAB_LIBRARY; ++i) total += widths[i] + 8;
    *x = (UI_WIDTH - total) / 2;
    if (index > TAB_LIBRARY) {
        clock_text(shell, clock, sizeof(clock));
        *x = PAGE_RIGHT - text_width(shell, FONT_CLOCK, clock) - 58;
        for (int i = index + 1; i <= TAB_LISTEN; ++i) if (nav_shown(shell, i)) *x -= 48;
    } else for (int i = 0; i < index; ++i) *x += widths[i] + 8;
    *width = widths[index];
}

/* What is always dark: a film, the browser, the first setup and the page of a film. */
static bool page_light(const Shell *shell) {
    return shell->light && !shell->saver && !shell->who.open && !shell->player.active && !shell->setup && !shell->web.open && !shell->games.open && !shell->cast.width && !shell->photo.open && !(shell->listen.open && listen_music(shell)) &&
           !(shell->page == PAGE_FILMS && shell->film.open && !shell->listen.open);
}

/* Follow the choice in the settings and the time of the day. Returns true if the look changed. */
static bool theme_update(Shell *shell) {
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    bool light = theme_wants_light(shell->options.theme, local ? local->tm_hour : 0);
    if (light == shell->light) return false;
    shell->light = light;
    SDL_AtomicSet(&picture_day, light);
    /* The large pictures are made for one of the two. */
    if (shell->sheet) SDL_DestroyTexture(shell->sheet);
    shell->sheet = NULL;
    for (int i = 0; i < FILM_SLOTS; ++i) {
        PictureSlot *slot = &shell->film.slots[i];
        if (!slot->used || slot->kind != PICTURE_SCENE) continue;
        SDL_FreeSurface(slot->surface);
        for (int c = 0; c < 2; ++c) if (slot->cards[c]) SDL_DestroyTexture(slot->cards[c]);
        memset(slot, 0, sizeof(*slot));
    }
    shell->film.seek_key = shell->film.back_key = shell->film.back_old = 0;
    if (shell->page == PAGE_SETTINGS) settings_build(shell);
    return true;
}

/* The plain background is dark already. */
static float quiet_dim(const Shell *shell) {
    static const float dims[] = {0, 0.3f, 0.6f};
    return dims[shell->options.backdrop];
}

static float dim_target(const Shell *shell) {
    bool scenic = shell->page == PAGE_HOME || shell->page == PAGE_FILMS;
    static const float base[] = {0, 0.35f, 0.72f};
    float dim = scenic && scroll_target(shell) > 0 ? page_light(shell) ? 0.86f : 0.55f : 0;
    if (page_light(shell)) return dim;
    return fmaxf(dim, base[shell->options.backdrop]);
}

static float list_target(const Shell *shell) {
    if (shell->page == PAGE_TV) return FILE_TOP + (float)FILE_STEP * (shell->tv.selected - shell->tv.scroll);
    return shell->page == PAGE_SETTINGS ? (float)(SETTINGS_TOP + SETTINGS_STEP * shell->settings_tab) :
           FILE_TOP + (float)FILE_STEP * (shell->library.selected - shell->library.scroll);
}

static float tv_section_target(const Shell *shell) {
    return FILE_TOP + (float)FILE_STEP * (shell->tv.section - shell->tv.section_scroll);
}

/* Advance all motion by one frame, or jump to the end when animations are off. */
static void motion_step(Shell *shell, bool jump) {
    float nav_x, nav_w;
    nav_place(shell, shell->row == 0 ? nav_tab(shell, shell->columns[0]) : tab_of(shell->page), &nav_x, &nav_w);
    struct { Spring *spring; float target; float rest; } moves[] = {
        {&shell->nav_x, nav_x, 0.2f}, {&shell->nav_w, nav_w, 0.2f},
        {&shell->scroll, scroll_target(shell), 0.2f}, {&shell->dim, dim_target(shell), 0.004f},
        {&shell->music.scroll, music_scroll_target(shell), 0.2f}, {&shell->music.words_scroll, lyrics_scroll_target(shell), 0.2f},
        {&shell->list_y, list_target(shell), 0.2f}, {&shell->item_scroll, item_scroll_target(shell), 0.2f},
        {&shell->tv.section_y, tv_section_target(shell), 0.2f},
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
    for (int i = 0; i < APP_SECTIONS + 1; ++i) {
        float target = 0;
        for (int r = 1; r < shell->row_count && (shell->page == PAGE_APP || shell->page == PAGE_SEARCH); ++r)
            if ((shell->rows[r].kind == ROW_SHELF || shell->rows[r].kind == ROW_FOUND) && shell->rows[r].first == i) target = (float)(SDL_max(shell->columns[r] - PAGE_W / POSTER_STEP + 1, 0) * POSTER_STEP);
        if (jump) shell->shelf_x[i] = (Spring){target, 0};
        else moving = spring_step(&shell->shelf_x[i], target, seconds, 0.2f) || moving;
    }
    shell->focus_ease = jump ? 1.0f : art_ease(shell->focus_changed, 170.0f);
    shell->page_ease = jump ? 1.0f : art_ease(shell->page_changed, 220.0f);
    /* A clock of its own: later moves of the focus must not repeat how the tiles changed places. */
    shell->store.shift_ease = jump ? 1.0f : art_ease(shell->store.shift_changed, 170.0f);
    shell->section_ease = jump ? 1.0f : art_ease(shell->section_changed, 240.0f);
    FilmUi *film = &shell->film;
    film->slide_ease = jump ? 1.0f : fminf(1, (float)(now - film->slide_changed) / HERO_TURN_MS);
    film->back_ease = jump ? 1.0f : fminf(1, (float)(now - film->back_changed) / HERO_SCENE_MS);
    film->lead_ease = jump ? 1.0f : fminf(1, 0.15f + (float)(now - film->lead_changed) / 260.0f);
    shell->animating = moving || film->lead_ease < 1 || shell->focus_ease < 1 || shell->page_ease < 1 || shell->store.shift_ease < 1 || shell->section_ease < 1 || film->slide_ease < 1 || film->back_ease < 1;
}

static float focus_of(const Shell *shell, int row, int column) {
    if (shell->row == row && shell->columns[row] == column) return shell->focus_ease;
    if (shell->old_row == row && shell->old_column == column && shell->page_ease >= 1) return 1 - shell->focus_ease;
    return 0;
}

/* How much a whole row has the focus, whichever of its columns that is. */
static float row_focus(const Shell *shell, int row) {
    if (shell->row == row) return shell->old_row == row ? 1 : shell->focus_ease;
    return shell->old_row == row ? 1 - shell->focus_ease : 0;
}

/*
 * How far the focus is above the apps of the home page, on the film or in the bar of pages. Both show there
 * together, so going from one to the other moves nothing but the focus.
 */
static bool row_above(const Shell *shell, int row) {
    return row == 0 || (row > 0 && row < shell->row_count && shell->rows[row].kind == ROW_HERO);
}

static float hero_words(const Shell *shell) {
    bool before = row_above(shell, shell->old_row);
    if (row_above(shell, shell->row)) return before ? 1 : shell->focus_ease;
    return before ? 1 - shell->focus_ease : 0;
}

/* Shared pieces */

static void panel(Shell *shell, float x, float y, int w, int h, int radius, float focus, float grow, float alpha) {
    if (focus > 0.01f)
        art_shape(&shell->art, SPRITE_GLOW, x, y, w, h, radius, theme.glow, theme.glow, grow * focus, focus * alpha);
    if (focus < 0.99f)
        art_shape(&shell->art, SPRITE_PANEL, x, y, w, h, radius, theme.glass_top, theme.glass_bottom, grow * focus, alpha);
    if (focus > 0.01f)
        art_shape(&shell->art, SPRITE_PANEL, x, y, w, h, radius, bright_top, bright_bottom, grow * focus, focus * alpha);
}

static float button(Shell *shell, Icon icon, const char *name, float x, float y, float focus, float alpha) {
    int width = (int)text_width(shell, FONT_HEAD, name) + 76;
    SDL_Color color = focus > 0.5f ? ink : theme.strong;
    panel(shell, x, y, width, 44, 22, focus, 0.03f, alpha);
    art_icon(&shell->art, icon, x + 22, y + 11, 22, color, alpha);
    text(shell, FONT_HEAD, name, x + 54, y + 22, 0, 0, color, alpha);
    return width;
}

/* A button of a row. The first is always open, the others show their name while they have the focus. */
static float action(Shell *shell, Icon icon, const char *name, float x, float y, int row, int column, float alpha) {
    float focus = focus_of(shell, row, column);
    if (column && focus <= 0.5f) {
        static const SDL_Color dark = {20, 20, 26, 120};
        art_shape(&shell->art, SPRITE_PANEL, x, y, ACTION_H, ACTION_H, ACTION_H / 2, dark, dark, 0, alpha);
        art_shape(&shell->art, SPRITE_RING, x, y, ACTION_H, ACTION_H, ACTION_H / 2, white, white, 0, 0.45f * alpha);
        art_icon(&shell->art, icon, x + 13, y + 13, 22, theme.strong, alpha);
        return ACTION_H;
    }
    int width = (int)text_width(shell, FONT_HEAD, name) + 84;
    /* The first one of a film page stays bright while the focus is elsewhere. On the home page the bar above is as bright. */
    bool rests = !column && shell->row != row && shell->page != PAGE_HOME;
    if (rests) art_shape(&shell->art, SPRITE_PANEL, x, y, width, ACTION_H, ACTION_H / 2, bright_top, bright_bottom, 0, 0.92f * alpha);
    else {
        static const SDL_Color dark = {20, 20, 26, 120};
        if (focus < 1) {
            art_shape(&shell->art, SPRITE_PANEL, x, y, width, ACTION_H, ACTION_H / 2, dark, dark, 0, alpha * (1 - focus));
            art_shape(&shell->art, SPRITE_RING, x, y, width, ACTION_H, ACTION_H / 2, white, white, 0, 0.45f * alpha * (1 - focus));
        }
        if (focus > 0) panel(shell, x, y, width, ACTION_H, ACTION_H / 2, focus, 0.03f, alpha * focus);
    }
    SDL_Color color = rests || focus > 0.5f ? ink : theme.strong;
    art_icon(&shell->art, icon, x + 25, y + 13, 22, color, alpha);
    text(shell, FONT_HEAD, name, x + 57, y + ACTION_H / 2.0f, 0, 0, color, alpha);
    return width;
}

/* The colour of a name on a plate. */
static SDL_Color plate_ink(SDL_Color plate) {
    return plate.r * 3 + plate.g * 6 + plate.b > 1950 ? ink : white;
}

/* The logo of an app, or its icon, in a square. */
static void draw_logo(Shell *shell, int logo, Icon icon, float x, float y, float size, SDL_Color color, float alpha) {
    SDL_Texture *texture = NULL;
    int width = 1, height = 1;
    SDL_AtomicLock(&app_logo_lock);
    if (logo > 0 && logo <= app_logo_count) {
        SDL_Surface *surface = app_logos[logo - 1].surface;
        if (!app_logos[logo - 1].texture) {
            app_logos[logo - 1].texture = SDL_CreateTextureFromSurface(shell->renderer, surface);
            if (app_logos[logo - 1].texture) SDL_SetTextureScaleMode(app_logos[logo - 1].texture, SDL_ScaleModeLinear);
        }
        texture = app_logos[logo - 1].texture;
        width = surface->w;
        height = surface->h;
    }
    SDL_AtomicUnlock(&app_logo_lock);
    if (!texture) {
        art_glyph_icon(&shell->art, icon, x + size / 2, y + size / 2, (int)(size * 0.72f), 0, color, alpha);
        return;
    }
    float step = size / (float)SDL_max(width, height);
    SDL_FRect target = {x + (size - (float)width * step) / 2, y + (size - (float)height * step) / 2, (float)width * step, (float)height * step};
    SDL_SetTextureAlphaMod(texture, (Uint8)(255 * SDL_clamp(alpha, 0, 1)));
    SDL_RenderCopyF(shell->renderer, texture, NULL, &target);
}

/* The tile of an app or page. Its name is below it, always or while it has the focus. */
static void draw_tile(Shell *shell, const Tile *tile, float x, float y, float focus, float alpha, bool named) {
    if (alpha <= 0.01f || y > UI_HEIGHT + 30 || y + TILE_ROW < 0) return;
    float grow = 0.13f * focus, middle = x + TILE_W / 2.0f;
    int mark = tile->logo ? 66 : 70;
    float size = (float)mark * (1 + grow);
    SDL_Color color = plate_ink(tile->top);
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, TILE_W, TILE_H, 20, theme.glow, theme.glow, grow, 0.75f * focus * alpha);
    art_shape(&shell->art, SPRITE_PANEL, x, y, TILE_W, TILE_H, 20, tile->top, tile->bottom, grow, alpha);
    art_shape(&shell->art, SPRITE_RING, x, y, TILE_W, TILE_H, 20, white, white, grow, (0.08f + 0.82f * focus) * alpha);
    if (tile->logo) draw_logo(shell, tile->logo, tile->icon, middle - size / 2, y + (TILE_H - size) / 2, size, color, alpha);
    else art_glyph_icon(&shell->art, tile->icon, middle, y + TILE_H / 2.0f, mark, grow, color, alpha);
    if (!tile->id[0] && tile->page == PAGE_SETTINGS && shell->updates_new[0]) /* A new version is there. */
        art_shape(&shell->art, SPRITE_PANEL, x + TILE_W - 26, y + 12, 14, 14, 7, theme.amber, theme.amber, grow, alpha);
    text(shell, FONT_BODY, tile->id[0] ? tile->name : T(tile->name), middle, y + TILE_H + (named ? 24 : DOCK_EDGE + 15), 0.5f, TILE_W + 20, focus > 0.5f ? theme.strong : theme.soft,
         alpha * (named ? fmaxf(focus, 0.8f) : focus));
}

static void heading(Shell *shell, const char *name, float y) {
    /* The first one of the films still lies over the picture. */
    if (y < 420 && shell->dim.value < 0.4f) theme_use(false);
    text(shell, FONT_HEAD, name, PAGE_X, y, 0, 0, theme.strong, 1);
    theme_use(page_light(shell));
}

static void progress(Shell *shell, float x, float y, int width, double ratio, SDL_Color color) {
    ratio = ratio < 0 ? 0 : ratio > 1 ? 1 : ratio;
    fill(shell->renderer, (int)x, (int)y, width, 3, (SDL_Color){color.r, color.g, color.b, 64});
    fill(shell->renderer, (int)x, (int)y, (int)(width * ratio), 3, color);
}

static void clock_text(const Shell *shell, char *value, size_t size) {
    time_text(shell, time(NULL), value, size);
}

/* The name of the system, the same on every page: a sunrise plate with a play sign, then the two words. Returns its width. */
static float draw_brand(Shell *shell, float x, float middle, float size, float alpha) {
    static const SDL_Color top = {255, 190, 92, 255}, bottom = {238, 84, 58, 255}, shine = {255, 255, 255, 70};
    bool large = size > 40;
    int plate = (int)size, radius = (int)(size * 0.3f);
    float y = middle - size / 2, left = x;
    art_shape(&shell->art, SPRITE_PANEL, x, y, plate, plate, radius, top, bottom, 0, alpha);
    art_shape(&shell->art, SPRITE_RING, x, y, plate, plate, radius, shine, shine, 0, 0.35f * alpha);
    art_icon(&shell->art, ICON_PLAY, x + size * 0.21f, y + size * 0.2f, (int)(size * 0.6f), white, alpha);
    if (size < 30) return size; /* Only the sign. */
    x += size + size * 0.32f;
    x += text(shell, large ? FONT_HERO : FONT_LABEL, "fos", x, middle - 1, 0, 0, theme.strong, alpha) + size * 0.2f;
    x += text(shell, large ? FONT_TITLE : FONT_CLOCK, "TV", x, middle + (large ? 5.5f : 0.5f), 0, 0, theme_light ? theme.amber : (SDL_Color){255, 176, 96, 255}, alpha);
    return x - left;
}

/* Navigation bar */

/* Wi-Fi needs some seconds after the start, which is nothing to warn of. */
static bool offline(const Shell *shell) {
    return shell->last_system_check && !shell->system.interface_name[0] && (shell->system.uptime_s < 0 || shell->system.uptime_s > 40);
}

/* All that the home page shows at the top while the focus is further down: the clock and the sign of FOS TV. */
static void draw_corner(Shell *shell, float alpha) {
    const SDL_Color glass = theme_light ? theme.dock_top : (SDL_Color){22, 22, 28, 150};
    if (alpha <= 0.01f) return;
    char value[48];
    clock_text(shell, value, sizeof(value));
    const char *warning = offline(shell) ? T("Ağ yok") : shell->muted ? T("Sessiz") : "";
    bool music = listening(shell);
    float clock = text_width(shell, FONT_HEAD, value), extra = warning[0] ? text_width(shell, FONT_SMALL, warning) + 14 : 0;
    float sky = weather_width(shell);
    if (sky > 0) sky += 16;
    int width = (int)(clock + extra + sky) + 62 + (music ? 32 : 0);
    float x = PAGE_RIGHT - (float)width;
    art_shape(&shell->art, SPRITE_PANEL, x, 28, width, 40, 20, glass, glass, 0, alpha);
    x += 18;
    if (music) {
        art_icon(&shell->art, ICON_NOTE, x - 2, 38, 20, theme.amber, alpha);
        x += 32;
    }
    text(shell, FONT_SMALL, warning, x, 48, 0, 0, shell->muted && !offline(shell) ? theme.soft : theme.amber, alpha);
    if (sky > 0) draw_weather(shell, x + extra + sky - 16, 48, theme.strong, alpha);
    text(shell, FONT_HEAD, value, x + extra + sky, 48, 0, 0, theme.strong, alpha);
    draw_brand(shell, PAGE_RIGHT - 34, 48, 26, alpha);
}

static void draw_nav(Shell *shell) {
    Art *art = &shell->art;
    float x = PAGE_X, width;
    char value[48];
    float focus = row_focus(shell, 0), alpha = shell->page == PAGE_HOME ? hero_words(shell) : shell->page == PAGE_SETTINGS ? focus : 1;
    if (alpha < 1) draw_corner(shell, (1 - alpha) * (1 - shell->scroll.value / 70));
    if (alpha <= 0.01f) return;
    clock_text(shell, value, sizeof(value));
    text(shell, FONT_CLOCK, value, PAGE_RIGHT, 41, 1, 0, theme.strong, alpha);
    if (shell->page == PAGE_FILMS && shell->film.open) {
        /* A film has the screen for itself. */
        art_icon(art, ICON_BACK, PAGE_X - 6, 29, 24, theme.strong, 1);
        draw_brand(shell, PAGE_X + 34, 41, 32, 1);
        return;
    }
    draw_brand(shell, x, 41, 32, alpha);
    int here = tab_of(shell->page), current = shell->row == 0 ? nav_tab(shell, shell->columns[0]) : here;
    if (focus > 0.01f) {
        /* Stretch the pill while it slides, so only one sprite per tab is needed. */
        nav_place(shell, current, &x, &width);
        SpriteKey key;
        memset(&key, 0, sizeof(key));
        key.kind = SPRITE_PANEL;
        key.width = (int)width;
        key.height = 42;
        key.radius = 21;
        key.top = bright_top;
        key.bottom = bright_bottom;
        art_draw(art, &key, shell->nav_x.value, 20, shell->nav_w.value, 42, focus);
    }
    for (int i = 0; i <= TAB_LISTEN; ++i) {
        if (!nav_shown(shell, i)) continue;
        nav_place(shell, i, &x, &width);
        bool covered = focus > 0.5f && i == current;
        SDL_Color color = covered ? ink : i == here ? theme.strong : i == TAB_LISTEN ? theme.amber : theme.soft;
        if (i == TAB_PROFILE) {
            draw_avatar(shell, profile_now(shell), x + 6, 26, 30, 0, alpha);
            continue;
        }
        if (i == TAB_SEARCH || i > TAB_LIBRARY) {
            art_icon(art, tabs[i].icon, x + 10, 30, 22, color, alpha);
            continue;
        }
        text(shell, FONT_HEAD, T(tabs[i].name), x + width / 2, 41, 0.5f, 0, color, alpha);
        if (i == here && !covered && alpha > 0.9f) fill(shell->renderer, (int)x + 22, 60, (int)width - 44, 3, theme.strong);
    }
    nav_place(shell, nav_shown(shell, TAB_SETTINGS) ? TAB_SETTINGS : TAB_PROFILE, &x, &width);
    x -= 14;
    if (shell->muted || shell->volume < 100) {
        if (shell->muted) snprintf(value, sizeof(value), T("Sessiz"));
        else snprintf(value, sizeof(value), T("Ses %%%d"), shell->volume);
        x -= text(shell, FONT_SMALL, value, x, 42, 1, 0, theme.soft, alpha) + 14;
    }
    if (offline(shell)) text(shell, FONT_SMALL, T("Ağ yok"), x, 42, 1, 0, theme.amber, alpha);
}

/* Home and films */

/* The video that was left open last, or a file of the newest film. */
static int work_find(const FilmUi *film, uint64_t key) {
    for (int i = 0; key && film->data && i < film->data->work_count; ++i) if (film->data->works[i].key == key) return i;
    return -1;
}

static int featured_film(const Shell *shell) {
    const FilmUi *film = &shell->film;
    int lead = shell->page == PAGE_FILMS ? work_find(film, film->lead_key) : -1;
    if (lead >= 0) return film_target(shell, lead);
    return film->continue_count ? film->continued[0] : film_target(shell, film->recent[0]);
}

static void draw_hero(Shell *shell, int row, float alpha) {
    if (alpha <= 0.01f) return;
    float y = shell->rows[row].y - 246 - shell->scroll.value, shown = shell->page == PAGE_HOME ? alpha * hero_words(shell) : alpha;
    const char *eyebrow, *title, *first, *second = NULL;
    char detail[128] = "";
    Icon first_icon = ICON_PLAY, second_icon = ICON_FILM;
    const FilmUi *film = &shell->film;
    const char *third = NULL;
    if (film->recent_count) {
        const ArchiveFile *file = &film->data->files[featured_film(shell)];
        const ResumePoint *resume = resume_find(&shell->resume, file->key);
        bool lead = shell->page == PAGE_FILMS && film->lead_key && file->work != film->recent[0];
        WorkKind kind = film->data->works[file->work].kind;
        eyebrow = resume ? T("KALDIĞIN YERDEN") : !lead ? T("SON EKLENEN") : kind == WORK_SERIES ? T("DİZİ") : kind == WORK_FILM ? T("FİLM") : T("VİDEO");
        if (shell->page == PAGE_FILMS) alpha *= film->lead_ease;
        title = film->data->works[file->work].name;
        first = resume ? T("Devam Et") : T("Hemen İzle");
        second = shell->page == PAGE_HOME ? "Tüm Filmler" : T("Ayrıntılar");
        if (shell->page == PAGE_FILMS) {
            second_icon = ICON_INFO;
            third = T("Ara");
        }
        film_facts(shell, file->work, detail, sizeof(detail));
        if (file->episode) {
            char episode[60], facts[128];
            film_episode(file, episode, sizeof(episode));
            snprintf(facts, sizeof(facts), "%s", detail);
            snprintf(detail, sizeof(detail), "%s  ·  %.60s", episode, facts);
        }
    } else {
        time_t now = time(NULL);
        struct tm *local = localtime(&now);
        int hour = local ? local->tm_hour : 12;
        eyebrow = "FOS TV";
        title = hour < 5 ? T("İyi geceler") : hour < 12 ? T("Günaydın") : hour < 18 ? T("İyi günler") : hour < 22 ? T("İyi akşamlar") : T("İyi geceler");
        snprintf(detail, sizeof(detail), T("Keyifli bir seans için her şey hazır."));
        first = T("Dosyalara Göz At");
        first_icon = ICON_FOLDER;
        second = T("Ayarlar");
        second_icon = ICON_GEAR;
        if (profile_child) {
            snprintf(detail, sizeof(detail), T("Buradaki filmleri bir yetişkin seçer."));
            first = T("Profil Değiştir");
            first_icon = ICON_PERSON;
            second = NULL;
        }
    }
    text(shell, FONT_SMALL, eyebrow, PAGE_X + 3, y + 118, 0, 0, theme.soft, alpha);
    bool large = text_width(shell, FONT_HERO, title) <= 660;
    text(shell, large ? FONT_HERO : FONT_TITLE, title, PAGE_X, y + 164, 0, 660, theme.strong, alpha);
    text(shell, FONT_BODY, detail, PAGE_X + 3, y + 214, 0, 620, theme.soft, alpha);
    float x = PAGE_X;
    x += action(shell, first_icon, first, x, y + 246, row, 0, shown) + 14;
    if (second) x += action(shell, second_icon, second, x, y + 246, row, 1, shown) + 14;
    if (third) action(shell, ICON_SEARCH, third, x, y + 246, row, 2, alpha);
}

static void draw_scenic(Shell *shell) {
    float hero = 1 - shell->scroll.value / 70;
    bool films_page = shell->page == PAGE_FILMS;
    if (films_page && shell->film.open) {
        draw_detail(shell);
        return;
    }
    if (films_page && !shell->film.grid_count) {
        theme_use(false);
        text(shell, FONT_HERO, T("Kitaplık"), PAGE_X - 2, 164, 0, 0, theme.strong, 1);
        text(shell, FONT_BODY, T("Videoların burada toplanacak."), PAGE_X + 3, 214, 0, 0, theme.soft, 1);
        theme_use(page_light(shell));
    }
    /* The focused row comes last, so its glow lies over its neighbours. */
    for (int pass = 0; pass < 2; ++pass) {
        for (int r = 1; r < shell->row_count; ++r) {
            if ((r == shell->row) != (pass == 1)) continue;
            const Row *row = &shell->rows[r];
            float y = row->y - shell->scroll.value;
            if (row->kind == ROW_HERO) {
                if (!films_page || shell->dim.value < 0.4f) theme_use(false); /* Over the picture, until that goes pale. */
                if (!films_page && shell->film.slide_count) draw_slides(shell, r, hero);
                else draw_hero(shell, r, hero);
                theme_use(page_light(shell));
            } else if (row->kind == ROW_TILES) {
                if (row->first == 0) {
                                        art_shape(&shell->art, SPRITE_PANEL, PAGE_X - DOCK_EDGE, y - DOCK_EDGE, PAGE_W + 2 * DOCK_EDGE, TILE_H + 2 * DOCK_EDGE, 34, theme.dock_top, theme.dock_bottom, 0, 1);
                    art_shape(&shell->art, SPRITE_RING, PAGE_X - DOCK_EDGE, y - DOCK_EDGE, PAGE_W + 2 * DOCK_EDGE, TILE_H + 2 * DOCK_EDGE, 34, white, white, 0, 0.14f);
                }
                for (int order = 0; order <= row->count; ++order) {
                    int i = order < row->count ? order : shell->columns[r];
                    if ((order < row->count) == (r == shell->row && i == shell->columns[r])) continue;
                    const StoreUi *store = &shell->store;
                    bool moving = store->moving[0], own = r == shell->row && i == shell->columns[r];
                    SDL_FPoint shift = store->shift[row->first + i];
                    float left = 1 - store->shift_ease, x = PAGE_X + TILE_STEP * (float)i + shift.x * left, top = y + shift.y * left;
                    draw_tile(shell, &store->tiles[row->first + i], x, top, moving ? own : focus_of(shell, r, i), moving && !own ? 0.5f : 1, false);
                    if (!moving || !own) continue;
                    /* Arrows show where the tile can go. */
                    int at = row->first + i;
                    static const SDL_Color badge = {255, 255, 255, 255};
                    for (int side = 0; side < 2; ++side) {
                        if (side ? at + 1 >= store->tile_count : at == 0) continue;
                        float middle = side ? x + TILE_W + 5 : x - 5;
                        art_shape(&shell->art, SPRITE_PANEL, middle - 17, top + TILE_H / 2.0f - 17, 34, 34, 17, badge, badge, 0, 1);
                        text(shell, FONT_HEAD, side ? "›" : "‹", middle, top + TILE_H / 2.0f - 2, 0.5f, 0, ink, 1);
                    }
                }
            } else if (row->kind == ROW_EMPTY) {
                if (!films_page) heading(shell, T("Filmlerin"), y - 24);
                float focus = focus_of(shell, r, 0);
                SDL_Color color = focus > 0.5f ? ink : theme.strong;
                panel(shell, PAGE_X, y, PAGE_W, WIDE_H, 18, focus, 0.008f, 1);
                art_icon(&shell->art, ICON_DISK, PAGE_X + 32, y + 33, 40, color, 1);
                text(shell, FONT_HEAD, shell->film.ready ? profile_child ? T("Henüz izin verilen film yok") : T("USB belleğini tak, filmlerin burada görünsün") :
                     T("Medya taranıyor"), PAGE_X + 100, y + 40, 0, 0, color, 1);
                text(shell, FONT_SMALL, profile_child ? T("Bir yetişkin kendi profilinden izin verince burada görünür.") : T("Eklediğin videolar küçük resimleriyle otomatik olarak listelenir."),
                     PAGE_X + 100, y + 68, 0, 0, focus > 0.5f ? quiet_ink : theme.muted, 1);
            } else {
                const FilmUi *film = &shell->film;
                bool wall = row->kind == ROW_POSTERS || row->kind == ROW_GRID;
                if (wall && (y > UI_HEIGHT + 40 || y + row->height < 0)) continue;
                float slide = row->kind == ROW_CONTINUE ? shell->continue_x.value : wall ? 0 : shell->recent_x.value;
                if (row->kind == ROW_CONTINUE) heading(shell, T("Kaldığın yerden devam et"), y - 24);
                else if (!wall) heading(shell, T("Son eklenenler"), y - 24);
                else if (row->first == 0 && film->series) heading(shell, T("Diziler"), y - 24);
                else if (row->first == film->series && film->films) heading(shell, T("Filmler"), y - 24);
                else if (row->first == film->series + film->films) heading(shell, T("Videolar"), y - 24);
                for (int order = 0; order <= row->count; ++order) {
                    /* Draw the focused card after the others. */
                    int i = order < row->count ? order : shell->columns[r];
                    if (order < row->count && r == shell->row && i == shell->columns[r]) continue;
                    if (order == row->count && r != shell->row) continue;
                    float x = PAGE_X + (float)POSTER_STEP * i - slide, focus = focus_of(shell, r, i);
                    if (row->kind == ROW_POSTERS) film_poster(shell, film->grid[row->first + i], -1, x, y, POSTER_W, POSTER_H, focus, 1);
                    else if (wall) film_card(shell, film->data->works[film->grid[row->first + i]].first, x, y, POSTER_W, VIDEO_H, focus);
                    else if (row->kind == ROW_CONTINUE) film_poster(shell, film->data->files[film->continued[i]].work, film->continued[i], x, y, POSTER_W, POSTER_H, focus, 2);
                    else film_poster(shell, film->recent[i], -1, x, y, POSTER_W, POSTER_H, focus, 2);
                }
            }
        }
    }
}

/* Library */

static void draw_library(Shell *shell) {
    Library *library = &shell->library;
    bool focused = shell->row > 0;
    text(shell, FONT_HERO, T("Dosyalar"), PAGE_X - 2, 132, 0, 0, theme.strong, 1);
    const char *inside = library->path + strlen(library->root);
    char place[PATH_MAX];
    size_t shares = strlen(LIBRARY_SHARES);
    if (strncmp(inside, "/" LIBRARY_SHARES, shares + 1) == 0) {
        snprintf(place, sizeof(place), "/%s%s", T(LIBRARY_SHARES), inside + 1 + shares);
        inside = place;
    }
    if (strncmp(inside, "/USB/", 5) == 0) {
        char drive[64], name[64];
        size_t length = strcspn(inside + 5, "/");
        snprintf(name, sizeof(name), "%.*s", (int)SDL_min(length, sizeof(name) - 1), inside + 5);
        usb_title(name, drive, sizeof(drive));
        snprintf(place, sizeof(place), "/USB/%s%.3900s", drive, inside + 5 + length);
        inside = place;
    }
    text(shell, FONT_BODY, *inside == '/' ? inside + 1 : T("Cihazındaki tüm dosyalar"),
         PAGE_X + 3, 180, 0, 900, theme.soft, 1);
    if (library->failed || !library->count) {
        panel(shell, PAGE_X, FILE_TOP, PAGE_W, 120, 18, 0, 0, 1);
        art_icon(&shell->art, ICON_FOLDER, PAGE_X + 32, FILE_TOP + 40, 40, theme.soft, 1);
        text(shell, FONT_HEAD, library->failed ? T("Klasör okunamadı") : T("Bu klasör boş"),
             PAGE_X + 100, FILE_TOP + 47, 0, 0, theme.strong, 1);
        text(shell, FONT_SMALL, T("USB bellek taktığında içindekiler burada görünür."), PAGE_X + 100, FILE_TOP + 75, 0, 0, theme.muted, 1);
        return;
    }
    if (library->detail) {
        LibraryEntry *item = &library->entries[library->selected];
        char size[64];
        snprintf(size, sizeof(size), "%.2f MB", item->size / 1e6);
        panel(shell, PAGE_X, FILE_TOP, PAGE_W, 150, 18, 0, 0, 1);
        art_icon(&shell->art, ICON_FILE, PAGE_X + 32, FILE_TOP + 52, 44, theme.soft, 1);
        text(shell, FONT_HEAD, item->name, PAGE_X + 104, FILE_TOP + 60, 0, 1020, theme.strong, 1);
        text(shell, FONT_BODY, size, PAGE_X + 104, FILE_TOP + 92, 0, 0, theme.soft, 1);
        return;
    }
    char count[64];
    snprintf(count, sizeof(count), "%d / %d%s", library->selected + 1, library->count, library->truncated ? "+" : "");
    text(shell, FONT_BODY, count, PAGE_RIGHT, 180, 1, 0, theme.muted, 1);
    for (int i = 0; i < FILE_ROWS && library->scroll + i < library->count; ++i)
        panel(shell, PAGE_X, FILE_TOP + (float)FILE_STEP * i, PAGE_W, 52, 14, 0, 0, 0.42f);
    float marker = shell->list_y.value;
    if (focused) panel(shell, PAGE_X, marker, PAGE_W, 52, 14, 1, 0, shell->old_row > 0 ? 1 : shell->focus_ease);
    for (int i = 0; i < FILE_ROWS && library->scroll + i < library->count; ++i) {
        LibraryEntry *item = &library->entries[library->scroll + i];
        float y = FILE_TOP + (float)FILE_STEP * i;
        bool covered = focused && fabsf(marker - y) < 26;
        SDL_Color color = covered ? ink : theme.strong, quiet = covered ? quiet_ink : theme.muted;
        Icon icon = item->directory ? ICON_FOLDER : library_matches(item->name, LIBRARY_VIDEO) ? ICON_FILM :
                    library_matches(item->name, LIBRARY_AUDIO) ? ICON_NOTE : photo_file(item->name) ? ICON_PHOTO : ICON_FILE;
        art_icon(&shell->art, icon, PAGE_X + 20, y + 14, 24, color, 1);
        char drive[64] = "";
        if (strcmp(inside, "/USB") == 0) usb_title(item->name, drive, sizeof(drive));
        text(shell, FONT_BODY, drive[0] ? drive : strcmp(item->name, LIBRARY_SHARES) == 0 ? T(LIBRARY_SHARES) : item->name, PAGE_X + 62, y + 26, 0, 900, color, 1);
        char size[48];
        if (item->directory) snprintf(size, sizeof(size), T("Klasör"));
        else snprintf(size, sizeof(size), "%.1f MB", item->size / 1e6);
        text(shell, FONT_SMALL, size, PAGE_RIGHT - 22, y + 26, 1, 0, quiet, 1);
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
    if (!shell->layering) fill(renderer, 0, 0, UI_WIDTH, UI_HEIGHT, black);
    if (!shell->layering && player->texture && player->width > 0 && player->height > 0) {
        double ratio = player->aspect > 0 ? player->aspect : (double)player->width / player->height;
        int width = UI_WIDTH, height = (int)(width / ratio);
        if (height > UI_HEIGHT) {
            height = UI_HEIGHT;
            width = (int)(height * ratio);
        }
        SDL_Rect destination = {(UI_WIDTH - width) / 2, (UI_HEIGHT - height) / 2, width, height};
        SDL_RenderCopy(renderer, player->texture, NULL, &destination);
    }
    if (shell->tv.playing) {
        draw_live(shell);
        return;
    }
    draw_subtitles(shell, player->paused || SDL_GetTicks64() < shell->player_controls_until);
    if (shell->film.panel) shell->player_controls_until = SDL_GetTicks64() + 1000;
    draw_intro(shell);
    bool controls = player->direct || player->failed || player->paused || player->finished || !player->texture ||
                    SDL_GetTicks64() < shell->player_controls_until;
    if (!controls) return;
    fill(renderer, 0, 0, UI_WIDTH, 84, bar);
    text(shell, FONT_CLOCK, player->title, PAGE_X, 42, 0, 1120, theme.strong, 1);
    if (player->failed) {
        text(shell, FONT_TITLE, T("Oynatma başlatılamadı"), PAGE_X, 300, 0, 0, theme.strong, 1);
        text(shell, FONT_BODY, player->error, PAGE_X, 348, 0, 1120, theme.soft, 1);
    } else if (!player->texture && !player->direct) {
        const char *status = player->position > 0 ? T("Ses oynatılıyor") : T("Medya açılıyor…");
        if (player->paused) status = T("Duraklatıldı");
        text(shell, FONT_TITLE, status, PAGE_X, 320, 0, 0, theme.strong, 1);
    }
    fill(renderer, 0, 600, UI_WIDTH, 120, bar);
    fill(renderer, PAGE_X, 622, PAGE_W, 5, (SDL_Color){58, 58, 66, 255});
    if (player->duration > 0) {
        double ratio = player->position / player->duration;
        ratio = ratio < 0 ? 0 : ratio > 1 ? 1 : ratio;
        fill(renderer, PAGE_X, 622, (int)(PAGE_W * ratio), 5, theme.strong);
    }
    char position[32], duration[32], value[80];
    format_time(player->position, position, sizeof(position));
    format_time(player->duration, duration, sizeof(duration));
    snprintf(value, sizeof(value), "%s / %s", position, duration);
    text(shell, FONT_BODY, value, PAGE_X, 650, 0, 0, theme.strong, 1);
    if (shell->muted) snprintf(value, sizeof(value), T("Sessiz"));
    else snprintf(value, sizeof(value), T("Ses %%%d"), shell->volume);
    text(shell, FONT_BODY, value, UI_WIDTH / 2.0f, 650, 0.5f, 0, theme.soft, 1);
    const char *state = player->failed ? T("Hata") : player->finished ? T("Tamamlandı") : player->paused ? T("Duraklatıldı") : T("Oynatılıyor");
    text(shell, FONT_BODY, state, PAGE_RIGHT, 650, 1, 0, theme.soft, 1);
    text(shell, FONT_SMALL, T("Enter  Oynat/Duraklat     ← →  10 sn     ↑ ↓  Altyazı ve Ses     Esc  Geri"), PAGE_X, 688, 0, 0, theme.muted, 1);
    if (player->silent) text(shell, FONT_SMALL, T("Sanal ekran · Ses kapalı"), PAGE_RIGHT, 688, 1, 0, theme.muted, 1);
    if (player->finished) draw_next(shell);
    if (shell->film.panel) draw_panel(shell);
}

static void draw_page(Shell *shell) {
    if (shell->page == PAGE_HOME || shell->page == PAGE_FILMS) hero_backdrop(shell, 0, 1);
    else art_quiet(&shell->art, 0, quiet_dim(shell), 1);
    bool scrolled = shell->scroll.value > 0.5f && shell->page != PAGE_HOME;
    if (scrolled) SDL_RenderSetClipRect(shell->renderer, &(SDL_Rect){0, NAV_BOTTOM, UI_WIDTH, UI_HEIGHT - NAV_BOTTOM});
    if (shell->page == PAGE_HOME || shell->page == PAGE_FILMS) draw_scenic(shell);
    else if (shell->page == PAGE_SETTINGS) draw_settings(shell);
    else if (shell->page == PAGE_TV) draw_tv(shell);
    else if (shell->page == PAGE_APPS) app_page_open(shell) ? draw_app_detail(shell) : draw_apps(shell);
    else if (shell->page == PAGE_APP) draw_app(shell);
    else if (shell->page == PAGE_SEARCH) draw_find(shell);
    else if (shell->page == PAGE_PHOTOS) draw_photos(shell);
    else draw_library(shell);
    if (scrolled) SDL_RenderSetClipRect(shell->renderer, NULL);
    /* Fade new pages in by laying the backdrop over them. */
    if (shell->page_ease < 1) {
        if (shell->page == PAGE_HOME || shell->page == PAGE_FILMS) hero_backdrop(shell, shell->page == PAGE_HOME ? 0 : NAV_BOTTOM, 1 - shell->page_ease);
        else art_quiet(&shell->art, NAV_BOTTOM, quiet_dim(shell), 1 - shell->page_ease);
    }
    /* The bar lies over a picture, unless that has faded behind the rows. */
    if ((shell->page == PAGE_HOME || shell->page == PAGE_FILMS) && shell->dim.value < 0.4f) theme_use(false);
    draw_nav(shell);
    theme_use(page_light(shell));
    if (shell->store.moving[0]) {
        const char *hint = T("Oklarla taşı, Tamam ile bırak");
        int width = (int)text_width(shell, FONT_BODY, hint) + 52;
                art_shape(&shell->art, SPRITE_PANEL, (UI_WIDTH - width) / 2.0f, UI_HEIGHT - 58, width, 42, 21, theme.sheet_top, theme.sheet_top, 0, 1);
        text(shell, FONT_BODY, hint, UI_WIDTH / 2.0f, UI_HEIGHT - 37, 0.5f, 0, theme.strong, 1);
    }
}

#endif
