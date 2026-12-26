#ifndef FOS_FAR_UI_H
#define FOS_FAR_UI_H

/* The page of the computers in the game center, and a game that runs on one of them. Included by main.c, see far.h. */

#define FAR_STEP_X 199
#define FAR_TOP 170

static void far_order(Shell *shell, const char *word, const char *value) {
    screen_do(&shell->games.far.screen, word, value);
}

static void far_start(Shell *shell) {
    FarUi *far = &shell->games.far;
    if (far->started || shell->self_test || profile_child || far->failures > 3) return;
    bool plain = true;
#ifdef FOS_HAVE_GSTREAMER
    plain = !gpu_video.ready;
#endif
    const char *device = shell->remote.enabled ? "" : player_audio_device[0] ? player_audio_device : getenv("FOS_ALSA_DEVICE");
    far->started_at = SDL_GetTicks64();
    if (!screen_start(&far->screen, shell->games.app, UI_WIDTH, UI_HEIGHT, 100, plain, device, &shell->sounds, shell->muted ? 0 : shell->volume)) {
        far->failures = 9;
        return;
    }
    far->started = true;
    far->live = false;
    far_order(shell, "devices", plain ? "1" : "0");
    if (!far->art.thread) far_art_start(&far->art, shell->games.app);
}

/* Ends the program. What it has told stays on the page. */
static void far_stop(Shell *shell) {
    FarUi *far = &shell->games.far;
    pads_connect(&shell->controllers, 0);
    if (far->state != FAR_IDLE) SDL_AtomicSet(&shell->controllers.playing, 0);
    if (far->started) screen_stop(&far->screen);
    far->started = far->loading = false;
    far->state = FAR_IDLE;
    far->pairing[0] = far->listed[0] = far->quitting[0] = '\0';
    far->next = 0;
}

static void far_close(Shell *shell) {
    FarUi *far = &shell->games.far;
    int id = shell->dialog.kind ? shell->dialog.id : 0;
    far_stop(shell);
    far_art_stop(&far->art);
    if (id >= SET_FAR_ADD && id <= SET_FAR_TEXT) dialog_close(shell);
}

static FarHost *far_host(FarUi *far, const char *key) {
    for (int i = 0; i < far->host_count; ++i) if (strcmp(far->hosts[i].key, key) == 0) return &far->hosts[i];
    return NULL;
}

/* The computers on the first page: those that this TV may use. */
static int far_paired(const FarUi *far, int index) {
    int count = 0;
    for (int i = 0; i < far->host_count && count < FAR_TILES; ++i) if (far->hosts[i].paired && count++ == index) return i;
    return index < 0 ? count : -1;
}

static void far_choose(Shell *shell, const char *key) {
    FarUi *far = &shell->games.far;
    SDL_strlcpy(far->chosen, key, sizeof(far->chosen));
    far->row = far->column = far->scroll = 0;
}

static void far_open(Shell *shell, const char *key) {
    FarUi *far = &shell->games.far;
    far->failures = 0;
    far_start(shell);
    far->open = true;
    far_choose(shell, key ? key : far->host_count ? far->hosts[0].key : "");
}

static const FarGame *far_focus(const FarUi *far) {
    int index = (far->row - 1) * GAME_COLUMNS + far->column;
    return far->row > 0 && strcmp(far->listed, far->chosen) == 0 && index < far->count ? &far->games[index] : NULL;
}

/* A stream */

static void far_play(Shell *shell, const char *key, int id, const char *title) {
    FarUi *far = &shell->games.far;
    char value[40], name[32];
    if (!far->started || far->state != FAR_IDLE) return;
    listen_stop(shell);
    SDL_strlcpy(far->key, key, sizeof(far->key));
    SDL_strlcpy(far->title, title, sizeof(far->title));
    far->id = id;
    far->state = FAR_BEGINS;
    far->leaving = far->poor = false;
    far->live = false;
    far->next = far->stage = 0;
    far->pads_version = -1;
    far->aspect = 16.0 / 9;
    far->begun_at = SDL_GetTicks64();
    memset(shell->games.key_until, 0, sizeof(shell->games.key_until));
    far->remote = 0;
    snprintf(name, sizeof(name), "far_%s", key);
    far->way = settings_number(name, 0, 0, 2);
    far_order(shell, "pause", "0");
    far_order(shell, "remote", "0");
    far_order(shell, "hands", far->way == 1 ? "1" : far->way == 2 ? "2" : "0");
    snprintf(value, sizeof(value), "%s %d", key, id);
    far_order(shell, "play", value);
    shell->last_input = SDL_GetTicks64();
}

/* Back to the page. The words of the program come later. */
static void far_leave(Shell *shell) {
    FarUi *far = &shell->games.far;
    if (far->state == FAR_IDLE) return;
    far->leaving = true;
    pads_connect(&shell->controllers, 0);
    far_order(shell, "end", NULL);
}

