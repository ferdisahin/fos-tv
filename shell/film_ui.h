#ifndef FOS_FILM_UI_H
#define FOS_FILM_UI_H

static void intro_wish(Shell *shell, int file);
static void intro_recent(Shell *shell);
static bool intro_tick(Shell *shell);

/*
 * Film pages: the poster wall, details of one film or series, search, subtitles and the
 * panel for sound and subtitles during playback. Included by main.c after settings.h.
 */

#define DETAIL_ACTIONS 352
#define DETAIL_TABS 452
#define DETAIL_BODY 516
#define DETAIL_W 640
#define FACE_W 142
#define FACE_STEP 171
#define FACE_COUNT 7
#define EPISODE_H 84
#define EPISODE_W 800 /* The summary of an episode. */
#define EPISODE_LINES 6
#define NEXT_EPISODE_MS 8000

enum { ACTION_PLAY, ACTION_RESTART, ACTION_WATCHED, ACTION_SUBTITLE, ACTION_KIDS, ACTION_NAME, ACTION_COUNT };
/* The lower half of the page of a film. Seasons have their own number, from 0. */
enum { PART_FIRST = -9, PART_ABOUT = -4, PART_SIMILAR, PART_CAST, PART_FILES };
enum { PANEL_TEXT, PANEL_SOUND, PANEL_SIZE, PANEL_DELAY, PANEL_VOLUME, PANEL_FIND, PANEL_COUNT };

static const int subtitle_sizes[] = {26, 32, 40, 50};
static const char *subtitle_size_names[] = {"Küçük", "Normal", "Büyük", "Çok Büyük"};

/* Pictures */

static PictureSlot *film_picture(Shell *shell, uint64_t key, int kind, const char *source) {
    FilmUi *film = &shell->film;
    PictureSlot *oldest = &film->slots[0], *slot = NULL;
    if (!source[0]) return NULL;
    for (int i = 0; i < FILM_SLOTS && !slot; ++i) {
        PictureSlot *item = &film->slots[i];
        if (item->used && item->key == key && item->kind == kind) slot = item;
        else if (item->used < oldest->used) oldest = item;
    }
    if (!slot && kind == PICTURE_SCENE) {
        /* These are large, so only the last few stay in memory. */
        PictureSlot *last = NULL;
        int scenes = 0;
        for (int i = 0; i < FILM_SLOTS; ++i) {
            PictureSlot *item = &film->slots[i];
            if (!item->used || item->kind != kind) continue;
            ++scenes;
            if (!last || item->used < last->used) last = item;
        }
        if (scenes >= SCENE_SLOTS) oldest = last;
    }
    Uint64 now = SDL_GetTicks64();
    if (!slot) {
        slot = oldest;
        SDL_FreeSurface(slot->surface);
        for (int i = 0; i < 2; ++i) if (slot->cards[i]) SDL_DestroyTexture(slot->cards[i]);
        *slot = (PictureSlot){.key = key, .kind = kind};
    }
    /* A request can be pushed out of the queue by newer ones, so it is repeated. */
    if (!slot->done && (!slot->asked || now - slot->asked > 15000)) {
        slot->asked = now;
        films_picture(&shell->films, key, kind, source);
    }
    slot->used = ++film->order;
    return slot;
}

static SDL_Texture *film_texture(Shell *shell, PictureSlot *slot, int w, int h, int radius, bool shaded) {
    if (!slot || !slot->surface) return NULL;
    int at = slot->cards[0] && (slot->widths[0] != w || slot->radii[0] != radius || slot->shaded[0] != shaded) ? 1 : 0;
    if (slot->cards[at] && (slot->widths[at] != w || slot->radii[at] != radius || slot->shaded[at] != shaded)) {
        SDL_DestroyTexture(slot->cards[at]);
        slot->cards[at] = NULL;
    }
    if (!slot->cards[at]) slot->cards[at] = art_picture(&shell->art, slot->surface, w, h, radius, shaded);
    slot->widths[at] = w;
    slot->radii[at] = radius;
    slot->shaded[at] = shaded;
    return slot->cards[at];
}

/* Drop a picture that has changed, so that it is asked for again. */
static void film_repaint(Shell *shell, uint64_t key) {
    for (int i = 0; i < FILM_SLOTS; ++i) {
        PictureSlot *slot = &shell->film.slots[i];
        if (slot->key != key || slot->kind != PICTURE_POSTER) continue;
        SDL_FreeSurface(slot->surface);
        for (int c = 0; c < 2; ++c) if (slot->cards[c]) SDL_DestroyTexture(slot->cards[c]);
        memset(slot, 0, sizeof(*slot));
    }
}

static PictureSlot *film_frame(Shell *shell, int file) {
    const ArchiveFile *item = &shell->film.data->files[file];
    return film_picture(shell, item->key, PICTURE_FRAME, item->path);
}

/* Lists */

static int film_find(const Shell *shell, uint64_t key) {
    const Archive *data = shell->film.data;
    for (int i = 0; data && i < data->file_count; ++i) if (data->files[i].key == key) return i;
    return -1;
}

static void refresh_continued(Shell *shell) {
    FilmUi *film = &shell->film;
    film->continue_count = 0;
    if (shell->options.resume)
        for (int i = 0; i < shell->resume.count; ++i) {
            int file = film_find(shell, shell->resume.points[i].key);
            if (file >= 0) film->continued[film->continue_count++] = file;
        }
    layout(shell);
}

static const Archive *film_sorting;

static const FilmSet *film_sorting_sets;

static int film_name_compare(const void *left, const void *right) {
    int one = *(const int *)left, two = *(const int *)right;
    const FilmSet *first = one < 0 ? &film_sorting_sets[-1 - one] : NULL, *second = two < 0 ? &film_sorting_sets[-1 - two] : NULL;
    const Work *a = &film_sorting->works[first ? first->first : one], *b = &film_sorting->works[second ? second->first : two];
    static const int order[] = {[WORK_SERIES] = 0, [WORK_FILM] = 1, [WORK_VIDEO] = 2};
    if (a->kind != b->kind) return order[a->kind] - order[b->kind];
    int names = strcasecmp(first ? first->name : a->name, second ? second->name : b->name);
    return names ? names : a->year - b->year;
}

/* The parts of a story in the order in which they came out. Without a year they come last. */
static int film_year_compare(const void *left, const void *right) {
    const Work *a = &film_sorting->works[*(const int *)left], *b = &film_sorting->works[*(const int *)right];
    if (a->year != b->year) return !a->year ? 1 : !b->year ? -1 : a->year - b->year;
    return strcasecmp(a->name, b->name);
}

static int film_date_compare(const void *left, const void *right) {
    const Work *a = &film_sorting->works[*(const int *)left], *b = &film_sorting->works[*(const int *)right];
    return a->modified != b->modified ? (a->modified < b->modified ? 1 : -1) : strcasecmp(a->name, b->name);
}

/* Sets of films */

static int film_set_find(const FilmUi *film, uint64_t key) {
    for (int i = 0; key && i < film->set_count; ++i) if (film->sets[i].key == key) return i;
    return -1;
}

/* The work that stands for a place on the wall: for a set its first film. */
static int film_cell_work(const FilmUi *film, int cell) {
    return cell < 0 ? film->sets[-1 - cell].first : cell;
}

static uint64_t film_cell_key(const FilmUi *film, int cell) {
    return cell < 0 ? film->sets[-1 - cell].key : film->data->works[cell].key;
}

/* Collect the sets of which the library has at least two films. */
static void film_sets(FilmUi *film) {
    const Archive *data = film->data;
    int count = data ? data->work_count : 0, kept = 0;
    free(film->sets);
    film->sets = count ? malloc(sizeof(*film->sets) * (size_t)count) : NULL;
    film->set_count = 0;
    if (!film->sets) return;
    film_sorting = data;
    for (int i = 0; i < count; ++i) {
        const Work *work = &data->works[i];
        if (!work->set) continue;
        int at = film_set_find(film, work->set);
        if (at < 0) film->sets[at = film->set_count++] = (FilmSet){work->set, work->set_name, work->set_poster, i, 0};
        FilmSet *set = &film->sets[at];
        ++set->count;
        if (!set->poster[0]) set->poster = work->set_poster;
        if (film_year_compare(&i, &set->first) < 0) set->first = i;
    }
    for (int i = 0; i < film->set_count; ++i) if (film->sets[i].count > 1) film->sets[kept++] = film->sets[i];
    film->set_count = kept;
}

/* Genres */

enum { FILTER_ALL, FILTER_SERIES, FILTER_FILMS, FILTER_GENRE };

/* The next name of a list such as "Drama, Action & Adventure", which has three. */
static bool genre_next(const char **at, char *name, size_t size) {
    while (**at) {
        *at += strspn(*at, " ,&");
        size_t length = strcspn(*at, ",&"), kept = length;
        while (kept && (*at)[kept - 1] == ' ') --kept;
        snprintf(name, size, "%.*s", (int)kept, *at);
        text_trim(name);
        *at += length;
        if (name[0]) return true;
    }
    return false;
}

/* Films have "Bilim-Kurgu" and series "Bilim Kurgu & Fantazi". */
static void genre_fold(const char *name, char *folded, size_t size) {
    text_fold(name, folded, size);
    for (char *c = folded; *c; ++c) if (*c == '-') *c = ' ';
}

static bool film_matches(const FilmUi *film, const Work *work, int filter) {
    if (film->filter_kinds[filter] == FILTER_ALL) return true;
    if (film->filter_kinds[filter] == FILTER_SERIES) return work->kind == WORK_SERIES;
    if (film->filter_kinds[filter] == FILTER_FILMS) return work->kind == WORK_FILM;
    char name[40], folded[2][60];
    genre_fold(film->filters[filter], folded[0], sizeof(folded[0]));
    for (const char *at = work->genres; genre_next(&at, name, sizeof(name));) {
        genre_fold(name, folded[1], sizeof(folded[1]));
        if (strcmp(folded[0], folded[1]) == 0) return true;
    }
    return false;
}

/* What the library can be narrowed down to: only what is there, and the most frequent genres first. */
static void film_filters(FilmUi *film) {
    static struct { char name[40], folded[60]; int count; } genres[80];
    const Archive *data = film->data;
    int count = 0, series = 0, films = 0, kind = film->filter_count ? film->filter_kinds[film->filter] : FILTER_ALL;
    char chosen[60], name[40], folded[60];
    genre_fold(film->filters[film->filter], chosen, sizeof(chosen));
    for (int i = 0; data && i < data->work_count; ++i) {
        const Work *work = &data->works[i];
        series += work->kind == WORK_SERIES;
        films += work->kind == WORK_FILM;
        for (const char *at = work->genres; genre_next(&at, name, sizeof(name));) {
            int g = 0;
            genre_fold(name, folded, sizeof(folded));
            while (g < count && strcmp(genres[g].folded, folded) != 0) ++g;
            if (g == COUNT_OF(genres) || !folded[0]) continue;
            if (g == count) {
                strcpy(genres[g].name, name);
                strcpy(genres[g].folded, folded);
                genres[count++].count = 0;
            }
            ++genres[g].count;
        }
    }
    film->filter_count = film->filter = 0;
#define FILTER_ADD(what, label) (film->filter_kinds[film->filter_count] = what, snprintf(film->filters[film->filter_count++], sizeof(film->filters[0]), "%s", label))
    FILTER_ADD(FILTER_ALL, "");
    if (series && films) {
        FILTER_ADD(FILTER_SERIES, "");
        FILTER_ADD(FILTER_FILMS, "");
    }
    while (film->filter_count < FILM_FILTERS) {
        int best = -1;
        for (int g = 0; g < count; ++g)
            if (genres[g].count && (best < 0 || genres[g].count > genres[best].count || (genres[g].count == genres[best].count && strcmp(genres[g].folded, genres[best].folded) < 0))) best = g;
        if (best < 0) break;
        FILTER_ADD(FILTER_GENRE, genres[best].name);
        genres[best].count = 0;
    }
#undef FILTER_ADD
    /* The choice stays while the library changes. */
    for (int i = 0; i < film->filter_count; ++i) {
        genre_fold(film->filters[i], folded, sizeof(folded));
        if (film->filter_kinds[i] == kind && (kind != FILTER_GENRE || strcmp(folded, chosen) == 0)) film->filter = i;
    }
}

