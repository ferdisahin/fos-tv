#ifndef FOS_INTRO_UI_H
#define FOS_INTRO_UI_H

/* The button that skips the opening of an episode. */

#define INTRO_BUTTON_MS 12000

/* The season of an episode as a list for the thread, beginning with a place of its own when "first" is given. */
static IntroSeason *intro_collect(const Archive *data, int file, int *index) {
    const ArchiveFile *files = data->files;
    int from = file, to = file + 1;
    while (from > 0 && files[from - 1].work == files[file].work && files[from - 1].season == files[file].season) --from;
    while (to < data->file_count && files[to].work == files[file].work && files[to].season == files[file].season) ++to;
    if (to - from < 2) return NULL;
    IntroSeason *season = intro_season(to - from);
    for (int i = from; season && i < to; ++i) {
        /* To listen, begin with this episode and the next ones. To compare, keep the order. */
        int at = index ? i - from : (i - file + to - from) % (to - from);
        season->files[at].key = files[i].key;
        season->files[at].path = strdup(files[i].path);
        if (!season->files[at].path) {
            intro_season_free(season);
            return NULL;
        }
    }
    if (index) *index = file - from;
    return season;
}

static void intro_wish(Shell *shell, int file) {
    const Archive *data = shell->film.data;
    if (!shell->options.intro || !data || file < 0 || file >= data->file_count || !data->files[file].episode) return;
    intros_wish(&shell->intros, intro_collect(data, file, NULL));
}

/* The series that were watched last, when the films are there. */
static void intro_recent(Shell *shell) {
    FilmUi *film = &shell->film;
    if (film->intro_begun || !film->data || !film->data->file_count) return;
    film->intro_begun = true;
    for (int i = SDL_min(film->continue_count, INTRO_SEASONS) - 1; i >= 0; --i) intro_wish(shell, film->continued[i]);
}

static void intro_begin(Shell *shell) {
    FilmUi *film = &shell->film;
    int file = film_find(shell, shell->playing_key), index = 0;
    film->intro_shown = film->intro_inside = film->intro_skipped = false;
    if (!shell->options.intro || file < 0 || !film->data->files[file].episode) return;
    intros_play(&shell->intros, intro_collect(film->data, file, &index), index);
    intro_wish(shell, file); /* For the next time. It waits until nothing plays. */
}

static bool intro_span(Shell *shell, IntroSpan *span) {
    const Player *player = &shell->player;
    int file = film_find(shell, shell->playing_key);
    if (!shell->options.intro || file < 0 || !shell->film.data->files[file].episode) return false;
    if (player->opening_to > player->opening_from) *span = (IntroSpan){(float)player->opening_from, (float)player->opening_to};
    else if (!intros_answer(&shell->intros, shell->playing_key, span)) return false;
    return true;
}

/* Returns true when the button comes or goes. */
static bool intro_tick(Shell *shell) {
    FilmUi *film = &shell->film;
    const Player *player = &shell->player;
    IntroSpan span;
    double now = player->position;
    bool inside = player->frames > 0 && !player->finished && !(shell->resume_at > 0) && !shell->seek_wait && intro_span(shell, &span) && now >= span.from && now < span.to - 3;
    if (inside && !film->intro_inside) film->intro_until = SDL_GetTicks64() + INTRO_BUTTON_MS;
    if (film->intro_skipped && intro_span(shell, &span) && now < span.from) film->intro_skipped = false;
    film->intro_inside = inside;
    bool shown = inside && !film->intro_skipped && !film->panel && SDL_GetTicks64() < film->intro_until;
    bool changed = shown != film->intro_shown;
    film->intro_shown = shown;
    return changed;
}

static void intro_skip(Shell *shell) {
    IntroSpan span;
    if (!intro_span(shell, &span)) return;
    shell->film.intro_skipped = true;
    shell->film.intro_shown = false;
    /* The film goes on at the last whole picture before this moment, which is most often the first one of the scene. */
    player_seek_to(&shell->player, span.to + 0.4);
}

static void draw_intro(Shell *shell) {
    if (!shell->film.intro_shown) return;
    const char *label = T("İntroyu Atla");
    float width = text_width(shell, FONT_BODY, label) + 82, x = PAGE_RIGHT - width, y = controls_visible(shell) ? 470 : 524;
    art_shape(&shell->art, SPRITE_PANEL, x, y, (int)width, 52, 16, white, (SDL_Color){232, 232, 238, 255}, 0, 0.96f);
    art_icon(&shell->art, ICON_NEXT, x + 24, y + 16, 20, ink, 1);
    text(shell, FONT_BODY, label, x + 56, y + 26, 0, 0, ink, 1);
}

#endif