static void far_ended(Shell *shell, const char *why) {
    static const struct { const char *why, *text; } words[] = {
        {"off", "Bilgisayara ulaşılamadı. Açık olduğundan emin ol."},
        {"unknown", "Bilgisayar bu TV'yi artık tanımıyor. Yeniden eşleştir."},
        {"launch", "Bilgisayar oyunu başlatamadı."},
        {"connect", "Bağlantı kurulamadı. Bilgisayarın güvenlik duvarı Sunshine'a izin vermeli."},
        {"ports", "Bilgisayardan görüntü gelmedi. Güvenlik duvarı Sunshine'a izin vermeli."},
        {"slow", "Ağ çok yavaş, görüntü gelemedi. Kabloyla bağlamayı dene."},
        {"protected", "Bilgisayar bu içeriğin yansıtılmasına izin vermiyor."},
        {"decoder", "Görüntü çözülemedi."},
        {"lost", "Bilgisayarla bağlantı koptu."},
        {"key", "Bu TV'nin anahtarı oluşturulamadı."},
    };
    FarUi *far = &shell->games.far;
    bool left = far->leaving;
    fprintf(stderr, "FOS_FAR_ENDED %.20s after_ms=%llu pictures=%ld\n", why, (unsigned long long)(SDL_GetTicks64() - far->begun_at), far->screen.frames);
    pads_connect(&shell->controllers, 0);
    SDL_AtomicSet(&shell->controllers.playing, 0);
    far->state = FAR_IDLE;
    far->leaving = false;
    far->screen.frame = -1;
    shell->last_input = SDL_GetTicks64();
    if (shell->dialog.kind && (shell->dialog.id == SET_FAR_MENU || shell->dialog.id == SET_FAR_TEXT)) dialog_close(shell);
    if (far->quitting[0]) far_order(shell, "quit", far->quitting);
    for (int i = 0; i < COUNT_OF(words) && !left; ++i) if (strcmp(words[i].why, why) == 0) notice(shell, T(words[i].text));
}

enum { FAR_MENU_ON, FAR_MENU_WAY, FAR_MENU_OTHER_WAY, FAR_MENU_TEXT, FAR_MENU_LEAVE, FAR_MENU_QUIT };
enum { FAR_HOST_LIST, FAR_HOST_QUIT, FAR_HOST_WAKE, FAR_HOST_PAIR, FAR_HOST_FORGET };

static void far_option(Dialog *dialog, int what, const char *name) {
    snprintf(dialog->values[SDL_min(dialog->count, DIALOG_OPTIONS - 1)], sizeof(dialog->values[0]), "%d", what);
    dialog_option(dialog, name);
}

static void far_menu(Shell *shell) {
    FarUi *far = &shell->games.far;
    const char *ways[3] = {T("Oyun Kolu Olarak Kullan"), T("Fare Olarak Kullan"), T("Klavye ve Fare Olarak Kullan")};
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_FAR_MENU, far->title, T("Oyun bilgisayarda sürüyor"));
    far_option(dialog, FAR_MENU_ON, T("Oyuna Dön"));
    far_option(dialog, FAR_MENU_WAY, ways[far->way == 0 ? 1 : 0]);
    far_option(dialog, FAR_MENU_OTHER_WAY, ways[far->way == 2 ? 1 : 2]);
    far_option(dialog, FAR_MENU_TEXT, T("Yazı Yaz"));
    far_option(dialog, FAR_MENU_LEAVE, T("Bağlantıyı Kes"));
    far_option(dialog, FAR_MENU_QUIT, T("Oyunu Bilgisayarda Kapat"));
}

static void far_way(Shell *shell, int way) {
    FarUi *far = &shell->games.far;
    char name[32], value[4];
    snprintf(name, sizeof(name), "far_%s", far->key);
    snprintf(value, sizeof(value), "%d", way);
    far->way = way;
    settings_save_number(name, way);
    far_order(shell, "hands", value);
    notice(shell, way == 0 ? T("Bilgisayar bir oyun kolu görüyor.") : way == 1 ? T("Sol çubuk ya da oklar fareyi oynatır, alt düğme ya da Tamam tıklar.") : T("Sol çubuk WASD, sağ çubuk fare, tetikler fare düğmeleri."));
}

/* What can be done with a computer. */
static void far_host_menu(Shell *shell, const FarHost *host) {
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_FAR_HOST, host->name, !host->online ? T("Bilgisayar kapalı ya da uykuda") : host->paired ? T("Bağlanmaya hazır") : T("Henüz eşleşmedi"));
    if (host->online && host->paired) {
        far_option(dialog, FAR_HOST_LIST, T("Listeyi Yenile"));
        if (host->current) far_option(dialog, FAR_HOST_QUIT, T("Açık Oyunu Kapat"));
    }
    if (host->online && !host->paired) far_option(dialog, FAR_HOST_PAIR, T("Eşleştir"));
    if (!host->online) far_option(dialog, FAR_HOST_WAKE, T("Uyandır"));
    if (host->paired) far_option(dialog, FAR_HOST_FORGET, T("Bu TV'den Kaldır"));
}