/* Put on the wall what was chosen, and sort it. */
static void film_filter(Shell *shell) {
    FilmUi *film = &shell->film;
    const Archive *data = film->data;
    if (film_set_find(film, film->set) < 0) film->set = 0;
    film->grid_count = film->series = film->films = 0;
    for (int i = 0; data && film->grid && i < data->work_count; ++i) {
        const Work *work = &data->works[i];
        int cell = i;
        if (film->set ? work->set != film->set : !film_matches(film, work, film->filter)) continue;
        int set = film->set ? -1 : film_set_find(film, work->set);
        if (set >= 0) {
            cell = -1 - set;
            bool there = false;
            for (int j = 0; j < film->grid_count && !there; ++j) there = film->grid[j] == cell;
            if (there) continue;
        }
        film->grid[film->grid_count++] = cell;
        film->series += work->kind == WORK_SERIES;
        film->films += work->kind == WORK_FILM;
    }
    film_sorting = data;
    film_sorting_sets = film->sets;
    if (film->grid_count) qsort(film->grid, (size_t)film->grid_count, sizeof(int), film->set ? film_year_compare : film_name_compare);
}

/* Whoever comes back to the library later sees all of it. */
static void film_wall_reset(Shell *shell) {
    FilmUi *film = &shell->film;
    if (!film->set && !film->filter) return;
    film->set = 0;
    film->filter = 0;
    film_filter(shell);
}

static void film_seasons(Shell *shell) {
    FilmUi *film = &shell->film;
    film->season_count = 0;
    if (film->work < 0) return;
    const Work *work = &film->data->works[film->work];
    for (int i = work->first; i < work->first + work->count; ++i) {
        int season = film->data->files[i].season;
        if ((!film->season_count || film->seasons[film->season_count - 1] != season) && film->season_count < FILM_SEASONS)
            film->seasons[film->season_count++] = season;
    }
    if (film->season >= film->season_count) film->season = film->season_count ? film->season_count - 1 : 0;
}

/* The film, or the episode to watch next: the one that was left open, or the one after the last that was seen. */
static int film_target(const Shell *shell, int index) {
    const Archive *data = shell->film.data;
    const Work *work = &data->works[index];
    for (int i = 0; i < shell->resume.count; ++i)
        for (int j = work->first; j < work->first + work->count; ++j)
            if (data->files[j].key == shell->resume.points[i].key) return j;
    int last = -1;
    for (int j = work->first; j < work->first + work->count; ++j) if (watched_find(&shell->film.watched, data->files[j].key)) last = j;
    return last < 0 || last + 1 >= work->first + work->count ? work->first : last + 1;
}

static bool subtitles_offered(const Shell *shell);
static void subtitle_search(Shell *shell, int file);

/* The buttons of a film: two depend on where the viewer is and on the add-ons. */
static int film_actions(const Shell *shell, int *actions) {
    const FilmUi *film = &shell->film;
    int target = film_target(shell, film->work), count = 0;
    actions[count++] = ACTION_PLAY;
    if (target >= 0 && resume_find(&shell->resume, film->data->files[target].key)) actions[count++] = ACTION_RESTART;
    actions[count++] = ACTION_WATCHED;
    if (target >= 0 && subtitles_offered(shell)) actions[count++] = ACTION_SUBTITLE;
    if (kids_known(shell)) actions[count++] = ACTION_KIDS;
    if (!profile_child) actions[count++] = ACTION_NAME;
    return count;
}

/* What the lower half can show. */
static int film_parts(const FilmUi *film, int *parts) {
    const Work *work = &film->data->works[film->work];
    int count = 0;
    if (work->kind == WORK_SERIES) for (; count < film->season_count; ++count) parts[count] = count;
    else if (work->count > 1) parts[count++] = PART_FILES;
    if (work->cast[0]) parts[count++] = PART_CAST;
    if (film->similar_count) parts[count++] = PART_SIMILAR;
    parts[count++] = PART_ABOUT;
    return count;
}

static int film_part(const FilmUi *film, const int *parts, int count) {
    for (int i = 0; i < count; ++i) if (parts[i] == film->tab) return i;
    return 0;
}

static int genres_shared(const char *left, const char *right) {
    char copy[120], *rest = copy;
    int count = 0;
    snprintf(copy, sizeof(copy), "%s", left);
    for (char *part; (part = strsep(&rest, ","));) {
        while (*part == ' ') ++part;
        count += *part && strstr(right, part) != NULL;
    }
    return count;
}

/* Other works of the library with the same genres, the closest first. */
static void film_similar(FilmUi *film) {
    int scores[GRID_SIMILAR] = {0};
    film->similar_count = 0;
    if (film->work < 0) return;
    const Work *work = &film->data->works[film->work];
    for (int i = 0; i < film->data->work_count; ++i) {
        const Work *other = &film->data->works[i];
        int score = i == film->work ? 0 : genres_shared(work->genres, other->genres) * 4;
        if (!score) continue;
        score += (other->kind == work->kind) + (work->director[0] && strcmp(work->director, other->director) == 0) * 4;
        int at = film->similar_count;
        while (at > 0 && scores[at - 1] < score) --at;
        if (at == GRID_SIMILAR) continue;
        if (film->similar_count < GRID_SIMILAR) ++film->similar_count;
        for (int j = film->similar_count - 1; j > at; --j) scores[j] = scores[j - 1], film->similar[j] = film->similar[j - 1];
        scores[at] = score;
        film->similar[at] = i;
    }
}

/* Rows of the film page. Included in the layout of ui.h. */
static void film_layout(Shell *shell) {
    FilmUi *film = &shell->film;
    if (film->open) {
        const Work *work = &film->data->works[film->work];
        int actions[ACTION_COUNT], parts[FILM_TABS], count = film_parts(film, parts), part = film_part(film, parts, count), y = DETAIL_BODY;
        add_row(shell, ROW_ACTIONS, film_actions(shell, actions), DETAIL_ACTIONS, ACTION_H, 0);
        add_row(shell, ROW_SEASONS, count, DETAIL_TABS, 40, 0);
        shell->columns[2] = part;
        if (parts[part] == PART_SIMILAR) add_row(shell, ROW_SIMILAR, film->similar_count, y, POSTER_H + 28, 0);
        for (int i = work->first; (parts[part] >= 0 || parts[part] == PART_FILES) && i < work->first + work->count; ++i) {
            if (parts[part] >= 0 && film->data->files[i].season != film->seasons[parts[part]]) continue;
            add_row(shell, ROW_EPISODE, 1, y, EPISODE_H, i);
            y += EPISODE_H + 10;
        }
        return;
    }
    if (!film->grid_count) {
        add_row(shell, ROW_EMPTY, 1, 352, WIDE_H, 0);
        return;
    }
    /* One genre alone is no choice. */
    bool filters = !film->set && film->filter_count > 2;
    add_row(shell, ROW_HERO, 3, filters ? 230 : 246, 44, 0);
    int y = filters ? 388 : 384;
    if (filters) {
        add_row(shell, ROW_FILTERS, film->filter_count, 300, 40, 0);
        shell->columns[2] = film->filter;
    }
    for (int first = 0; first < film->grid_count;) {
        int section = first < film->series ? film->series : first < film->series + film->films ? film->series + film->films : film->grid_count;
        bool posters = first < film->series + film->films;
        if (first) y += 36;
        for (; first < section; first += GRID_COLUMNS) {
            int count = section - first > GRID_COLUMNS ? GRID_COLUMNS : section - first;
            add_row(shell, posters ? ROW_POSTERS : ROW_GRID, count, y, posters ? POSTER_H + 28 : VIDEO_H, first);
            y += posters ? POSTER_H + 46 : VIDEO_H + 18;
        }
        first = section;
    }
}

static bool film_play(Shell *shell, int file, bool restart);

/* The folders on the network are there: try the missing pictures again, and start the film that was chosen meanwhile. */
static void films_arrived(Shell *shell) {
    FilmUi *film = &shell->film;
    int arrived = SDL_AtomicGet(&shell->films.arrived);
    if (arrived == film->arrived) return;
    film->arrived = arrived;
    for (int i = 0; i < FILM_SLOTS; ++i) {
        PictureSlot *slot = &film->slots[i];
        if (slot->used && slot->done && !slot->surface) slot->done = false, slot->asked = 0;
    }
    uint64_t key = film->expected;
    film->expected = 0;
    /* Whoever went on to something else does not want it any more. */
    if (!key || !film->data || shell->player.active || shell->dialog.kind || shell->last_input > film->expected_at + 700) return;
    for (int i = 0; i < film->data->file_count; ++i)
        if (film->data->files[i].key == key) {
            shell->notice[0] = '\0';
            film_play(shell, i, film->expected_restart);
            return;
        }
}

/* Everything that is made from the archive, for whoever is watching. */
static void film_show(Shell *shell) {
    FilmUi *film = &shell->film;
    if (film->data != film->full) archive_free(film->data);
    film->data = profile_child && film->full ? archive_allowed(film->full, &shell->who.films) : film->full;
    int count = film->data ? film->data->work_count : 0;
    shell->find.stale_films = true;
    free(film->grid);
    film->grid = malloc(sizeof(int) * (size_t)(count + 1));
    film->recent_count = 0;
    if (film->grid && count) {
        for (int i = 0; i < count; ++i) film->grid[i] = i;
        film_sorting = film->data;
        qsort(film->grid, (size_t)count, sizeof(int), film_date_compare);
        while (film->recent_count < 12 && film->recent_count < count) {
            film->recent[film->recent_count] = film->grid[film->recent_count];
            ++film->recent_count;
        }
    }
    film_sets(film);
    film_filters(film);
    film_filter(shell);
    if (film->open) {
        film->work = -1;
        for (int i = 0; i < count; ++i) if (film->data->works[i].key == film->open) film->work = i;
        if (film->work < 0) {
            film->open = 0;
            shell->row = 0;
        }
        film_seasons(shell);
        film_similar(film);
    }
    refresh_continued(shell);
    intro_recent(shell);
}

