#ifndef FOS_PROFILE_UI_H
#define FOS_PROFILE_UI_H

/*
 * Who is watching: the page that asks, the PIN, the settings of the profiles and what children may see.
 * Included by main.c after the pages that it changes.
 */

#define WHO_SIZE 148
#define WHO_STEP 188
#define WHO_TOP 270
#define PIN_COLUMNS 3
#define PIN_ROWS 4

enum { PIN_ENTER, PIN_NEW, PIN_AGAIN };

/* Children */

static bool kids_known(const Shell *shell) {
    return !profile_child && profiles_children(&shell->who.all);
}

static bool kids_place(const Shell *shell, const Tile *tile) {
    char key[APP_ID + 1];
    if (tile->page == PAGE_FILMS || tile->page == PAGE_TV) return true;
    if (tile->page != PAGE_MUSIC && tile->page != PAGE_PHOTOS && tile->page != PAGE_APP) return false;
    tile_key(tile, key);
    return names_have(shell->who.places, key);
}

/* An app is only reached by its tile, which was asked about before. */
static bool kids_page(const Shell *shell, int page) {
    return page == PAGE_HOME || page == PAGE_SEARCH || page == PAGE_APP || kids_place(shell, &(Tile){.page = page});
}

static bool kids_film(const Shell *shell, uint64_t key) {
    return watched_find(&shell->who.films, key);
}

static bool kids_channel(const Shell *shell, uint64_t key) {
    return watched_find(&shell->who.channels, key);
}

static void kids_turn(Shell *shell, bool film, uint64_t key) {
    WatchedList *list = film ? &shell->who.films : &shell->who.channels;
    bool on = !watched_find(list, key);
    if (!keys_set(list, film ? "kids_films" : "kids_channels", key, on)) notice(shell, T("Ayar kaydedilemedi."));
    else notice(shell, on ? T("Çocuk profillerinde görünecek.") : T("Çocuk profillerinden kaldırıldı."));
    motion_start(shell);
}

/* The work under the focus on the wall of the library, or -1. */
static int kids_wall(const Shell *shell) {
    if (!kids_known(shell) || shell->page != PAGE_FILMS || shell->film.open || shell->row < 1 || shell->row >= shell->row_count) return -1;
    const Row *row = &shell->rows[shell->row];
    /* A set has a place of its own, but each of its films is allowed by itself. */
    return row->kind == ROW_POSTERS || row->kind == ROW_GRID ? SDL_max(shell->film.grid[row->first + shell->columns[shell->row]], -1) : -1;
}

static bool kids_wall_turn(Shell *shell) {
    int work = kids_wall(shell);
    if (work < 0) return false;
    kids_turn(shell, true, shell->film.data->works[work].key);
    return true;
}

/* Profiles */

static const char *profile_name(const Profile *profile) {
    return profile->name[0] ? profile->name : T("Ana Profil");
}

static const Profile *profile_now(const Shell *shell) {
    return &shell->who.all.list[SDL_max(profile_at(&shell->who.all, settings_profile), 0)];
}

/* What belongs to the profile, from its files. */
static void profile_read(Shell *shell) {
    resume_load(&shell->resume);
    watched_load(&shell->film.watched);
    tv_favorites_load(shell);
    shell->film.size = settings_number("subtitle_size", 1, 0, COUNT_OF(subtitle_sizes) - 1);
    shell->find.past_known = shell->store.ordered = false;
    shell->store.favorites_of[0] = '\0';
}

static void profile_use(Shell *shell, int at) {
    settings_profile = shell->who.all.list[at].id;
    profile_child = shell->who.all.list[at].child;
}

/* Before the first picture: who was here last, and the question when there are several. */
static void who_start(Shell *shell) {
    WhoUi *who = &shell->who;
    profiles_load(&who->all);
    keys_load(&who->films, "kids_films");
    keys_load(&who->channels, "kids_channels");
    settings_text("kids_places", who->places, sizeof(who->places));
    profile_use(shell, SDL_max(profile_at(&who->all, settings_number("profile", 0, 0, PROFILE_LIMIT - 1)), 0));
    if (who->all.count > 1) who_open(shell, true);
}

static void who_open(Shell *shell, bool must) {
    WhoUi *who = &shell->who;
    who->open = true;
    shell->quick.open = false;
    who->must = must && kids_known(shell);
    who->at = who->old = SDL_max(profile_at(&who->all, settings_profile), 0);
    who->opened = who->changed = SDL_GetTicks64();
    motion_start(shell);
}

