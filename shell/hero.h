#ifndef FOS_HERO_H
#define FOS_HERO_H

/* The picture behind the wall of films: the work under the focus, or the one in front. */

#define SEEK_REST_MS 300
#define SEEK_KEEP_MS 1600

/* What the large picture of a work is made from, and the number that it is kept under. */
static uint64_t hero_source(const FilmUi *film, int index, const char **source) {
    const Work *work = &film->data->works[index];
    const ArchiveFile *file = &film->data->files[work->first];
    if (source) *source = work->backdrop[0] ? work->backdrop : file->path;
    return work->backdrop[0] ? catalog_key(work->backdrop, 0) : file->key;
}

static PictureSlot *hero_picture(Shell *shell, int index) {
    const char *source;
    uint64_t key = hero_source(&shell->film, index, &source);
    PictureSlot *slot = film_picture(shell, key, PICTURE_SCENE, source);
    /* Without the internet, a frame of the video has to do. */
    if (slot && slot->done && !slot->surface && !slot->cards[0] && live_web(source)) {
        const ArchiveFile *file = &shell->film.data->files[shell->film.data->works[index].first];
        slot = film_picture(shell, file->key, PICTURE_SCENE, file->path);
    }
    /* The graphics chip keeps its own copy. */
    if (slot && slot->surface && !slot->cards[0] && !shell->art.canvas) {
        slot->cards[0] = art_texture(shell->renderer, slot->surface);
        slot->surface = NULL;
    }
    return slot;
}

static bool hero_pictured(const PictureSlot *slot) {
    return slot && (slot->surface || slot->cards[0]);
}

/* The work under the focus, or -1. */
static int focused_work(const Shell *shell) {
    const FilmUi *film = &shell->film;
    if (!film->data || shell->row >= shell->row_count || shell->page != PAGE_FILMS || film->open) return -1;
    const Row *row = &shell->rows[shell->row];
    int column = shell->columns[shell->row];
    if (column >= row->count) return -1;
    if (row->kind == ROW_POSTERS || row->kind == ROW_GRID) return film_cell_work(film, film->grid[row->first + column]);
    return -1;
}

enum { SEEK_WAITS, SEEK_ASKED, SEEK_ENDED };

static bool backdrop_waits(const Shell *shell) {
    return (shell->page == PAGE_HOME || shell->page == PAGE_FILMS) && !shell->player.active && !shell->setup && shell->film.seek_step != SEEK_ENDED;
}

/* Whether the background has to be looked at again although no key was pressed. */
static bool backdrop_due(const Shell *shell) {
    const FilmUi *film = &shell->film;
    return backdrop_waits(shell) && SDL_GetTicks64() - film->seek_since >= (film->seek_step == SEEK_WAITS ? SEEK_REST_MS : SEEK_KEEP_MS);
}