/* Take over a new archive and new pictures. Returns true if anything changed. */
static bool films_sync(Shell *shell) {
    FilmUi *film = &shell->film;
    int version = SDL_AtomicGet(&shell->films.version);
    if (version == film->version) return false;
    film->version = version;
    SDL_LockMutex(shell->films.mutex);
    Archive *archive = shell->films.ready;
    shell->films.ready = NULL;
    Gallery *gallery = shell->films.photos;
    shell->films.photos = NULL;
    MusicData *music = NULL;
    MusicAnswer answer = MUSIC_NO_ANSWER;
    Lyrics *lyrics = NULL;
    if (shell->films.music) {
        music = shell->films.music->ready;
        answer = shell->films.music->answer;
        shell->films.music->ready = NULL;
        lyrics = shell->films.music->lyrics;
        shell->films.music->lyrics = NULL;
        shell->films.music->answer = MUSIC_NO_ANSWER;
        if (answer == MUSIC_ANSWER_CHOOSE) shell->music.offers = shell->films.music->hits;
    }
    for (int i = 0; i < shell->films.result_count; ++i) {
        PictureResult *result = &shell->films.results[i];
        PictureSlot *slot = NULL;
        if (result->kind == PICTURE_PHOTO) {
            photo_arrived(shell, result);
            continue;
        }
        for (int j = 0; j < FILM_SLOTS && !slot; ++j)
            if (film->slots[j].used && film->slots[j].key == result->key && film->slots[j].kind == result->kind) slot = &film->slots[j];
        if (slot && !slot->done) {
            slot->surface = result->surface;
            slot->header = result->header;
            slot->done = true;
        } else SDL_FreeSurface(result->surface);
    }
    shell->films.result_count = 0;
    for (int i = 0; i < shell->films.repainted_count; ++i) film_repaint(shell, shell->films.repainted[i]);
    shell->films.repainted_count = 0;
    SDL_CondBroadcast(shell->films.condition);
    SDL_UnlockMutex(shell->films.mutex);
    if (gallery) photos_take(shell, gallery);
    if (music) music_take(shell, music);
    if (answer) music_answered(shell, answer);
    if (lyrics) lyrics_arrived(shell, lyrics);
    if (!archive) {
        films_arrived(shell);
        return true;
    }

    /* Keep the focus on the same film when the wall changes. */
    uint64_t focused = 0;
    const Row *row = &shell->rows[shell->row];
    if (shell->page == PAGE_FILMS && !film->open && (row->kind == ROW_POSTERS || row->kind == ROW_GRID))
        focused = film_cell_key(film, film->grid[row->first + shell->columns[shell->row]]);
    if (film->data != film->full) archive_free(film->data);
    archive_free(film->full);
    film->full = film->data = archive;
    film->ready = true;
    film_show(shell);
    for (int i = 0; focused && i < shell->row_count; ++i) {
        const Row *item = &shell->rows[i];
        if (item->kind != ROW_POSTERS && item->kind != ROW_GRID) continue;
        for (int c = 0; c < item->count; ++c)
            if (film_cell_key(film, film->grid[item->first + c]) == focused) {
                shell->row = i;
                shell->columns[i] = c;
                focused = 0;
                break;
            }
    }
    films_arrived(shell);
    return true;
}

static void subtitle_reset_lines(FilmUi *film) {
    for (int i = 0; i < SUBTITLE_LINES; ++i) {
        if (film->lines[i]) SDL_DestroyTexture(film->lines[i]);
        film->lines[i] = NULL;
    }
    film->shown[0] = '\0';
}

static void subtitle_reset(Shell *shell) {
    FilmUi *film = &shell->film;
    subtitles_free(&film->subtitles);
    subtitle_reset_lines(film);
}

static void film_free(Shell *shell) {
    FilmUi *film = &shell->film;
    for (int i = 0; i < FILM_SLOTS; ++i) {
        SDL_FreeSurface(film->slots[i].surface);
        for (int c = 0; c < 2; ++c) if (film->slots[i].cards[c]) SDL_DestroyTexture(film->slots[i].cards[c]);
    }
    subtitle_reset(shell);
    if (film->subtitle_font) TTF_CloseFont(film->subtitle_font);
    if (film->subtitle_fallback) TTF_CloseFont(film->subtitle_fallback);
    if (film->subtitle_wide) TTF_CloseFont(film->subtitle_wide);
    if (film->data != film->full) archive_free(film->data);
    archive_free(film->full);
    free(film->grid);
    free(film->sets);
    memset(film, 0, sizeof(*film));
}

/* Drawing */

static const char *film_quality(int width) {
    return width >= 3000 ? "4K" : width >= 1800 ? "Full HD" : width >= 1200 ? "HD" : "";
}

static void film_join(char *value, size_t size, const char *part) {
    size_t used = strlen(value);
    if (part[0]) snprintf(value + used, size - used, "%s%s", used ? "  ·  " : "", part);
}

/* Year, length, quality, genres and rating of a work, as far as they are known. */
static void film_facts(Shell *shell, int index, char *value, size_t size) {
    const Work *work = &shell->film.data->works[index];
    char part[120];
    value[0] = '\0';
    snprintf(part, sizeof(part), "%d", work->year);
    if (work->year) film_join(value, size, part);
    if (work->kind == WORK_SERIES) {
        int seasons = 0, last = -1;
        for (int i = work->first; i < work->first + work->count; ++i)
            if (shell->film.data->files[i].season != last) ++seasons, last = shell->film.data->files[i].season;
        if (seasons > 1) snprintf(part, sizeof(part), T("%d sezon, %d bölüm"), seasons, work->count);
        else snprintf(part, sizeof(part), T("%d bölüm"), work->count);
        film_join(value, size, part);
    } else {
        const PictureSlot *frame = film_frame(shell, work->first);
        if (frame && frame->header.duration > 0) {
            format_span(frame->header.duration, part, sizeof(part));
            film_join(value, size, part);
        }
    }
    film_join(value, size, work->genres);
    if (work->rating[0]) {
        snprintf(part, sizeof(part), "%s / 10", work->rating);
        film_join(value, size, part);
    }
}

/* The facts in a line, followed by the quality in a frame. */
static void film_details(Shell *shell, int index, const char *facts, float x, float y, int limit, SDL_Color color, float alpha) {
    const Work *work = &shell->film.data->works[index];
    const PictureSlot *frame = work->kind == WORK_SERIES ? NULL : film_frame(shell, work->first);
    const char *quality = frame ? film_quality(frame->header.width) : "";
    int badge = quality[0] ? (int)text_width(shell, FONT_SMALL, quality) + 20 : 0;
    float width = text(shell, FONT_BODY, facts, x, y, 0, limit - (badge ? badge + 16 : 0), color, alpha);
    if (!badge) return;
    x += width + (width > 0 ? 16 : 0);
    art_shape(&shell->art, SPRITE_RING, x + 2, y - 12, badge - 4, 24, 6, white, white, 0, 0.6f * alpha);
    text(shell, FONT_SMALL, quality, x + (float)badge / 2, y, 0.5f, 0, color, alpha);
}

static void film_episode(const ArchiveFile *file, char *value, size_t size) {
    snprintf(value, size, T("%d. Sezon %d. Bölüm"), file->season, file->episode);
}

/* Where the details come from. They are stored in Turkish and shown in the language of the interface. */
static void film_source(const char *source, char *value, size_t size) {
    static const char lead[] = "Kaynak: ", wiki[] = "Vikipedi";
    if (strncmp(source, lead, sizeof(lead) - 1) != 0) {
        snprintf(value, size, "%s", T(source));
        return;
    }
    const char *from = source + sizeof(lead) - 1;
    const char *known = strstr(from, wiki);
    if (known) snprintf(value, size, "%s%.*s%s%s", T("Kaynak: "), (int)(known - from), from, T(wiki), known + sizeof(wiki) - 1);
    else snprintf(value, size, "%s%s", T("Kaynak: "), from);
}

static void film_plate(Shell *shell, uint64_t key, Icon icon, float x, float y, int w, int h, float grow) {
    static const SDL_Color shades[][2] = {
        {{96, 62, 44, 255}, {32, 24, 24, 255}}, {{48, 62, 92, 255}, {22, 24, 34, 255}},
        {{82, 44, 60, 255}, {30, 20, 28, 255}}, {{44, 78, 76, 255}, {20, 28, 30, 255}},
    };
    const SDL_Color *shade = shades[key % 4];
    art_shape(&shell->art, SPRITE_PANEL, x, y, w, h, 14, shade[0], shade[1], grow, 1);
    art_icon(&shell->art, icon, x + w - 46, y + 14, 30, white, 0.4f);
}

/* A wide card with a frame of the video. A work shows its name, a file also where it was left. */
static void film_kids(Shell *shell, uint64_t key, float x, float y) {
    if (shell->page != PAGE_FILMS || !kids_known(shell) || !kids_film(shell, key)) return;
    art_shape(&shell->art, SPRITE_PANEL, x + 10, y + 10, 28, 28, 14, (SDL_Color){20, 20, 24, 200}, (SDL_Color){20, 20, 24, 200}, 0, 1);
    art_icon(&shell->art, ICON_KIDS, x + 14, y + 14, 20, (SDL_Color){255, 190, 110, 255}, 1);
}

static void film_card(Shell *shell, int file, float x, float y, int w, int h, float focus) {
    if (y > UI_HEIGHT + 30 || y + h < 0 || x > UI_WIDTH + 30 || x + w < -30) return;
    const ArchiveFile *item = &shell->film.data->files[file];
    const Work *work = &shell->film.data->works[item->work];
    PictureSlot *slot = film_frame(shell, file);
    float grow = 0.045f * focus;
    SDL_FRect target = {x - w * grow / 2, y - h * grow / 2, w * (1 + grow), h * (1 + grow)};
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, w, h, 14, theme.glow, theme.glow, grow, focus);
    SDL_Texture *card = film_texture(shell, slot, w, h, 14, true);
    if (card) SDL_RenderCopyF(shell->renderer, card, NULL, &target);
    else film_plate(shell, item->key, work->kind == WORK_SERIES ? ICON_TV : ICON_FILM, x, y, w, h, grow);
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, w, h, 14, white, white, grow, focus);

    const ResumePoint *resume = work->count > 1 ? NULL : resume_find(&shell->resume, item->key);
    text(shell, FONT_SMALL, work->name, x + 14, y + h - (resume ? 24 : 18), 0, w - 28, white, 1);
    if (resume) progress(shell, x + 15, y + h - 12, w - 28, resume->position / resume->duration, white);
    film_kids(shell, work->key, x, y);
}

/* The poster of a work. Without one, a frame of the video carries the name. */
/* With a file, the poster stands for that file and says how much of it is left. */
static void film_poster(Shell *shell, int index, int file, float x, float y, int w, int h, float focus, int captions) {
    if (y > UI_HEIGHT + 30 || y + h + 30 < 0) return;
    const Work *work = &shell->film.data->works[index];
    float grow = 0.045f * focus;
    SDL_FRect target = {x - w * grow / 2, y - h * grow / 2, w * (1 + grow), h * (1 + grow)};
    PictureSlot *slot = film_picture(shell, work->key, PICTURE_POSTER, work->poster);
    bool poster = slot && (slot->surface || !slot->done);
    if (!poster) slot = film_frame(shell, work->first);
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, w, h, 14, theme.glow, theme.glow, grow, focus);
    SDL_Texture *card = film_texture(shell, slot, w, h, 14, !poster);
    if (card) SDL_RenderCopyF(shell->renderer, card, NULL, &target);
    else film_plate(shell, work->key, work->kind == WORK_SERIES ? ICON_TV : ICON_FILM, x, y, w, h, grow);
    if (!card || !poster) paragraph(shell, FONT_BODY, work->name, x + 14, y + h - 64, w - 28, 2, white, 1);
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, w, h, 14, white, white, grow, focus);
    const ArchiveFile *item = &shell->film.data->files[file >= 0 ? file : work->first];
    const ResumePoint *resume = file >= 0 || work->count == 1 ? resume_find(&shell->resume, item->key) : NULL;
    if (resume) progress(shell, x + 14, y + h - 12, w - 28, resume->position / resume->duration, white);
    else if (work->count == 1 && watched_find(&shell->film.watched, shell->film.data->files[work->first].key)) {
        art_shape(&shell->art, SPRITE_PANEL, x + w - 38, y + 10, 28, 28, 14, (SDL_Color){20, 20, 24, 200}, (SDL_Color){20, 20, 24, 200}, 0, 1);
        art_icon(&shell->art, ICON_CHECK, x + w - 32, y + 16, 16, theme.amber, 1);
    }
    film_kids(shell, work->key, x, y);
    if (file >= 0 && focus > 0.01f) {
        /* These start at once, without the page of the film. */
        art_shape(&shell->art, SPRITE_PANEL, x + w / 2.0f - 27, y + h / 2.0f - 27, 54, 54, 27, (SDL_Color){20, 20, 24, 200}, (SDL_Color){20, 20, 24, 200}, 0, focus);
        art_icon(&shell->art, ICON_PLAY, x + w / 2.0f - 12, y + h / 2.0f - 13, 26, white, focus);
    }
    if (captions) text(shell, FONT_SMALL, work->name, x + w / 2.0f, y + h + 18 + 6 * focus, 0.5f, w - 4, focus > 0.5f ? theme.strong : theme.soft, 1);
    if (captions < 2) return;
    char detail[96] = "", span[32];
    if (file >= 0 && resume) {
        format_span(resume->duration - resume->position, span, sizeof(span));
        if (item->episode) snprintf(detail, sizeof(detail), T("S%d B%d  ·  %s kaldı"), item->season, item->episode, span);
        else snprintf(detail, sizeof(detail), T("%s kaldı"), span);
    } else if (work->kind == WORK_SERIES) snprintf(detail, sizeof(detail), T("%d bölüm"), work->count);
    else if (work->year) snprintf(detail, sizeof(detail), "%d", work->year);
    text(shell, FONT_SMALL, detail, x + w / 2.0f, y + h + 39 + 6 * focus, 0.5f, w - 4, theme.muted, 1);
}