static void who_close(Shell *shell) {
    shell->quick.open = false;
    shell->who.open = shell->who.must = false;
    shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

/* Leave everything that is open and go on as somebody else. */
static void profile_switch(Shell *shell, int at) {
    FilmUi *film = &shell->film;
    if (shell->who.all.list[at].id == settings_profile) {
        who_close(shell);
        return;
    }
    if (shell->store.moving[0]) tile_move_end(shell, true);
    if (shell->player.active) playback_stop(shell);
    listen_stop(shell);
    shell->listen.open = false;
    web_close(shell);
    games_close(shell);
    cast_close(shell);
    photo_close(shell);
    app_leave(shell);
    music_forget(&shell->music);
    profile_use(shell, at);
    if (!shell->self_test) settings_save_number("profile", settings_profile);
    profile_read(shell);
    /* No name or picture of the one before stays in sight. */
    film->open = film->expected = film->back_key = film->back_old = film->seek_key = film->lead_key = 0;
    shell->find.text[0] = shell->tv.search[0] = '\0';
    shell->store.left_row = 0;
    film_show(shell);
    shell->tv.side = false;
    tv_section(shell, shell->tv.favorite_count ? TV_SECTION_FAVORITES : TV_SECTION_ALL);
    tiles_collect(shell);
    shell->row = HOME_ROW;
    page_open(shell, PAGE_HOME, 1);
    who_close(shell);
}

/* The PIN */

static Dialog *pin_open(Shell *shell, int purpose, int profile) {
    Dialog *dialog = dialog_open(shell, DIALOG_PIN, SET_PIN, purpose == PIN_ENTER ? T("PIN'i gir") : purpose == PIN_NEW ? T("Yeni PIN belirle") : T("PIN'i bir daha gir"),
                                 purpose == PIN_ENTER ? profile_name(&shell->who.all.list[profile]) : T("4 rakam. Çocuk profilinden çıkarken sorulur."));
    dialog->number = purpose;
    dialog->subject = (uint64_t)profile;
    dialog->limit = PIN_LENGTH;
    dialog->row = dialog->column = 1;
    return dialog;
}

static void who_choose(Shell *shell, int at) {
    const Profile *profile = &shell->who.all.list[at];
    bool guarded = !profile->child && profiles_children(&shell->who.all) && (profile_child || shell->who.must);
    if (guarded && pin_rescue()) notice(shell, T("PIN kaldırıldı. Ayarlardan yenisini belirle."));
    if (guarded && pin_known()) pin_open(shell, PIN_ENTER, at);
    else profile_switch(shell, at);
}

static void profile_name_ask(Shell *shell, int number, const char *name) {
    Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_PROFILE_NAME, T("Profil Adı"), T("Seçim ekranında bu ad görünür"));
    dialog->number = number;
    dialog->minimum = 1;
    dialog->limit = 30;
    SDL_strlcpy(dialog->input, name, sizeof(dialog->input));
}

static void pin_done(Shell *shell) {
    Dialog *dialog = &shell->dialog;
    WhoUi *who = &shell->who;
    char typed[PIN_LENGTH + 1];
    int profile = (int)dialog->subject;
    SDL_strlcpy(typed, dialog->input, sizeof(typed));
    memset(dialog->input, 0, sizeof(dialog->input));
    if (dialog->number == PIN_ENTER) {
        if (SDL_GetTicks64() < who->wait_until) SDL_strlcpy(dialog->text, T("Çok fazla deneme oldu. 1 dakika bekle."), sizeof(dialog->text));
        else if (pin_matches(typed)) {
            who->wrong = 0;
            dialog_close(shell);
            profile_switch(shell, profile);
        } else if (++who->wrong % PIN_TRIES == 0) {
            who->wait_until = SDL_GetTicks64() + PIN_WAIT_MS;
            SDL_strlcpy(dialog->text, T("Çok fazla deneme oldu. 1 dakika bekle."), sizeof(dialog->text));
        } else SDL_strlcpy(dialog->text, T("PIN yanlış. Yeniden dene."), sizeof(dialog->text));
    } else if (dialog->number == PIN_NEW) {
        dialog = pin_open(shell, PIN_AGAIN, profile);
        SDL_strlcpy(dialog->values[0], typed, sizeof(dialog->values[0]));
    } else if (strcmp(typed, dialog->values[0]) != 0) {
        dialog = pin_open(shell, PIN_NEW, profile);
        SDL_strlcpy(dialog->text, T("İki PIN aynı değildi. Yeniden belirle."), sizeof(dialog->text));
    } else {
        bool saved = pin_save(typed);
        dialog_close(shell);
        notice(shell, saved ? T("PIN kaydedildi.") : T("Ayar kaydedilemedi."));
        if (saved && profile) profile_name_ask(shell, -2, ""); /* The first child was waiting for it. */
    }
    memset(typed, 0, sizeof(typed));
}

