#ifndef FOS_LISTEN_H
#define FOS_LISTEN_H

/*
 * Radio and music. The sound goes on while the viewer looks around in the menus, and ends when a film
 * or a channel starts. Up and down change the station or the track. Included by main.c.
 */

#define LISTEN_PLATE_W 320
#define LISTEN_PLATE_H 180

typedef enum { LISTEN_PREVIOUS, LISTEN_TOGGLE, LISTEN_NEXT, LISTEN_FAVORITE, LISTEN_ADD, LISTEN_REPEAT, LISTEN_LYRICS, LISTEN_BUTTONS } ListenButton;

static bool playback_silent(Shell *shell);
static bool listen_music(const Shell *shell);
static void music_player_key(Shell *shell, int button);
static bool app_favorite(const Shell *shell, const char *app, const AppEntry *entry);
static void app_favorite_toggle(Shell *shell, const char *app, const AppEntry *entry);

static bool listening(const Shell *shell) {
    return shell->listen.player.active;
}

static void entries_free(EntryList *list) {
    free(list->text);
    free(list->entries);
    memset(list, 0, sizeof(*list));
}

/* Copy entries with their texts, so that the page they came from may go. */
static bool entries_copy(EntryList *target, const AppEntry *entries, int count) {
    size_t size = 1, used = 0;
    EntryList copy = {.count = count};
    for (int i = 0; i < count; ++i) {
        const char *texts[] = {entries[i].title, entries[i].detail, entries[i].picture, entries[i].path, entries[i].url};
        for (int j = 0; j < 5; ++j) size += strlen(texts[j]) + 1;
    }
    copy.text = malloc(size);
    copy.entries = calloc((size_t)count + 1, sizeof(AppEntry));
    if (!copy.text || !copy.entries) {
        entries_free(&copy);
        return false;
    }
    for (int i = 0; i < count; ++i) {
        const char *texts[] = {entries[i].title, entries[i].detail, entries[i].picture, entries[i].path, entries[i].url};
        const char **places[] = {&copy.entries[i].title, &copy.entries[i].detail, &copy.entries[i].picture, &copy.entries[i].path, &copy.entries[i].url};
        copy.entries[i].folder = entries[i].folder;
        for (int j = 0; j < 5; ++j) {
            strcpy(copy.text + used, texts[j]);
            *places[j] = copy.text + used;
            used += strlen(texts[j]) + 1;
        }
    }
    entries_free(target);
    *target = copy;
    return true;
}

static void listen_stop(Shell *shell) {
    ListenUi *listen = &shell->listen;
    if (!listen->player.active) return;
    player_stop(&listen->player);
    listen->open = false;
    listen->retry_at = 0;
    if (!shell->player.active) sounds_hold(&shell->sounds, false);
    layout(shell);
    if (shell->row == 0) shell->columns[0] = tab_of(shell->page);
}

static void listen_play(Shell *shell, int index) {
    ListenUi *listen = &shell->listen;
    if (!listen->list.count) return;
    listen->at = (index % listen->list.count + listen->list.count) % listen->list.count;
    const AppEntry *entry = &listen->list.entries[listen->at];
    bool silent = playback_silent(shell);
    snprintf(player_stream_agent, sizeof(player_stream_agent), "%s", LIVE_AGENT);
    player_stream_bitrate = 0;
    player_sound_only = true;
    player_start(&listen->player, entry->url, entry->title, silent, UI_WIDTH, UI_HEIGHT, -1, -1);
    player_sound_only = false;
    listen->player.active = true;
    player_set_volume(&listen->player, shell->volume, shell->muted);
    listen->retry_at = 0;
    listen->steady = false;
    listen->moment = 0;
    listen->moved_at = SDL_GetTicks64();
}