/* A set of films: the poster of all, with the edges of others behind it, and how many there are. */
static void film_set_poster(Shell *shell, const FilmSet *set, float x, float y, float focus) {
    if (y > UI_HEIGHT + 30 || y + POSTER_H + 30 < 0) return;
    const Work *work = &shell->film.data->works[set->first];
    const int w = POSTER_W, h = POSTER_H;
    float grow = 0.045f * focus, top = y - h * grow / 2;
    PictureSlot *slot = film_picture(shell, catalog_key(set->poster, 0), PICTURE_POSTER, set->poster);
    bool poster = slot && (slot->surface || !slot->done);
    if (!poster) {
        slot = film_picture(shell, work->key, PICTURE_POSTER, work->poster);
        poster = slot && (slot->surface || !slot->done);
    }
    if (!poster) slot = film_frame(shell, work->first);
    static const SDL_Color far = {84, 84, 96, 255}, near = {128, 128, 142, 255};
    art_shape(&shell->art, SPRITE_PANEL, x + 20, top - 10, w - 40, 40, 10, far, far, 0, 1);
    art_shape(&shell->art, SPRITE_PANEL, x + 10, top - 5, w - 20, 40, 12, near, near, 0, 1);
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, w, h, 14, theme.glow, theme.glow, grow, focus);
    SDL_Texture *card = film_texture(shell, slot, w, h, 14, !poster);
    if (card) SDL_RenderCopyF(shell->renderer, card, NULL, &(SDL_FRect){x - w * grow / 2, top, w * (1 + grow), h * (1 + grow)});
    else film_plate(shell, set->key, ICON_FILM, x, y, w, h, grow);
    if (!card || !poster) paragraph(shell, FONT_BODY, set->name, x + 14, y + h - 64, w - 28, 2, white, 1);
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, w, h, 14, white, white, grow, focus);
    char value[32];
    snprintf(value, sizeof(value), T("%d film"), set->count);
    int width = (int)text_width(shell, FONT_SMALL, value) + 22;
    static const SDL_Color dark = {20, 20, 24, 215};
    art_shape(&shell->art, SPRITE_PANEL, x + (float)(w - width) - 10, y + 10, width, 28, 14, dark, dark, 0, 1);
    text(shell, FONT_SMALL, value, x + w - 10 - width / 2.0f, y + 24, 0.5f, 0, white, 1);
    text(shell, FONT_SMALL, set->name, x + w / 2.0f, y + h + 18 + 6 * focus, 0.5f, w - 4, focus > 0.5f ? theme.strong : theme.soft, 1);
}

static void film_set_heading(Shell *shell, float y) {
    const FilmUi *film = &shell->film;
    int at = film_set_find(film, film->set);
    char count[32], value[200];
    if (at < 0) return;
    snprintf(count, sizeof(count), T("%d film"), film->sets[at].count);
    snprintf(value, sizeof(value), "%s  ·  %s", film->sets[at].name, count);
    heading(shell, value, y);
}

static int film_action(const Shell *shell, int column) {
    int actions[ACTION_COUNT], count = film_actions(shell, actions);
    return actions[column < count ? column : count - 1];
}

static bool film_seen(const Shell *shell) {
    const Work *work = &shell->film.data->works[shell->film.work];
    for (int i = work->first; i < work->first + work->count; ++i)
        if (!watched_find(&shell->film.watched, shell->film.data->files[i].key)) return false;
    return true;
}

/* How much taller the row of an episode gets under the focus, so that all of its summary can be read. */
static int film_row_extra(const Shell *shell, int r) {
    if (shell->page != PAGE_FILMS || r < 1 || r >= shell->row_count || shell->rows[r].kind != ROW_EPISODE) return 0;
    const char *value = shell->film.data->files[shell->rows[r].first].overview;
    int lines = 0;
    while (*value && lines < EPISODE_LINES) {
        value = line_end((Shell *)shell, FONT_SMALL, value, EPISODE_W);
        while (*value == ' ') ++value;
        ++lines;
    }
    return lines > 1 ? (int)((float)(lines - 1) * font_sizes[FONT_SMALL] * 1.4f + 0.5f) : 0;
}

/* The rows below make room while the focus moves from one episode to the next. */
static float film_row_shift(const Shell *shell, int r, int extra, int old_extra) {
    float shift = 0;
    if (r > shell->row) shift += (float)extra * shell->focus_ease;
    if (r > shell->old_row && shell->old_row != shell->row && shell->page_ease >= 1) shift += (float)old_extra * (1 - shell->focus_ease);
    return shift;
}

static void draw_episode(Shell *shell, int r, float y, int extra) {
    const ArchiveFile *file = &shell->film.data->files[shell->rows[r].first];
    if (y > UI_HEIGHT || y + EPISODE_H + (float)extra < 0) return;
    float focus = focus_of(shell, r, 0);
    bool bright = focus > 0.5f;
    SDL_Color color = bright ? ink : theme.strong, quiet = bright ? quiet_ink : theme.muted;
    if (extra && focus > 0.01f) {
        /* Two panels of a fixed size: one for each height in between would be drawn anew every time. */
        if (focus < 0.99f) panel(shell, PAGE_X, y, PAGE_W, EPISODE_H, 16, 0, 0, 0.55f * (1 - focus));
        panel(shell, PAGE_X, y, PAGE_W, EPISODE_H + extra, 16, 1, 0.006f * focus, focus);
    } else panel(shell, PAGE_X, y, PAGE_W, EPISODE_H, 16, focus, 0.006f, 0.55f + 0.45f * focus);
    PictureSlot *slot = film_frame(shell, shell->rows[r].first);
    SDL_Texture *card = film_texture(shell, slot, 121, 68, 10, false);
    if (card) SDL_RenderCopyF(shell->renderer, card, NULL, &(SDL_FRect){PAGE_X + 9, y + 8, 121, 68});
    else {
        art_shape(&shell->art, SPRITE_PANEL, PAGE_X + 9, y + 8, 121, 68, 10, (SDL_Color){60, 60, 72, 255}, (SDL_Color){34, 34, 42, 255}, 0, 1);
        art_icon(&shell->art, ICON_FILM, PAGE_X + 57, y + 29, 26, white, 0.5f);
    }
    char name[260], length[40] = "";
    if (file->episode && file->title[0]) snprintf(name, sizeof(name), "%d.  %s", file->episode, file->title);
    else if (file->episode) snprintf(name, sizeof(name), T("%d. Bölüm"), file->episode);
    else snprintf(name, sizeof(name), "%s", file->title);
    const ResumePoint *resume = resume_find(&shell->resume, file->key);
    if (resume) {
        char span[32];
        format_span(resume->duration - resume->position, span, sizeof(span));
        snprintf(length, sizeof(length), T("%s kaldı"), span);
    } else if (slot && slot->header.duration > 0) format_span(slot->header.duration, length, sizeof(length));
    bool line = file->overview[0] || resume;
    text(shell, FONT_BODY, name, PAGE_X + 150, y + (line ? 28 : 42), 0, 760, color, 1);
    int lines = 1 + (int)((float)extra * focus / (font_sizes[FONT_SMALL] * 1.4f) + 0.05f);
    if (file->overview[0]) paragraph(shell, FONT_SMALL, file->overview, PAGE_X + 150, y + 56, EPISODE_W, lines, quiet, 1);
    else if (resume) progress(shell, PAGE_X + 150, y + 56, 400, resume->position / resume->duration, color);
    float x = PAGE_RIGHT - 24;
    x -= text(shell, FONT_SMALL, length, x, y + 42, 1, 0, quiet, 1) + 14;
    if (watched_find(&shell->film.watched, file->key)) art_icon(&shell->art, ICON_CHECK, x - 20, y + 32, 20, bright ? ink : theme.amber, 1);
}

/* The name of a button on the page of a film. */
static Icon film_label(const Shell *shell, int column, char *label, size_t size) {
    const FilmUi *film = &shell->film;
    Icon icon = ICON_PLAY;
    int target = film_target(shell, film->work), action = film_action(shell, column);
    const ArchiveFile *file = &film->data->files[target];
    if (action == ACTION_PLAY) {
        const char *verb = film_action(shell, 1) == ACTION_RESTART ? T("Devam Et") : T("İzle");
        if (file->episode) snprintf(label, size, T("S%d B%d  %s"), file->season, file->episode, verb);
        else snprintf(label, size, "%s", verb);
    } else if (action == ACTION_RESTART) snprintf(label, size, T("Baştan")), icon = ICON_RESTART;
    else if (action == ACTION_WATCHED) snprintf(label, size, film_seen(shell) ? T("İzlenmedi Yap") : T("İzlendi Yap")), icon = ICON_CHECK;
    else if (action == ACTION_SUBTITLE) snprintf(label, size, T("Altyazı Bul")), icon = ICON_SEARCH;
    else if (action == ACTION_KIDS) snprintf(label, size, kids_film(shell, shell->film.data->works[shell->film.work].key) ? T("Çocuğa Kapat") : T("Çocuğa Aç")), icon = ICON_KIDS;
    else snprintf(label, size, T("Adı Düzelt")), icon = ICON_KEYBOARD;
    return icon;
}

/* The people in front of the camera, with their pictures. */
static void draw_cast(Shell *shell, const Work *work, float y) {
    char list[2400], *rest = list, *name, *picture;
    snprintf(list, sizeof(list), "%s", work->cast);
    for (int i = 0; i < FACE_COUNT && (name = strsep(&rest, "|")) && *name && (picture = strsep(&rest, "|")); ++i) {
        float x = PAGE_X + (float)FACE_STEP * i;
        PictureSlot *slot = film_picture(shell, catalog_key(picture, 0), PICTURE_FACE, picture);
        SDL_Texture *card = film_texture(shell, slot, FACE_W, FACE_W, FACE_W / 2, false);
        if (card) SDL_RenderCopyF(shell->renderer, card, NULL, &(SDL_FRect){x, y, FACE_W, FACE_W});
        else {
            char letter[8] = "";
            size_t length = 1;
            while ((name[length] & 0xc0) == 0x80 && length < 4) ++length;
            snprintf(letter, sizeof(letter), "%.*s", (int)length, name);
            art_shape(&shell->art, SPRITE_PANEL, x, y, FACE_W, FACE_W, FACE_W / 2, theme.track, theme.chosen, 0, 1);
            text(shell, FONT_TITLE, letter, x + FACE_W / 2.0f, y + FACE_W / 2.0f, 0.5f, 0, theme.soft, 1);
        }
        text(shell, FONT_SMALL, name, x + FACE_W / 2.0f, y + FACE_W + 20, 0.5f, FACE_STEP - 8, theme.strong, 1);
    }
}