static void far_accept(Shell *shell, const Dialog *done) {
    FarUi *far = &shell->games.far;
    char key[17];
    if (!shell->games.open || !far->started) return;
    int what = atoi(done->values[done->selected]);
    if (done->id == SET_FAR_PIN) return; /* Without the dialog the pairing ends, see far_tick(). */
    if (done->id == SET_FAR_HOST) {
        FarHost *host = far_host(far, far->chosen);
        if (!host) return;
        SDL_strlcpy(key, host->key, sizeof(key));
        if (what == FAR_HOST_LIST) far->listed[0] = '\0';
        else if (what == FAR_HOST_QUIT) {
            SDL_strlcpy(far->quitting, key, sizeof(far->quitting));
            far_order(shell, "quit", key);
        } else if (what == FAR_HOST_WAKE) {
            far_order(shell, "wake", key);
            notice(shell, T("Uyandırma sinyali gönderildi."));
        } else if (what == FAR_HOST_PAIR) far_order(shell, "pair", key);
        else if (what == FAR_HOST_FORGET) {
            char name[32], path[PATH_MAX];
            snprintf(name, sizeof(name), "far_%s", key);
            if (settings_place(name, path, sizeof(path), false)) unlink(path);
            far_order(shell, "forget", key);
        }
        return;
    }
    if (done->id == SET_FAR_BUSY) {
        if (done->selected == 1) far_play(shell, far->key, far_host(far, far->key) ? far_host(far, far->key)->current : 0, T("Açık Oyun"));
        else if (done->selected == 2) {
            far->next = far->id;
            SDL_strlcpy(far->quitting, far->key, sizeof(far->quitting));
            far_order(shell, "quit", far->key);
        }
        return;
    }
    if (done->id != SET_FAR_MENU || far->state == FAR_IDLE) return;
    switch (what) {
        case FAR_MENU_WAY: far_way(shell, far->way == 0 ? 1 : 0); break;
        case FAR_MENU_OTHER_WAY: far_way(shell, far->way == 2 ? 1 : 2); break;
        case FAR_MENU_TEXT: dialog_open(shell, DIALOG_KEYBOARD, SET_FAR_TEXT, T("Yazı Yaz"), T("Bilgisayarda seçili olan yere yazılır"))->limit = 200; break;
        case FAR_MENU_QUIT: SDL_strlcpy(far->quitting, far->key, sizeof(far->quitting)); /* fall through */
        case FAR_MENU_LEAVE: far_leave(shell); break;
        default: break;
    }
}

static void far_add(Shell *shell) {
    dialog_open(shell, DIALOG_KEYBOARD, SET_FAR_ADD, T("Bilgisayarın Adresi"), T("Örneğin 192.168.1.20. Aynı ağdaki bilgisayarlar kendiliğinden bulunur."))->limit = 70;
}

static void far_typed(Shell *shell, int id, const char *text) {
    FarUi *far = &shell->games.far;
    if (!shell->games.open || !far->started || !text[0]) return;
    if (id == SET_FAR_ADD) {
        far->adding = true;
        far_order(shell, "add", text);
        notice(shell, T("Bilgisayar aranıyor…"));
    } else if (far->state == FAR_RUNS) far_order(shell, "text", text);
}

static bool far_page_key(Shell *shell, SDL_Keycode key) {
    FarUi *far = &shell->games.far;
    FarHost *host = far_host(far, far->chosen);
    const FarGame *game = far_focus(far);
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        if (far->row) far->row = far->scroll = 0;
        else far->open = false;
        return true;
    }
    if (key == SDLK_MENU && host) {
        far_host_menu(shell, host);
        return true;
    }
    if (is_enter(key)) {
        if (game) far_play(shell, far->chosen, game->id, game->name);
        else if (!host) far_add(shell);
        else if (host->online && !host->paired) far_order(shell, "pair", host->key);
        else far_host_menu(shell, host);
        return true;
    }
    if (!far->row) {
        int at = host ? (int)(host - far->hosts) : far->host_count, to = at + (key == SDLK_RIGHT) - (key == SDLK_LEFT);
        if (key == SDLK_DOWN && host && far->count && strcmp(far->listed, far->chosen) == 0) {
            far->row = 1;
            far->column = 0;
            return true;
        }
        if (to == at || to < 0 || to > far->host_count) return false;
        far_choose(shell, to < far->host_count ? far->hosts[to].key : "");
        return true;
    }
    int index = (far->row - 1) * GAME_COLUMNS + far->column, lines = (far->count + GAME_COLUMNS - 1) / GAME_COLUMNS;
    if (key == SDLK_LEFT && far->column) --far->column;
    else if (key == SDLK_RIGHT && far->column + 1 < GAME_COLUMNS && index + 1 < far->count) ++far->column;
    else if (key == SDLK_UP || key == SDLK_PAGEUP) --far->row;
    else if ((key == SDLK_DOWN || key == SDLK_PAGEDOWN) && far->row < lines) {
        ++far->row;
        far->column = SDL_min(far->column, far->count - 1 - (far->row - 1) * GAME_COLUMNS);
    } else return false;
    int line = SDL_max(far->row - 1, 0);
    far->scroll = SDL_clamp(far->scroll, line - 1, line);
    if (far->scroll < 0) far->scroll = 0;
    return true;
}

