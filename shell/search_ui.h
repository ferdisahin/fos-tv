#ifndef FOS_SEARCH_UI_H
#define FOS_SEARCH_UI_H

/*
 * One search for everything: films and series, channels, apps and settings. The results follow every
 * letter, from the row of letters on the TV, a keyboard or the phone. Included by main.c.
 */

#define FIND_KEYS_Y 164
#define FIND_KEY_H 42
#define FIND_TOP 330
#define FIND_FIRST 4 /* The first row below the keys. */
#define FIND_PAD 300 /* The digits, beside the letters. */
#define FIND_KEYS (BOARD_KEYS + 5)

/* Words in small letters without marks and signs, one space between them. */
static void find_fold(const char *value, char *output, size_t size) {
    static const struct { const char *from, *to; } marks[] = {
        {"ç", "c"}, {"Ç", "c"}, {"ğ", "g"}, {"Ğ", "g"}, {"ı", "i"}, {"İ", "i"}, {"ö", "o"}, {"Ö", "o"}, {"ş", "s"}, {"Ş", "s"}, {"ü", "u"}, {"Ü", "u"},
        {"â", "a"}, {"Â", "a"}, {"î", "i"}, {"Î", "i"}, {"û", "u"}, {"ä", "a"}, {"Ä", "a"}, {"ß", "ss"}, {"é", "e"}, {"É", "e"}, {"è", "e"}, {"ê", "e"}, {"ë", "e"},
        {"à", "a"}, {"á", "a"}, {"ã", "a"}, {"å", "a"}, {"Å", "a"}, {"í", "i"}, {"ï", "i"}, {"ñ", "n"}, {"ó", "o"}, {"ô", "o"}, {"ø", "o"}, {"Ø", "o"},
        {"ú", "u"}, {"ù", "u"}, {"\u2019", ""}, {"\u2018", ""}, {"\u2013", " "}, {"\u2014", " "}, {"\u00b7", " "}, {"\u2026", " "},
    };
    size_t used = 0;
    while (*value && used + 4 < size) {
        unsigned char c = (unsigned char)*value;
        if (c < 0x80) {
            ++value;
            if (c == '\'') continue;
            if (isalnum(c)) output[used++] = (char)tolower(c);
            else if (used && output[used - 1] != ' ') output[used++] = ' ';
            continue;
        }
        const char *put = NULL;
        for (int i = 0; i < COUNT_OF(marks) && !put; ++i)
            if ((unsigned char)marks[i].from[0] == c && strncmp(value, marks[i].from, strlen(marks[i].from)) == 0) {
                put = marks[i].to;
                value += strlen(marks[i].from);
            }
        if (!put) {
            /* Other writing stays as it is, one whole letter at a time. */
            do output[used++] = *value++;
            while (((unsigned char)*value & 0xc0) == 0x80 && used + 1 < size);
            continue;
        }
        for (; *put; ++put) if (*put != ' ' || (used && output[used - 1] != ' ')) output[used++] = *put;
    }
    while (used && output[used - 1] == ' ') --used;
    output[used] = '\0';
}

/* How well a folded text answers a folded question: 0 not at all, 4 when it begins with it. */
static int find_score(const char *text, const char *wanted) {
    size_t length = strlen(wanted);
    if (!length || !text[0]) return 0;
    if (strncmp(text, wanted, length) == 0) return 4;
    for (const char *at = text; (at = strstr(at, wanted)); ++at) if (at[-1] == ' ') return 3;
    /* Every word on its own, in any order. */
    bool all = true;
    for (const char *word = wanted; all && *word;) {
        size_t size = strcspn(word, " ");
        bool found = false;
        for (const char *at = text; !found && at; at = strchr(at, ' '), at = at ? at + 1 : NULL) found = strncmp(at, word, size) == 0;
        all = found;
        word += size;
        word += *word == ' ';
    }
    if (all) return 2;
    if (length < 3) return 0;
    if (strstr(text, wanted)) return 1;
    /* "spiderman" is "Spider-Man", and "trt 1" is "TRT1". */
    const char *at = text;
    for (; *at; at = strchr(at, ' '), at = at ? at + 1 : "") {
        const char *a = at, *b = wanted;
        while (*b) {
            if (*b == ' ') ++b;
            else if (*a == ' ') ++a;
            else if (*a++ != *b++) break;
            else if (!*b) return 1;
        }
    }
    return 0;
}