static void draw_about(Shell *shell, const Work *work, float y) {
    const ArchiveFile *file = &shell->film.data->files[work->first];
    const PictureSlot *frame = film_frame(shell, work->first);
    char root[PATH_MAX], place[PATH_MAX], source[160], size[40] = "", date[40] = "";
    library_root(root, sizeof(root));
    size_t length = strlen(root);
    snprintf(place, sizeof(place), "%s", strncmp(file->path, root, length) == 0 && file->path[length] == '/' ? file->path + length + 1 : file->path);
    if (work->kind == WORK_SERIES && strrchr(place, '/')) *strrchr(place, '/') = '\0';
    if (frame && frame->header.width > 0) snprintf(size, sizeof(size), "%d × %d", frame->header.width, frame->header.height);
    time_t added = (time_t)work->modified;
    struct tm *day = localtime(&added);
    if (day && added > 0) strftime(date, sizeof(date), "%d.%m.%Y", day);
    film_source(work->source, source, sizeof(source));
    const char *lead = T("Kaynak: ");
    const char *from = strncmp(source, lead, strlen(lead)) == 0 ? source + strlen(lead) : source;
    const char *lines[][2] = {{T("Özgün Ad"), work->other}, {work->kind == WORK_SERIES ? T("Klasör") : T("Dosya"), place}, {T("Çözünürlük"), size}, {T("Eklenme"), date}, {T("Bilgi Kaynağı"), from}};
    for (int i = 0; i < COUNT_OF(lines); ++i) {
        if (!lines[i][1][0]) continue;
        text(shell, FONT_BODY, lines[i][0], PAGE_X, y + 14, 0, 220, theme.muted, 1);
        text(shell, FONT_BODY, lines[i][1], PAGE_X + 240, y + 14, 0, PAGE_W - 240, theme.strong, 1);
        y += 34;
    }
}

/* Words in a line, of which one is chosen. Many of them slide along with it. */
static void draw_strip(Shell *shell, int r, float y, const char (*labels)[40], int count, int part, bool plate) {
    float widths[FILM_TABS], total = 0, x = PAGE_X;
    for (int i = 0; i < count; ++i) {
        widths[i] = text_width(shell, FONT_HEAD, labels[i]) + 36;
        total += widths[i] + 8;
        if (i < part) x -= widths[i] + 8;
    }
    x = total <= PAGE_W ? PAGE_X - 18 : fminf(PAGE_X - 18, fmaxf(x + 300, PAGE_RIGHT - total));
    /* Over a picture the words need something dark behind them. */
    static const SDL_Color dark = {14, 14, 18, 170};
    if (plate) art_shape(&shell->art, SPRITE_PANEL, PAGE_X - 24, y - 4, (int)fminf(total + 4, PAGE_W + 48), 49, 24, dark, dark, 0, 1);
    /* What does not fit ends inside the plate. The page may have a clip of its own by now. */
    bool cut = plate && total > PAGE_W, clipped = SDL_RenderIsClipEnabled(shell->renderer);
    SDL_Rect before, inside = {PAGE_X - 24, (int)y - 24, PAGE_W + 48, 92};
    SDL_RenderGetClipRect(shell->renderer, &before);
    if (cut && clipped) SDL_IntersectRect(&before, &inside, &inside);
    if (cut) SDL_RenderSetClipRect(shell->renderer, &inside);
    for (int i = 0; i < count; ++i) {
        float focus = i == part ? focus_of(shell, r, i) : 0;
        if (focus > 0.01f) panel(shell, x, y, (int)widths[i], 40, 20, focus, 0, focus);
        text(shell, FONT_HEAD, labels[i], x + widths[i] / 2, y + 20, 0.5f, 0, focus > 0.5f ? ink : i == part ? theme.strong : plate ? theme.soft : theme.muted, 1);
        if (i == part && focus <= 0.5f) fill(shell->renderer, (int)x + 18, (int)y + 39, (int)widths[i] - 36, 3, theme.strong);
        x += widths[i] + 8;
    }
    if (cut) SDL_RenderSetClipRect(shell->renderer, clipped ? &before : NULL);
}

static void draw_filters(Shell *shell, int r, float y) {
    const FilmUi *film = &shell->film;
    char labels[FILM_FILTERS][40];
    if (y + 44 < 0) return;
    for (int i = 0; i < film->filter_count; ++i) {
        int kind = film->filter_kinds[i];
        snprintf(labels[i], sizeof(labels[i]), "%s", kind == FILTER_ALL ? T("Tümü") : kind == FILTER_SERIES ? T("Diziler") : kind == FILTER_FILMS ? T("Filmler") : film->filters[i]);
    }
    draw_strip(shell, r, y, labels, film->filter_count, film->filter, !theme_light);
}

static void draw_detail(Shell *shell) {
    FilmUi *film = &shell->film;
    const Work *work = &film->data->works[film->work];
    float top = -shell->scroll.value, fade = fminf(1, 1 - shell->scroll.value / 160);
    if (fade > 0.01f) {
        char facts[300], folded[2][200];
        text_fold(work->name, folded[0], sizeof(folded[0]));
        text_fold(work->other, folded[1], sizeof(folded[1]));
        bool other = work->other[0] && strcmp(folded[0], folded[1]) != 0, large = text_width(shell, FONT_HERO, work->name) <= DETAIL_W + 60;
        float y = top + (other ? 122 : 136);
        text(shell, large ? FONT_HERO : FONT_TITLE, work->name, PAGE_X - 2, y, 0, DETAIL_W + 60, theme.strong, fade);
        y += 46;
        if (other) {
            text(shell, FONT_BODY, work->other, PAGE_X + 2, y, 0, DETAIL_W, theme.soft, fade);
            y += 32;
        }
        film_facts(shell, film->work, facts, sizeof(facts));
        film_details(shell, film->work, facts, PAGE_X + 2, y, DETAIL_W + 60, theme.strong, fade);
        y += 38;
        const char *empty = work->looked || !SDL_AtomicGet(&shell->films.working) ? profile_child ? T("Bu video için özet bulunamadı.") : T("Bu video için özet bulunamadı. Adını düzelterek yeniden arayabilirsin.") : T("Bilgiler aranıyor…");
        int lines = SDL_min((int)((top + DETAIL_ACTIONS - 4 - y) / (font_sizes[FONT_BODY] * 1.4f)), 4);
        paragraph(shell, FONT_BODY, work->overview[0] ? work->overview : empty, PAGE_X + 2, y, DETAIL_W, lines, work->overview[0] ? theme.summary : theme.muted, fade);
        if (work->director[0]) {
            float x = PAGE_X + 2;
            x += text(shell, FONT_BODY, work->kind == WORK_SERIES ? T("Yaratıcı") : T("Yönetmen"), x, top + DETAIL_ACTIONS + 74, 0, 0, theme.amber, fade) + 16;
            text(shell, FONT_BODY, work->director, x, top + DETAIL_ACTIONS + 74, 0, 800, theme.strong, fade);
        }
    }
    int parts[FILM_TABS], count = film_parts(film, parts), part = film_part(film, parts, count);
    if (parts[part] == PART_CAST) draw_cast(shell, work, top + DETAIL_BODY);
    if (parts[part] == PART_ABOUT) draw_about(shell, work, top + DETAIL_BODY);
    int extra = film_row_extra(shell, shell->row), old_extra = film_row_extra(shell, shell->old_row);
    for (int pass = 0; pass < 2; ++pass)
        for (int r = 1; r < shell->row_count; ++r) {
            if ((r == shell->row) != (pass == 1)) continue;
            const Row *row = &shell->rows[r];
            float y = row->y - shell->scroll.value + film_row_shift(shell, r, extra, old_extra);
            if (row->kind == ROW_ACTIONS) {
                char label[80];
                float x = PAGE_X;
                for (int i = 0; i < row->count; ++i) {
                    Icon icon = film_label(shell, i, label, sizeof(label));
                    x += action(shell, icon, label, x, y, r, i, fade) + 14;
                }
            } else if (row->kind == ROW_SEASONS) {
                char labels[FILM_TABS][40];
                for (int i = 0; i < count; ++i) {
                    if (parts[i] >= 0) snprintf(labels[i], sizeof(labels[i]), T("%d. Sezon"), film->seasons[parts[i]]);
                    else snprintf(labels[i], sizeof(labels[i]), "%s", parts[i] == PART_CAST ? T("Oyuncular") : parts[i] == PART_SIMILAR ? T("Benzerleri") : parts[i] == PART_FILES ? T("Dosyalar") : T("Ayrıntılar"));
                }
                draw_strip(shell, r, y, labels, count, part, false);
            } else if (row->kind == ROW_SIMILAR) {
                for (int order = 0; order <= row->count; ++order) {
                    int i = order < row->count ? order : shell->columns[r];
                    if ((order < row->count) == (r == shell->row && i == shell->columns[r])) continue;
                    film_poster(shell, film->similar[i], -1, PAGE_X + (float)POSTER_STEP * i, y, POSTER_W, POSTER_H, focus_of(shell, r, i), 1);
                }
            } else if (row->kind == ROW_EPISODE) draw_episode(shell, r, y, r == shell->row ? extra : r == shell->old_row ? old_extra : 0);
        }
}

/* Opening and leaving details */

static void film_open(Shell *shell, int index) {
    FilmUi *film = &shell->film;
    if (!film->open) {
        film->from_page = shell->page;
        film->from_row = shell->row;
        film->from_column = shell->columns[shell->row];
        film->from_scroll = shell->scroll.value;
    }
    film->open = film->data->works[index].key;
    film->work = index;
    film->season = 0;
    film->tab = PART_FIRST;
    film_seasons(shell);
    film_similar(film);
    const Work *work = &film->data->works[index];
    const ArchiveFile *target = &film->data->files[film_target(shell, index)];
    for (int i = 0; work->kind == WORK_SERIES && i < film->season_count; ++i) if (film->seasons[i] == target->season) film->season = film->tab = i;
    intro_wish(shell, film_target(shell, index));
    page_open(shell, PAGE_FILMS, 1);
    shell->scroll = (Spring){0, 0};
    shell->page_changed = SDL_GetTicks64();
}