static void pin_type(Shell *shell, int digit) {
    Dialog *dialog = &shell->dialog;
    size_t length = strlen(dialog->input);
    if (length < PIN_LENGTH) dialog->input[length] = (char)('0' + digit), dialog->input[++length] = '\0';
    if (length == PIN_LENGTH) pin_done(shell);
}

static bool pin_key(Shell *shell, SDL_Keycode key) {
    Dialog *dialog = &shell->dialog;
    if (key >= SDLK_KP_1 && key <= SDLK_KP_0) key = key == SDLK_KP_0 ? SDLK_0 : SDLK_1 + (key - SDLK_KP_1);
    if (key >= SDLK_0 && key <= SDLK_9) pin_type(shell, (int)(key - SDLK_0));
    else if (key == SDLK_BACKSPACE && dialog->input[0]) dialog->input[strlen(dialog->input) - 1] = '\0';
    else if (key == SDLK_BACKSPACE) dialog_close(shell);
    else if (key == SDLK_LEFT && dialog->column > 0) --dialog->column;
    else if (key == SDLK_RIGHT && dialog->column + 1 < PIN_COLUMNS) ++dialog->column;
    else if (key == SDLK_UP && dialog->row > 0) --dialog->row;
    else if (key == SDLK_DOWN && dialog->row + 1 < PIN_ROWS) ++dialog->row;
    else if (!is_enter(key)) return false;
    else if (dialog->row + 1 < PIN_ROWS) pin_type(shell, dialog->row * PIN_COLUMNS + dialog->column + 1);
    else if (dialog->column == 1) pin_type(shell, 0);
    else if (dialog->column == 2) dialog_close(shell);
    else if (dialog->input[0]) dialog->input[strlen(dialog->input) - 1] = '\0';
    else return false;
    return true;
}

static void draw_pin(Shell *shell) {
    const Dialog *dialog = &shell->dialog;
    const int width = 460, height = 470;
    const float middle = UI_WIDTH / 2.0f, y = (UI_HEIGHT - (float)height) / 2;
    size_t length = strlen(dialog->input);
    art_shape(&shell->art, SPRITE_PANEL, middle - width / 2.0f, y, width, height, 28, theme.sheet_top, theme.sheet_bottom, 0, 1);
    text(shell, FONT_CLOCK, dialog->title, middle, y + 44, 0.5f, width - 50, theme.strong, 1);
    text(shell, FONT_SMALL, dialog->text, middle, y + 76, 0.5f, width - 40, theme.soft, 1);
    for (int i = 0; i < PIN_LENGTH; ++i) {
        SDL_Color color = (size_t)i < length ? theme.strong : theme.track;
        art_shape(&shell->art, SPRITE_PANEL, middle - 63 + 36.0f * (float)i, y + 108, 18, 18, 9, color, color, 0, 1);
    }
    for (int row = 0; row < PIN_ROWS; ++row)
        for (int column = 0; column < PIN_COLUMNS; ++column) {
            float x = middle - 176 + 120.0f * (float)column, top = y + 158 + 72.0f * (float)row;
            bool current = dialog->row == row && dialog->column == column, word = row + 1 == PIN_ROWS && column != 1;
            char label[24];
            if (word) snprintf(label, sizeof(label), "%s", column ? T("Vazgeç") : T("Sil"));
            else snprintf(label, sizeof(label), "%d", row + 1 == PIN_ROWS ? 0 : row * PIN_COLUMNS + column + 1);
            panel(shell, x, top, 112, 62, 18, current ? 1 : 0, 0.03f, 1);
            text(shell, word ? FONT_BODY : FONT_LABEL, label, x + 56, top + 31, 0.5f, 104, current ? ink : theme.strong, 1);
        }
}

/* Drawing */