/* Keys while a game of a computer has the screen. */
static bool far_game_key(Shell *shell, SDL_Keycode key) {
    FarUi *far = &shell->games.far;
    if (key != SDLK_ESCAPE && key != SDLK_BACKSPACE && key != SDLK_MENU && key != SDLK_AUDIOSTOP) return false;
    if (far->state == FAR_RUNS) far_menu(shell);
    else far_leave(shell);
    return true;
}

/* The tiles of the first page behind the computers move with them, and so does the chosen one. */
static void far_moved(GamesUi *games, int before) {
    int now = far_paired(&games->far, -1);
    if (games->at >= games_rail(games) + SDL_min(before, now)) games->at = games->before = SDL_clamp(games->at + now - before, 0, games_tiles(games) - 1);
}

/* What the program tells. The names in it come from other computers. */
static void far_word(Shell *shell, char *text) {
    FarUi *far = &shell->games.far;
    char *rest = text, *word = strsep(&rest, " "), *key = "";
    bool keyed = rest && strlen(rest) >= 16 && (rest[16] == ' ' || !rest[16]);
    if (keyed) {
        key = strsep(&rest, " ");
        if (!far_key_valid(key)) return;
    }
    if (!rest) rest = "";
    if (strcmp(word, "host") == 0 && keyed) {
        int online, paired, current, used = 0;
        if (sscanf(rest, "%d %d %d %n", &online, &paired, &current, &used) != 3) return;
        FarHost *host = far_host(far, key);
        bool fresh = !host;
        int before = far_paired(far, -1);
        if (!host) {
            if (far->host_count == FAR_HOSTS) return;
            host = &far->hosts[far->host_count++];
        }
        if (!host->online && online && strcmp(far->listed, key) == 0) far->listed[0] = '\0';
        *host = (FarHost){.online = online == 1, .paired = paired == 1, .current = current};
        SDL_strlcpy(host->key, key, sizeof(host->key));
        SDL_utf8strlcpy(host->name, used && rest[used] ? rest + used : T("Bilgisayar"), sizeof(host->name));
        text_plain(host->name);
        far_moved(&shell->games, before);
        if (far->adding) shell->notice[0] = '\0';
        /* The first one that is found, or the one that was asked for, comes to the front. */
        if (fresh && far->open && !shell->dialog.kind && !far->chosen[0] && (far->adding || far->host_count == 1)) far_choose(shell, key);
        far->adding = false;
    } else if (strcmp(word, "gone") == 0 && keyed) {
        FarHost *host = far_host(far, key);
        if (!host) return;
        int at = (int)(host - far->hosts), before = far_paired(far, -1);
        memmove(host, host + 1, (size_t)(far->host_count - at - 1) * sizeof(*host));
        --far->host_count;
        if (strcmp(far->chosen, key) == 0) far_choose(shell, far->host_count ? far->hosts[SDL_min(at, far->host_count - 1)].key : "");
        far_moved(&shell->games, before);
    } else if (strcmp(word, "none") == 0) {
        far->adding = false;
        notice(shell, T("Bu adreste Sunshine bulunamadı."));
    } else if (strcmp(word, "pin") == 0 && keyed) {
        if (shell->dialog.kind || !far->open || strlen(rest) != 4 || strspn(rest, "0123456789") != 4) {
            far_order(shell, "cancel", NULL);
            return;
        }
        char wide[12];
        snprintf(wide, sizeof(wide), "%c %c %c %c", rest[0], rest[1], rest[2], rest[3]);
        SDL_strlcpy(far->pairing, key, sizeof(far->pairing));
        Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_FAR_PIN, T("Bu PIN'i bilgisayardaki Sunshine'a yaz"), wide);
        dialog->large = true;
        if (getenv("FOS_TEST_GAMES")) fprintf(stderr, "FOS_FAR_PIN %s\n", rest);
        dialog_option(dialog, T("Vazgeç"));
    } else if (strcmp(word, "paired") == 0 && keyed) {
        bool shown = shell->dialog.kind && shell->dialog.id == SET_FAR_PIN;
        far->pairing[0] = '\0';
        if (shown) dialog_close(shell);
        if (rest[0] == '1') {
            far_choose(shell, key);
            notice(shell, T("Eşleşti. Oyunların geliyor."));
        } else if (strcmp(rest, "0 over") != 0)
            notice(shell, strcmp(rest, "0 pin") == 0 ? T("PIN yanlış yazıldı.") : strcmp(rest, "0 off") == 0 ? T("Bilgisayara ulaşılamadı. Açık olduğundan emin ol.") : T("Eşleştirilemedi. Biraz sonra yeniden dene."));
    } else if (strcmp(word, "app") == 0 && keyed) {
        int id, used = 0;
        if (strcmp(key, far->listed) != 0 || sscanf(rest, "%d %n", &id, &used) != 1 || far->fresh_count == FAR_GAMES) return;
        FarGame *game = &far->fresh[far->fresh_count++];
        *game = (FarGame){.id = id};
        SDL_utf8strlcpy(game->name, rest + used, sizeof(game->name));
        text_plain(game->name);
    } else if (strcmp(word, "listed") == 0 && keyed) {
        if (strcmp(key, far->listed) != 0) return;
        far->loading = false;
        far->failed = atoi(rest) < 0;
        /* The pictures that are known stay. */
        for (int i = 0; i < far->fresh_count; ++i) for (int k = 0; k < far->count; ++k) if (far->games[k].id == far->fresh[i].id) far->fresh[i].art = far->games[k].art;
        memcpy(far->games, far->fresh, sizeof(far->games));
        far->count = far->fresh_count;
        if (far->row > 0) far->row = far->column = far->scroll = 0;
    } else if (strcmp(word, "art") == 0 && keyed) {
        for (int i = 0; i < far->count && strcmp(key, far->listed) == 0; ++i) if (far->games[i].id == atoi(rest)) far->games[i].art = FAR_ART_KNOWN;
    } else if (strcmp(word, "closed") == 0 && keyed) {
        int next = far->next;
        far->next = 0;
        far->quitting[0] = '\0';
        if (rest[0] != '1') notice(shell, T("Oyun kapatılamadı. Onu başka bir cihaz açmış olabilir."));
        else if (next && far->state == FAR_IDLE) far_play(shell, key, next, far->title);
    } else if (strcmp(word, "busy") == 0 && keyed) {
        /* The end of this try comes right after it. */
        Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_FAR_BUSY, T("Bilgisayarda başka bir oyun açık"), T("Kapatırsan kaydedilmeyen ilerleme silinebilir"));
        dialog_option(dialog, T("Vazgeç"));
        dialog_option(dialog, T("Açık Oyuna Bağlan"));
        dialog_option(dialog, T("Kapat ve Bunu Başlat"));
    } else if (strcmp(word, "stage") == 0) far->stage = atoi(keyed ? key : rest);
    else if (strcmp(word, "running") == 0) {
        int width, height;
        if (sscanf(rest, "%d %d", &width, &height) == 2 && width > 0 && height > 0) far->aspect = SDL_clamp((double)width / height, 0.5, 4);
    } else if (strcmp(word, "playing") == 0 && far->state == FAR_BEGINS) {
        far->state = FAR_RUNS;
        far->poor = false;
        if (!far->leaving) {
            fprintf(stderr, "FOS_FAR_PLAYS after_ms=%llu\n", (unsigned long long)(SDL_GetTicks64() - far->begun_at));
            far->begun_at = SDL_GetTicks64();
        }
    } else if (strcmp(word, "poor") == 0) far->poor = rest[0] == '1';
    else if (strcmp(word, "ended") == 0 && far->state != FAR_IDLE) far_ended(shell, rest);
}