/* Keep the best few, in the order they came. */
static void find_keep(Found *list, int *count, int limit, int index, int score) {
    if (score <= 0 || (*count == limit && list[limit - 1].score >= score)) return;
    int at = *count < limit ? (*count)++ : limit - 1;
    for (; at > 0 && list[at - 1].score < score; --at) list[at] = list[at - 1];
    list[at] = (Found){index, score};
}

static void find_words_free(FindUi *find) {
    for (int i = 0; i < find->word_count; ++i) free(find->words[i].names);
    free(find->words);
    find->words = NULL;
    find->word_count = 0;
}

/* The words of all films, prepared once, so that a letter does not wait for a large archive. */
static void find_words_make(Shell *shell) {
    static char name[600], other[600], people[3000];
    FindUi *find = &shell->find;
    const Archive *data = shell->film.data;
    find_words_free(find);
    find->words = data && data->work_count ? calloc((size_t)data->work_count, sizeof(*find->words)) : NULL;
    for (int i = 0; find->words && i < data->work_count; ++i) {
        const Work *work = &data->works[i];
        FindWords *words = &find->words[i];
        find_fold(work->name, name, sizeof(name));
        find_fold(work->other, other, sizeof(other));
        find_fold(work->director, people, 600);
        size_t used = strlen(people), first = strlen(name) + 1, second = strlen(other) + 1;
        if (used) people[used++] = ' ';
        find_fold(work->cast, people + used, sizeof(people) - used);
        words->names = malloc(first + second + strlen(people) + 1);
        if (!words->names) break;
        words->other = words->names + first;
        words->people = words->other + second;
        strcpy(words->names, name);
        strcpy(words->names + first, other);
        strcpy(words->names + first + second, people);
        find->word_count = i + 1;
    }
}

static void find_films(Shell *shell, const char *wanted) {
    FindUi *find = &shell->find;
    find->film_count = 0;
    for (int i = 0; i < find->word_count; ++i) {
        const FindWords *words = &find->words[i];
        int score = SDL_max(find_score(words->names, wanted), find_score(words->other, wanted));
        if (!score && strlen(wanted) > 2 && find_score(words->people, wanted) > 1) score = 1;
        find_keep(find->films, &find->film_count, FIND_LIMIT, i, score);
    }
}

static void find_channels(Shell *shell, const char *wanted) {
    FindUi *find = &shell->find;
    const LiveUi *tv = &shell->tv;
    char name[300];
    int64_t now = (int64_t)time(NULL);
    find->channel_count = 0;
    for (int i = 0; tv->list && i < tv->list->count; ++i) {
        if (profile_child && !kids_channel(shell, tv->list->channels[i].key)) continue;
        find_fold(tv->list->channels[i].name, name, sizeof(name));
        int score = find_score(name, wanted);
        /* What is on now counts too. */
        const Programme *next, *programme = score || !tv->guide || strlen(wanted) < 3 ? NULL : live_programme(tv->guide, i, now, &next);
        if (programme) {
            find_fold(tv->guide->text + programme->title, name, sizeof(name));
            score = find_score(name, wanted) > 1;
        }
        find_keep(find->channels, &find->channel_count, FIND_LIMIT, i, score);
    }
}

static int find_place_score(const char *name, const char *about, const char *wanted) {
    char folded[600];
    find_fold(name, folded, sizeof(folded));
    int score = find_score(folded, wanted);
    if (score || strlen(wanted) < 3) return score;
    find_fold(about, folded, sizeof(folded));
    return find_score(folded, wanted) > 1;
}

