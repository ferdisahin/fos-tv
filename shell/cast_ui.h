#ifndef FOS_CAST_UI_H
#define FOS_CAST_UI_H

/*
 * FOS Cast: the screen, the films and the music of phones and computers. The receiver is an app with a system of its
 * own, see app_screen.h. Here is what the viewer sees: how to connect, the code, the picture, and the song.
 */

/* Whether something of a phone fills the screen. */
static bool cast_playing(const Shell *shell) {
    return shell->cast.width > 0 || shell->cast.music;
}

static void cast_idle(CastUi *cast) {
    cast->width = cast->height = 0;
    cast->music = cast->cover = false;
    cast->guest_until = 0;
    cast->code[0] = cast->name[0] = cast->song[0] = cast->artist[0] = cast->album[0] = '\0';
}

/* The app that receives, or NULL. */
static const AppFacts *cast_app(const Shell *shell) {
    for (int i = 0; i < shell->store.installed.count; ++i) {
        const AppFacts *app = &shell->store.installed.items[i];
        if (app->abilities & APP_CAST && app_enabled(app->id)) return app;
    }
    return NULL;
}

static const char *cast_device(const Shell *shell) {
    const char *device = shell->remote.enabled ? "" : player_audio_device[0] ? player_audio_device : getenv("FOS_ALSA_DEVICE");
    return device ? device : "";
}

/* Let devices find the TV. */
static void cast_run(Shell *shell, const char *app) {
    CastUi *cast = &shell->cast;
    const AppFacts *facts = cast_app(shell);
    int width = UI_WIDTH, height = UI_HEIGHT;
    bool plain = true, open = cast->open;
    memset(cast, 0, sizeof(*cast));
    cast->screen.file = cast->screen.frame = -1;
    SDL_strlcpy(cast->app, app, sizeof(cast->app));
    SDL_strlcpy(cast->shown_as, shell->options.name, sizeof(cast->shown_as));
    cast->number = facts ? facts->number : 0;
    cast->open = open;
    cast->running = true;
    if (!shell->remote.enabled) SDL_GetRendererOutputSize(shell->renderer, &width, &height);
#ifdef FOS_HAVE_GSTREAMER
    plain = !gpu_video.ready;
#endif
    if (height > 1080) {
        width = 1920;
        height = 1080;
    }
    const char *device = cast_device(shell);
    bool started = screen_start(&cast->screen, app, width, height, 100, plain, device, &shell->sounds, shell->muted ? 0 : shell->volume);
    cast->state = started ? CAST_STARTING : CAST_FAILED;
    if (started) screen_do(&cast->screen, "name", shell->options.name);
    if (started) direct_start(&cast->direct, shell->options.name);
}

static void cast_open(Shell *shell, const char *app) {
    CastUi *cast = &shell->cast;
    listen_stop(shell);
    cast->open = true;
    cast->guest = false;
    if (!cast->running || cast->state == CAST_FAILED) {
        cast_end(shell);
        cast->open = true;
        cast_run(shell, app);
    }
}

static void cast_end(Shell *shell) {
    CastUi *cast = &shell->cast;
    if (!cast->open && !cast->running) return;
    if (cast->screen.frames) fprintf(stderr, "FOS_CAST_CLOSED pictures=%ld\n", cast->screen.frames);
    /* It takes its name off the network, so that phones do not offer it any longer. */
    if (cast->screen.child > 0) {
        screen_do(&cast->screen, "end", NULL);
        for (int i = 0; i < 40 && waitpid(cast->screen.child, NULL, WNOHANG) == 0; ++i) SDL_Delay(10);
        if (kill(cast->screen.child, 0) != 0) cast->screen.child = 0;
    }
    screen_stop(&cast->screen);
    direct_stop(&cast->direct);
    cast_idle(cast);
    cast->open = cast->running = cast->guest = cast->sent = false;
    memset(&cast->peer, 0, sizeof(cast->peer));
}

/* Leave the page. What is shown ends, but devices still find the TV. */
static void cast_close(Shell *shell) {
    CastUi *cast = &shell->cast;
    if (!cast->open) return;
    if (!cast->running || !shell->options.cast || cast->state == CAST_FAILED) {
        cast_end(shell);
        return;
    }
    if (cast_playing(shell) || cast->code[0] || cast->peer.state > DIRECT_READY) {
        screen_do(&cast->screen, "stop", NULL);
        direct_order(&cast->direct, DIRECT_END);
        cast_idle(cast);
        cast->state = CAST_STARTING;
    }
    cast->open = cast->guest = false;
}