static void listen_open(Shell *shell) {
    shell->listen.open = true;
    shell->listen.button = LISTEN_TOGGLE;
    shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

/* The sound goes on behind another page. */
static void listen_leave(Shell *shell) {
    shell->listen.open = false;
}

/* Play one of the entries. The others follow. `app` is empty for files. */
static void listen_start(Shell *shell, const char *app, const AppEntry *entries, int count, int index) {
    ListenUi *listen = &shell->listen;
    bool same = listening(shell) && !listen->player.failed && strcmp(listen->app, app) == 0 && listen->list.count &&
                strcmp(listen->list.entries[listen->at].url, entries[index].url) == 0;
    if (!entries_copy(&listen->list, entries, count)) return;
    snprintf(listen->app, sizeof(listen->app), "%s", app);
    listen->attempts = 0;
    if (same) listen->at = index;
    else listen_play(shell, index);
    listen_open(shell);
    layout(shell);
}

static void listen_step(Shell *shell, int step) {
    shell->listen.attempts = 0;
    if (shell->listen.list.count > 1) listen_play(shell, shell->listen.at + step);
}

/* Follow the stream. Returns true if anything on the screen changed. */
static bool listen_tick(Shell *shell) {
    ListenUi *listen = &shell->listen;
    Player *player = &listen->player;
    if (!player->active) return false;
    Uint64 now = SDL_GetTicks64();
    bool changed = player_poll(player, shell->renderer), files = !listen->app[0];
    if (player->position != listen->moment) {
        listen->moment = player->position;
        listen->moved_at = now;
        if (!listen->steady && player->position > 0) listen->steady = changed = true;
        if (player->position > 20) listen->attempts = 0;
    }
    if (listen->retry_at) {
        if (now < listen->retry_at) return changed;
        listen_play(shell, listen->at);
        return true;
    }
    if (files && player->finished) {
        /* The album ends after its last track, or starts again. What gave no sound is not tried for ever. */
        int repeat = listen_music(shell) && listen->steady ? shell->options.repeat : REPEAT_OFF;
        if (repeat == REPEAT_ONE) listen_play(shell, listen->at);
        else if (repeat == REPEAT_ALL && listen->at + 1 == listen->list.count) listen_play(shell, 0);
        else if (listen->at + 1 < listen->list.count) listen_play(shell, listen->at + 1);
        else listen_stop(shell);
        return true;
    }
    if (files && lyrics_tick(shell)) changed = true;
    if (files) {
        /* Once for each new position. */
        bool ticked = player->ticked && (listen->open || shell->page == PAGE_MUSIC);
        player->ticked = false;
        return changed || ticked;
    }
    bool stuck = !player->paused && now - listen->moved_at > (listen->steady ? 15000 : 25000);
    if ((player->failed || player->finished || stuck) && !player->paused) {
        if (listen->attempts >= 3) {
            if (!player->failed) {
                player->failed = true;
                changed = true;
            }
            return changed;
        }
        listen->retry_at = now + 1500u * (Uint64)++listen->attempts;
        return true;
    }
    return changed;
}

static void listen_toggle(Shell *shell) {
    ListenUi *listen = &shell->listen;
    Player *player = &listen->player;
    /* A station is live: it starts anew instead of going on where it was. */
    if (listen->app[0] && (player->paused || player->failed)) {
        listen->attempts = 0;
        listen_play(shell, listen->at);
    } else player_toggle(player);
}

static bool listen_key(Shell *shell, SDL_Keycode key) {
    ListenUi *listen = &shell->listen;
    const bool music = listen_music(shell);
    const int buttons = music ? LISTEN_BUTTONS : listen->app[0] ? 4 : 3;
    if (listen->button >= buttons) listen->button = LISTEN_TOGGLE;
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        listen->open = false;
        if (listen->player.paused || listen->player.failed) listen_stop(shell);
        shell->page_changed = SDL_GetTicks64();
        motion_start(shell);
        return true;
    }
    if (key == SDLK_AUDIOSTOP) {
        listen_stop(shell);
        return true;
    }
    if (key == SDLK_LEFT || key == SDLK_RIGHT) {
        int next = listen->button + (key == SDLK_LEFT ? -1 : 1);
        if (next < 0 || next >= buttons) return false;
        listen->button = next;
        return true;
    }
    if (key == SDLK_UP || key == SDLK_AUDIOPREV) listen_step(shell, -1);
    else if (key == SDLK_DOWN || key == SDLK_AUDIONEXT) listen_step(shell, 1);
    else if (key == SDLK_AUDIOPLAY || key == SDLK_PAUSE) listen_toggle(shell);
    else if (key == SDLK_AUDIOREWIND || key == SDLK_AUDIOFASTFORWARD) return !listen->app[0] && player_seek(&listen->player, key == SDLK_AUDIOREWIND ? -10 : 10);
    else if (music && (key == SDLK_MENU || (is_enter(key) && listen->button >= LISTEN_FAVORITE))) music_player_key(shell, key == SDLK_MENU ? LISTEN_BUTTONS : listen->button);
    else if (key == SDLK_MENU && buttons == 4) app_favorite_toggle(shell, listen->app, &listen->list.entries[listen->at]);
    else if (!is_enter(key)) return false;
    else switch (listen->button) {
        case LISTEN_PREVIOUS: listen_step(shell, -1); break;
        case LISTEN_NEXT: listen_step(shell, 1); break;
        case LISTEN_FAVORITE: app_favorite_toggle(shell, listen->app, &listen->list.entries[listen->at]); break;
        default: listen_toggle(shell); break;
    }
    return true;
}

/* The song when the stream names it. Stations like to repeat their own name there. */
static void listen_song(const Shell *shell, char *value, size_t size) {
    const Player *player = &shell->listen.player;
    const char *title = shell->listen.list.count ? shell->listen.list.entries[shell->listen.at].title : "";
    value[0] = '\0';
    if (listen_music(shell)) return;
    if (!player->song[0] || strcmp(player->song, title) == 0 || strcmp(player->song, "-") == 0) {
        if (player->artist[0] && !shell->listen.app[0]) snprintf(value, size, "%s", player->artist);
    } else if (player->artist[0] && strcmp(player->artist, title) != 0) snprintf(value, size, "%s  ·  %s", player->artist, player->song);
    else snprintf(value, size, "%s", player->song);
}