static void find_place_add(FindUi *find, const Tile *tile, FindKind kind, int number, int score) {
    static const Tile empty = {0};
    if (!score || find->place_count == COUNT_OF(find->places)) return;
    int at = find->place_count++;
    for (; at > 0 && find->places[at - 1].score < score; --at) find->places[at] = find->places[at - 1];
    find->places[at] = (FindPlace){tile ? *tile : empty, kind, number, score};
}

static void find_places(Shell *shell, const char *wanted) {
    FindUi *find = &shell->find;
    const StoreUi *store = &shell->store;
    find->place_count = 0;
    for (int i = 0; i < store->tile_count; ++i) {
        const Tile *tile = &store->tiles[i];
        const AppFacts *app = tile->id[0] ? app_find(&store->installed, tile->id) : NULL;
        find_place_add(find, tile, FIND_TILE, 0, find_place_score(app ? tile->name : T(tile->name), app ? app->summary : "", wanted));
    }
    for (int i = 0; !profile_child && i < SETTINGS_COUNT; ++i) {
        Tile tile = {.icon = settings_icons[i], .top = {150, 152, 162, 255}, .bottom = {104, 106, 118, 255}, .page = PAGE_SETTINGS};
        SDL_strlcpy(tile.name, settings_tabs[i], sizeof(tile.name));
        find_place_add(find, &tile, FIND_SETTING, i, find_place_score(T(settings_tabs[i]), T(settings_about[i]), wanted));
    }
    for (int i = 0; !profile_child && i < store->offered.count; ++i) {
        const AppFacts *app = &store->offered.items[i];
        if (app_find(&store->installed, app->id)) continue;
        Tile tile = {.icon = app->icon, .top = app->top, .bottom = app->bottom, .page = PAGE_APPS, .logo = app->logo};
        strcpy(tile.id, app->id);
        SDL_strlcpy(tile.name, app->name, sizeof(tile.name));
        find_place_add(find, &tile, FIND_OFFER, 0, find_place_score(app->name, app->summary, wanted));
    }
    const Gallery *photos = profile_child && !kids_place(shell, &(Tile){.page = PAGE_PHOTOS}) ? NULL : shell->photo.data;
    for (int i = 0; photos && i < photos->album_count; ++i) {
        Tile tile = {.icon = ICON_PHOTO, .top = {92, 206, 112, 255}, .bottom = {38, 158, 82, 255}, .page = PAGE_PHOTOS};
        char name[256];
        album_name(&photos->albums[i], name, sizeof(name));
        SDL_strlcpy(tile.name, name, sizeof(tile.name));
        strcpy(tile.id, "+"); /* Its name is not one of the interface. */
        find_place_add(find, &tile, FIND_ALBUM, i, find_place_score(name, "", wanted));
    }
    /* Apps that can look for the same words themselves. */
    find->elsewhere_count = 0;
    for (int i = 0; i < store->tile_count && find->elsewhere_count < COUNT_OF(find->elsewhere); ++i) {
        const AppFacts *app = store->tiles[i].id[0] ? app_find(&store->installed, store->tiles[i].id) : NULL;
        if (app && app->abilities & (APP_BROWSE | APP_SCREEN)) find->elsewhere[find->elsewhere_count++] = store->tiles[i];
    }
}