static bool cast_busy(const Shell *shell) {
    return shell->player.active || shell->web.open || shell->games.running || shell->games.far.state != FAR_IDLE || shell->setup;
}

/* A code for a new device, while a film goes on. The film ends only when the device shows something. */
static bool cast_chip(const Shell *shell) {
    return shell->cast.running && !shell->cast.open && shell->cast.code[0];
}

/* Keep it running behind the other pages. */
static bool cast_keep(Shell *shell) {
    CastUi *cast = &shell->cast;
    Uint64 now = SDL_GetTicks64();
    if (now < cast->look_at) return false;
    cast->look_at = now + 1000;
    const AppFacts *app = cast_app(shell);
    bool wanted = app && shell->options.cast && !shell->setup;
    if (cast->running && !cast->open) {
        bool stale = app && (app->number != cast->number || strcmp(cast->shown_as, shell->options.name) != 0 || strcmp(cast->screen.sound.device, cast_device(shell)) != 0);
        bool failed = cast->state == CAST_FAILED;
        if (wanted && !stale && !failed) return false;
        cast_end(shell);
        cast->retry_at = now + (failed ? 60000 : 0);
    }
    if (!cast->running && !cast->open && wanted && now >= cast->retry_at && now > 6000) cast_run(shell, app->id);
    return false;
}

/* A device takes the screen, or gives it back. */
static bool cast_turn(Shell *shell) {
    CastUi *cast = &shell->cast;
    Uint64 now = SDL_GetTicks64();
    bool shows = cast->width > 0 || cast->music, waits = cast->code[0] || cast->peer.state > DIRECT_READY;
    if (shows || waits) cast->guest_until = now + 2500;
    if (!cast->open && !shell->setup && (shows || (waits && !cast_busy(shell)))) {
        if (shell->player.active) playback_stop(shell);
        web_close(shell);
        games_close(shell);
        listen_stop(shell);
        if (shell->dialog.kind) dialog_close(shell);
        shell->quick.open = false;
        shell->saver = false;
        shell->last_input = now;
        cast->open = cast->guest = true;
        return true;
    }
    if (!cast->open || !cast->guest || now < cast->guest_until) return false;
    cast->open = cast->guest = false;
    return true;
}

static void cast_word(Shell *shell, char *text) {
    CastUi *cast = &shell->cast;
    char *value = strchr(text, ' ');
    if (value) *value++ = '\0';
    else value = text + strlen(text);
#define IS(name) (strcmp(text, name) == 0)
    if (IS("gone")) {
        cast_idle(cast);
        cast->sent = false;
        cast->state = CAST_STARTING;
        direct_order(&cast->direct, DIRECT_END);
        if (IS("gone") && value[0]) notice(shell, T("Bağlantı kurulamadı. Yeniden dene."));
    } else if (IS("ready")) cast->state = CAST_READY;
    else if (IS("idle")) cast_idle(cast);
    else if (IS("offline") || IS("failed")) {
        cast_idle(cast);
        cast->state = IS("offline") ? CAST_OFFLINE : CAST_FAILED;
    } else if (IS("lost")) {
        cast_idle(cast);
        notice(shell, T("Bağlantı koptu."));
    } else if (IS("code")) {
        if (strlen(value) == 4 && strspn(value, "0123456789") == 4) {
            SDL_strlcpy(cast->code, value, sizeof(cast->code));
            cast->code_until = SDL_GetTicks64() + 120000;
        }
    } else if (IS("known")) cast->code[0] = '\0';
    else if (IS("name")) {
        SDL_utf8strlcpy(cast->name, value, sizeof(cast->name));
        text_plain(cast->name);
    } else if (IS("video")) {
        int width = 0, height = 0;
        if (sscanf(value, "%d %d", &width, &height) != 2 || width < 0 || height < 0) return;
        cast->width = height ? width : 0;
        cast->height = width ? height : 0;
        if (cast->width) cast->code[0] = '\0';
    } else if (IS("sound")) {
        cast->music = value[0] == '1';
        if (cast->music) cast->code[0] = '\0';
        else cast->song[0] = cast->artist[0] = cast->album[0] = '\0';
    } else if (IS("cover")) cast->cover = value[0] == '1';
    else if (IS("song")) {
        char *parts[] = {cast->song, cast->artist, cast->album};
        for (int i = 0; i < 3; ++i) {
            char *line = value ? strsep(&value, "\n") : "";
            SDL_utf8strlcpy(parts[i], line, sizeof(cast->song));
            text_plain(parts[i]);
        }
    }
#undef IS
}