static bool far_live(const Shell *shell) {
    const FarUi *far = &shell->games.far;
    return far->state == FAR_RUNS && !far->leaving && !shell->dialog.kind && !shell->saver && !shell->who.open && !shell->quick.open && !shell->player.active;
}

static int far_remote_button(SDL_Keycode key) {
    return key == SDLK_UP ? PAD_UP : key == SDLK_DOWN ? PAD_DOWN : key == SDLK_LEFT ? PAD_LEFT : key == SDLK_RIGHT ? PAD_RIGHT :
           is_enter(key) ? PAD_DOWN_BUTTON : key == SDLK_AUDIOPLAY || key == SDLK_PAUSE ? PAD_START : key == SDLK_PAGEUP ? PAD_RIGHT_BUTTON : -1;
}

/* The controllers go their own way, see pads_wire(). Here is who plays, and the remote control. */
static void far_hands(Shell *shell, bool live) {
    FarUi *far = &shell->games.far;
    Pads *pads = &shell->controllers;
    Uint64 now = SDL_GetTicks64();
    int version = pads->mutex ? SDL_AtomicGet(&pads->version) : 0;
    char value[16];
    if (live != far->live) {
        far->live = live;
        far_order(shell, "pause", live ? "0" : "1");
        far->pads_version = version - 1;
        if (!live) pads_connect(pads, 0);
    }
    SDL_AtomicSet(&pads->playing, live);
    if (live && version != far->pads_version) {
        far->pads_version = version;
        snprintf(value, sizeof(value), "%x", pads_connect(pads, 0));
        far_order(shell, "players", value); /* First who there is, then what they press. */
        pads_connect(pads, far->screen.file);
    }
    uint32_t remote = 0;
    for (int button = 0; button <= PAD_HOME; ++button) {
        if (!live) shell->games.key_until[button] = 0;
        if (shell->games.key_until[button] > now) remote |= PAD_BIT(button);
    }
    if (remote != far->remote) {
        far->remote = remote;
        snprintf(value, sizeof(value), "%x", remote);
        far_order(shell, "remote", value);
    }
    if (pads->mutex) {
        SDL_LockMutex(pads->mutex);
        int moved = pads->moved;
        SDL_UnlockMutex(pads->mutex);
        if (moved != far->moved && live) shell->last_input = now;
        far->moved = moved;
    }
}