/* The first letter of a name, as a large one. */
static void profile_letter(const char *name, char letter[8]) {
    static const char *const large[][2] = {{"ç", "Ç"}, {"ğ", "Ğ"}, {"ı", "I"}, {"ö", "Ö"}, {"ş", "Ş"}, {"ü", "Ü"}, {"ä", "Ä"}, {"é", "É"}, {"ñ", "Ñ"}};
    int length = 1;
    while (((unsigned char)name[length] & 0xc0) == 0x80 && length < 4) ++length;
    snprintf(letter, 8, "%.*s", length, name);
    if (length == 1) {
        if (letter[0] == 'i' && SDL_AtomicGet(&language_now) == LANGUAGE_TR) strcpy(letter, "İ");
        else letter[0] = (char)toupper((unsigned char)letter[0]);
    }
    for (int i = 0; i < COUNT_OF(large); ++i) if (strcmp(letter, large[i][0]) == 0) strcpy(letter, large[i][1]);
}

static void draw_avatar(Shell *shell, const Profile *profile, float x, float y, int size, float grow, float alpha) {
    static const SDL_Color colors[PROFILE_LIMIT][2] = {
        {{255, 168, 76, 255}, {238, 104, 40, 255}}, {{88, 160, 255, 255}, {38, 96, 232, 255}}, {{92, 210, 140, 255}, {28, 150, 92, 255}},
        {{188, 132, 255, 255}, {118, 70, 228, 255}}, {{255, 122, 150, 255}, {226, 50, 96, 255}}, {{70, 208, 214, 255}, {20, 146, 168, 255}},
    };
    const SDL_Color *color = colors[profile->id % PROFILE_LIMIT];
    float middle = x + size / 2.0f;
    char letter[8];
    art_shape(&shell->art, SPRITE_PANEL, x, y, size, size, size / 2, color[0], color[1], grow, alpha);
    if (profile->child) {
        int mark = size * 6 / 10;
        art_icon(&shell->art, ICON_KIDS, middle - mark / 2.0f, y + (size - mark) / 2.0f, mark, white, alpha);
        return;
    }
    profile_letter(profile_name(profile), letter);
    text(shell, size > 100 ? FONT_HERO : size > 40 ? FONT_LABEL : FONT_SMALL, letter, middle, y + size / 2.0f, 0.5f, 0, white, alpha);
}

static void draw_who(Shell *shell) {
    WhoUi *who = &shell->who;
    /* A film below does not leave time for motion. */
    bool still = shell->lite || shell->self_test || shell->player.active;
    float ease = still ? 1 : art_ease(who->changed, 170.0f), shown = still ? 1 : art_ease(who->opened, 260.0f);
    if (ease < 1 || shown < 1) shell->animating = true;
    float left = (UI_WIDTH - (float)(WHO_STEP * (who->all.count - 1) + WHO_SIZE)) / 2;
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, (SDL_Color){0, 0, 0, 255});
    art_quiet(&shell->art, 0, 0, 1);
    draw_brand(shell, PAGE_X, 41, 32, shown);
    text(shell, FONT_HERO, T("Kim izliyor?"), UI_WIDTH / 2.0f, 166, 0.5f, 0, theme.strong, shown);
    for (int i = 0; i < who->all.count; ++i) {
        const Profile *profile = &who->all.list[i];
        float focus = i == who->at ? who->old == i ? 1 : ease : i == who->old ? 1 - ease : 0;
        float x = left + (float)(WHO_STEP * i), y = WHO_TOP + 14 * (1 - shown), grow = 0.09f * focus, middle = x + WHO_SIZE / 2.0f;
        if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, WHO_SIZE, WHO_SIZE, WHO_SIZE / 2, theme.glow, theme.glow, grow, focus * shown);
        draw_avatar(shell, profile, x, y, WHO_SIZE, grow, shown * (0.72f + 0.28f * focus));
        if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, WHO_SIZE, WHO_SIZE, WHO_SIZE / 2, white, white, grow, focus * shown);
        text(shell, FONT_HEAD, profile_name(profile), middle, y + WHO_SIZE + 36, 0.5f, WHO_STEP - 14, focus > 0.5f ? theme.strong : theme.soft, shown);
        if (profile->child) text(shell, FONT_SMALL, T("Çocuk"), middle, y + WHO_SIZE + 62, 0.5f, 0, theme.muted, shown);
    }
    if (!who->must) text(shell, FONT_SMALL, T("Enter  Seç     Esc  Geri"), UI_WIDTH / 2.0f, 664, 0.5f, 0, theme.muted, shown);
}