/* What Wi-Fi Direct says. The app gets the address as soon as there is one. */
static bool cast_peer(Shell *shell) {
    CastUi *cast = &shell->cast;
    char value[40];
    bool silent = !cast->sent && (cast_playing(shell) || cast->code[0] || cast_busy(shell) || listening(shell));
    SDL_AtomicSet(&cast->direct.pace, silent ? DIRECT_SILENT : cast->open ? DIRECT_OFTEN : DIRECT_SELDOM);
    const char *test = getenv("FOS_TEST_PEER"); /* An address that is reached without Wi-Fi Direct. */
    if (test && !cast->sent && cast->state == CAST_READY) {
        screen_do(&cast->screen, "source", test);
        return cast->sent = true;
    }
    if (!direct_look(&cast->direct, &cast->peer, &cast->peer_version)) return false;
    text_plain(cast->peer.name);
    if (cast->peer.failures != cast->peer_failures) notice(shell, T("Bağlantı kurulamadı. Yeniden dene."));
    cast->peer_failures = cast->peer.failures;
    if (cast->peer.state == DIRECT_JOINED && !cast->sent) {
        snprintf(value, sizeof(value), "%s %d", cast->peer.address, cast->peer.port);
        screen_do(&cast->screen, "source", value);
        cast->sent = true;
    } else if (cast->peer.state < DIRECT_JOINED && cast->sent && !test) {
        /* The device has left the network. */
        screen_do(&cast->screen, "stop", NULL);
        cast_idle(cast);
        cast->sent = false;
        cast->state = CAST_STARTING;
    }
    return true;
}

/* Returns true when the screen has to be drawn again. */
static bool cast_tick(Shell *shell) {
    CastUi *cast = &shell->cast;
    static char text[SCREEN_TEXT];
    bool changed = cast_keep(shell);
    if (!cast->running) return changed;
    changed = cast_peer(shell) || changed;
    for (int i = 0; i < 40; ++i) {
        ScreenNews news = screen_next(&cast->screen, text, sizeof(text));
        if (news == SCREEN_NOTHING) break;
        changed = true;
        if (news == SCREEN_WORD) cast_word(shell, text);
        if (news == SCREEN_ENDED) {
            screen_stop(&cast->screen);
            cast_idle(cast);
            cast->state = CAST_FAILED;
            break;
        }
    }
    if (getenv("FOS_TEST_SCREEN")) {
        static Uint64 at;
        static long before;
        Uint64 now = SDL_GetTicks64();
        if (now - at >= 3000) {
            if (cast->screen.frames > before + 10) fprintf(stderr, "FOS_CAST_RATE %.1f %dx%d draw_ms=%.1f\n", (double)(cast->screen.frames - before) * 1000 / (double)(now - at), cast->width, cast->height, shell->last_frame_ms);
            at = now;
            before = cast->screen.frames;
        }
    }
    SDL_AtomicSet(&cast->screen.sound.volume, shell->muted ? 0 : shell->volume);
    if (cast->code[0] && SDL_GetTicks64() > cast->code_until) {
        cast->code[0] = '\0';
        changed = true;
    }
    return cast_turn(shell) || changed;
}

/* Back ends the connection first, and then the app. */
static bool cast_key(Shell *shell, SDL_Keycode key) {
    CastUi *cast = &shell->cast;
    if (cast->peer.state == DIRECT_ASKING && is_enter(key)) {
        direct_order(&cast->direct, DIRECT_YES);
        return true;
    }
    if (key != SDLK_ESCAPE && key != SDLK_BACKSPACE && key != SDLK_AUDIOSTOP) {
        if (cast->state != CAST_FAILED || !is_enter(key)) return false;
        char app[sizeof(cast->app)];
        SDL_strlcpy(app, cast->app, sizeof(app));
        cast_end(shell);
        cast_open(shell, app);
        return true;
    }
    if (cast->peer.state > DIRECT_READY && key != SDLK_AUDIOSTOP) {
        if (cast->sent) screen_do(&cast->screen, "stop", NULL);
        direct_order(&cast->direct, DIRECT_END);
    } else if (cast_playing(shell) || cast->code[0]) {
        screen_do(&cast->screen, "stop", NULL);
        cast_idle(cast);
        cast->state = CAST_STARTING;
    } else if (key == SDLK_AUDIOSTOP) return false;
    else cast_close(shell);
    return true;
}