static void film_close(Shell *shell) {
    FilmUi *film = &shell->film;
    film->open = 0;
    page_open(shell, film->from_page, film->from_row);
    if (film->from_row < shell->row_count) shell->row = film->from_row;
    if (shell->row < shell->row_count && film->from_column < shell->rows[shell->row].count) shell->columns[shell->row] = film->from_column;
    shell->scroll = (Spring){film->from_scroll, 0};
    shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

static void film_set_open(Shell *shell, int index) {
    FilmUi *film = &shell->film;
    film->set_row = shell->row;
    film->set_column = shell->columns[shell->row];
    film->set_scroll = shell->scroll.value;
    film->set = film->sets[index].key;
    film_filter(shell);
    page_open(shell, PAGE_FILMS, 2);
    shell->scroll = (Spring){scroll_target(shell), 0};
    shell->page_changed = SDL_GetTicks64();
}

static void film_set_close(Shell *shell) {
    FilmUi *film = &shell->film;
    film->set = 0;
    film_filter(shell);
    page_open(shell, PAGE_FILMS, film->set_row);
    if (film->set_column < shell->rows[shell->row].count) shell->columns[shell->row] = film->set_column;
    shell->scroll = (Spring){film->set_scroll, 0};
    shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

static void film_filter_choose(Shell *shell, int column) {
    FilmUi *film = &shell->film;
    film->filter = SDL_clamp(column, 0, film->filter_count - 1);
    film_filter(shell);
    layout(shell);
    for (int i = 3; i < shell->row_count; ++i) shell->columns[i] = 0;
    /* The top of the page follows, but everything together begins with the newest again. */
    film->lead_key = film->filter && film->grid_count ? film->data->works[film_cell_work(film, film->grid[0])].key : 0;
    film->lead_changed = SDL_GetTicks64();
}

/* Show another season or another part of the page. */
static void film_tab_choose(Shell *shell, int column) {
    int parts[FILM_TABS], count = film_parts(&shell->film, parts);
    shell->film.tab = parts[SDL_clamp(column, 0, count - 1)];
    if (shell->film.tab >= 0) shell->film.season = shell->film.tab;
    layout(shell);
}

static bool film_play(Shell *shell, int file, bool restart) {
    const Archive *data = shell->film.data;
    if (!data || file < 0 || file >= data->file_count) return false;
    const ArchiveFile *item = &data->files[file];
    const Work *work = &data->works[item->work];
    char title[256], path[PATH_MAX];
    if (item->episode) snprintf(title, sizeof(title), T("%.120s  ·  S%d B%d%s%.100s"), work->name, item->season, item->episode, item->title[0] ? "  ·  " : "", item->title);
    else snprintf(title, sizeof(title), "%.250s", work->name);
    text_trim(title);
    snprintf(path, sizeof(path), "%s", item->path);
    if (SDL_AtomicGet(&shell->films.waiting) && access(path, F_OK) != 0) {
        /* It starts by itself when the folder is there, see films_sync. */
        shell->film.expected = item->key;
        shell->film.expected_restart = restart;
        shell->film.expected_at = SDL_GetTicks64();
        notice(shell, T("Klasör bağlanıyor, film birazdan başlayacak."));
        return true;
    }
    shell->film.expected = 0;
    playback_start(shell, path, title, true, item->key);
    if (restart) shell->resume_at = 0;
    return true;
}

static bool film_activate(Shell *shell) {
    FilmUi *film = &shell->film;
    const Row *row = &shell->rows[shell->row];
    int column = shell->columns[shell->row];
    const Work *work = film->open ? &film->data->works[film->work] : NULL;
    switch (row->kind) {
        case ROW_POSTERS:
        case ROW_GRID: {
            int cell = film->grid[row->first + column];
            if (cell < 0) film_set_open(shell, -1 - cell);
            else film_open(shell, cell);
            return true;
        }
        case ROW_FILTERS: return shell->row + 1 < shell->row_count ? (focus_move(shell, shell->row + 1, 0), true) : false;
        case ROW_SIMILAR: film_open(shell, film->similar[column]); return true;
        case ROW_SEASONS: return shell->row + 1 < shell->row_count ? (focus_move(shell, shell->row + 1, 0), true) : false;
        case ROW_EPISODE: return film_play(shell, row->first, false);
        case ROW_ACTIONS: break;
        default: return false;
    }
    int action = film_action(shell, column);
    if (action == ACTION_PLAY || action == ACTION_RESTART) return film_play(shell, film_target(shell, film->work), action == ACTION_RESTART);
    if (action == ACTION_SUBTITLE) subtitle_search(shell, film_target(shell, film->work));
    else if (action == ACTION_KIDS) kids_turn(shell, true, work->key);
    else if (action == ACTION_WATCHED) {
        bool seen = !film_seen(shell);
        for (int i = work->first; i < work->first + work->count; ++i) {
            uint64_t key = film->data->files[i].key;
            watched_set(&film->watched, key, seen);
            if (seen && resume_find(&shell->resume, key)) resume_note(&shell->resume, key, 1, 1);
        }
        if (seen) resume_save(&shell->resume);
        refresh_continued(shell);
        notice(shell, seen ? T("İzlendi olarak işaretlendi.") : T("İzlenmedi olarak işaretlendi."));
    } else {
        Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_FILM_NAME, T("Adı Düzelt"), T("Adı ve varsa yılı yaz, örneğin: Sintel 2010"));
        dialog->minimum = 1;
        dialog->limit = 100;
        dialog->subject = work->key;
        if (work->year) snprintf(dialog->input, sizeof(dialog->input), "%.90s %d", work->name, work->year);
        else snprintf(dialog->input, sizeof(dialog->input), "%.90s", work->name);
    }
    return true;
}

/* Subtitles */

static int subtitle_choices(const Shell *shell) {
    return shell->film.file_count + shell->player.text_count;
}

static bool subtitle_usable(const Shell *shell, int choice) {
    return choice < shell->film.file_count || shell->player.texts[choice - shell->film.file_count].usable;
}

static const char *subtitle_language(const Shell *shell, int choice) {
    if (choice < 0) return "off";
    if (choice < shell->film.file_count) return shell->film.files[choice].language;
    return language_code(shell->player.texts[choice - shell->film.file_count].language);
}

static void subtitle_choose(Shell *shell, int choice) {
    FilmUi *film = &shell->film;
    subtitle_reset(shell);
    film->choice = -1;
    player_choose_text(&shell->player, choice >= film->file_count ? choice - film->file_count : -1);
    if (choice >= 0 && choice < film->file_count && !subtitles_load(film->files[choice].path, &film->subtitles)) {
        notice(shell, T("Altyazı dosyası okunamadı."));
        return;
    }
    film->choice = choice;
}

static void track_label(const char *language, const char *title, const char *fallback, int number, char *value, size_t size) {
    const char *name = T(language_name(language_code(language)));
    if (name[0] && title[0]) snprintf(value, size, "%s (%.40s)", name, title);
    else if (name[0] || title[0]) snprintf(value, size, "%s", name[0] ? name : title);
    else snprintf(value, size, "%s %d", fallback, number);
}

/* Prepare the subtitles of a file that starts to play. */
static void film_begin(Shell *shell, const char *path) {
    FilmUi *film = &shell->film;
    subtitle_reset(shell);
    film->file_count = subtitles_kept(shell->playing_key, film->files, subtitles_find(path, film->files));
    film->held = false;
    film->choice = -1;
    film->decided = film->panel = false;
    film->decide_until = 0;
    film->delay = 0;
    film->next_at = 0;
}

/* The viewer's languages, or else that of the interface: subtitles when the sound is in another language. */
static void film_decide(Shell *shell) {
    FilmUi *film = &shell->film;
    Player *player = &shell->player;
    char sound[16], subtitle[16] = "auto";
    film->decided = true;
    if (!settings_text("sound_language", sound, sizeof(sound))) snprintf(sound, sizeof(sound), "%s", language_code_now());
    if (!settings_text("subtitle_language", subtitle, sizeof(subtitle))) strcpy(subtitle, "auto");
    for (int i = 0; i < player->sound_count; ++i)
        if (strcmp(language_code(player->sounds[i].language), sound) == 0) {
            if (i != player->sound && strcmp(language_code(player->sounds[player->sound].language), sound) != 0) player_choose_sound(player, i);
            break;
        }
    if (strcmp(subtitle, "off") == 0) return;
    const char *spoken = player->sound < player->sound_count ? language_code(player->sounds[player->sound].language) : "";
    bool automatic = strcmp(subtitle, "auto") == 0;
    if (automatic && strcmp(spoken, language_code_now()) == 0) return;
    const char *wanted = automatic ? language_code_now() : subtitle;
    int choice = -1;
    for (int i = subtitle_choices(shell) - 1; i >= 0; --i) if (subtitle_usable(shell, i) && strcmp(subtitle_language(shell, i), wanted) == 0) choice = i;
    /* A file beside the video without a language is most likely meant to be used. */
    for (int i = film->file_count - 1; choice < 0 && i >= 0; --i) if (!film->files[i].language[0]) choice = i;
    if (choice >= 0) subtitle_choose(shell, choice);
}

/* The text for this moment. */
static void subtitle_now(Shell *shell, char *value, size_t size) {
    FilmUi *film = &shell->film;
    if (film->choice < film->file_count) subtitles_at(&film->subtitles, shell->player.clock - film->delay, value, size);
    else {
        player_cue(&shell->player, shell->player.clock - film->delay, value, size);
        if (value[0] != PLAYER_PICTURE) subtitle_clean(value);
    }
}

/* Pictures are made for the whole screen. Only the controls move them. */
static void draw_picture_subtitles(Shell *shell, bool raised) {
    FilmUi *film = &shell->film;
    float wide = film->canvas_stretch > 0 ? film->canvas_stretch : 1, lift = 0;
    float scale = fminf((float)UI_WIDTH / ((float)film->canvas.w * wide), (float)UI_HEIGHT / (float)film->canvas.h), across = scale * wide;
    float left = (UI_WIDTH - (float)film->canvas.w * across) / 2, top = (UI_HEIGHT - (float)film->canvas.h * scale) / 2;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < SUBTITLE_LINES; ++i) {
            int width, height;
            if (!film->lines[i] || SDL_QueryTexture(film->lines[i], NULL, NULL, &width, &height) != 0) continue;
            SDL_FRect area = {left + (float)film->spots[i].x * across, top + (float)film->spots[i].y * scale, (float)width * across, (float)height * scale};
            if (!pass && raised && area.y > UI_HEIGHT / 2.0f) lift = fmaxf(lift, area.y + area.h - 580);
            if (pass) {
                if (area.y > UI_HEIGHT / 2.0f) area.y -= lift;
                SDL_RenderCopyF(shell->renderer, film->lines[i], NULL, &area);
            }
        }
}

