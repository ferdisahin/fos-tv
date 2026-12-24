#ifndef FOS_SETUP_H
#define FOS_SETUP_H

/*
 * The first start: a remote control, language, internet, time and a last page. Every page is a list of the
 * same items as in the settings, so the choices are made and stored in the same way.
 * Included by main.c after settings.h.
 */

#define SETUP_X 72
#define SETUP_W 460

/* The first sensible zone and Wi-Fi region for a language: indexes of zones and countries. */
static const struct { int zone; const char *country; } setup_places[LANGUAGE_COUNT] = {
    [LANGUAGE_TR] = {0, "TR"}, [LANGUAGE_EN] = {5, "GB"}, [LANGUAGE_DE] = {3, "DE"}, [LANGUAGE_ZH] = {12, "CN"},
};

static bool setup_online(const Shell *shell) {
    char address[INET_ADDRSTRLEN];
    return (interface_carrier("eth0") && interface_address("eth0", address, sizeof(address))) || shell->wifi_view.current[0];
}

/* The device has no clock of its own, so the time is wrong until the internet tells it. */
static bool setup_dated(void) {
    return time(NULL) > 1767225600;
}

static void setup_items(Shell *shell) {
    if (shell->setup == SETUP_REMOTE) {
        item_add(shell, ITEM_ACTION, SET_SETUP_NEXT, ICON_CHECK, T("İleri"), NULL); /* Not drawn: any other remote or keyboard goes on with it. */
        return;
    }
    if (shell->setup == SETUP_LANGUAGE) {
        for (int i = 0; i < LANGUAGE_COUNT; ++i) {
            Item *item = item_add(shell, ITEM_ACTION, SET_LANGUAGE, ICON_GLOBE, interface_languages[i].name, NULL);
            item->index = i;
            item->key = (uint64_t)i + 1;
        }
        return;
    }
    if (shell->setup == SETUP_NETWORK) {
        char address[INET_ADDRSTRLEN];
        item_add(shell, ITEM_ACTION, SET_SETUP_NEXT, ICON_CHECK, setup_online(shell) ? T("İleri") : T("Şimdilik Geç"), NULL);
        if (interface_carrier("eth0"))
            item_add(shell, ITEM_INFO, 0, ICON_GLOBE, "Ethernet", interface_address("eth0", address, sizeof(address)) ? address : T("Adres alınıyor…"));
        build_wifi(shell);
    } else if (shell->setup == SETUP_TIME) {
        item_add(shell, ITEM_ACTION, SET_SETUP_NEXT, ICON_CHECK, T("İleri"), NULL);
        build_time(shell);
    } else {
        item_add(shell, ITEM_ACTION, SET_SETUP_NEXT, ICON_PLAY, T("FOS TV'yi Kullanmaya Başla"), NULL);
        item_add(shell, ITEM_ACTION, SET_NAME, ICON_TV, T("Cihaz Adı"), shell->options.name);
        if (shell->shares.count < SHARE_LIMIT) item_add(shell, ITEM_ACTION, SET_SHARE_ADDRESS, ICON_FOLDER, T("Ağ Klasörü Ekle"), NULL);
        item_add(shell, ITEM_TOGGLE, SET_WEB, ICON_FILM, T("Film ve Müzik Bilgilerini İnternetten Al"), NULL)->on = shell->options.web;
        item_add(shell, ITEM_NOTE, 0, 0, T("Film ve dizi adları Vikipedi ve TVmaze sitelerinde aranır."), NULL);
    }
}

static void setup_page(Shell *shell, int page) {
    shell->setup = page;
    shell->item = 0;
    shell->item_count = 0;
    shell->item_focus = true;
    shell->item_scroll = (Spring){0, 0};
    shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
    settings_build(shell);
    if (page == SETUP_LANGUAGE)
        for (int i = 0; i < shell->item_count; ++i) if (shell->items[i].index == SDL_AtomicGet(&language_now)) shell->item = i;
}

static void setup_open(Shell *shell, int page) {
    page_open(shell, PAGE_HOME, 1);
    setup_page(shell, page);
}

static void setup_next(Shell *shell) {
    int language = SDL_AtomicGet(&language_now);
    if (shell->setup == SETUP_LANGUAGE && shell->options.zone < 0) {
        shell->options.zone = setup_places[language].zone;
        option_save(shell, "zone", shell->options.zone);
        zone_apply(shell->options.zone);
        tv_home(shell);
    }
    if (shell->setup < SETUP_READY) {
        setup_page(shell, shell->setup + 1);
        return;
    }
    option_save(shell, "setup_done", 1);
    shell->setup = SETUP_NONE;
    shell->item_focus = false;
    shell->item_count = 0;
    page_open(shell, PAGE_HOME, 1);
    shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

static bool setup_key(Shell *shell, SDL_Keycode key) {
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE || key == SDLK_LEFT) {
        if (shell->setup <= SETUP_LANGUAGE) return false;
        setup_page(shell, shell->setup - 1);
        return true;
    }
    if (key == SDLK_RIGHT) key = SDLK_RETURN;
    if (key != SDLK_UP && key != SDLK_DOWN && !is_enter(key)) return false;
    bool changed = handle_settings(shell, key);
    /* The page speaks the language under the marker. */
    if (shell->setup == SETUP_LANGUAGE && changed && !is_enter(key)) language_apply(shell, shell->items[shell->item].index);
    return changed;
}