static void find_collect(Shell *shell) {
    FindUi *find = &shell->find;
    char wanted[FIND_TEXT];
    int64_t minute = (int64_t)time(NULL) / 60;
    if (!find->words || find->stale_films) find_words_make(shell);
    find->stale = find->stale_films = false;
    find->minute = minute;
    find_fold(find->text, wanted, sizeof(wanted));
    find_films(shell, wanted);
    find_channels(shell, wanted);
    find_places(shell, wanted);
    if (!wanted[0]) find->elsewhere_count = 0;
    /* The best answer comes first. Among equals films lead, then channels. */
    static const int usual[] = {SHELF_FILMS, SHELF_CHANNELS, SHELF_PLACES};
    int best[SHELF_COUNT] = {0};
    if (find->film_count) best[SHELF_FILMS] = find->films[0].score;
    if (find->channel_count) best[SHELF_CHANNELS] = find->channels[0].score;
    if (find->place_count) best[SHELF_PLACES] = find->places[0].score;
    find->shelf_count = 0;
    for (int score = 4; score > 0; --score)
        for (int i = 0; i < COUNT_OF(usual); ++i) if (best[usual[i]] == score) find->shelves[find->shelf_count++] = usual[i];
    if (find->elsewhere_count) find->shelves[find->shelf_count++] = SHELF_ELSEWHERE;
}

static int find_shelf_size(const FindUi *find, int shelf) {
    return shelf == SHELF_FILMS ? find->film_count : shelf == SHELF_CHANNELS ? find->channel_count : shelf == SHELF_PLACES ? find->place_count : find->elsewhere_count;
}

static bool find_nothing(const FindUi *find) {
    return !find->film_count && !find->channel_count && !find->place_count;
}

/* The key of one of the three rows: letters as on the keyboard, and beside them the digits, Space, Delete and Clear. Returns how many there are. */
static int find_keys(const Shell *shell, int row, BoardKey keys[FIND_KEYS]) {
    int columns, count = board_row(board_chosen(shell->options.keyboard), row, false, false, keys, &columns);
    const float step = (float)(PAGE_W - FIND_PAD - 32) / (float)columns, left = PAGE_X + ((float)columns - (float)count) * step / 2, pad = PAGE_RIGHT - FIND_PAD;
    for (int i = 0; i < count; ++i) keys[i].x = left + step * (float)i, keys[i].width = step;
    if (row < 2) {
        for (int i = 0; i < 5; ++i) {
            BoardKey *key = &keys[count++];
            *key = (BoardKey){.kind = BOARD_LETTER, .x = pad + FIND_PAD / 5.0f * (float)i, .width = FIND_PAD / 5.0f};
            key->label[0] = (char)('0' + (row * 5 + i + 1) % 10);
        }
        return count;
    }
    keys[count++] = (BoardKey){.kind = BOARD_SPACE, .x = pad, .width = FIND_PAD * 0.3f};
    keys[count++] = (BoardKey){.kind = BOARD_ERASE, .x = pad + FIND_PAD * 0.3f, .width = FIND_PAD * 0.3f};
    keys[count++] = (BoardKey){.kind = BOARD_CLEAR, .x = pad + FIND_PAD * 0.6f, .width = FIND_PAD * 0.4f};
    return count;
}

static void find_layout(Shell *shell) {
    FindUi *find = &shell->find;
    if (find->stale || find->stale_films) find_collect(shell);
    BoardKey keys[FIND_KEYS];
    for (int i = 0; i < 3; ++i) add_row(shell, ROW_LETTERS, find_keys(shell, i, keys), FIND_KEYS_Y + 48 * i, FIND_KEY_H, i);
    if (!find->text[0]) {
        add_row(shell, ROW_PAST, find->past_count, FIND_TOP + 34, 44, 0);
        return;
    }
    int y = FIND_TOP + (find_nothing(find) ? 70 : 0);
    for (int i = 0; i < find->shelf_count; ++i) {
        int shelf = find->shelves[i], height = shelf == SHELF_FILMS ? POSTER_H + 48 : TILE_H + 58;
        add_row(shell, ROW_FOUND, find_shelf_size(find, shelf), y + 30, height, shelf);
        y += height + 60;
    }
}

/* What was searched before */

static void find_past_load(FindUi *find) {
    char text[FIND_PAST * FIND_TEXT], *rest = text, *item;
    find->past_known = true;
    find->past_count = 0;
    if (!settings_text("searches", text, sizeof(text))) return;
    while ((item = strsep(&rest, "\t")) && find->past_count < FIND_PAST)
        if (item[0]) SDL_strlcpy(find->past[find->past_count++], item, FIND_TEXT);
}