/* A track with names of its own, not just a file. */
static bool listen_music(const Shell *shell) {
    const ListenUi *listen = &shell->listen;
    return listening(shell) && !listen->app[0] && listen->list.count && listen->list.entries[listen->at].detail[0];
}

static void draw_listen(Shell *shell) {
    ListenUi *listen = &shell->listen;
    Player *player = &listen->player;
    const AppEntry *entry = &listen->list.entries[listen->at];
    const float middle = UI_WIDTH / 2.0f;
    if (listen_music(shell)) {
        draw_music_player(shell);
        if (shell->page_ease < 1) art_quiet(&shell->art, 0, quiet_dim(shell), 1 - shell->page_ease);
        return;
    }
    art_quiet(&shell->art, 0, quiet_dim(shell), 1);
    float x = middle - LISTEN_PLATE_W / 2.0f, y = 116;
    if (listen->app[0]) {
        Channel station = {.name = entry->title, .group = entry->title, .logo = entry->picture};
        tv_logo(shell, &station, x, y, LISTEN_PLATE_W, LISTEN_PLATE_H, 0);
    } else {
        art_shape(&shell->art, SPRITE_PANEL, x, y, LISTEN_PLATE_W, LISTEN_PLATE_H, 20, (SDL_Color){255, 96, 122, 255}, (SDL_Color){242, 40, 80, 255}, 0, 1);
        art_glyph_icon(&shell->art, ICON_NOTE, middle, y + LISTEN_PLATE_H / 2.0f, 96, 0, white, 1);
    }
    const char *title = !listen->app[0] && player->song[0] ? player->song : entry->title;
    text(shell, text_width(shell, FONT_TITLE, title) > 1000 ? FONT_CLOCK : FONT_TITLE, title, middle, 346, 0.5f, 1000, theme.strong, 1);
    char song[360];
    listen_song(shell, song, sizeof(song));
    if (!listen->app[0]) snprintf(song, sizeof(song), "%s", player->artist);
    text(shell, FONT_BODY, song[0] ? song : entry->detail, middle, 392, 0.5f, 1000, song[0] ? theme.amber : theme.soft, 1);
    const char *state = player->failed ? listen->app[0] ? T("Bu yayına şu anda ulaşılamıyor.") : T("Bu dosya çalınamadı.") : listen->retry_at ? T("Yeniden bağlanılıyor…") :
                        player->paused ? T("Duraklatıldı") : !listen->steady || player->buffering ? T("Bağlanıyor…") : "";
    if (listen->app[0]) text(shell, FONT_SMALL, state[0] ? state : T("CANLI YAYIN"), middle, 430, 0.5f, 0, state[0] ? theme.soft : theme.muted, 1);
    else {
        char from[24], to[24];
        double ratio = player->duration > 0 ? player->position / player->duration : 0;
        format_time(player->position, from, sizeof(from));
        format_time(player->duration, to, sizeof(to));
        progress(shell, middle - 260, 436, 520, ratio, theme.strong);
        text(shell, FONT_SMALL, from, middle - 276, 437, 1, 0, theme.muted, 1);
        text(shell, FONT_SMALL, player->failed ? state : to, middle + 276, 437, 0, 0, theme.muted, 1);
    }
    int buttons = listen->app[0] ? 4 : 3;
    x = middle - (float)(buttons * 72 + (buttons - 1) * 18) / 2;
    for (int i = 0; i < buttons; ++i, x += 90) {
        bool current = i == listen->button, star = i == LISTEN_FAVORITE && app_favorite(shell, listen->app, entry);
        Icon icon = i == LISTEN_PREVIOUS ? ICON_PREVIOUS : i == LISTEN_NEXT ? ICON_NEXT : i == LISTEN_FAVORITE ? ICON_STAR :
                    player->paused || player->failed ? ICON_PLAY : ICON_PAUSE;
        panel(shell, x, 488, 72, 72, 36, current ? 1 : 0, 0.04f, 1);
        art_icon(&shell->art, icon, x + 22, 510, 28, star ? current ? (SDL_Color){196, 104, 24, 255} : theme.amber : current ? ink : theme.strong, 1);
    }
    const char *names[] = {T("Önceki"), player->paused || player->failed ? T("Çal") : T("Duraklat"), T("Sonraki"),
                           buttons == 4 && app_favorite(shell, listen->app, entry) ? T("Favorilerden Çıkar") : T("Favorilere Ekle")};
    text(shell, FONT_SMALL, names[listen->button], middle, 586, 0.5f, 0, theme.soft, 1);
    text(shell, FONT_SMALL, T("Geri tuşuna basınca menüde çalmaya devam eder."), middle, 664, 0.5f, 0, theme.muted, 1);
    if (shell->page_ease < 1) art_quiet(&shell->art, 0, quiet_dim(shell), 1 - shell->page_ease);
}

#endif