/* The region decides which networks can be found, so it is set as soon as the Wi-Fi answers. */
static void setup_region(Shell *shell) {
    /* Once a network is joined there is nothing left to do here but to go on. */
    bool joined = shell->setup == SETUP_NETWORK && shell->wifi_view.current[0];
    if (joined && !shell->setup_joined && !shell->dialog.kind) {
        shell->item = 0;
        motion_start(shell);
    }
    shell->setup_joined = joined;
    if (shell->setup != SETUP_NETWORK || shell->region_asked || shell->wifi_view.state == WIFI_OFF) return;
    shell->region_asked = true;
    if (!shell->wifi_view.country[0] || strcmp(shell->wifi_view.country, "00") == 0)
        wifi_request(&shell->wifi, WIFI_COUNTRY, NULL, setup_places[SDL_AtomicGet(&language_now)].country);
}

/* A picture of a remote control. The two keys to hold light up together. */
static void draw_remote(Shell *shell, float x, float y) {
    static const SDL_Color body[2] = {{70, 72, 84, 255}, {38, 39, 47, 255}}, key = {24, 25, 31, 255}, ring = {92, 95, 110, 255};
    float beat = shell->lite ? 1 : 0.5f + 0.5f * sinf((float)(SDL_GetTicks64() % 1600) / 1600.0f * 6.2832f);
    Art *art = &shell->art;
    art_shape(art, SPRITE_PANEL, x, y, 168, 452, 60, body[0], body[1], 0, 1);
    art_shape(art, SPRITE_RING, x, y, 168, 452, 60, white, white, 0, 0.16f);
    art_shape(art, SPRITE_PANEL, x + 74, y + 18, 20, 6, 3, theme.amber, theme.amber, 0, 0.25f + 0.75f * beat);
    art_shape(art, SPRITE_PANEL, x + 18, y + 42, 132, 132, 66, ring, key, 0, 1);
    art_shape(art, SPRITE_PANEL, x + 54, y + 78, 60, 60, 30, body[0], body[1], 0, 1);
    for (int i = 0; i < 6; ++i) {
        float left = x + (i % 2 ? 94 : 26), top = y + 200 + 66 * (float)(i / 2);
        if (i < 2) {
            art_shape(art, SPRITE_GLOW, left, top, 48, 48, 24, theme.amber, theme.amber, 0, beat);
            art_shape(art, SPRITE_PANEL, left, top, 48, 48, 24, bright_top, bright_bottom, 0.10f * beat, 1);
            art_icon(art, i ? ICON_HOME : ICON_BACK, left + 12, top + 12, 24, ink, 1);
        } else art_shape(art, SPRITE_PANEL, left, top, 48, 48, 24, key, key, 0, 0.8f);
    }
}

/* Nobody can choose a language without a remote, so this page speaks all of them in turn. */
static void draw_setup_remote(Shell *shell) {
    const BluetoothView *view = &shell->bluetooth_view;
    int language = (SDL_AtomicGet(&language_now) + (int)((SDL_GetTicks64() - shell->page_changed) / 5000)) % LANGUAGE_COUNT;
    float fade = shell->lite ? 1 : fminf(1, (float)((SDL_GetTicks64() - shell->page_changed) % 5000) / 400.0f), y = 226;
    const char *title = text_in("Kumandanı bağla", language);
    art_quiet(&shell->art, 0, 0, 1);
    draw_brand(shell, SETUP_X, 92, 52, 1);
    paragraph(shell, FONT_TITLE, title, SETUP_X, y, 560, 2, theme.strong, fade);
    y += font_sizes[FONT_TITLE] * 1.4f * (text_width(shell, FONT_TITLE, title) > 560 ? 2 : 1);
    paragraph(shell, FONT_LABEL, text_in("Kumandada Geri ve Ana Sayfa tuşlarına birlikte bas ve basılı tut. Işığı yanıp sönünce bırak, gerisi kendiliğinden olur.", language),
              SETUP_X + 2, y + 6, 560, 5, theme.soft, fade);
    text(shell, FONT_HEAD, text_in(view->busy ? "Kumanda bağlanıyor…" : view->ready ? "Kumanda aranıyor…" : "Bluetooth başlatılıyor…", language), SETUP_X + 2, 560, 0, 0, theme.amber, fade);
    text(shell, FONT_SMALL, text_in("Başka bir kumanda veya klavye kullanıyorsan Enter'a bas", language), SETUP_X + 2, 600, 0, 0, theme.muted, fade);
    draw_remote(shell, 872, 134);
    if (shell->page_ease < 1) art_quiet(&shell->art, 0, 0, 1 - shell->page_ease);
}