static void find_past_note(Shell *shell) {
    FindUi *find = &shell->find;
    char text[FIND_PAST * FIND_TEXT];
    int at = find->past_count < FIND_PAST ? find->past_count : FIND_PAST - 1;
    size_t used = 0;
    if (!find->text[0]) return;
    for (int i = 0; i < find->past_count; ++i) if (strcasecmp(find->past[i], find->text) == 0) at = i;
    if (at == find->past_count) ++find->past_count;
    memmove(find->past[1], find->past[0], (size_t)at * FIND_TEXT);
    SDL_strlcpy(find->past[0], find->text, FIND_TEXT);
    for (int i = 0; i < find->past_count; ++i) used += (size_t)snprintf(text + used, sizeof(text) - used, "%s%s", i ? "\t" : "", find->past[i]);
    if (!shell->self_test) settings_save_text("searches", text);
}

/* The text has changed: show what fits, from the start of every shelf. */
static void find_changed(Shell *shell) {
    FindUi *find = &shell->find;
    int row = SDL_min(shell->row, FIND_FIRST - 1);
    find->stale = true;
    memset(shell->shelf_x, 0, sizeof(shell->shelf_x));
    layout(shell);
    memset(shell->columns + FIND_FIRST, 0, sizeof(shell->columns) - FIND_FIRST * sizeof(shell->columns[0]));
    if (shell->row >= FIND_FIRST) {
        shell->row = row;
        shell->old_row = -1;
    }
    motion_start(shell);
}

static void find_type(Shell *shell, const char *value) {
    FindUi *find = &shell->find;
    size_t length = strlen(find->text);
    while (*value) {
        size_t size = 1;
        while (((unsigned char)value[size] & 0xc0) == 0x80) ++size;
        unsigned char c = (unsigned char)*value;
        /* No space at the start and no two in a row. */
        bool wanted = c == ' ' ? length && find->text[length - 1] != ' ' : (c > ' ' && c < 127) || (c >= 0xc2 && size > 1);
        if (wanted && length + size < FIND_TEXT) {
            memcpy(find->text + length, value, size);
            length += size;
        }
        value += size;
    }
    find->text[length] = '\0';
    find_changed(shell);
}

static bool find_erase(Shell *shell) {
    char *text = shell->find.text;
    size_t length = strlen(text);
    if (!length) return false;
    while (length && ((unsigned char)text[--length] & 0xc0) == 0x80) {}
    text[length] = '\0';
    find_changed(shell);
    return true;
}

/* True while letters go into the field. */
static bool find_typing(const Shell *shell) {
    return shell->page == PAGE_SEARCH && !shell->dialog.kind && !shell->who.open && !shell->quick.open && !shell->player.active && !shell->setup && !shell->web.open && !shell->games.open && !shell->cast.open &&
           !shell->listen.open && !shell->photo.open && !shell->saver;
}

/* An empty field, and the way back to where the viewer was. */
static void find_open(Shell *shell) {
    FindUi *find = &shell->find;
    if (shell->page != PAGE_SEARCH) {
        find->from_page = shell->page == PAGE_APP || (shell->page == PAGE_FILMS && shell->film.open) ? PAGE_HOME : shell->page;
        shell->film.open = 0;
    }
    shell->listen.open = false;
    photo_close(shell);
    find->text[0] = '\0';
    page_open(shell, PAGE_SEARCH, 1);
    find_changed(shell);
    shell->row = 1;
}

/* The page comes on the screen, also when a film that was found is closed. */
static void find_shown(Shell *shell) {
    if (!shell->find.past_known) find_past_load(&shell->find);
    shell->find.stale = true;
    apps_look(&shell->apps, false);
}