static bool who_key(Shell *shell, SDL_Keycode key) {
    WhoUi *who = &shell->who;
    if (is_enter(key)) {
        who_choose(shell, who->at);
        return true;
    }
    if ((key == SDLK_ESCAPE || key == SDLK_BACKSPACE) && !who->must) {
        who_close(shell);
        return true;
    }
    int next = who->at + (key == SDLK_LEFT ? -1 : key == SDLK_RIGHT ? 1 : 0);
    if (next == who->at || next < 0 || next >= who->all.count) return false;
    who->old = who->at;
    who->at = next;
    who->changed = SDL_GetTicks64();
    motion_start(shell);
    return true;
}

/* The device was left alone with the profile of an adult, so it asks again. What is cast from a phone goes on. */
static bool who_due(Shell *shell) {
    WhoUi *who = &shell->who;
    if (shell->saver) {
        who->locked = who->locked || (kids_known(shell) && pin_known());
        return false;
    }
    if (!who->locked || shell->cast.open) return false;
    who->locked = false;
    if (!kids_known(shell)) return false;
    if (shell->dialog.kind) dialog_close(shell);
    who_open(shell, true);
    return true;
}

/* Settings */

/* The pages and apps that a parent can allow, in one order. */
static int kids_places(const Shell *shell, Tile *tiles) {
    static const Tile own[] = {{"", "Fotoğraflar", ICON_PHOTO, {0}, {0}, PAGE_PHOTOS, 0}, {"", "Müzik", ICON_NOTE, {0}, {0}, PAGE_MUSIC, 0}};
    int count = 0;
    for (int i = 0; i < COUNT_OF(own); ++i) tiles[count++] = own[i];
    for (int i = 0; i < shell->store.installed.count; ++i) {
        const AppFacts *app = &shell->store.installed.items[i];
        if (!(app->abilities & (APP_BROWSE | APP_SCREEN | APP_CAST | APP_GAMES)) || !app_enabled(app->id)) continue;
        Tile *tile = &tiles[count++];
        *tile = (Tile){.icon = app->icon, .page = PAGE_APP};
        SDL_strlcpy(tile->id, app->id, sizeof(tile->id));
        SDL_strlcpy(tile->name, app->name, sizeof(tile->name));
    }
    return count;
}

static void build_profiles(Shell *shell) {
    WhoUi *who = &shell->who;
    char value[64];
    item_add(shell, ITEM_SECTION, 0, 0, T("Profiller"), NULL);
    for (int i = 0; i < who->all.count; ++i) {
        const Profile *profile = &who->all.list[i];
        Item *item = item_add(shell, ITEM_ACTION, SET_PROFILE, profile->child ? ICON_KIDS : ICON_PERSON, profile_name(profile),
                              profile->id == settings_profile ? T("Şu an izleyen") : profile->child ? T("Çocuk") : NULL);
        item->index = i;
        item->key = (uint64_t)profile->id + 1;
    }
    if (who->all.count < PROFILE_LIMIT) item_add(shell, ITEM_ACTION, SET_PROFILE_ADD, ICON_PERSON, T("Profil Ekle"), NULL);
    item_add(shell, ITEM_NOTE, 0, 0, T("Kalınan yerler, favoriler ve ana ekranın sırası her profilde ayrıdır."), NULL);
    if (!profiles_children(&who->all)) return;
    item_add(shell, ITEM_SECTION, 0, 0, T("Çocuk Kilidi"), NULL);
    item_add(shell, ITEM_ACTION, SET_PIN, ICON_LOCK, pin_known() ? T("PIN'i Değiştir") : T("PIN Belirle"), NULL);
    snprintf(value, sizeof(value), "%d", who->films.count);
    item_add(shell, ITEM_INFO, 0, ICON_FILM, T("İzin Verilen Film ve Diziler"), value);
    snprintf(value, sizeof(value), "%d", who->channels.count);
    item_add(shell, ITEM_INFO, 0, ICON_TV, T("İzin Verilen Kanallar"), value);
    item_add(shell, ITEM_NOTE, 0, 0, T("Kitaplıkta filmin üstünde Tamam'a uzun bas. Canlı TV'de kanalın üstünde sağ tuşa bas."), NULL);
    item_add(shell, ITEM_SECTION, 0, 0, T("Çocukların Açabildikleri"), NULL);
    static Tile tiles[TILE_LIMIT];
    int count = kids_places(shell, tiles);
    for (int i = 0; i < count; ++i) {
        Item *item = item_add(shell, ITEM_TOGGLE, SET_KIDS_PLACE, tiles[i].icon, tiles[i].id[0] ? tiles[i].name : T(tiles[i].name), NULL);
        item->index = i;
        item->on = kids_place(shell, &tiles[i]);
    }
    item_add(shell, ITEM_NOTE, 0, 0, T("Uygulamaların içi süzülmez. Tarayıcıya izin verirsen bütün internet açılır."), NULL);
}

