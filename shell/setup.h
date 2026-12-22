#ifndef FOS_SETUP_H
#define FOS_SETUP_H

/*
 * The first start: language, internet, time and a last page. Every page is a list of the
 * same items as in the settings, so the choices are made and stored in the same way.
 * Included by main.c after settings.h.
 */

enum { SETUP_NONE, SETUP_LANGUAGE, SETUP_NETWORK, SETUP_TIME, SETUP_READY };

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
    if (shell->setup == SETUP_LANGUAGE) {
        for (int i = 0; i < LANGUAGE_COUNT; ++i) {
            if (!language_shown(i)) continue;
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
        item_add(shell, ITEM_TOGGLE, SET_WEB, ICON_FILM, T("Film Bilgilerini İnternetten Al"), NULL)->on = shell->options.web;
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

static void setup_open(Shell *shell) {
    page_open(shell, PAGE_HOME, 1);
    setup_page(shell, SETUP_LANGUAGE);
}

static void setup_next(Shell *shell) {
    int language = SDL_AtomicGet(&language_now);
    if (shell->setup == SETUP_LANGUAGE && shell->options.zone < 0) {
        shell->options.zone = setup_places[language].zone;
        option_save(shell, "zone", shell->options.zone);
        zone_apply(shell->options.zone);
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
        if (shell->setup == SETUP_LANGUAGE) return false;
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

static void draw_setup(Shell *shell) {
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
    art_backdrop(&shell->art, 0, 0.45f, 1);
    art_icon(&shell->art, ICON_PLAY, SETUP_X - 4, 70, 40, amber, 1);
    float x = SETUP_X + 44;
    x += text(shell, FONT_TITLE, "fos", x, 90, 0, 0, white, 1);
    text(shell, FONT_CLOCK, "TV", x + 8, 92, 0, 0, soft, 1);

    /* Long titles take two lines. */
    int lines = text_width(shell, FONT_TITLE, title) > SETUP_W ? 2 : 1;
    float y = 226;
    paragraph(shell, FONT_TITLE, title, SETUP_X, y, SETUP_W, 2, white, 1);
    y += (float)lines * font_sizes[FONT_TITLE] * 1.4f;
    y += paragraph(shell, FONT_BODY, about, SETUP_X + 2, y, SETUP_W, 5, soft, 1);
    if (shell->setup == SETUP_TIME && setup_dated()) {
        char clock[32], day[48];
        time_t now = time(NULL);
        struct tm *local = localtime(&now);
        clock_text(shell, clock, sizeof(clock));
        int language = SDL_AtomicGet(&language_now);
        const char *form = language == LANGUAGE_ZH ? "%Y年%m月%d日" : language == LANGUAGE_EN ? "%d/%m/%Y" : "%d.%m.%Y";
        if (!local || !strftime(day, sizeof(day), form, local)) day[0] = '\0';
        text(shell, FONT_HERO, clock, SETUP_X, y + 44, 0, 0, white, 1);
        text(shell, FONT_BODY, day, SETUP_X + 3, y + 92, 0, 0, amber, 1);
    }
    for (int i = SETUP_LANGUAGE; i <= SETUP_READY; ++i) {
        bool here = i == shell->setup;
        SDL_Color color = here ? white : (SDL_Color){255, 255, 255, i < shell->setup ? 170 : 84};
        art_shape(&shell->art, SPRITE_PANEL, SETUP_X + 2 + 18.0f * (float)(i - 1) + (i > shell->setup ? 14 : 0), 626, here ? 22 : 8, 8, 4, color, color, 0, 1);
    }
    text(shell, FONT_SMALL, T("Enter  Seç     Esc  Geri"), SETUP_X + 2, 664, 0, 0, muted, 1);

    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < shell->item_count; ++i)
            if ((i == shell->item) == (pass == 1)) draw_item(shell, &shell->items[i], shell->items[i].y - shell->item_scroll.value, i == shell->item);
    if (shell->page_ease < 1) art_backdrop(&shell->art, 130, 0.45f, 1 - shell->page_ease);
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