/* News from the other threads, or a new minute for the programmes. */
static bool find_tick(Shell *shell) {
    FindUi *find = &shell->find;
    if (shell->page != PAGE_SEARCH || shell->player.active) return false;
    if (find->text[0] && find->channel_count && find->minute != (int64_t)time(NULL) / 60) find->stale = true;
    if (!find->stale && !find->stale_films) return false;
    layout(shell);
    return true;
}

static bool find_enter(Shell *shell) {
    FindUi *find = &shell->find;
    const Row *row = &shell->rows[shell->row];
    int column = shell->columns[shell->row];
    if (row->kind == ROW_LETTERS) {
        BoardKey keys[FIND_KEYS];
        const BoardKey *key = &keys[SDL_min(column, find_keys(shell, shell->row - 1, keys) - 1)];
        if (key->kind == BOARD_LETTER) find_type(shell, key->label);
        else if (key->kind == BOARD_SPACE) find_type(shell, " ");
        else if (key->kind == BOARD_ERASE) return find_erase(shell);
        else {
            if (!find->text[0]) return false;
            find->text[0] = '\0';
            find_changed(shell);
        }
    } else if (row->kind == ROW_PAST) {
        SDL_strlcpy(find->text, find->past[column], FIND_TEXT);
        find_changed(shell);
        if (shell->row_count > FIND_FIRST) focus_move(shell, FIND_FIRST, 0);
    } else {
        find_past_note(shell);
        if (row->first == SHELF_FILMS) film_open(shell, find->films[column].index);
        else if (row->first == SHELF_CHANNELS) {
            /* Up and down then go through all channels, not only through what was found. */
            int channel = find->channels[column].index;
            channel = tv_find(shell, channel);
            if (channel >= 0) tv_play(shell, channel);
        } else if (row->first == SHELF_PLACES) {
            const FindPlace place = find->places[column];
            if (place.kind == FIND_SETTING) {
                shell->settings_tab = place.number;
                page_open(shell, PAGE_SETTINGS, 1);
            } else if (place.kind == FIND_ALBUM) album_open(shell, place.number);
            else if (place.tile.page != PAGE_APP && place.tile.id[0]) tile_settings(shell, place.tile.id);
            else launch_open(shell, &place.tile, NULL);
        } else {
            const Tile tile = find->elsewhere[column];
            const AppFacts *app = app_find(&shell->store.installed, tile.id);
            char query[FIND_TEXT];
            SDL_strlcpy(query, find->text, sizeof(query));
            app_run_open(shell, tile.id);
            if (app && app->abilities & APP_SCREEN && shell->web.open) {
                char url[sizeof(shell->web.url)];
                web_address(query, url, sizeof(url));
                web_go(shell, url);
            } else if (shell->page == PAGE_APP) app_search(shell, query);
        }
    }
    return true;
}

/* Keys of the page itself. Returns false for those that work as on other pages. */
static bool find_key(Shell *shell, SDL_Keycode key, bool *changed) {
    RowKind kind = shell->rows[shell->row].kind;
    int column = shell->columns[shell->row];
    if (key == SDLK_BACKSPACE) {
        *changed = find_erase(shell);
        return true;
    }
    if (key == SDLK_ESCAPE) {
        *changed = true;
        if (shell->row >= FIND_FIRST) focus_move(shell, 1, shell->columns[1]);
        else page_open(shell, shell->find.from_page, 1);
        return true;
    }
    if (kind != ROW_LETTERS) return false;
    BoardKey keys[FIND_KEYS];
    int row = shell->row, next = row + (key == SDLK_DOWN) - (key == SDLK_UP), count = find_keys(shell, row - 1, keys);
    if (next != row && next >= 1 && next < FIND_FIRST) {
        const float middle = keys[column].x + keys[column].width / 2;
        float best = 1e9f;
        count = find_keys(shell, next - 1, keys);
        for (int i = 0; i < count; ++i) {
            float away = fabsf(keys[i].x + keys[i].width / 2 - middle);
            if (away < best) best = away, column = i;
        }
        focus_move(shell, next, column);
        return *changed = true;
    }
    if ((key == SDLK_LEFT && column == 0) || (key == SDLK_RIGHT && column + 1 == count)) {
        focus_move(shell, row, column ? 0 : count - 1); /* Round, as on the keyboard. */
        return *changed = true;
    }
    return false;
}