static void draw_subtitles(Shell *shell, bool raised) {
    FilmUi *film = &shell->film;
    if (film->choice < 0) return;
    char value[sizeof(film->shown)];
    subtitle_now(shell, value, sizeof(value));
    if (value[0] == PLAYER_PICTURE) {
        if (strcmp(value, film->shown) != 0) {
            PictureSubtitle picture;
            subtitle_reset_lines(film);
            strcpy(film->shown, value);
            if (player_cue_picture(&shell->player, value, &picture)) {
                film->canvas = (SDL_Rect){0, 0, picture.canvas_width, picture.canvas_height};
                film->canvas_stretch = picture.stretch;
                for (int i = 0; i < picture.count && i < SUBTITLE_LINES; ++i) {
                    film->lines[i] = SDL_CreateTextureFromSurface(shell->renderer, picture.parts[i].surface);
                    film->spots[i] = (SDL_Point){picture.parts[i].x, picture.parts[i].y};
                    if (film->lines[i]) SDL_SetTextureScaleMode(film->lines[i], SDL_ScaleModeLinear);
                }
            }
            picture_free(&picture);
        }
        draw_picture_subtitles(shell, raised);
        return;
    }
    int size = (int)lroundf((float)subtitle_sizes[film->size] * shell->art.scale), outline = size / 14 + 1;
    if (!film->subtitle_font || film->font_size != size) {
        if (film->subtitle_font) TTF_CloseFont(film->subtitle_font);
        if (film->subtitle_fallback) TTF_CloseFont(film->subtitle_fallback);
        SDL_RWops *stream = SDL_RWFromConstMem(fos_font_strong, fos_font_strong_size);
        film->subtitle_font = stream ? TTF_OpenFontRW(stream, 1, size) : NULL;
        film->subtitle_fallback = open_fallback(size);
        if (film->subtitle_wide) TTF_CloseFont(film->subtitle_wide);
        film->subtitle_wide = open_wide(size);
        film->font_size = size;
        film->shown[0] = '\0';
    }
    if (!film->subtitle_font) return;
    if (strcmp(value, film->shown) != 0) {
        strcpy(film->shown, value);
        for (int i = 0; i < SUBTITLE_LINES; ++i) {
            if (film->lines[i]) SDL_DestroyTexture(film->lines[i]);
            film->lines[i] = NULL;
        }
        int count = 0;
        const int limit = (int)(1120 * shell->art.scale);
        for (char *at = value; *at && count < SUBTITLE_LINES;) {
            char line[300];
            size_t length = strcspn(at, "\n");
            snprintf(line, sizeof(line), "%.*s", length > 295 ? 295 : (int)length, at);
            text_trim(line);
            TTF_Font *font = film->subtitle_font;
            TTF_Font *face = font_for(shell, FONT_HEAD, line);
            if (face == shell->wide[FONT_HEAD] && film->subtitle_wide) font = film->subtitle_wide;
            else if (face != shell->fonts[FONT_HEAD] && film->subtitle_fallback) font = film->subtitle_fallback;
            /* Break lines that are wider than the screen. */
            int width = 0, extent = 0, fit = 0;
            size_t taken = strlen(line);
            if (TTF_SizeUTF8(font, line, &width, NULL) == 0 && width > limit && TTF_MeasureUTF8(font, line, limit, &extent, &fit) == 0) {
                size_t end = 0, space = 0;
                while (line[end] && fit-- > 0) {
                    if (line[end] == ' ') space = end;
                    ++end;
                    while ((line[end] & 0xc0) == 0x80) ++end;
                }
                taken = space ? space : end ? end : taken;
                line[taken] = '\0';
            }
            at += taken;
            while (*at == ' ' || *at == '\r') ++at;
            if (*at == '\n') ++at;
            if (!line[strspn(line, " \r\t")]) continue;
            TTF_SetFontOutline(font, outline);
            SDL_Surface *back = TTF_RenderUTF8_Blended(font, line, (SDL_Color){0, 0, 0, 235});
            TTF_SetFontOutline(font, 0);
            SDL_Surface *front = TTF_RenderUTF8_Blended(font, line, (SDL_Color){250, 250, 250, 255});
            if (back && front) {
                SDL_SetSurfaceBlendMode(front, SDL_BLENDMODE_BLEND);
                SDL_BlitSurface(front, NULL, back, &(SDL_Rect){outline, outline, front->w, front->h});
                film->lines[count] = SDL_CreateTextureFromSurface(shell->renderer, back);
                if (film->lines[count]) SDL_SetTextureScaleMode(film->lines[count], SDL_ScaleModeLinear);
                if (film->lines[count]) ++count;
            }
            SDL_FreeSurface(back);
            SDL_FreeSurface(front);
        }
    }
    float bottom = raised ? 580 : 678;
    for (int i = SUBTITLE_LINES - 1; i >= 0; --i) {
        int width, height;
        if (!film->lines[i] || SDL_QueryTexture(film->lines[i], NULL, NULL, &width, &height) != 0) continue;
        float w = (float)width / shell->art.scale, h = (float)height / shell->art.scale;
        SDL_RenderCopyF(shell->renderer, film->lines[i], NULL, &(SDL_FRect){(UI_WIDTH - w) / 2, bottom - h, w, h});
        bottom -= h * 0.92f;
    }
}

/* Panel for sound and subtitles */

static void panel_value(const Shell *shell, int row, char *value, size_t size) {
    const FilmUi *film = &shell->film;
    const Player *player = &shell->player;
    if (row == PANEL_TEXT) {
        if (film->choice < 0) {
            int usable = 0;
            for (int i = 0; i < subtitle_choices(shell); ++i) usable += subtitle_usable(shell, i);
            snprintf(value, size, "%s", usable ? T("Kapalı") : player->text_count ? T("Gösterilemeyen biçim") : T("Yok"));
        } else if (film->choice < film->file_count) {
            const SubtitleFile *file = &film->files[film->choice];
            const char *name = T(language_name(file->language));
            if (name[0]) snprintf(value, size, T("%s (dosya)"), name);
            else snprintf(value, size, "%.60s", strrchr(file->path, '/') + 1);
        } else {
            const PlayerTrack *track = &player->texts[film->choice - film->file_count];
            track_label(track->language, track->title, T("Altyazı"), film->choice - film->file_count + 1, value, size);
        }
    } else if (row == PANEL_SOUND) {
        if (!player->sound_count) snprintf(value, size, T("Yok"));
        else {
            const PlayerTrack *track = &player->sounds[player->sound < player->sound_count ? player->sound : 0];
            track_label(track->language, track->title, T("Ses"), player->sound + 1, value, size);
        }
    } else if (row == PANEL_SIZE) snprintf(value, size, "%s", T(subtitle_size_names[film->size]));
    else if (row == PANEL_DELAY) {
        if (fabs(film->delay) < 0.05) snprintf(value, size, T("Normal"));
        else snprintf(value, size, T("%.1f sn %s"), fabs(film->delay), film->delay > 0 ? T("geç") : T("erken"));
    } else if (shell->muted) snprintf(value, size, T("Sessiz"));
    else snprintf(value, size, T("%%%d"), shell->volume);
}

/* Subtitles can be looked for when the film is in the archive. */
static int panel_rows(const Shell *shell) {
    return subtitles_offered(shell) && film_find(shell, shell->playing_key) >= 0 ? PANEL_COUNT : PANEL_FIND;
}

static void draw_panel(Shell *shell) {
    const int rows = panel_rows(shell);
    static const char *names[PANEL_COUNT] = {"Altyazı", "Ses Dili", "Altyazı Boyutu", "Altyazı Zamanı", "Ses Düzeyi", "İnternetten Altyazı Bul"};
    static const Icon icons[PANEL_COUNT] = {ICON_LIST, ICON_SPEAKER, ICON_KEYBOARD, ICON_CLOCK, ICON_SPEAKER, ICON_SEARCH};
    const float x = 350, y = 104;
    art_shape(&shell->art, SPRITE_PANEL, x, y, 580, rows * 58 + 38, 24, (SDL_Color){34, 34, 42, 246}, (SDL_Color){24, 24, 30, 246}, 0, 1);
    for (int i = 0; i < rows; ++i) {
        char value[120];
        bool current = i == shell->film.panel_row;
        float ky = y + 22 + 58.0f * i;
        SDL_Color color = current ? ink : theme.strong;
        panel(shell, x + 22, ky, 536, 50, 14, current ? 1 : 0, 0, 1);
        art_icon(&shell->art, icons[i], x + 40, ky + 14, 22, color, 1);
        text(shell, FONT_BODY, T(names[i]), x + 76, ky + 25, 0, 0, color, 1);
        if (i == PANEL_FIND) {
            art_icon(&shell->art, ICON_CHEVRON, x + 524, ky + 17, 16, color, 1);
            continue;
        }
        panel_value(shell, i, value, sizeof(value));
        if (current) {
            text(shell, FONT_BODY, "‹", x + 262, ky + 24, 0.5f, 0, quiet_ink, 1);
            text(shell, FONT_BODY, "›", x + 540, ky + 24, 0.5f, 0, quiet_ink, 1);
        }
        text(shell, FONT_BODY, value, x + 401, ky + 25, 0.5f, 250, current ? ink : theme.soft, 1);
    }
}

static bool panel_key(Shell *shell, SDL_Keycode key) {
    FilmUi *film = &shell->film;
    Player *player = &shell->player;
    if (key == SDLK_UP) film->panel_row = (film->panel_row + panel_rows(shell) - 1) % panel_rows(shell);
    else if (key == SDLK_DOWN) film->panel_row = (film->panel_row + 1) % panel_rows(shell);
    else if (film->panel_row == PANEL_FIND && (is_enter(key) || key == SDLK_RIGHT)) subtitle_search(shell, film_find(shell, shell->playing_key));
    else if (film->panel_row == PANEL_FIND && key == SDLK_LEFT) return false;
    else if (key == SDLK_LEFT || key == SDLK_RIGHT) {
        int step = key == SDLK_LEFT ? -1 : 1;
        if (film->panel_row == PANEL_TEXT) {
            int count = subtitle_choices(shell) + 1, next = film->choice + 1;
            do next = (next + step + count) % count; while (next && !subtitle_usable(shell, next - 1));
            if (next - 1 == film->choice) return false;
            subtitle_choose(shell, next - 1);
            const char *language = subtitle_language(shell, film->choice);
            settings_save_text("subtitle_language", language[0] ? language : "auto");
        } else if (film->panel_row == PANEL_SOUND) {
            if (player->sound_count < 2) return false;
            player_choose_sound(player, (player->sound + step + player->sound_count) % player->sound_count);
            const char *language = language_code(player->sounds[player->sound].language);
            if (language[0]) settings_save_text("sound_language", language);
        } else if (film->panel_row == PANEL_SIZE) {
            int next = film->size + step;
            if (next < 0 || next >= COUNT_OF(subtitle_sizes)) return false;
            film->size = next;
            settings_save_number("subtitle_size", next);
        } else if (film->panel_row == PANEL_DELAY) {
            film->delay = fmax(-60, fmin(60, film->delay + step * 0.25));
        } else handle_key(shell, step < 0 ? SDLK_VOLUMEDOWN : SDLK_VOLUMEUP);
    } else if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE || key == SDLK_MENU || is_enter(key)) film->panel = false;
    else return false;
    return true;
}

/* The next episode of the series that is playing, or -1. */
static int film_next(const Shell *shell) {
    int file = shell->playing_key ? film_find(shell, shell->playing_key) : -1;
    const Archive *data = shell->film.data;
    if (file < 0 || file + 1 >= data->file_count || !data->files[file].episode || data->files[file + 1].work != data->files[file].work) return -1;
    return file + 1;
}

/* Continue with the next episode shortly after the end of one. Returns true to redraw. */
static bool film_tick(Shell *shell) {
    FilmUi *film = &shell->film;
    bool redraw = intro_tick(shell);
    if (shell->player.tracks_known && !film->decided) {
        /* Languages are announced a little after the first picture. */
        Uint64 now = SDL_GetTicks64();
        if (!film->decide_until) film->decide_until = now + 2500;
        if (player_languages(&shell->player) || now >= film->decide_until) film_decide(shell);
    }
    if (!shell->player.finished) {
        film->next_at = 0;
        return redraw;
    }
    int next = film_next(shell);
    if (next < 0) return redraw;
    Uint64 now = SDL_GetTicks64();
    if (!film->next_at) {
        note_position(shell);
        film->next_at = now + NEXT_EPISODE_MS;
    }
    if (now >= film->next_at) film_play(shell, next, false);
    return true;
}

static void draw_next(Shell *shell) {
    int next = film_next(shell);
    Uint64 now = SDL_GetTicks64();
    if (next < 0 || !shell->film.next_at) return;
    const ArchiveFile *file = &shell->film.data->files[next];
    char value[200];
    int left = now < shell->film.next_at ? (int)((shell->film.next_at - now + 999) / 1000) : 0;
    art_shape(&shell->art, SPRITE_PANEL, 390, 270, 500, 170, 24, (SDL_Color){34, 34, 42, 246}, (SDL_Color){24, 24, 30, 246}, 0, 1);
    snprintf(value, sizeof(value), T("Sonraki bölüm %d saniye içinde"), left);
    text(shell, FONT_SMALL, value, 640, 304, 0.5f, 0, theme.soft, 1);
    film_episode(file, value, sizeof(value));
    text(shell, FONT_CLOCK, value, 640, 340, 0.5f, 460, theme.strong, 1);
    text(shell, FONT_BODY, file->title, 640, 374, 0.5f, 460, theme.strong, 1);
    text(shell, FONT_SMALL, T("Enter  Şimdi başlat     Esc  Geri"), 640, 412, 0.5f, 0, theme.muted, 1);
}

/* Folders on the network and typed names */

static char *share_field(Share *share, int field, int *limit) {
    char *const values[] = {share->host, share->folder, share->user, share->password};
    static const int limits[] = {120, 190, 70, 120};
    if (limit) *limit = limits[field];
    return values[field];
}