static void draw_cast_song(Shell *shell) {
    CastUi *cast = &shell->cast;
    const float middle = UI_WIDTH / 2.0f, size = 300, x = middle - size / 2, y = 92;
    art_quiet(&shell->art, 0, quiet_dim(shell), 1);
    if (cast->cover && cast->screen.texture) {
        art_shape(&shell->art, SPRITE_GLOW, x, y, (int)size, (int)size, 8, theme.glow, theme.glow, 0, 0.6f);
        SDL_RenderCopy(shell->renderer, cast->screen.texture, NULL, &(SDL_Rect){(int)x, (int)y, (int)size, (int)size});
    } else {
        art_shape(&shell->art, SPRITE_PANEL, x, y, (int)size, (int)size, 20, (SDL_Color){255, 96, 122, 255}, (SDL_Color){242, 40, 80, 255}, 0, 1);
        art_glyph_icon(&shell->art, ICON_NOTE, middle, y + size / 2, 130, 0, white, 1);
    }
    const char *title = cast->song[0] ? cast->song : T("Müzik");
    text(shell, text_width(shell, FONT_TITLE, title) > 1000 ? FONT_CLOCK : FONT_TITLE, title, middle, 446, 0.5f, 1000, theme.strong, 1);
    text(shell, FONT_BODY, cast->artist, middle, 494, 0.5f, 1000, theme.amber, 1);
    text(shell, FONT_BODY, cast->album, middle, 528, 0.5f, 1000, theme.soft, 1);
    text(shell, FONT_SMALL, cast->name, middle, 612, 0.5f, 1000, theme.muted, 1);
}

static void draw_cast_code(Shell *shell) {
    CastUi *cast = &shell->cast;
    const float middle = UI_WIDTH / 2.0f;
    text(shell, FONT_HERO, T("Bu Kodu Gir"), middle, 176, 0.5f, 0, theme.strong, 1);
    text(shell, FONT_BODY, T("Bağlanan cihazın ekranına bu dört rakamı yaz."), middle, 232, 0.5f, 1100, theme.soft, 1);
    float x = middle - (4 * 120 + 3 * 22) / 2.0f;
    for (int i = 0; i < 4; ++i, x += 142) {
        const char digit[2] = {cast->code[i], '\0'};
        panel(shell, x, 296, 120, 150, 26, 0, 0, 1);
        text(shell, FONT_HERO, digit, x + 60, 371, 0.5f, 0, theme.strong, 1);
    }
    text(shell, FONT_SMALL, T("Kod yalnızca ilk bağlantıda sorulur. Vazgeçmek için Geri tuşuna bas."), middle, 520, 0.5f, 1100, theme.muted, 1);
}

static void draw_cast_chip(Shell *shell) {
    const float x = UI_WIDTH - 372, y = 40;
    panel(shell, x, y, 332, 104, 24, 0, 0, 1);
    text(shell, FONT_SMALL, T("Bağlanan cihazın kodu"), x + 166, y + 28, 0.5f, 300, theme.soft, 1);
    text(shell, FONT_TITLE, shell->cast.code, x + 166, y + 68, 0.5f, 0, theme.strong, 1);
}

static void draw_cast_step(Shell *shell, float x, const char *title, const char *line) {
    panel(shell, x, 436, 358, 132, 22, 0, 0, 1);
    text(shell, FONT_HEAD, title, x + 179, 480, 0.5f, 320, theme.strong, 1);
    text(shell, FONT_SMALL, line, x + 179, 527, 0.5f, 326, theme.soft, 1);
}