/* Before a frame is drawn: choose the picture behind the page, and note when it changes. */
static void hero_update(Shell *shell) {
    FilmUi *film = &shell->film;
    if (shell->player.active || shell->setup) return;
    if (shell->page != PAGE_FILMS) film->lead_key = 0;
    if (shell->page != PAGE_HOME && shell->page != PAGE_FILMS) return;
    Uint64 now = SDL_GetTicks64();
    int work = focused_work(shell);
    bool browsing = work >= 0;
    if (browsing && shell->page == PAGE_FILMS && film->lead_key != film->data->works[work].key) {
        film->lead_key = film->data->works[work].key;
        film->lead_changed = now;
        if (!shell->animating) motion_start(shell);
    }
    if (film->open) work = film->work;
    else if (!browsing && shell->page == PAGE_FILMS && film->recent_count) work = film->data->files[featured_film(shell)].work;
    uint64_t key = work < 0 ? 0 : film->data->works[work].key;
    if (key != film->seek_key) {
        film->seek_key = key;
        film->seek_since = now;
        film->seek_step = SEEK_WAITS;
    }
    if (key) {
        /* Making a picture takes seconds, so ask for it only when the focus rests. */
        uint64_t large = hero_source(film, work, NULL);
        bool ready = false;
        for (int i = 0; i < FILM_SLOTS && !ready; ++i)
            ready = film->slots[i].used && film->slots[i].kind == PICTURE_SCENE && film->slots[i].key == large && hero_pictured(&film->slots[i]);
        PictureSlot *slot = ready || !browsing || shell->self_test || now - film->seek_since >= SEEK_REST_MS ? hero_picture(shell, work) : NULL;
        if (slot && film->seek_step == SEEK_WAITS) film->seek_step = SEEK_ASKED;
        if (hero_pictured(slot)) film->seek_step = SEEK_ENDED;
        else {
            bool failed = slot && slot->done;
            if (failed || now - film->seek_since >= SEEK_KEEP_MS) film->seek_step = SEEK_ENDED;
            /* The last picture stays for a moment instead of a short look at the wallpaper. */
            else if (film->back_key) return;
            key = 0;
        }
    } else film->seek_step = SEEK_ENDED;
    if (key == film->back_key) return;
    film->back_old = film->back_key;
    film->back_key = key;
    film->back_changed = now;
    if (!shell->animating) motion_start(shell);
}

static void hero_layer(Shell *shell, uint64_t key, int top, float dim, float alpha) {
    int work = work_find(&shell->film, key);
    PictureSlot *slot = work >= 0 ? hero_picture(shell, work) : NULL;
    if (hero_pictured(slot)) art_layer(&shell->art, slot->cards[0], slot->surface, top, dim, alpha);
    else art_backdrop(&shell->art, top, dim, alpha);
}

/* The background of the home page and of the wall of films. */
static void hero_backdrop(Shell *shell, int top, float alpha) {
    const FilmUi *film = &shell->film;
    float dim = shell->dim.value, words = shell->page == PAGE_HOME ? hero_words(shell) : 1;
    if (film->back_ease >= 1 || alpha < 1) hero_layer(shell, film->back_key, top, dim, alpha);
    else {
        hero_layer(shell, film->back_old, top, dim, 1);
        hero_layer(shell, film->back_key, top, dim, film->back_ease);
    }
    /* Words need a darker left half. The wallpaper is dark enough. */
    float pictured = (film->back_key ? film->back_ease : 0) + (film->back_old ? 1 - film->back_ease : 0);
    if (theme_light) pictured *= fmaxf(1 - dim / 0.5f, 0); /* The words have gone, and the page has become pale. */
    if (words * pictured * alpha > 0.01f && !shell->sheet) {
        SDL_Surface *surface = picture_sheet(shell->light);
        shell->sheet = surface ? SDL_CreateTextureFromSurface(shell->renderer, surface) : NULL;
        SDL_FreeSurface(surface);
        if (shell->sheet) SDL_SetTextureBlendMode(shell->sheet, SDL_BLENDMODE_BLEND);
    }
    if (words * pictured * alpha > 0.01f && shell->sheet) {
        SDL_Rect area = {0, top, UI_WIDTH, UI_HEIGHT - top};
        SDL_SetTextureAlphaMod(shell->sheet, (Uint8)(255 * fminf(1, words * pictured * alpha)));
        SDL_RenderCopy(shell->renderer, shell->sheet, &area, &area);
    }
    /* The page of a film is dark in both themes, but its picture was made for a light page. */
    if (!shell->light || theme_light) return;
    for (int y = SDL_max(top, 320); y < 440; y += 4) fill(shell->renderer, 0, y, UI_WIDTH, 4, (SDL_Color){10, 10, 13, (Uint8)(255 * alpha * picture_step((float)y, 316, 116))});
    fill(shell->renderer, 0, 440, UI_WIDTH, UI_HEIGHT - 440, (SDL_Color){10, 10, 13, (Uint8)(255 * alpha)});
}

#endif