/* Returns true when the screen has to be drawn again. */
static bool far_tick(Shell *shell) {
    FarUi *far = &shell->games.far;
    static char text[SCREEN_TEXT];
    bool changed = false;
    if (!far->started) {
        if (far->failures && far->failures < 4 && SDL_GetTicks64() - far->started_at > 3000) far_start(shell);
        return false;
    }
    if (far->pairing[0] && !(shell->dialog.kind && shell->dialog.id == SET_FAR_PIN)) {
        far->pairing[0] = '\0';
        far_order(shell, "cancel", NULL);
    }
    const FarHost *host = far->open ? far_host(far, far->chosen) : NULL;
    if (host && host->online && host->paired && far->state == FAR_IDLE && !far->loading && strcmp(far->listed, host->key) != 0) {
        SDL_strlcpy(far->listed, host->key, sizeof(far->listed));
        far->fresh_count = far->count = 0;
        far->loading = true;
        far->failed = false;
        far_order(shell, "apps", host->key);
    }
    SDL_AtomicSet(&far->art.paused, far->state != FAR_IDLE);
    int version = SDL_AtomicGet(&far->art.version);
    if (version != far->art_version) {
        far->art_version = version;
        changed = true;
    }
    if (far->state != FAR_IDLE) far_hands(shell, far_live(shell));
    for (int i = 0; i < 60 && far->started; ++i) {
        ScreenNews news = screen_next(&far->screen, text, sizeof(text));
        if (news == SCREEN_NOTHING) break;
        changed = true;
        if (news == SCREEN_WORD) far_word(shell, text);
        if (news == SCREEN_ENDED) {
            bool ran = far->state != FAR_IDLE;
            fprintf(stderr, "FOS_FAR_GONE after_ms=%llu\n", (unsigned long long)(SDL_GetTicks64() - far->started_at));
            if (SDL_GetTicks64() - far->started_at > 60000) far->failures = 0;
            far_stop(shell);
            ++far->failures;
            far->started_at = SDL_GetTicks64();
            if (shell->dialog.kind && shell->dialog.id >= SET_FAR_ADD && shell->dialog.id <= SET_FAR_TEXT) dialog_close(shell);
            if (ran) notice(shell, T("Bilgisayarla bağlantı koptu."));
        }
    }
    SDL_AtomicSet(&far->screen.sound.volume, shell->muted ? 0 : shell->volume);
    if (getenv("FOS_TEST_SCREEN") && far->state == FAR_RUNS) {
        static Uint64 at;
        static long before;
        Uint64 now = SDL_GetTicks64();
        if (now - at >= 3000) {
            if (far->screen.frames > before) fprintf(stderr, "FOS_FAR_RATE %.2f draw_ms=%.1f\n", (double)(far->screen.frames - before) * 1000 / (double)(now - at), shell->last_frame_ms);
            at = now;
            before = far->screen.frames;
        }
    }
    return changed;
}

/* Drawing */

static const GameShot *far_shot(Shell *shell, const char *host, const FarGame *game) {
    GamesUi *games = &shell->games;
    char key[32], path[PATH_MAX];
    PictureHeader header;
    snprintf(key, sizeof(key), "%s-%d", host, game->id);
    GameShot *shot = game_shot_place(games, key);
    if (shot->boxed || game->art == FAR_ART_NONE || far_art_state(&games->far.art, key) != FAR_ART_READY) return shot;
    SDL_Surface *box = far_art_path(&games->far.art, key, path, sizeof(path)) ? picture_load(path, PICTURE_BOX, &header) : NULL;
    SDL_Surface *blur = box ? game_box_blur(box) : NULL, *square = blur ? game_box_square(box, blur) : NULL;
    shot->boxed = true;
    if (square) shot->tile = art_picture(&shell->art, square, GAME_TILE, GAME_TILE, 20, false);
    if (shot->tile) SDL_SetTextureScaleMode(shot->tile, SDL_ScaleModeLinear);
    SDL_FreeSurface(box);
    SDL_FreeSurface(blur);
    SDL_FreeSurface(square);
    return shot;
}