/* An Android or Windows device wants to connect, or is about to. */
static void draw_cast_peer(Shell *shell) {
    CastUi *cast = &shell->cast;
    const float middle = UI_WIDTH / 2.0f;
    bool asking = cast->peer.state == DIRECT_ASKING;
    char line[200];
    art_shape(&shell->art, SPRITE_PANEL, middle - 66, 130, 132, 132, 32, (SDL_Color){140, 112, 255, 255}, (SDL_Color){96, 66, 232, 255}, 0, 1);
    art_glyph_icon(&shell->art, ICON_CAST, middle, 196, 84, 0, white, 1);
    text(shell, FONT_HERO, cast->peer.name[0] ? cast->peer.name : T("Bir cihaz"), middle, 328, 0.5f, 1000, theme.strong, 1);
    snprintf(line, sizeof(line), "%s", asking ? T("Ekranını burada göstermek istiyor.") : T("Bağlanıyor…"));
    text(shell, FONT_BODY, line, middle, 382, 0.5f, 1100, asking ? theme.amber : theme.soft, 1);
    text(shell, FONT_BODY, asking ? T("İzin vermek için OK, reddetmek için Geri tuşuna bas.") : T("Vazgeçmek için Geri tuşuna bas."), middle, 470, 0.5f, 1100, theme.muted, 1);
}

static void draw_receiver(Shell *shell) {
    CastUi *cast = &shell->cast;
    const float middle = UI_WIDTH / 2.0f;
    char line[160];
    screen_update(&cast->screen, shell->renderer);
    if (cast->width && cast->screen.texture) {
        /* As large as it fits. A phone that is held upright leaves black at both sides. */
        double scale = SDL_min((double)UI_WIDTH / cast->width, (double)UI_HEIGHT / cast->height);
        int width = (int)(cast->width * scale + 0.5), height = (int)(cast->height * scale + 0.5);
        fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, (SDL_Color){0, 0, 0, 255});
        SDL_RenderCopy(shell->renderer, cast->screen.texture, NULL, &(SDL_Rect){(UI_WIDTH - width) / 2, (UI_HEIGHT - height) / 2, width, height});
        return;
    }
    if (cast->music) {
        draw_cast_song(shell);
        return;
    }
    art_quiet(&shell->art, 0, quiet_dim(shell), 1);
    if (cast->code[0]) {
        draw_cast_code(shell);
        return;
    }
    if (cast->peer.state > DIRECT_READY) {
        draw_cast_peer(shell);
        return;
    }
    art_shape(&shell->art, SPRITE_PANEL, middle - 66, 84, 132, 132, 32, (SDL_Color){140, 112, 255, 255}, (SDL_Color){96, 66, 232, 255}, 0, 1);
    art_glyph_icon(&shell->art, ICON_CAST, middle, 150, 84, 0, white, 1);
    if (cast->state == CAST_OFFLINE || cast->state == CAST_FAILED) {
        bool offline = cast->state == CAST_OFFLINE;
        text(shell, FONT_HERO, offline ? T("Ağ Bağlantısı Yok") : T("FOS Cast Başlatılamadı"), middle, 282, 0.5f, 0, theme.strong, 1);
        text(shell, FONT_BODY, offline ? T("FOS TV'yi telefonunla aynı ağa bağla.") : T("Yeniden denemek için OK, çıkmak için Geri tuşuna bas."), middle, 338, 0.5f, 1100, theme.soft, 1);
        return;
    }
    text(shell, FONT_HERO, shell->options.name, middle, 278, 0.5f, 1000, theme.strong, 1);
    text(shell, FONT_BODY, cast->state == CAST_READY ? T("Bağlanmaya hazır") : T("Hazırlanıyor…"), middle, 330, 0.5f, 0, cast->state == CAST_READY ? theme.amber : theme.soft, 1);
    bool direct = cast->peer.state != DIRECT_OFF;
    draw_cast_step(shell, direct ? 81 : 461, "iPhone, iPad, Mac", T("Denetim Merkezi'nde Ekran Yansıtma"));
    if (direct) {
        draw_cast_step(shell, 461, "Android", T("Smart View, Yansıt veya Yayınla"));
        draw_cast_step(shell, 841, "Windows", T("Windows ve K tuşlarına birlikte bas"));
    }
    snprintf(line, sizeof(line), T("Sonra listeden \"%s\" seç. Apple cihazları FOS TV ile aynı ağda olmalı."), shell->options.name);
    text(shell, FONT_SMALL, line, middle, 624, 0.5f, 1150, theme.muted, 1);
}

#endif