static void draw_find_keys(Shell *shell, int r, float y) {
    BoardKey keys[FIND_KEYS];
    int count = find_keys(shell, r - 1, keys);
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < count; ++i) {
            const BoardKey *key = &keys[i];
            const float focus = focus_of(shell, r, i), left = roundf(key->x) + (i ? 3 : 0), right = roundf(key->x + key->width) - (i + 1 < count ? 3 : 0), middle = (left + right) / 2;
            if ((focus > 0.01f) != (pass == 1)) continue; /* The chosen key lies over its neighbours. */
            const bool letter = key->kind == BOARD_LETTER;
            const SDL_Color color = focus > 0.5f ? ink : letter ? theme.strong : theme.soft;
            panel(shell, left, y, (int)(right - left), FIND_KEY_H, 12, focus, letter ? 0.08f : 0.03f, 1);
            if (key->kind == BOARD_SPACE || key->kind == BOARD_ERASE)
                art_icon(&shell->art, key->kind == BOARD_SPACE ? ICON_SPACE : ICON_ERASE, middle - 13, y + FIND_KEY_H / 2.0f - 13, 26, color, 1);
            else text(shell, letter ? FONT_HEAD : FONT_BODY, letter ? key->label : T("Temizle"), middle, y + FIND_KEY_H / 2.0f, 0.5f, (int)(right - left) - 8, color, 1);
        }
}

static bool find_albums(const FindUi *find) {
    for (int i = 0; i < find->place_count; ++i) if (find->places[i].kind == FIND_ALBUM) return true;
    return false;
}

static void draw_found(Shell *shell, int r, float y) {
    FindUi *find = &shell->find;
    const Row *row = &shell->rows[r];
    char title[FIND_TEXT + 80];
    if (row->first == SHELF_ELSEWHERE) snprintf(title, sizeof(title), T("“%s” için başka yerde ara"), find->text);
    else snprintf(title, sizeof(title), "%s", row->first == SHELF_FILMS ? T("Film ve Diziler") : row->first == SHELF_CHANNELS ? T("Kanallar") : find_albums(find) ? T("Diğerleri") : T("Uygulamalar ve Ayarlar"));
    text(shell, FONT_HEAD, title, PAGE_X, y - 28, 0, PAGE_W, theme.strong, 1);
    float slide = shell->shelf_x[row->first].value;
    for (int order = 0; order <= row->count; ++order) {
        int i = order < row->count ? order : shell->columns[r];
        if (order < row->count && r == shell->row && i == shell->columns[r]) continue;
        if (order == row->count && r != shell->row) continue;
        float x = PAGE_X + (float)POSTER_STEP * i - slide, focus = focus_of(shell, r, i), grow = 0.045f * focus;
        if (x > UI_WIDTH + 30 || x + POSTER_W < -30) continue;
        if (row->first == SHELF_FILMS) film_poster(shell, find->films[i].index, -1, x, y, POSTER_W, POSTER_H, focus, 2);
        else if (row->first == SHELF_CHANNELS) {
            int channel = find->channels[i].index;
            const Channel *item = &shell->tv.list->channels[channel];
            const Programme *next, *programme = live_programme(shell->tv.guide, channel, (int64_t)time(NULL), &next);
            if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, POSTER_W, PLATE_H, 16, theme.glow, theme.glow, grow, focus);
            tv_logo(shell, item, x, y, POSTER_W, PLATE_H, grow);
            if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, POSTER_W, PLATE_H, 16, white, white, grow, focus);
            text(shell, FONT_SMALL, item->name, x + POSTER_W / 2.0f, y + PLATE_H + 20 + 5 * focus, 0.5f, POSTER_W - 4, focus > 0.5f ? theme.strong : theme.soft, 1);
            if (programme) text(shell, FONT_SMALL, shell->tv.guide->text + programme->title, x + POSTER_W / 2.0f, y + PLATE_H + 41 + 5 * focus, 0.5f, POSTER_W - 4, theme.muted, 1);
        } else {
            FindKind kind = row->first == SHELF_PLACES ? find->places[i].kind : FIND_TILE;
            draw_tile(shell, row->first == SHELF_PLACES ? &find->places[i].tile : &find->elsewhere[i], x + 6, y, focus, 1, true);
            if (kind != FIND_TILE) text(shell, FONT_SMALL, kind == FIND_OFFER ? T("Mağazada") : kind == FIND_ALBUM ? T("Fotoğraflar") : T("Ayarlar"), x + 6 + TILE_W / 2.0f, y + TILE_H + 46, 0.5f, TILE_W, kind == FIND_OFFER ? theme.amber : theme.muted, 1);
        }
    }
}