static void draw_far_lines(Shell *shell, Icon icon, const char *head, const char *const *lines, int count) {
    art_glyph_icon(&shell->art, icon, PAGE_X + 64, 268, 104, 0, white, 0.9f);
    text(shell, FONT_HERO, head, PAGE_X, 372, 0, PAGE_W, white, 1);
    for (int i = 0; i < count; ++i) text(shell, FONT_BODY, lines[i], PAGE_X, 428 + 36.0f * (float)i, 0, PAGE_W, i ? theme.soft : theme.summary, 1);
}

static void draw_far_page(Shell *shell) {
    static const SDL_Color ground[2] = {{26, 40, 66, 255}, {8, 10, 17, 255}}, plates[2] = {{58, 92, 148, 255}, {28, 42, 78, 255}}, on = {96, 214, 130, 255}, off = {130, 134, 150, 255};
    FarUi *far = &shell->games.far;
    const FarHost *host = far_host(far, far->chosen);
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, ground[0]);
    games_shade(shell, false, false, (SDL_FRect){0, 0, UI_WIDTH, UI_HEIGHT}, ground[1], 1);
    draw_games_bar(shell, T("Cihazlarım"));
    int at = host ? (int)(host - far->hosts) : far->host_count, first = SDL_max(at - 3, 0);
    float x = PAGE_X;
    for (int i = first; i <= far->host_count && x < PAGE_RIGHT - 60; ++i) {
        const FarHost *one = i < far->host_count ? &far->hosts[i] : NULL;
        char name[72];
        SDL_utf8strlcpy(name, one ? one->name : T("Cihaz Ekle"), 28);
        int width = (int)text_width(shell, FONT_BODY, name) + 66;
        bool chosen = i == at, focused = chosen && !far->row;
        if (chosen) panel(shell, x, 92, width, 44, 22, focused ? 1 : 0, 0.03f, 1);
        if (one) art_shape(&shell->art, SPRITE_PANEL, x + 20, 109, 10, 10, 5, one->online ? on : off, one->online ? on : off, 0, 1);
        else art_icon(&shell->art, ICON_DOWNLOAD, x + 15, 104, 20, focused ? ink : theme.soft, 1);
        text(shell, FONT_BODY, name, x + 44, 114, 0, 0, focused ? ink : chosen ? white : theme.soft, 1);
        x += (float)width + 6;
    }
    if (!host) {
        const char *lines[] = {T("Bilgisayarındaki oyunları televizyonda oyna. Oyun bilgisayarda çalışır, görüntüsü buraya gelir."),
                               T("1.  Bilgisayara ücretsiz Sunshine programını kur: app.lizardbyte.dev"),
                               T("2.  Bilgisayar aynı ağdaysa burada kendiliğinden görünür. Seç ve PIN ile eşleştir."),
                               T("3.  Görünmezse Tamam'a bas ve adresini yaz. En iyi sonuç için iki cihazı da kabloyla bağla."),
                               T("Mac'te de çalışır, ama Sunshine orada oyun kolu desteklemez: klavye ve fare olarak kullan.")};
        draw_far_lines(shell, ICON_DISPLAY, far->failures > 3 ? T("Bağlantı programı başlatılamadı") : T("Bilgisayarını Ekle"), lines, 5);
        return;
    }
    if (!host->paired) {
        const char *lines[] = {T("Eşleştirmek için Tamam'a bas. Televizyonda dört haneli bir PIN görünür."), T("PIN'i bilgisayarda yazacağın yer: https://localhost:47990 adresinde PIN bölümü.")};
        draw_far_lines(shell, ICON_LOCK, host->name, lines, 2);
        return;
    }
    if (!host->online) {
        const char *lines[] = {T("Bilgisayar kapalı ya da uykuda. Açılınca oyunları burada görünür."), T("Uyandırmak ya da kaldırmak için Tamam'a bas.")};
        draw_far_lines(shell, ICON_MOON, host->name, lines, 2);
        return;
    }
    bool here = strcmp(far->listed, host->key) == 0;
    if (!here || far->loading || !far->count) {
        const char *line = !here || far->loading ? T("Oyunlar geliyor…") : far->failed ? T("Oyun listesi alınamadı. Yenilemek için Tamam'a bas.") : T("Sunshine'da hiç oyun yok. Oraya eklediklerin burada görünür.");
        draw_far_lines(shell, ICON_DISPLAY, host->name, &line, 1);
        return;
    }
    for (int pass = 0; pass < 2; ++pass)
        for (int i = far->scroll * GAME_COLUMNS; i < SDL_min(far->count, (far->scroll + 3) * GAME_COLUMNS); ++i) {
            const FarGame *game = &far->games[i];
            bool current = far->row - 1 == i / GAME_COLUMNS && far->column == i % GAME_COLUMNS;
            if (current != (pass == 1)) continue;
            float tx = PAGE_X + (float)(i % GAME_COLUMNS * FAR_STEP_X), ty = FAR_TOP + (float)((i / GAME_COLUMNS - far->scroll) * GAME_STEP_Y), grow = current ? 0.06f : 0;
            const GameShot *shot = far_shot(shell, host->key, game);
            if (current) art_shape(&shell->art, SPRITE_GLOW, tx, ty, GAME_TILE, GAME_TILE, 20, theme.glow, theme.glow, grow, 1);
            if (shot->tile) SDL_RenderCopyF(shell->renderer, shot->tile, NULL, &(SDL_FRect){tx - GAME_TILE * grow / 2, ty - GAME_TILE * grow / 2, GAME_TILE * (1 + grow), GAME_TILE * (1 + grow)});
            else {
                art_shape(&shell->art, SPRITE_PANEL, tx, ty, GAME_TILE, GAME_TILE, 20, plates[0], plates[1], grow, 1);
                art_glyph_icon(&shell->art, ICON_DISPLAY, tx + GAME_TILE / 2.0f, ty + GAME_TILE / 2.0f, 84, grow, white, 0.95f);
            }
            if (current) art_shape(&shell->art, SPRITE_RING, tx - 5, ty - 5, GAME_TILE + 10, GAME_TILE + 10, 25, white, white, grow, 1);
            text(shell, FONT_BODY, game->name, tx + 2, ty + GAME_TILE + 26, 0, GAME_TILE, current ? white : theme.soft, 1);
            if (host->current == game->id) text(shell, FONT_SMALL, T("Şu an açık"), tx + 2, ty + GAME_TILE + 48, 0, GAME_TILE, on, 1);
        }
}