static void draw_setup(Shell *shell) {
    if (shell->setup == SETUP_REMOTE) {
        draw_setup_remote(shell);
        return;
    }
    const char *title = T("FOS TV'ye hoş geldin"), *about = T("Dilini seç. Sonra ayarlardan değiştirebilirsin.");
    if (shell->setup == SETUP_NETWORK) {
        title = T("İnternete bağlan");
        about = interface_carrier("eth0") ? T("Kabloyla bağlısın. Wi-Fi seçmene gerek yok.") :
                T("Film bilgileri, canlı TV ve saat için internet gerekir. Filmlerini internetsiz de izleyebilirsin.");
    } else if (shell->setup == SETUP_TIME) {
        title = T("Tarih ve saat");
        about = setup_dated() ? T("Saat internetten kendiliğinden ayarlanır. Bulunduğun yeri seçmen yeterli.") :
                T("Saat henüz alınamadı. İnternet bağlanınca kendiliğinden düzelir.");
    } else if (shell->setup == SETUP_READY) {
        title = T("Her şey hazır");
        about = T("USB belleğini takabilir, bilgisayarındaki bir klasörü de ekleyebilirsin.");
    }
    art_quiet(&shell->art, 0, 0, 1);
    draw_brand(shell, SETUP_X, 92, 52, 1);

    /* Long titles take two lines. */
    int lines = text_width(shell, FONT_TITLE, title) > SETUP_W ? 2 : 1;
    float y = 226;
    paragraph(shell, FONT_TITLE, title, SETUP_X, y, SETUP_W, 2, theme.strong, 1);
    y += (float)lines * font_sizes[FONT_TITLE] * 1.4f;
    y += paragraph(shell, FONT_BODY, about, SETUP_X + 2, y, SETUP_W, 5, theme.soft, 1);
    if (shell->setup == SETUP_TIME && setup_dated()) {
        char clock[32], day[48];
        time_t now = time(NULL);
        struct tm *local = localtime(&now);
        clock_text(shell, clock, sizeof(clock));
        int language = SDL_AtomicGet(&language_now);
        const char *form = language == LANGUAGE_ZH ? "%Y年%m月%d日" : language == LANGUAGE_EN ? "%d/%m/%Y" : "%d.%m.%Y";
        if (!local || !strftime(day, sizeof(day), form, local)) day[0] = '\0';
        text(shell, FONT_HERO, clock, SETUP_X, y + 44, 0, 0, theme.strong, 1);
        text(shell, FONT_BODY, day, SETUP_X + 3, y + 92, 0, 0, theme.amber, 1);
    }
    for (int i = SETUP_LANGUAGE; i <= SETUP_READY; ++i) {
        bool here = i == shell->setup;
        SDL_Color color = here ? theme.strong : (SDL_Color){255, 255, 255, i < shell->setup ? 170 : 84};
        art_shape(&shell->art, SPRITE_PANEL, SETUP_X + 2 + 18.0f * (float)(i - SETUP_LANGUAGE) + (i > shell->setup ? 14 : 0), 626, here ? 22 : 8, 8, 4, color, color, 0, 1);
    }
    text(shell, FONT_SMALL, T("Enter  Seç     Esc  Geri"), SETUP_X + 2, 664, 0, 0, theme.muted, 1);

    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < shell->item_count; ++i)
            if ((i == shell->item) == (pass == 1)) draw_item(shell, &shell->items[i], shell->items[i].y - shell->item_scroll.value, i == shell->item);
    if (shell->page_ease < 1) art_quiet(&shell->art, 130, 0, 1 - shell->page_ease);
}

/* Whether this device was never set up. Older versions left settings but no mark. */
static bool setup_wanted(void) {
    static const char *const marks[] = {"setup_done", "language", "performance", "volume", "device_name", "zone", "wifi", "bluetooth", "resume", "watched", "film_web"};
    char directory[PATH_MAX - 32], path[PATH_MAX];
    if (!settings_directory(directory, sizeof(directory), true)) return false;
    for (int i = 0; i < COUNT_OF(marks); ++i)
        if (snprintf(path, sizeof(path), "%s/%s", directory, marks[i]) < (int)sizeof(path) && access(path, F_OK) == 0) return false;
    return true;
}

#endif