static void share_form_open(Shell *shell, const Share *share) {
    ShareForm *form = &shell->share_form;
    memset(form, 0, sizeof(*form));
    if (share) {
        form->share = *share;
        snprintf(form->old, sizeof(form->old), "%s", share->name);
    }
    dialog_open(shell, DIALOG_FORM, SET_SHARE_FORM, "", "");
}

static void draw_share_form(Shell *shell) {
    static const char *names[] = {"Bilgisayar", "Klasör", "Kullanıcı Adı", "Parola"};
    static const char *hints[] = {"IP adresi, örneğin 192.168.1.20", "Paylaşılan klasörün adı, örneğin Filmler", "Parolasız paylaşımda boş bırak", "Parolasız paylaşımda boş bırak"};
    ShareForm *form = &shell->share_form;
    const float x = 270, y = 112;
    art_shape(&shell->art, SPRITE_PANEL, x, y, 740, 486, 24, theme.sheet_top, theme.sheet_bottom, 0, 1);
    text(shell, FONT_CLOCK, form->old[0] && !form->created ? T("Ağ Klasörünü Düzenle") : T("Ağ Klasörü Ekle"), x + 34, y + 42, 0, 660, theme.strong, 1);
    text(shell, FONT_SMALL, T("Bilgisayarında veya NAS cihazında paylaşıma açtığın klasör"), x + 34, y + 72, 0, 660, theme.soft, 1);
    for (int i = 0; i < 4; ++i) {
        const char *value = share_field(&form->share, i, NULL);
        bool current = form->field == i;
        float ky = y + 98 + 62.0f * i;
        char shown[400] = "";
        size_t length = strlen(value), first = length > 40 ? length - 40 : 0;
        while ((value[first] & 0xc0) == 0x80) ++first;
        if (i == 3) for (size_t c = first; c < length; ++c) strcat(shown, "•");
        else snprintf(shown, sizeof(shown), "%s", value + first);
        panel(shell, x + 26, ky, 688, 54, 14, current ? 1 : 0, 0, 1);
        text(shell, FONT_BODY, T(names[i]), x + 48, ky + 27, 0, 170, current ? ink : theme.strong, 1);
        float width = text(shell, FONT_BODY, shown[0] ? shown : T(hints[i]), x + 220, ky + 27, 0, 480, shown[0] ? (current ? ink : theme.strong) : current ? quiet_ink : theme.muted, 1);
        if (current) fill(shell->renderer, (int)(x + 222 + (shown[0] ? width : -6)), (int)ky + 15, 2, 24, ink);
    }
    text(shell, FONT_BODY, form->message, x + 34, y + 366, 0, 672, form->failed ? theme.amber : theme.soft, 1);
    panel(shell, x + 26, y + 394, 688, 54, 14, form->field == 4 ? 1 : 0, 0, 1);
    text(shell, FONT_BODY, form->waiting ? T("Bağlanıyor…") : T("Bağlan"), x + 370, y + 421, 0.5f, 0, form->field == 4 ? ink : theme.amber, 1);
    text(shell, FONT_SMALL, T("Enter  Ekran klavyesi     Esc  Vazgeç"), x + 370, y + 468, 0.5f, 0, theme.muted, 1);
}

static void share_form_say(ShareForm *form, const char *message, int field) {
    snprintf(form->message, sizeof(form->message), "%s", message);
    form->failed = true;
    form->waiting = form->typed = false;
    form->field = field;
}

static void share_form_type(Shell *shell, const char *value) {
    ShareForm *form = &shell->share_form;
    int limit;
    if (form->field > 3 || form->waiting) return;
    char *target = share_field(&form->share, form->field, &limit);
    size_t length = strlen(target), added = strlen(value);
    for (size_t i = 0; i < added; ++i) if ((unsigned char)value[i] < 32) return;
    if ((int)(length + added) > limit) return;
    memcpy(target + length, value, added + 1);
    form->typed = true;
}

static bool share_remove(Shell *shell, const char *name) {
    Shares *shares = &shell->shares;
    for (int i = 0; i < shares->count; ++i)
        if (strcmp(shares->list[i].name, name) == 0) {
            memmove(&shares->list[i], &shares->list[i + 1], sizeof(Share) * (size_t)(shares->count - i - 1));
            --shares->count;
            return true;
        }
    return false;
}

static void share_form_connect(Shell *shell) {
    ShareForm *form = &shell->share_form;
    Shares *shares = &shell->shares;
    char address[400];
    Share parsed;
    text_trim(form->share.host);
    text_trim(form->share.folder);
    text_trim(form->share.user);
    /* The whole address may be in the first field. */
    if (share_parse(form->share.host, &parsed)) {
        strcpy(form->share.host, parsed.host);
        strcpy(form->share.folder, parsed.folder);
    }
    if (!form->share.host[0]) {
        share_form_say(form, T("Bilgisayarın adresini yaz."), 0);
        return;
    }
    if (!form->share.folder[0]) {
        share_form_say(form, T("Klasörün adını da yaz. Bilgisayarda paylaşıma açtığın addır."), 1);
        return;
    }
    snprintf(address, sizeof(address), "%s/%s", form->share.host, form->share.folder);
    if (!share_parse(address, &parsed)) {
        share_form_say(form, T("Adres veya klasör adı geçerli değil."), 0);
        return;
    }
    strcpy(parsed.user, form->share.user);
    strcpy(parsed.password, form->share.password);
    form->share = parsed;
    bool known = false;
    for (int i = 0; i < shares->count; ++i) known = known || strcmp(shares->list[i].name, parsed.name) == 0;
    if (!known && !form->old[0]) form->created = true;
    if (form->old[0]) share_remove(shell, form->old);
    share_remove(shell, parsed.name);
    if (shares->count >= SHARE_LIMIT) {
        share_form_say(form, T("En fazla sayıda ağ klasörü eklenmiş."), 4);
        return;
    }
    shares->list[shares->count] = parsed;
    snprintf(form->old, sizeof(form->old), "%s", parsed.name);
    if (!shares_save(shares->list, shares->count + 1)) {
        share_form_say(form, T("Klasör kaydedilemedi."), 4);
        return;
    }
    shares_changed(shares, shares->count + 1);
    form->waiting = true;
    form->failed = form->typed = false;
    snprintf(form->message, sizeof(form->message), T("%.100s bilgisayarına bağlanılıyor…"), parsed.host);
}

/* Show the result of the attempt in the window. */
static void share_form_follow(Shell *shell) {
    ShareForm *form = &shell->share_form;
    if (shell->dialog.kind != DIALOG_FORM || !form->waiting) return;
    for (int i = 0; i < shell->shares.count; ++i) {
        ShareState state = shell->shares.states[i];
        if (strcmp(shell->shares.list[i].name, form->old) != 0 || state == SHARE_WAITING) continue;
        if (state == SHARE_READY) {
            char message[120];
            snprintf(message, sizeof(message), T("%.70s bağlandı."), form->share.folder);
            memset(form, 0, sizeof(*form));
            dialog_close(shell);
            if (shell->page == PAGE_SETTINGS) settings_build(shell);
            notice(shell, message);
        } else if (state == SHARE_DENIED)
            share_form_say(form, form->share.user[0] ? T("Kullanıcı adı veya parola yanlış.") : T("Bu klasör kullanıcı adı ve parola istiyor."), form->share.user[0] ? 3 : 2);
        else if (state == SHARE_MISSING) share_form_say(form, T("Bilgisayarda bu adda bir paylaşım yok."), 1);
        else if (state == SHARE_UNREACHABLE) share_form_say(form, T("Bilgisayara ulaşılamadı. Açık mı, paylaşım etkin mi?"), 0);
        else share_form_say(form, T("Bağlanılamadı. Bilgileri kontrol et."), 0);
        return;
    }
}

static bool share_form_key(Shell *shell, SDL_Keycode key) {
    static const int keyboards[] = {SET_SHARE_ADDRESS, SET_SHARE_FOLDER, SET_SHARE_USER, SET_SHARE_PASSWORD};
    static const char *titles[] = {"Bilgisayar", "Klasör", "Kullanıcı Adı", "Parola"};
    static const char *notes[] = {"IP adresi, örneğin 192.168.1.20", "Paylaşılan klasörün adı", "Parolasız paylaşımda boş bırak", "Parolasız paylaşımda boş bırak"};
    ShareForm *form = &shell->share_form;
    if (key == SDLK_ESCAPE) {
        /* Forget a new folder that never connected. */
        if (form->created && (form->failed || form->waiting) && share_remove(shell, form->old) &&
            shares_save(shell->shares.list, shell->shares.count)) shares_changed(&shell->shares, shell->shares.count);
        memset(form, 0, sizeof(*form));
        dialog_close(shell);
        if (shell->page == PAGE_SETTINGS) settings_build(shell);
        return true;
    }
    if (form->waiting) return false;
    bool typed = form->typed;
    form->typed = false;
    if (key == SDLK_UP) form->field = form->field ? form->field - 1 : 4;
    else if (key == SDLK_DOWN || key == SDLK_TAB || (is_enter(key) && form->field < 4 && typed)) form->field = (form->field + 1) % 5;
    else if (key == SDLK_BACKSPACE && form->field < 4) {
        char *value = share_field(&form->share, form->field, NULL);
        size_t length = strlen(value);
        while (length && (value[--length] & 0xc0) == 0x80) {}
        value[length] = '\0';
        form->typed = true;
    } else if (is_enter(key) && form->field == 4) share_form_connect(shell);
    else if (is_enter(key)) {
        int limit, field = form->field;
        const char *value = share_field(&form->share, field, &limit);
        Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, keyboards[field], titles[field], notes[field]);
        dialog->limit = limit;
        dialog->secret = field == 3;
        snprintf(dialog->input, sizeof(dialog->input), "%s", value);
    } else return false;
    return true;
}

static void film_typed(Shell *shell, int id, const char *value, uint64_t subject) {
    if (id == SET_FILM_NAME) {
        char path[PATH_MAX], name[120];
        snprintf(name, sizeof(name), "%.110s", value);
        if (names_save(subject, name) && info_path(path, sizeof(path), subject)) {
            unlink(path);
            if (live_cache(path, sizeof(path), "posters")) {
                size_t used = strlen(path);
                snprintf(path + used, sizeof(path) - used, "/%016llx", (unsigned long long)subject);
                unlink(path);
            }
            film_repaint(shell, subject);
            films_reload(&shell->films);
            notice(shell, shell->options.web ? T("Bilgiler yeniden aranıyor…") : T("Ad kaydedildi."));
        } else notice(shell, T("Ad kaydedilemedi."));
    } else if (id >= SET_SHARE_ADDRESS && id <= SET_SHARE_PASSWORD) {
        int field = id - SET_SHARE_ADDRESS, limit;
        char *target = share_field(&shell->share_form.share, field, &limit);
        snprintf(target, (size_t)limit + 1, "%s", value);
        shell->share_form.field = field + 1;
        dialog_open(shell, DIALOG_FORM, SET_SHARE_FORM, "", "");
    }
    motion_start(shell);
}

static void film_accept(Shell *shell, const Dialog *done) {
    Shares *shares = &shell->shares;
    if (done->id != SET_SHARE || done->number < 0 || done->number >= shares->count) return;
    if (done->selected == 0) share_form_open(shell, &shares->list[done->number]);
    if (done->selected != 1) return;
    Share gone = shares->list[done->number];
    if (share_remove(shell, gone.name) && shares_save(shares->list, shares->count)) {
        shares_changed(shares, shares->count);
        notice(shell, T("Ağ klasörü kaldırıldı."));
    } else notice(shell, T("Liste kaydedilemedi."));
    memset(&gone, 0, sizeof(gone));
}

#endif
