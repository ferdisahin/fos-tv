#ifndef FOS_HERO_H
#define FOS_HERO_H

/*
 * The sliding film area at the top of the home page. Every slide is a film or series of the
 * library: a large frame of it fills the screen, with its details and its poster in front.
 */

#define HERO_TEXT_W 660
#define HERO_LINES 3
#define HERO_SECONDS 9
#define HERO_GRACE_MS 450
#define SEEK_REST_MS 300
#define SEEK_KEEP_MS 1600

/* Pick the slides: what was left open first, then new works that have something to tell. */
static void hero_collect(Shell *shell) {
    FilmUi *film = &shell->film;
    uint64_t shown = film->slide < film->slide_count ? film->slide_key : 0;
    int found = 0, picked[HERO_SLIDES];
    for (int pass = 0; film->data && pass < 3; ++pass) {
        int count = pass == 0 ? film->continue_count : film->recent_count, before = found;
        for (int i = 0; i < count && found < HERO_SLIDES; ++i) {
            int index = pass == 0 ? film->data->files[film->continued[i]].work : film->recent[i];
            const Work *work = &film->data->works[index];
            bool known = false;
            for (int j = 0; j < found; ++j) known = known || picked[j] == index;
            if (known || (pass == 0 && found - before == 2) || (pass == 1 && !work->overview[0]) || (pass == 2 && found >= 3)) continue;
            picked[found++] = index;
        }
    }
    /* Stay on the same work when the library changes. */
    film->slide = 0;
    for (int i = 0; i < found; ++i) {
        film->slides[i] = picked[i];
        if (film->data->works[picked[i]].key == shown) film->slide = i;
    }
    film->slide_count = found;
    film->slide_key = found ? film->data->works[picked[film->slide]].key : 0;
    film->slide_old = film->slide;
    film->slide_by_itself = false;
}

static void hero_turn(Shell *shell, int step, bool by_itself) {
    FilmUi *film = &shell->film;
    film->slide_old = film->slide;
    film->slide = (film->slide + step + film->slide_count) % film->slide_count;
    film->slide_key = film->data->works[film->slides[film->slide]].key;
    film->slide_step = step;
    film->slide_changed = SDL_GetTicks64();
    film->slide_by_itself = by_itself;
    motion_start(shell);
}

/* The work that a key press means. Just after a slide changed by itself, that is still the old one. */
static int hero_work(const Shell *shell) {
    const FilmUi *film = &shell->film;
    bool late = film->slide_by_itself && SDL_GetTicks64() - film->slide_changed < HERO_GRACE_MS;
    return film->slides[late ? film->slide_old : film->slide];
}

static int focused_work(const Shell *shell);

/* Whether it is time for the next slide. */
static bool hero_due(const Shell *shell) {
    const FilmUi *film = &shell->film;
    if (shell->page != PAGE_HOME || shell->setup || film->slide_count < 2 || shell->player.active || shell->saver || shell->dialog.kind ||
        shell->lite || shell->self_test || shell->animating || scroll_target(shell) > 0 || focused_work(shell) >= 0) return false;
    /* Wait a little for a picture that is still being made. */
    const ArchiveFile *next = &film->data->files[film->data->works[film->slides[(film->slide + 1) % film->slide_count]].first];
    Uint64 now = SDL_GetTicks64(), patience = HERO_SECONDS * 1000;
    for (int i = 0; i < FILM_SLOTS; ++i) {
        const PictureSlot *slot = &film->slots[i];
        if (slot->used && slot->kind == PICTURE_SCENE && slot->key == next->key && !slot->done) patience *= 3;
    }
    Uint64 since = shell->last_input > film->slide_changed ? shell->last_input : film->slide_changed;
    return now - since >= patience;
}