/* The words of the first page for a computer. */
static void draw_far_words(Shell *shell, const FarHost *host, float x, float shown) {
    text(shell, FONT_HERO, host->name, x, 470, 0, 1000, white, shown);
    text(shell, FONT_BODY, !host->online ? T("Bilgisayar kapalı ya da uykuda. Açılınca oyunları burada görünür.") : host->current ? T("Bilgisayarında bir oyun açık. Kaldığın yerden devam et.") : T("Bilgisayarındaki oyunları televizyonda oyna."), x, 526, 0, PAGE_W, theme.summary, shown);
    draw_games_button(shell, ICON_DISPLAY, T("Aç"), x, 566, true, true);
}

static void draw_far_game(Shell *shell) {
    FarUi *far = &shell->games.far;
    static const SDL_Color glass = {20, 20, 26, 225};
    if (far->state == FAR_BEGINS || !far->screen.frames) {
        /* The first pictures are not shown yet, but the program waits for a word that they were taken. */
        const FarHost *host = far_host(far, far->key);
        draw_games_ground(shell, 1);
        if (far->state == FAR_RUNS) screen_update(&far->screen, shell->renderer);
        text(shell, FONT_HERO, far->title, PAGE_X - 2, 470, 0, 1000, white, 1);
        text(shell, FONT_BODY, far->leaving ? T("Kapatılıyor…") : far->stage ? T("Görüntü bekleniyor…") : T("Bilgisayar oyunu başlatıyor…"), PAGE_X, 526, 0, 0, theme.summary, 1);
        if (host) text(shell, FONT_SMALL, host->name, PAGE_X, 566, 0, 0, theme.soft, 1);
        return;
    }
    screen_update(&far->screen, shell->renderer);
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, (SDL_Color){0, 0, 0, 255});
    double width = UI_HEIGHT * far->aspect, height = UI_HEIGHT;
    if (width > UI_WIDTH) {
        height = UI_WIDTH / far->aspect;
        width = UI_WIDTH;
    }
    if (far->screen.texture) SDL_RenderCopyF(shell->renderer, far->screen.texture, NULL, &(SDL_FRect){(float)(UI_WIDTH - width) / 2, (float)(UI_HEIGHT - height) / 2, (float)width, (float)height});
    if (far->poor) {
        const char *line = T("Ağ bağlantısı zayıf");
        int wide = (int)text_width(shell, FONT_SMALL, line) + 40;
        art_shape(&shell->art, SPRITE_PANEL, PAGE_RIGHT - wide, 26, wide, 36, 18, glass, glass, 0, 1);
        text(shell, FONT_SMALL, line, PAGE_RIGHT - 20, 44, 1, 0, theme.amber, 1);
    }
    if (SDL_GetTicks64() - far->begun_at < 6000) {
        const char *hint = shell->games.pads ? T("Menü için Select + Start ya da ortadaki tuş") : T("Menü için Geri tuşuna bas");
        int wide = (int)text_width(shell, FONT_SMALL, hint) + 48;
        art_shape(&shell->art, SPRITE_PANEL, (float)(UI_WIDTH - wide) / 2, 660, wide, 40, 20, glass, glass, 0, 1);
        text(shell, FONT_SMALL, hint, UI_WIDTH / 2.0f, 680, 0.5f, 0, white, 1);
    }
}

#endif