static void draw_find(Shell *shell) {
    FindUi *find = &shell->find;
    if (find->stale || find->stale_films) layout(shell);
    float top = -shell->scroll.value;
    /* The field */
    art_shape(&shell->art, SPRITE_PANEL, PAGE_X, 90 + top, PAGE_W, 60, 30, theme.glass_top, theme.glass_bottom, 0, 1);
    art_icon(&shell->art, ICON_SEARCH, PAGE_X + 22, 108 + top, 24, theme.soft, 1);
    float end = PAGE_X + 62;
    if (find->text[0]) end += text(shell, FONT_TITLE, find->text, PAGE_X + 62, 120 + top, 0, PAGE_W - 110, theme.strong, 1) + 4;
    else text(shell, FONT_HEAD, T("Film, dizi, kanal, uygulama ya da ayar ara"), PAGE_X + 72, 120 + top, 0, PAGE_W - 110, theme.muted, 1);
    fill(shell->renderer, (int)end, (int)(104 + top), 2, 32, theme.amber);
    for (int pass = 0; pass < 2; ++pass)
        for (int r = 1; r < shell->row_count; ++r) {
            const Row *row = &shell->rows[r];
            float y = (float)row->y + top;
            if ((r == shell->row) != (pass == 1) || y > UI_HEIGHT + 40 || y + row->height < 0) continue;
            if (row->kind == ROW_LETTERS) draw_find_keys(shell, r, y);
            else if (row->kind == ROW_FOUND) draw_found(shell, r, y);
            else if (row->kind == ROW_PAST) {
                text(shell, FONT_HEAD, T("Son aramaların"), PAGE_X, y - 24, 0, 0, theme.strong, 1);
                float x = PAGE_X;
                for (int i = 0; i < row->count; ++i) {
                    int width = (int)SDL_min(text_width(shell, FONT_BODY, find->past[i]), 176) + 44;
                    float focus = focus_of(shell, r, i);
                    panel(shell, x, y, width, 44, 22, focus, 0.03f, 1);
                    text(shell, FONT_BODY, find->past[i], x + 22, y + 22, 0, 176, focus > 0.5f ? ink : theme.strong, 1);
                    x += (float)width + 12;
                }
            }
        }
    if (find->text[0] && find_nothing(find)) {
        text(shell, FONT_HEAD, T("Cihazında bir şey bulunamadı"), PAGE_X, FIND_TOP + 14 + top, 0, 0, theme.strong, 1);
        text(shell, FONT_SMALL, T("Adın bir bölümünü yazmayı dene."), PAGE_X, FIND_TOP + 42 + top, 0, 0, theme.muted, 1);
    }
    if (!find->text[0] && phone_beside(shell)) draw_phone_beside(shell, PAGE_RIGHT - 241, 412);
}

#endif