static void profile_activate(Shell *shell, const Item *item) {
    Dialog *dialog;
    if (item->id == SET_PROFILE) {
        const Profile *profile = &shell->who.all.list[item->index];
        dialog = dialog_open(shell, DIALOG_LIST, SET_PROFILE, profile_name(profile), profile->child ? T("Çocuk") : "");
        dialog->number = item->index;
        if (profile->id != settings_profile) dialog_option(dialog, T("Bu Profile Geç"));
        dialog_option(dialog, T("Adını Değiştir"));
        if (profile->id && profile->id != settings_profile) dialog_option(dialog, T("Profili Sil"));
        dialog_option(dialog, T("Vazgeç"));
    } else if (item->id == SET_PROFILE_ADD) {
        dialog = dialog_open(shell, DIALOG_LIST, SET_PROFILE_ADD, T("Profil Ekle"), T("Çocuk profilinde yalnızca izin verdiklerin görünür"));
        dialog_option(dialog, T("Yetişkin"));
        dialog_option(dialog, T("Çocuk"));
        dialog_option(dialog, T("Vazgeç"));
    } else if (item->id == SET_PIN) pin_open(shell, PIN_NEW, 0);
    else if (item->id == SET_KIDS_PLACE) {
        static Tile tiles[TILE_LIMIT];
        char key[APP_ID + 1];
        if (item->index >= kids_places(shell, tiles)) return;
        tile_key(&tiles[item->index], key);
        names_turn(shell->who.places, sizeof(shell->who.places), key);
        if (!settings_save_text("kids_places", shell->who.places)) notice(shell, T("Ayar kaydedilemedi."));
    }
}

static void profile_accept(Shell *shell, const Dialog *done) {
    const char *name = done->options[done->selected];
    if (done->id == SET_PROFILE_ADD) {
        if (done->selected == 0) profile_name_ask(shell, -1, "");
        else if (done->selected == 1 && !pin_known()) pin_open(shell, PIN_NEW, 1);
        else if (done->selected == 1) profile_name_ask(shell, -2, "");
        return;
    }
    if (done->number >= shell->who.all.count) return;
    if (done->id == SET_PROFILE_REMOVE) {
        if (done->selected != 1) return;
        history_lock(&shell->history);
        bool gone = profile_remove(&shell->who.all, done->number);
        history_unlock(&shell->history);
        notice(shell, gone ? T("Profil silindi.") : T("Ayar kaydedilemedi."));
        layout(shell);
    } else if (strcmp(name, T("Bu Profile Geç")) == 0) profile_switch(shell, done->number);
    else if (strcmp(name, T("Adını Değiştir")) == 0) profile_name_ask(shell, done->number, profile_name(&shell->who.all.list[done->number]));
    else if (strcmp(name, T("Profili Sil")) == 0) {
        char title[128];
        snprintf(title, sizeof(title), T("%.60s silinsin mi?"), profile_name(&shell->who.all.list[done->number]));
        dialog_confirm(shell, SET_PROFILE_REMOVE, title, T("Kaldığı yerler ve favorileri de silinir. Geri alınamaz."), T("Profili Sil"));
        shell->dialog.number = done->number;
    }
}

static void profile_typed(Shell *shell, int number, const char *value) {
    ProfileList *all = &shell->who.all;
    char name[PROFILE_NAME];
    while (*value == ' ') ++value;
    if (!*value) return;
    SDL_utf8strlcpy(name, value, sizeof(name));
    bool ok;
    if (number >= 0) {
        if (number >= all->count) return;
        SDL_utf8strlcpy(all->list[number].name, name, sizeof(all->list[number].name));
        ok = profiles_save(all);
    } else ok = profile_add(all, name, number == -2) >= 0;
    notice(shell, !ok ? T("Ayar kaydedilemedi.") : number >= 0 ? T("Ad değiştirildi.") : number == -2 ? T("Profil eklendi. Şimdi izin vereceğin filmleri seç.") : T("Profil eklendi."));
    layout(shell); /* The bar at the top has one more. */
}

#endif