static PictureSlot *hero_picture(Shell *shell, int index) {
    const Work *work = &shell->film.data->works[index];
    const ArchiveFile *file = &shell->film.data->files[work->first];
    PictureSlot *slot = film_picture(shell, file->key, PICTURE_SCENE, file->path);
    /* The poster is asked for last, so it is made first. Its card is ready before the slide comes. */
    PictureSlot *poster = film_picture(shell, work->key, PICTURE_POSTER, work->poster);
    if (!shell->animating) film_texture(shell, poster, POSTER_W, POSTER_H, 14, false);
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
    if (!film->data || shell->row >= shell->row_count || (shell->page != PAGE_HOME && shell->page != PAGE_FILMS) || film->open) return -1;
    const Row *row = &shell->rows[shell->row];
    int column = shell->columns[shell->row];
    if (column >= row->count) return -1;
    if (row->kind == ROW_CONTINUE) return film->data->files[film->continued[column]].work;
    if (row->kind == ROW_RECENT) return film->recent[column];
    if (row->kind == ROW_POSTERS || row->kind == ROW_GRID) return film->grid[row->first + column];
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
    if ((shell->page != PAGE_HOME && shell->page != PAGE_FILMS) || film->open) return;
    Uint64 now = SDL_GetTicks64();
    int work = focused_work(shell);
    bool browsing = work >= 0;
    if (browsing && shell->page == PAGE_FILMS && film->lead_key != film->data->works[work].key) {
        film->lead_key = film->data->works[work].key;
        film->lead_changed = now;
        if (!shell->animating) motion_start(shell);
    }
    if (!browsing && shell->page == PAGE_HOME && film->slide_count) work = film->slides[film->slide];
    if (!browsing && shell->page == PAGE_FILMS && film->recent_count && !film->search[0]) work = film->data->files[featured_film(shell)].work;
    uint64_t key = work < 0 ? 0 : film->data->works[work].key;
    if (key != film->seek_key) {
        film->seek_key = key;
        film->seek_since = now;
        film->seek_step = SEEK_WAITS;
    }
    if (key) {
        /* Making a picture takes seconds, so ask for it only when the focus rests. */
        const ArchiveFile *file = &film->data->files[film->data->works[work].first];
        bool ready = false;
        for (int i = 0; i < FILM_SLOTS && !ready; ++i)
            ready = film->slots[i].used && film->slots[i].kind == PICTURE_SCENE && film->slots[i].key == file->key && hero_pictured(&film->slots[i]);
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
    /* Have the neighbours ready before they are needed. */
    if (shell->page == PAGE_HOME && !browsing && !shell->animating && film->slide_count > 1) {
        hero_picture(shell, film->slides[(film->slide + 1) % film->slide_count]);
        hero_picture(shell, film->slides[(film->slide + film->slide_count - 1) % film->slide_count]);
    }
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
    float dim = shell->dim.value;
    if (film->back_ease >= 1 || alpha < 1) hero_layer(shell, film->back_key, top, dim, alpha);
    else {
        hero_layer(shell, film->back_old, top, dim, 1);
        hero_layer(shell, film->back_key, top, dim, film->back_ease);
    }
}

static void hero_slide(Shell *shell, int index, float left, float top, float alpha) {
    const FilmUi *film = &shell->film;
    const Work *work = &film->data->works[index];
    const ArchiveFile *file = &film->data->files[film_target(shell, index)];
    const ResumePoint *resume = resume_find(&shell->resume, file->key);
    char facts[300], label[120];
    snprintf(label, sizeof(label), "%s", resume ? T("KALDIĞIN YERDEN") : work->kind == WORK_SERIES ? T("SON EKLENEN DİZİ") : T("SON EKLENEN"));
    if (resume) {
        char span[32];
        format_span(resume->duration - resume->position, span, sizeof(span));
        snprintf(label, sizeof(label), T("KALDIĞIN YERDEN  ·  %s kaldı"), span);
    }
    film_facts(shell, index, facts, sizeof(facts));
    if (file->episode && resume) {
        char episode[60], rest[200];
        film_episode(file, episode, sizeof(episode));
        snprintf(rest, sizeof(rest), "%.199s", facts);
        snprintf(facts, sizeof(facts), "%s  ·  %s", episode, rest);
    }

    /* The text stands on the buttons, so a short summary leaves no hole. */
    float line = font_sizes[FONT_BODY] * 1.4f;
    int lines = (int)lroundf(paragraph(shell, FONT_BODY, work->overview, left, 0, HERO_TEXT_W, HERO_LINES, white, -1) / line);
    float y = top + HERO_BUTTONS - 36 - line * (float)(lines - 1);
    if (lines) paragraph(shell, FONT_BODY, work->overview, left + 3, y, HERO_TEXT_W, HERO_LINES, summary_color, alpha);
    y -= lines ? 34 : 6;
    text(shell, FONT_BODY, facts, left + 3, y, 0, HERO_TEXT_W, amber, alpha);
    y -= 48;
    bool large = text_width(shell, FONT_HERO, work->name) <= HERO_TEXT_W;
    text(shell, large ? FONT_HERO : FONT_TITLE, work->name, left, y, 0, HERO_TEXT_W, white, alpha);
    text(shell, FONT_SMALL, label, left + 3, y - 45, 0, HERO_TEXT_W, soft, alpha);

    PictureSlot *slot = film_picture(shell, work->key, PICTURE_POSTER, work->poster);
    SDL_Texture *card = film_texture(shell, slot, POSTER_W, POSTER_H, 14, false);
    if (!card) return;
    float x = PAGE_RIGHT - POSTER_W + (left - PAGE_X);
    SDL_SetTextureAlphaMod(card, (Uint8)(alpha * 255));
    SDL_RenderCopyF(shell->renderer, card, NULL, &(SDL_FRect){x, top + HERO_BUTTONS + 44 - POSTER_H, POSTER_W, POSTER_H});
    SDL_SetTextureAlphaMod(card, 255);
    art_shape(&shell->art, SPRITE_RING, x, top + HERO_BUTTONS + 44 - POSTER_H, POSTER_W, POSTER_H, 14, white, white, 0, 0.16f * alpha);
}

static void draw_slides(Shell *shell, int row, float alpha) {
    const FilmUi *film = &shell->film;
    if (alpha <= 0.01f) return;
    float top = -shell->scroll.value, turn = film->slide_ease;
    /* The old text leaves before the new one comes, so they are never read on top of each other. */
    if (turn < 0.4f) {
        float out = turn / 0.4f;
        hero_slide(shell, film->slides[film->slide_old], PAGE_X - 26 * out * out * (float)film->slide_step, top, alpha * (1 - out));
    } else {
        float rest = 1 - (turn - 0.4f) / 0.6f;
        hero_slide(shell, film->slides[film->slide], PAGE_X + 40 * rest * rest * rest * (float)film->slide_step, top, alpha * (1 - rest * rest));
    }
    int index = film->slides[turn < 0.4f ? film->slide_old : film->slide];
    const ArchiveFile *file = &film->data->files[film_target(shell, index)];
    float x = PAGE_X, y = top + HERO_BUTTONS;
    x += button(shell, ICON_PLAY, resume_find(&shell->resume, file->key) ? T("Devam Et") : T("Hemen İzle"), x, y, focus_of(shell, row, 0), alpha) + 14;
    button(shell, ICON_INFO, T("Ayrıntılar"), x, y, focus_of(shell, row, 1), alpha);
    if (film->slide_count < 2) return;
    x = UI_WIDTH / 2.0f - (float)(film->slide_count * 16 + 12) / 2;
    for (int i = 0; i < film->slide_count; ++i) {
        float lit = i == film->slide ? turn : i == film->slide_old ? 1 - turn : 0;
        int width = 8 + (int)lroundf(14 * lit);
        SDL_Color color = {255, 255, 255, (Uint8)(84 + 171 * lit)};
        art_shape(&shell->art, SPRITE_PANEL, x, y + 66, width, 8, 4, color, color, 0, alpha);
        x += (float)width + 8;
    }
}

#endif
