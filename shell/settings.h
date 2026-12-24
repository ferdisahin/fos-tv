#ifndef FOS_SETTINGS_H
#define FOS_SETTINGS_H

/*
 * Settings pages. Each tab is a list of items built from the current state, so
 * drawing, scrolling and key handling are shared. Included by main.c after ui.h.
 */

#define ITEM_H 54
#define DIALOG_ROWS 7
#define KEYBOARD_COLUMNS 10
#define KEYBOARD_ACTIONS 6

/* The pages of the first start, see setup.h. */
enum { SETUP_NONE, SETUP_REMOTE, SETUP_LANGUAGE, SETUP_NETWORK, SETUP_TIME, SETUP_READY };

enum {
    SET_NOTHING, SET_WIFI, SET_NETWORK, SET_COUNTRY, SET_BLUETOOTH, SET_REMOTE, SET_DEVICE, SET_VOLUME, SET_MUTE, SET_OUTPUT,
    SET_SAVER, SET_SAVER_LOOK, SET_THEME, SET_BACKDROP, SET_PERFORMANCE, SET_NAME, SET_ZONE, SET_CLOCK, SET_RESUME, SET_CLEAR_HISTORY, SET_CAST, SET_PHONE,
    SET_CLEAR_PICTURES, SET_RESET, SET_SLEEP, SET_POWEROFF, SET_RESTART, SET_SECRET, SET_PAIRING, SET_LANGUAGE, SET_SETUP, SET_SETUP_NEXT,
    SET_PROFILE, SET_PROFILE_ADD, SET_PROFILE_NAME, SET_PROFILE_REMOVE, SET_PIN, SET_KIDS_PLACE,
    SET_LIVE_SEARCH, SET_LIVE_CHANNEL, SET_LIVE_VIEW, SET_LIVE_LISTS, SET_LIVE_SOURCE, SET_LIVE_FILE, SET_LIVE_ADDRESS, SET_LIVE_GUIDE, SET_LIVE_HOME,
    SET_LIVE_RECORD, SET_LIVE_RECORD_END, SET_LIVE_RECORDING, SET_LIVE_RECORDING_REMOVE,
    SET_FILM_SEARCH, SET_FILM_NAME, SET_SHARE_ADDRESS, SET_SHARE_FOLDER, SET_SHARE_USER, SET_SHARE_PASSWORD, SET_SHARE, SET_SHARE_FORM, SET_WEB, SET_SOUNDS, SET_NEWS, SET_INTRO, SET_SURROUND, SET_MATCH,
    SET_APP_INSTALL, SET_APP_OPEN, SET_APP_ON, SET_APP_FIELD, SET_APP_REMOVE, SET_APP_SEARCH, SET_TILE_MENU, SET_TILE_REMOVE, SET_SUBTITLE_WAIT, SET_SUBTITLE_PICK,
    SET_HISTORY_LINK, SET_HISTORY_LEAVE, SET_WEB_MENU, SET_WEB_ADDRESS, SET_WEB_FIELD, SET_WEB_CHOICE, SET_WEB_CONFIRM, SET_WEB_CLEAR,
    SET_USB, SET_DISPLAY, SET_DISPLAY_KEEP, SET_MARGIN, SET_UPDATE, SET_UPDATE_BACK,
    SET_WEATHER, SET_WEATHER_PLACE, SET_WEATHER_UNIT, SET_WEATHER_NAME, SET_WEATHER_PICK, SET_ABOUT,
    SET_DISC_KIND, SET_DISC_NAME, SET_DISC_PLACE, SET_DISC_CANCEL, SET_GAME_START, SET_GAME_MENU,
    SET_MUSIC_SEARCH, SET_MUSIC_NAME, SET_MUSIC_RECENT, SET_MUSIC_SONG, SET_MUSIC_ADD, SET_MUSIC_LIST, SET_MUSIC_LIST_NEW, SET_MUSIC_LIST_NAME, SET_MUSIC_LIST_REMOVE
};

static const char *preferences[] = {"Otomatik", "Hafif", "Standart"};
#define SETTINGS_TAB_SYSTEM 7
#define SETTINGS_TAB_ABOUT 9
static const char *settings_tabs[SETTINGS_COUNT] = {"Ağ", "Bluetooth", "Ses", "Görüntü", "Genel", "Profiller", "Depolama", "Sistem", "Güç", "Hakkında"};
static const Icon settings_icons[SETTINGS_COUNT] = {
    ICON_WIFI, ICON_BLUETOOTH, ICON_SPEAKER, ICON_DISPLAY, ICON_GEAR, ICON_PERSON, ICON_DISK, ICON_CHIP, ICON_POWER, ICON_INFO
};

static const char *settings_about[SETTINGS_COUNT] = {
    "Wi-Fi, kablolu ağ ve bağlantı bilgileri", "Kumanda, kulaklık, hoparlör ve klavye", "Ses düzeyi, ses çıkışı ve tuş sesleri",
    "Görüntü modu, ekran koruyucu ve arka plan", "Dil, saat, cihaz adı ve izleme", "Kim izliyor, çocuk kilidi ve PIN", "Boş alan ve ağ klasörleri", "Sürüm, güncelleme ve cihaz bilgileri",
    "Uyku zamanlayıcısı, yeniden başlatma ve kapatma", "Proje, kaynak kodu ve lisanslar"
};

static const int saver_minutes[] = {0, 3, 5, 10, 20, 30};
static const int sleep_minutes[] = {0, 15, 30, 60, 90, 120};
static const char *saver_looks[] = {"Fotoğraflar", "Saat"}; /* See SaverLook. */
static const char *themes[] = {"Koyu", "Açık", "Otomatik"};
static const char *backdrops[] = {"Canlı", "Yumuşak", "Karanlık"};
static const struct { const char *code; const char *name; } countries[] = {
    {"TR", "Türkiye"}, {"DE", "Almanya"}, {"AT", "Avusturya"}, {"AZ", "Azerbaycan"}, {"BE", "Belçika"}, {"FR", "Fransa"},
    {"NL", "Hollanda"}, {"GB", "Birleşik Krallık"}, {"CH", "İsviçre"}, {"US", "ABD"}, {"CN", "Çin"},
};
static const struct { const char *name; const char *rule; const char *country; } zones[] = {
    {"İstanbul", "<+03>-3", "TR"}, {"Lefkoşa", "EET-2EEST,M3.5.0/3,M10.5.0/4", "CY"}, {"Atina", "EET-2EEST,M3.5.0/3,M10.5.0/4", "GR"},
    {"Berlin", "CET-1CEST,M3.5.0,M10.5.0/3", "DE"}, {"Paris", "CET-1CEST,M3.5.0,M10.5.0/3", "FR"}, {"Londra", "GMT0BST,M3.5.0/1,M10.5.0", "GB"},
    {"Bakü", "<+04>-4", "AZ"}, {"Dubai", "<+04>-4", "AE"}, {"Tokyo", "JST-9", "JP"}, {"New York", "EST5EDT,M3.2.0,M11.1.0", "US"},
    {"Los Angeles", "PST8PDT,M3.2.0,M11.1.0", "US"}, {"UTC", "UTC0", ""}, {"Şanghay", "CST-8", "CN"},
};
#define COUNT_OF(list) ((int)(sizeof(list) / sizeof((list)[0])))

static void notice(Shell *shell, const char *message) {
    snprintf(shell->notice, sizeof(shell->notice), "%s", message);
    shell->notice_until = SDL_GetTicks64() + 4500;
}

/* Preferences */

static void zone_apply(int zone) {
    if (zone < 0) return; /* Keep the system default until a zone is chosen. */
    SDL_setenv("TZ", zones[zone].rule, 1);
    tzset();
}

static bool app_page_open(const Shell *shell);
static float paragraph(Shell *shell, int font, const char *value, float x, float y, int width, int lines, SDL_Color color, float alpha);
static void app_detail_close(Shell *shell);
static void tiles_collect(Shell *shell);
static void build_app(Shell *shell);
static void app_activate(Shell *shell, const Item *item);
static void app_accept(Shell *shell, const Dialog *done);
static void app_typed(Shell *shell, int id, const char *typed, uint64_t subject);
static bool apps_sync(Shell *shell);
static bool history_sync(Shell *shell);
static void history_link_close(Shell *shell);
static void draw_history_code(Shell *shell, float y);
static void subtitle_cancel(Shell *shell);
static void build_usb(Shell *shell);
static void build_screen(Shell *shell);
static void build_updates(Shell *shell);
static void margin_apply(const Shell *shell);
static bool device_sync(Shell *shell);
static void device_activate(Shell *shell, const Item *item);
static void device_accept(Shell *shell, const Dialog *done);
static void build_weather(Shell *shell);
static void build_about(Shell *shell);
static bool draw_about_code(Shell *shell, float middle);
static void weather_apply(Shell *shell);
static bool weather_sync(Shell *shell);
static void tv_home(Shell *shell);
static void weather_activate(Shell *shell, const Item *item);
static void weather_accept(Shell *shell, const Dialog *done);
static void weather_typed(Shell *shell, const char *name);
static void disc_accept(Shell *shell, const Dialog *done);
static void games_accept(Shell *shell, const Dialog *done);
static void disc_typed(Shell *shell, const char *name);

static void language_apply(Shell *shell, int language) {
    SDL_AtomicSet(&language_now, language);
    apps_reload(&shell->apps); /* Their names come in every language. */
    motion_start(shell);
}

static void options_load(Shell *shell) {
    Options *options = &shell->options;
    char language[8];
    int spoken = settings_text("language", language, sizeof(language)) ? language_find(language) : LANGUAGE_TR;
    SDL_AtomicSet(&language_now, spoken < 0 ? LANGUAGE_EN : spoken);
    options->wifi = settings_number("wifi", 1, 0, 1);
    options->bluetooth = settings_number("bluetooth", 1, 0, 1);
    options->saver = settings_number("screensaver", 10, 0, 240);
    options->saver_look = settings_number("saver_look", SAVER_PHOTOS, 0, COUNT_OF(saver_looks) - 1);
    options->backdrop = settings_number("backdrop", 0, 0, COUNT_OF(backdrops) - 1);
    options->theme = settings_number("theme", THEME_DARK, 0, THEME_COUNT - 1);
    options->clock12 = settings_number("clock12", 0, 0, 1);
    options->resume = settings_number("resume_row", 1, 0, 1);
    options->web = settings_number("film_web", 1, 0, 1);
    options->music_web = settings_number("music_web", options->web, 0, 1); /* Once it was the same setting. */
    options->covers = settings_number("game_covers", options->web, 0, 1);
    options->faces = settings_number("music_faces", 1, 0, 1);
    options->repeat = settings_number("music_repeat", REPEAT_OFF, REPEAT_OFF, REPEAT_ONE);
    options->lyrics = settings_number("music_lyrics", 1, 0, 1);
    options->sounds = settings_number("key_sounds", 1, 0, 1);
    options->cast = settings_number("cast_always", 1, 0, 1);
    options->phone = settings_number("phone", 1, 0, 1);
    options->news = settings_number("update_news", 1, 0, 1);
    options->weather = settings_number("weather", WEATHER_HERE, WEATHER_OFF, WEATHER_CHOSEN);
    options->fahrenheit = settings_number("weather_fahrenheit", 0, 0, 1);
    options->intro = settings_number("intro_skip", 1, 0, 1);
    options->surround = settings_number("surround", 0, 0, 1);
    options->match = settings_number("match_rate", 0, 0, 1);
    options->margin = settings_number("screen_margin", 0, 0, MARGIN_LIMIT);
    player_surround = options->surround;
    player_match = options->match;
    options->zone = settings_number("zone", -1, 0, COUNT_OF(zones) - 1);
    if (!settings_text("device_name", options->name, sizeof(options->name)))
        snprintf(options->name, sizeof(options->name), "FOS TV");
    settings_text("audio_output", options->speaker, sizeof(options->speaker));
    zone_apply(options->zone);
}

static void option_save(Shell *shell, const char *name, int value) {
    if (!settings_save_number(name, value)) notice(shell, T("Ayar kaydedilemedi."));
}

/* Tell the threads what they may look up. */
static void web_apply(Shell *shell) {
    SDL_AtomicSet(&shell->films.web, shell->options.web);
    SDL_AtomicSet(&shell->films.music_web, shell->options.music_web);
    SDL_AtomicSet(&shell->films.music_faces, shell->options.faces);
}

/* The chosen speaker while it is connected, or NULL for the television. */
static const BluetoothDevice *active_speaker(const Shell *shell) {
    if (!shell->options.speaker[0]) return NULL;
    for (int i = 0; i < shell->bluetooth_view.count; ++i) {
        const BluetoothDevice *device = &shell->bluetooth_view.devices[i];
        if (device->connected && strcmp(device->address, shell->options.speaker) == 0) return device;
    }
    return NULL;
}

/* Items */

static Item *item_add(Shell *shell, ItemKind kind, int id, Icon icon, const char *title, const char *value) {
    if (shell->item_count == ITEM_LIMIT) return &shell->items[ITEM_LIMIT - 1];
    Item *item = &shell->items[shell->item_count++];
    memset(item, 0, sizeof(*item));
    item->kind = kind;
    item->id = id;
    item->icon = icon;
    item->level = -1;
    snprintf(item->title, sizeof(item->title), "%s", title);
    snprintf(item->value, sizeof(item->value), "%.159s", value ? value : "");
    item->height = kind == ITEM_SECTION ? 48 : kind == ITEM_NOTE ? 36 : ITEM_H + 6;
    return item;
}

static bool item_focusable(const Item *item) {
    return item->kind != ITEM_SECTION && item->kind != ITEM_NOTE;
}

static bool interface_address(const char *name, char *address, size_t size) {
    struct ifaddrs *interfaces;
    bool found = false;
    if (getifaddrs(&interfaces) != 0) return false;
    for (struct ifaddrs *entry = interfaces; entry && !found; entry = entry->ifa_next) {
        if (!entry->ifa_addr || entry->ifa_addr->sa_family != AF_INET || strcmp(entry->ifa_name, name) != 0) continue;
        found = inet_ntop(AF_INET, &((struct sockaddr_in *)entry->ifa_addr)->sin_addr, address, (socklen_t)size) != NULL;
    }
    freeifaddrs(interfaces);
    return found;
}

static bool interface_carrier(const char *name) {
    char path[96];
    snprintf(path, sizeof(path), "/sys/class/net/%s/carrier", name);
    FILE *file = fopen(path, "r");
    int value = 0;
    if (!file) return false;
    if (fscanf(file, "%d", &value) != 1) value = 0;
    fclose(file);
    return value == 1;
}

static void build_wifi(Shell *shell) {
    const WifiView *view = &shell->wifi_view;
    item_add(shell, ITEM_TOGGLE, SET_WIFI, ICON_WIFI, T("Wi-Fi"), NULL)->on = shell->options.wifi;
    if (shell->options.wifi && view->state == WIFI_OFF) {
        item_add(shell, ITEM_NOTE, 0, 0, SDL_GetTicks64() - shell->wifi_since > 20000 ?
                 T("Wi-Fi hizmetine ulaşılamıyor.") : T("Wi-Fi başlatılıyor…"), NULL);
    } else if (shell->options.wifi) {
        for (int i = 0; i < view->count; ++i) {
            const WifiNetwork *network = &view->networks[i];
            bool joining = view->state == WIFI_JOINING && strcmp(view->target, network->name) == 0;
            const char *state = joining ? T("Bağlanıyor…") : network->connected ? T("Bağlı") :
                                network->signal <= -200 ? T("Kapsama dışında") : network->saved >= 0 ? T("Kayıtlı") :
                                network->unsupported ? T("Desteklenmiyor") : network->secure ? "" : T("Açık ağ");
            int signal = network->signal;
            Icon icon = signal > -60 ? ICON_WIFI : signal > -72 ? ICON_WIFI_FAIR : ICON_WIFI_WEAK;
            Item *item = item_add(shell, ITEM_ACTION, SET_NETWORK, icon, network->name, state);
            item->index = i;
            item->locked = network->secure;
            item->on = network->connected;
            item->key = catalog_key(network->name, (unsigned long long)network->ssid_length);
        }
        if (!view->count) item_add(shell, ITEM_NOTE, 0, 0, view->scanned ? T("Yakında ağ bulunamadı.") : T("Ağlar aranıyor…"), NULL);
        const char *country = view->country;
        for (int i = 0; i < COUNT_OF(countries); ++i)
            if (strcmp(countries[i].code, view->country) == 0) country = T(countries[i].name);
        item_add(shell, ITEM_ACTION, SET_COUNTRY, ICON_GLOBE, T("Wi-Fi Bölgesi"), country[0] ? country : T("Seçilmedi"));
    }
}

static void build_network(Shell *shell) {
    char address[INET_ADDRSTRLEN];
    item_add(shell, ITEM_SECTION, 0, 0, T("Wi-Fi"), NULL);
    build_wifi(shell);
    item_add(shell, ITEM_SECTION, 0, 0, T("Bağlantı"), NULL);
    bool cable = interface_carrier("eth0");
    item_add(shell, ITEM_INFO, 0, ICON_GLOBE, "Ethernet", !cable ? T("Kablo takılı değil") :
             interface_address("eth0", address, sizeof(address)) ? address : T("Adres alınıyor…"));
    item_add(shell, ITEM_INFO, 0, ICON_WIFI, T("Wi-Fi Adresi"), interface_address("wlan0", address, sizeof(address)) ? address :
             shell->wifi_view.current[0] ? T("Adres alınıyor…") : T("Bağlı değil"));
}

static Icon device_icon(const BluetoothDevice *device) {
    if (device->audio) return ICON_SPEAKER;
    return device->input ? ICON_KEYBOARD : strcmp(device->icon, "video-display") == 0 ? ICON_TV : ICON_BLUETOOTH;
}

static void build_bluetooth(Shell *shell) {
    const BluetoothView *view = &shell->bluetooth_view;
    item_add(shell, ITEM_SECTION, 0, 0, T("Bluetooth"), NULL);
    item_add(shell, ITEM_TOGGLE, SET_BLUETOOTH, ICON_BLUETOOTH, T("Bluetooth"), NULL)->on = shell->options.bluetooth;
    if (!shell->options.bluetooth) {
        item_add(shell, ITEM_NOTE, 0, 0, T("Kulaklık, hoparlör, klavye ve kumanda bağlamak için aç."), NULL);
        return;
    }
    if (!view->ready) {
        item_add(shell, ITEM_NOTE, 0, 0, SDL_GetTicks64() - shell->bluetooth_since > 25000 ?
                 T("Bluetooth hizmetine ulaşılamıyor.") : T("Bluetooth başlatılıyor…"), NULL);
        return;
    }
    bool searching = shell->remote_until > SDL_GetTicks64();
    item_add(shell, ITEM_ACTION, SET_REMOTE, ICON_KEYBOARD, T("Kumanda Ekle"), searching ? T("Aranıyor…") : NULL);
    if (searching) item_add(shell, ITEM_NOTE, 0, 0, T("Kumandada Geri ve Ana Sayfa tuşlarına birlikte, ışığı yanıp sönene kadar bas. Gerisi kendiliğinden olur."), NULL);
    for (int paired = 1; paired >= 0; --paired) {
        bool heading = false;
        for (int i = 0; i < view->count; ++i) {
            const BluetoothDevice *device = &view->devices[i];
            if (device->paired != paired) continue;
            if (!heading) item_add(shell, ITEM_SECTION, 0, 0, paired ? T("Cihazların") : T("Yakındaki Cihazlar"), NULL);
            heading = true;
            bool target = view->busy && strcmp(view->target, device->name) == 0;
            Item *item = item_add(shell, ITEM_ACTION, SET_DEVICE, device_icon(device), device->name,
                                  target ? T("Bağlanıyor…") : device->connected ? T("Bağlı") : paired ? T("Bağlı değil") : "");
            item->index = i;
            item->on = device->connected;
            item->key = catalog_key(device->address, 0);
        }
        if (!paired) {
            if (!heading) item_add(shell, ITEM_SECTION, 0, 0, T("Yakındaki Cihazlar"), NULL);
            item_add(shell, ITEM_NOTE, 0, 0, T("Aranıyor… Bağlamak istediğin cihazı eşleştirme moduna al."), NULL);
        }
    }
}

static void build_sound(Shell *shell) {
    char value[128];
    item_add(shell, ITEM_SECTION, 0, 0, T("Ses"), NULL);
    snprintf(value, sizeof(value), T("%%%d"), shell->volume);
    item_add(shell, ITEM_SLIDER, SET_VOLUME, ICON_SPEAKER, T("Ses Düzeyi"), value)->level = shell->volume;
    item_add(shell, ITEM_TOGGLE, SET_MUTE, ICON_SPEAKER, T("Sessiz"), NULL)->on = shell->muted;
    item_add(shell, ITEM_TOGGLE, SET_SOUNDS, ICON_KEYBOARD, T("Tuş Sesleri"), NULL)->on = shell->options.sounds;
    SurroundSink sink;
    bool offered = surround_read(&sink) && sink.dolby >= 6;
    if (offered || shell->options.surround) {
        item_add(shell, ITEM_TOGGLE, SET_SURROUND, ICON_SPEAKER, T("Filmlerde 5.1 Ses"), NULL)->on = shell->options.surround;
        item_add(shell, ITEM_NOTE, 0, 0, offered ? T("TV'ye ARC veya optik kabloyla bağlı bir ses sistemin varsa aç. Ses gelmezse kapat.") :
                 T("Bağlı TV 5.1 ses aldığını bildirmiyor. Ses gelmezse kapat."), NULL);
    }
    const char *output = T("Televizyon (HDMI)");
    bool waiting = shell->options.speaker[0] && !active_speaker(shell);
    for (int i = 0; i < shell->bluetooth_view.count; ++i)
        if (strcmp(shell->bluetooth_view.devices[i].address, shell->options.speaker) == 0) output = shell->bluetooth_view.devices[i].name;
    item_add(shell, ITEM_ACTION, SET_OUTPUT, ICON_TV, T("Ses Çıkışı"), output);
    if (waiting) item_add(shell, ITEM_NOTE, 0, 0, T("Seçili hoparlör bağlı değil. Ses şimdilik televizyondan çıkıyor."), NULL);
    else if (shell->remote.enabled && !active_speaker(shell))
        item_add(shell, ITEM_NOTE, 0, 0, T("Uzak ekranda ses iletilmez. Televizyon veya Bluetooth hoparlör gerekir."), NULL);
}

static void minutes_label(int minutes, char *value, size_t size) {
    if (!minutes) snprintf(value, size, T("Kapalı"));
    else if (minutes % 60 == 0) snprintf(value, size, T("%d saat"), minutes / 60);
    else snprintf(value, size, T("%d dakika"), minutes);
}

static const char *display_driver(const Shell *shell) {
    if (shell->remote.enabled) return "FOS native";
    const char *driver = SDL_GetCurrentVideoDriver();
    return driver ? driver : "unknown";
}

static void build_display(Shell *shell) {
    char value[128];
    int width = 0, height = 0;
    item_add(shell, ITEM_SECTION, 0, 0, T("Görüntü"), NULL);
    build_screen(shell);
    minutes_label(shell->options.saver, value, sizeof(value));
    item_add(shell, ITEM_ACTION, SET_SAVER, ICON_MOON, T("Ekran Koruyucu"), value);
    if (shell->options.saver) item_add(shell, ITEM_ACTION, SET_SAVER_LOOK, ICON_PHOTO, T("Ekran Koruyucuda"), T(saver_looks[shell->options.saver_look]));
    item_add(shell, ITEM_ACTION, SET_THEME, ICON_MOON, T("Görünüm"), T(themes[shell->options.theme]));
    if (!shell->light) item_add(shell, ITEM_ACTION, SET_BACKDROP, ICON_DISPLAY, T("Arka Plan"), T(backdrops[shell->options.backdrop]));
    item_add(shell, ITEM_ACTION, SET_PERFORMANCE, ICON_GAUGE, T("Performans Modu"), T(preferences[shell->preference]));
    item_add(shell, ITEM_NOTE, 0, 0, shell->lite ? T("Şu an animasyonlar kapalı.") : T("Şu an animasyonlar açık."), NULL);
#ifdef FOS_HAVE_GSTREAMER
    if (screen_video.ready) {
        item_add(shell, ITEM_TOGGLE, SET_MATCH, ICON_FILM, T("TV'yi Filmin Hızına Geçir"), NULL)->on = shell->options.match;
        item_add(shell, ITEM_NOTE, 0, 0, T("Filmler saniyede 24 karedir. Hareketler daha düzgün olur, ama ekran film başlarken ve biterken bir an kararır."), NULL);
    }
#endif
    item_add(shell, ITEM_SECTION, 0, 0, T("Ekran Bilgisi"), NULL);
    SDL_GetRendererOutputSize(shell->renderer, &width, &height);
    snprintf(value, sizeof(value), "%d × %d", width, height);
    item_add(shell, ITEM_INFO, 0, ICON_DISPLAY, T("Çözünürlük"), value);
    item_add(shell, ITEM_INFO, 0, ICON_TV, T("Çıkış"), shell->remote.enabled ? T("Uzak ekran") : display_driver(shell));
    if (shell->cec.fd >= 0) {
        bool heard = SDL_AtomicGet(&shell->cec.answered) > 0;
        item_add(shell, ITEM_INFO, 0, ICON_TV, T("TV Kumandası (HDMI-CEC)"), heard ? T("Bağlı") : T("TV yanıt vermiyor"));
        if (!heard) item_add(shell, ITEM_NOTE, 0, 0, T("Televizyonun ayarlarından HDMI-CEC özelliğini aç. Adı markaya göre değişir: T-Link, Anynet+, Simplink…"), NULL);
    }
}

static void build_time(Shell *shell) {
    item_add(shell, ITEM_ACTION, SET_ZONE, ICON_GLOBE, T("Saat Dilimi"), T(zones[shell->options.zone < 0 ? 0 : shell->options.zone].name));
    item_add(shell, ITEM_TOGGLE, SET_CLOCK, ICON_CLOCK, T("24 Saat Biçimi"), NULL)->on = !shell->options.clock12;
}

static void build_general(Shell *shell) {
    item_add(shell, ITEM_SECTION, 0, 0, T("Genel"), NULL);
    item_add(shell, ITEM_ACTION, SET_LANGUAGE, ICON_GLOBE, T("Dil"), interface_languages[SDL_AtomicGet(&language_now)].name);
    item_add(shell, ITEM_ACTION, SET_NAME, ICON_TV, T("Cihaz Adı"), shell->options.name);
    item_add(shell, ITEM_ACTION, SET_PHONE, ICON_KEYBOARD, T("Telefonla Kumanda"), shell->options.phone ? NULL : T("Kapalı"));
    build_time(shell);
    build_weather(shell);
    item_add(shell, ITEM_SECTION, 0, 0, T("İzleme"), NULL);
    item_add(shell, ITEM_TOGGLE, SET_RESUME, ICON_PLAY, T("Kaldığın Yerden Devam Et"), NULL)->on = shell->options.resume;
    item_add(shell, ITEM_TOGGLE, SET_INTRO, ICON_NEXT, T("Dizilerde İntroyu Atla"), NULL)->on = shell->options.intro;
    item_add(shell, ITEM_NOTE, 0, 0, T("TV boştayken bölümlerin ortak müziği bulunur. Bölüm oynarken bir düğme çıkar."), NULL);
    item_add(shell, ITEM_TOGGLE, SET_WEB, ICON_FILM, T("Film Bilgilerini İnternetten Al"), NULL)->on = shell->options.web;
    item_add(shell, ITEM_NOTE, 0, 0, SDL_AtomicGet(&shell->films.app_on) ? T("Film ve dizi adları yüklü uygulamada, Vikipedi ve TVmaze sitelerinde aranır.") :
             T("Film ve dizi adları Vikipedi ve TVmaze sitelerinde aranır."), NULL);
    if (cast_app(shell)) {
        item_add(shell, ITEM_TOGGLE, SET_CAST, ICON_CAST, T("FOS Cast Hep Açık"), NULL)->on = shell->options.cast;
        item_add(shell, ITEM_NOTE, 0, 0, T("Telefonlar TV'yi her zaman görür. Bağlanınca ekran kendiliğinden açılır."), NULL);
    }
    char value[64];
    snprintf(value, sizeof(value), shell->resume.count ? T("%d video") : T("Boş"), shell->resume.count);
    item_add(shell, ITEM_ACTION, SET_CLEAR_HISTORY, ICON_RESTART, T("İzleme Geçmişini Temizle"), value);
    item_add(shell, ITEM_SECTION, 0, 0, T("Kurulum ve Sıfırlama"), NULL);
    item_add(shell, ITEM_ACTION, SET_SETUP, ICON_GEAR, T("Kurulum Ekranını Aç"), NULL);
    item_add(shell, ITEM_ACTION, SET_RESET, ICON_RESTART, T("Ayarları Sıfırla"), NULL);
}

static bool pictures_path(char *path, size_t size, const char *kind) {
    const char *cache = getenv("FOS_CACHE_DIR");
    return cache && *cache && snprintf(path, size, "%s/%s", cache, kind) < (int)size;
}

/* Add up the cached pictures, or delete them. */
static double pictures_visit_one(bool remove, const char *kind) {
    char path[PATH_MAX], child[PATH_MAX];
    DIR *directory = pictures_path(path, sizeof(path), kind) ? opendir(path) : NULL;
    double bytes = 0;
    struct dirent *entry;
    if (!directory) return 0;
    while ((entry = readdir(directory))) {
        struct stat status;
        if (entry->d_name[0] == '.' || snprintf(child, sizeof(child), "%s/%s", path, entry->d_name) >= (int)sizeof(child) ||
            lstat(child, &status) != 0 || !S_ISREG(status.st_mode)) continue;
        bytes += (double)status.st_size;
        if (remove) unlink(child);
    }
    closedir(directory);
    return bytes;
}

static double pictures_visit(bool remove) {
    return pictures_visit_one(remove, "pictures") + pictures_visit_one(remove, "posters") + pictures_visit_one(remove, "scenes") + pictures_visit_one(remove, "faces") + pictures_visit_one(remove, "covers") + pictures_visit_one(remove, "lyrics") + pictures_visit_one(remove, "boxes");
}

static void storage_item(Shell *shell, Icon icon, const char *title, const char *path) {
    struct statvfs status;
    char value[96];
    if (statvfs(path, &status) != 0 || !status.f_blocks) return;
    double total = (double)status.f_blocks * status.f_frsize / 1e9, left = (double)status.f_bavail * status.f_frsize / 1e9;
    if (total < 1) snprintf(value, sizeof(value), T("%.0f MB boş / %.0f MB"), left * 1000, total * 1000);
    else snprintf(value, sizeof(value), T("%.1f GB boş / %.1f GB"), left, total);
    item_add(shell, ITEM_INFO, 0, icon, title, value)->level = (int)((1 - left / total) * 100);
}

static void build_storage(Shell *shell) {
    char root[PATH_MAX], value[64];
    library_root(root, sizeof(root));
    item_add(shell, ITEM_SECTION, 0, 0, T("Bu Cihaz"), NULL);
    storage_item(shell, ICON_DISK, T("Veri Alanı"), root);
    snprintf(value, sizeof(value), "%.1f MB", pictures_visit(false) / 1e6);
    item_add(shell, ITEM_ACTION, SET_CLEAR_PICTURES, ICON_FILM, T("Afiş ve Küçük Resimleri Temizle"), value);
    item_add(shell, ITEM_SECTION, 0, 0, T("Ağ Klasörleri"), NULL);
    for (int i = 0; i < shell->shares.count; ++i) {
        Item *item = item_add(shell, ITEM_ACTION, SET_SHARE, ICON_GLOBE, shell->shares.list[i].name, T(share_states[shell->shares.states[i]]));
        item->index = i;
        item->key = (uint64_t)i + 1;
    }
    if (shell->shares.count < SHARE_LIMIT) item_add(shell, ITEM_ACTION, SET_SHARE_ADDRESS, ICON_FOLDER, T("Ağ Klasörü Ekle"), NULL);
    item_add(shell, ITEM_NOTE, 0, 0, T("Bilgisayar veya NAS üzerindeki paylaşılan klasörler. Yalnızca okunur."), NULL);
    build_usb(shell);
}

static void build_system(Shell *shell) {
    const SystemInfo *info = &shell->system;
    char value[160];
    item_add(shell, ITEM_SECTION, 0, 0, T("Sistem"), NULL);
    item_add(shell, ITEM_INFO, 0, ICON_INFO, T("FOS Sürümü"), FOS_VERSION);
    item_add(shell, ITEM_INFO, 0, ICON_CHIP, T("Cihaz"), info->model);
    snprintf(value, sizeof(value), T("%ld / %ld MB kullanımda"), info->memory_total_mb - info->memory_available_mb, info->memory_total_mb);
    item_add(shell, ITEM_INFO, 0, ICON_DISK, T("Bellek"), value)->level =
        info->memory_total_mb > 0 ? (int)(100 - info->memory_available_mb * 100 / info->memory_total_mb) : -1;
    if (info->temperature_c >= 0) snprintf(value, sizeof(value), "%.0f °C", info->temperature_c);
    else snprintf(value, sizeof(value), T("Bilinmiyor"));
    item_add(shell, ITEM_INFO, 0, ICON_HEAT, T("İşlemci Sıcaklığı"), value);
    long uptime = info->uptime_s >= 0 ? (long)info->uptime_s : 0;
    snprintf(value, sizeof(value), T("%ld sa %ld dk"), uptime / 3600, uptime / 60 % 60);
    item_add(shell, ITEM_INFO, 0, ICON_CLOCK, T("Çalışma Süresi"), value);
    item_add(shell, ITEM_INFO, 0, ICON_GEAR, T("Linux Çekirdeği"), info->kernel);
    item_add(shell, ITEM_INFO, 0, ICON_GAUGE, T("Grafik Motoru"), shell->info.name ? shell->info.name : T("Bilinmiyor"));
    build_updates(shell);
}

static void build_power(Shell *shell) {
    char value[64];
    minutes_label(0, value, sizeof(value));
    if (shell->sleep_at) {
        long left = (long)((shell->sleep_at - SDL_GetTicks64()) / 60000) + 1;
        snprintf(value, sizeof(value), T("%ld dakika kaldı"), left);
    }
    item_add(shell, ITEM_SECTION, 0, 0, T("Güç"), NULL);
    item_add(shell, ITEM_ACTION, SET_SLEEP, ICON_MOON, T("Uyku Zamanlayıcısı"), value);
    item_add(shell, ITEM_ACTION, SET_RESTART, ICON_RESTART, T("Yeniden Başlat"), NULL);
    item_add(shell, ITEM_ACTION, SET_POWEROFF, ICON_POWER, T("Kapat"), NULL);
}

static void setup_items(Shell *shell);
static void setup_open(Shell *shell, int page);
static void setup_next(Shell *shell);

/* Rebuild the current tab. The selection follows its item when a list changes order. */
/* Where the list is: at the right half for the settings and the first setup, wider for the page of an app. */
static bool settings_open(const Shell *shell) {
    return shell->page == PAGE_SETTINGS && !shell->setup;
}

static int side_left(const Shell *shell) {
    return shell->setup ? 612 : settings_open(shell) ? PAGE_RIGHT - 596 : SIDE_X;
}

static int side_width(const Shell *shell) {
    return shell->setup || settings_open(shell) ? 596 : SIDE_W;
}

static void settings_build(Shell *shell) {
    static void (*const builders[SETTINGS_COUNT])(Shell *) = {
        build_network, build_bluetooth, build_sound, build_display, build_general, build_profiles, build_storage, build_system, build_power, build_about
    };
    Item selected = {0};
    if (shell->item < shell->item_count) selected = shell->items[shell->item];
    int previous = shell->item;
    shell->item_count = 0;
    if (shell->setup) setup_items(shell);
    else if (app_page_open(shell)) build_app(shell);
    else builders[shell->settings_tab](shell);
    /* The title of the page says the first heading already. */
    if (settings_open(shell) && shell->item_count && shell->items[0].kind == ITEM_SECTION && strcmp(shell->items[0].title, T(settings_tabs[shell->settings_tab])) == 0) {
        shell->items[0].title[0] = '\0';
        shell->items[0].height = 0;
    }
    int y = shell->setup ? 200 : settings_open(shell) ? SETTINGS_TOP : 122, match = -1, nearest = -1;
    for (int i = 0; i < shell->item_count; ++i) {
        Item *item = &shell->items[i];
        if (item->kind == ITEM_SECTION && i) y += 12;
        item->y = y;
        if (item->kind == ITEM_NOTE) {
            item->lines = SDL_min((int)(text_width(shell, FONT_SMALL, item->title) / (float)(side_width(shell) - 70)) + 1, 3);
            item->height = 14 + (int)((float)item->lines * font_sizes[FONT_SMALL] * 1.4f);
        }
        y += item->height;
        if (!item_focusable(item)) continue;
        if (match < 0 && item->id == selected.id && item->key == selected.key && strcmp(item->title, selected.title) == 0) match = i;
        if (nearest < 0 || i <= previous) nearest = i;
    }
    shell->item = match >= 0 ? match : nearest < 0 ? 0 : nearest;
}

static float item_scroll_target(const Shell *shell) {
    if (!shell->item_focus || shell->item >= shell->item_count) return 0;
    const Item *item = &shell->items[shell->item], *last = &shell->items[shell->item_count - 1];
    if (settings_open(shell)) {
        /* The focus stays near the middle, with what comes next in sight. */
        int middle = item->y + item->height / 2 - 400, end = last->y + last->height + 40 - UI_HEIGHT;
        return (float)SDL_max(SDL_min(middle, end), 0);
    }
    int below = item->y + item->height + 70 - UI_HEIGHT;
    return below > 0 ? (float)below : 0;
}

static void settings_tab_open(Shell *shell, int tab) {
    shell->settings_tab = tab;
    shell->item_focus = false;
    shell->item = 0;
    shell->item_count = 0;
    shell->item_scroll = (Spring){0, 0};
    system_read(&shell->system);
    apply_profile(shell);
    settings_build(shell);
}

/* Drawing */

static void draw_toggle(Shell *shell, float x, float y, bool on, bool covered) {
    SDL_Color track = on ? (SDL_Color){62, 180, 104, 255} : covered ? (SDL_Color){168, 168, 176, 255} : theme.track;
    art_shape(&shell->art, SPRITE_PANEL, x, y, 52, 28, 14, track, track, 0, 1);
    art_shape(&shell->art, SPRITE_PANEL, x + (on ? 27 : 3), y + 3, 22, 22, 11, white, white, 0, 1);
}

static void draw_item(Shell *shell, const Item *item, float y, bool focused) {
    const int side_x = side_left(shell), side_w = side_width(shell);
    const bool plain = settings_open(shell);
    if (y > UI_HEIGHT || y + item->height < (shell->setup ? 0 : NAV_BOTTOM)) return;
    if (item->kind == ITEM_SECTION) {
        if (plain) text(shell, FONT_SMALL, item->title, side_x + 22, y + 26, 0, 0, theme.soft, 1);
        else text(shell, FONT_CLOCK, item->title, side_x, y + 18, 0, 0, theme.strong, 1);
        return;
    }
    if (item->kind == ITEM_NOTE) {
        paragraph(shell, FONT_SMALL, item->title, (float)side_x + (plain ? 22 : 4), y + 16, side_w - (plain ? 44 : 8), item->lines, theme.muted, 1);
        return;
    }
    panel(shell, side_x, y, side_w, ITEM_H, 14, focused ? 1 : 0, plain ? 0.015f : 0, focused ? 1 : item->kind == ITEM_INFO ? 0.42f : 0.62f);
    SDL_Color color = focused ? ink : theme.strong, quiet = focused ? quiet_ink : theme.soft;
    float middle = y + ITEM_H / 2.0f, right = side_x + side_w - 22;
    /* Only what differs from row to row needs an icon in the settings: the strength of a network, the kind of a device. */
    bool marked = !plain || item->id == SET_NETWORK || item->id == SET_DEVICE || item->id == SET_PROFILE || item->id == SET_SHARE;
    const int left = side_x + (marked ? 62 : 22), room = SDL_min(420, side_w / 2);
    if (marked) art_icon(&shell->art, item->icon, side_x + 20, y + 15, 24, item->on && item->kind == ITEM_ACTION && !focused ? theme.amber : color, 1);
    if (item->kind == ITEM_TOGGLE) {
        draw_toggle(shell, right - 52, y + 13, item->on, focused);
        right -= 70;
    } else if (item->kind == ITEM_ACTION) {
        art_icon(&shell->art, ICON_CHEVRON, right - 14, y + 20, 14, quiet, 1);
        right -= 32;
        if (item->locked) {
            art_icon(&shell->art, ICON_LOCK, right - 16, y + 18, 18, quiet, 1);
            right -= 32;
        }
    } else if (item->kind == ITEM_SLIDER) {
        right -= text(shell, FONT_BODY, item->value, right, middle, 1, 0, color, 1);
        right = side_x + side_w - 100;
        const int bar = side_w > 700 ? 360 : 230;
        SDL_Color track = focused ? (SDL_Color){190, 190, 198, 255} : theme.track;
        fill(shell->renderer, (int)right - bar, (int)middle - 3, bar, 6, track);
        fill(shell->renderer, (int)right - bar, (int)middle - 3, bar * item->level / 100, 6, color);
        art_shape(&shell->art, SPRITE_PANEL, right - (float)bar + (float)(bar * item->level) / 100 - 9, middle - 9, 18, 18, 9, color, color, 0, 1);
        text(shell, FONT_BODY, item->title, left, middle, 0, (int)right - bar - left - 24, color, 1);
        return;
    }
    float width = text(shell, FONT_SMALL, item->value, right, middle, 1, room, quiet, 1);
    float raise = item->level >= 0 ? 4 : 0;
    text(shell, FONT_BODY, item->title, left, middle - raise, 0, (int)(right - width) - left - 24, color, 1);
    if (item->level >= 0) {
        fill(shell->renderer, left, (int)y + ITEM_H - 11, side_x + side_w - 22 - left, 3, focused ? (SDL_Color){190, 190, 198, 255} : theme.track);
        fill(shell->renderer, left, (int)y + ITEM_H - 11, (side_x + side_w - 22 - left) * item->level / 100, 3, color);
    }
}

/* The list on the right, for the settings and for the page of an app. */
static void draw_items(Shell *shell) {
    int left = side_left(shell) - 30, top = settings_open(shell) ? SETTINGS_TOP - 30 : NAV_BOTTOM + 4;
    SDL_RenderSetClipRect(shell->renderer, &(SDL_Rect){left, top, UI_WIDTH - left, UI_HEIGHT - top});
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < shell->item_count; ++i) {
            bool current = shell->row > 0 && shell->item_focus && i == shell->item;
            if (current == (pass == 1)) draw_item(shell, &shell->items[i], shell->items[i].y - shell->item_scroll.value, current);
        }
    SDL_RenderSetClipRect(shell->renderer, NULL);
}

/* Cover a part of the page with its background again. */
static void settings_cover(Shell *shell, int y, int height, float alpha) {
    int left = side_left(shell) - 30;
    art_quiet_part(&shell->art, (SDL_Rect){left, y, UI_WIDTH - left, height}, quiet_dim(shell), alpha);
}

/* One list at a time: first the sections, then what is in one of them. The picture on the left tells which. */
static void draw_settings(Shell *shell) {
    static const SDL_Color plate_top = {150, 152, 162, 255}, plate_bottom = {104, 106, 118, 255};
    const float middle = 320, list = (float)side_left(shell);
    const int width = side_width(shell), tab = shell->settings_tab;
    text(shell, FONT_TITLE, shell->item_focus ? T(settings_tabs[tab]) : T("Ayarlar"), UI_WIDTH / 2.0f, 96, 0.5f, 0, theme.soft, 1);
    if (!draw_about_code(shell, middle)) {
        art_shape(&shell->art, SPRITE_PANEL, middle - 140, 196, 280, 280, 64, plate_top, plate_bottom, 0, 1);
        art_shape(&shell->art, SPRITE_RING, middle - 140, 196, 280, 280, 64, white, white, 0, 0.12f);
        art_glyph_icon(&shell->art, settings_icons[tab], middle, 336, 150, 0, white, 1);
        text(shell, FONT_BODY, T(settings_about[tab]), middle, 520, 0.5f, 500, theme.muted, 1);
    }
    if (shell->item_focus) {
        draw_items(shell);
        /* Rows leave softly at both ends. */
        float scroll = shell->item_scroll.value;
        const Item *last = &shell->items[shell->item_count - 1];
        for (int i = 0; i < 10 && scroll > 1; ++i) settings_cover(shell, SETTINGS_TOP - 30 + i * 3, 3, (1 - (float)i / 10) * fminf(1, scroll / 20));
        float hidden = (float)(last->y + last->height) - scroll - UI_HEIGHT;
        for (int i = 0; i < 16 && hidden > 0; ++i) settings_cover(shell, UI_HEIGHT - 48 + i * 3, 3, (float)(i + 1) / 16 * fminf(1, hidden / 20));
    } else {
        float marker = shell->list_y.value;
        bool focused = shell->row > 0;
        /* One section more than the screen holds: the list moves up over the last steps. */
        const float over = SETTINGS_TOP + SETTINGS_STEP * SETTINGS_COUNT + 24 - UI_HEIGHT, top = SETTINGS_TOP -
            (focused ? over * SDL_clamp((marker - (SETTINGS_TOP + SETTINGS_STEP * (SETTINGS_COUNT - 4))) / (SETTINGS_STEP * 2.0f), 0.0f, 1.0f) : 0);
        marker += top - SETTINGS_TOP;
        SDL_RenderSetClipRect(shell->renderer, &(SDL_Rect){0, SETTINGS_TOP - 24, UI_WIDTH, UI_HEIGHT - SETTINGS_TOP + 24});
        for (int i = 0; i < SETTINGS_COUNT; ++i) panel(shell, list, top + (float)(SETTINGS_STEP * i), width, ITEM_H, 14, 0, 0, 0.62f);
        if (focused) panel(shell, list, marker, width, ITEM_H, 14, 1, 0.015f, 1);
        for (int i = 0; i < SETTINGS_COUNT; ++i) {
            float y = top + (float)(SETTINGS_STEP * i);
            bool covered = focused && fabsf(marker - y) < 27;
            text(shell, FONT_BODY, T(settings_tabs[i]), list + 22, y + ITEM_H / 2.0f, 0, 0, covered ? ink : theme.strong, 1);
            art_icon(&shell->art, ICON_CHEVRON, list + (float)width - 36, y + 20, 14, covered ? quiet_ink : theme.soft, 1);
            if (i == SETTINGS_TAB_SYSTEM && shell->updates_new[0]) {
                char value[48];
                snprintf(value, sizeof(value), T("%s çıktı"), shell->updates_new);
                text(shell, FONT_SMALL, value, list + (float)width - 52, y + ITEM_H / 2.0f, 1, 0, covered ? quiet_ink : theme.amber, 1);
            }
        }
        SDL_RenderSetClipRect(shell->renderer, NULL);
        for (int i = 0; i < 10 && top < SETTINGS_TOP - 1; ++i) settings_cover(shell, SETTINGS_TOP - 24 + i * 3, 3, (1 - (float)i / 10) * fminf(1, (SETTINGS_TOP - top) / 20));
        float below = top + SETTINGS_STEP * SETTINGS_COUNT - UI_HEIGHT;
        for (int i = 0; i < 16 && below > 0; ++i) settings_cover(shell, UI_HEIGHT - 48 + i * 3, 3, (float)(i + 1) / 16 * fminf(1, below / 20));
    }
    if (shell->section_ease < 1) settings_cover(shell, NAV_BOTTOM, UI_HEIGHT - NAV_BOTTOM, 1 - shell->section_ease);
}

static void draw_notice(Shell *shell) {
    if (!shell->notice[0]) return;
    float width = text_width(shell, FONT_BODY, shell->notice);
    int box = (int)(width > 1000 ? 1000 : width) + 56;
    box += box & 1;
    float x = (UI_WIDTH - box) / 2.0f, y = shell->player.active && shell->film.choice >= 0 ? 88 : 648; /* Not over subtitles. */
    art_shape(&shell->art, SPRITE_PANEL, x, y, box, 48, 24, theme.sheet_top, theme.sheet_top, 0, 1);
    text(shell, FONT_BODY, shell->notice, UI_WIDTH / 2.0f, y + 24, 0.5f, 1000, theme.strong, 1);
}

static void draw_saver(Shell *shell) {
    if (draw_photo_saver(shell)) return;
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, (SDL_Color){0, 0, 0, 255});
    char clock[32];
    clock_text(shell, clock, sizeof(clock));
    /* A new place every minute keeps still pixels from wearing the panel. */
    unsigned minute = (unsigned)(time(NULL) / 60);
    float x = 200 + (float)(minute * 2654435761u >> 8 & 1023) / 1023 * 880, y = 140 + (float)(minute * 40503u >> 3 & 1023) / 1023 * 440;
    text(shell, FONT_HERO, clock, x, y, 0.5f, 0, (SDL_Color){150, 150, 158, 255}, 1);
    text(shell, FONT_BODY, shell->options.name, x, y + 48, 0.5f, 0, (SDL_Color){84, 84, 92, 255}, 1);
    draw_weather_line(shell, x, y + 84, 0.5f, (SDL_Color){112, 112, 120, 255}, false, 1);
}

/* Dialogs */

static const char *keyboard_layers[3][4] = {
    {"1234567890", "qwertyuiop", "asdfghjkl@", "zxcvbnm.-_"},
    {"1234567890", "QWERTYUIOP", "ASDFGHJKL@", "ZXCVBNM.-_"},
    {"1234567890", "!\"#$%&'()*", "+,/:;<=>?[", "\\]^`{|}~@_"},
};

/* The row below them, for the fields that take more than plain letters. */
static const char *keyboard_letters[3][KEYBOARD_COLUMNS] = {
    {"ç", "ğ", "ı", "ö", "ş", "ü", "ä", "ß", "é", "ñ"},
    {"Ç", "Ğ", "İ", "Ö", "Ş", "Ü", "Ä", "ẞ", "É", "Ñ"},
    {"€", "£", "¥", "§", "°", "·", "…", "–", "«", "»"},
};

/* Wi-Fi passwords, codes and addresses of lists and computers are plain. */
static bool keyboard_plain(const Dialog *dialog) {
    return dialog->id == SET_SECRET || dialog->id == SET_PAIRING || dialog->id == SET_LIVE_ADDRESS || dialog->id == SET_LIVE_GUIDE ||
           dialog->id == SET_SHARE_ADDRESS;
}

/* The rows of letters. The wide keys come after them. */
static int keyboard_rows(const Dialog *dialog) {
    return keyboard_plain(dialog) ? 4 : 5;
}

static void keyboard_label(const Dialog *dialog, int row, int column, char label[8]) {
    if (row == 4) snprintf(label, 8, "%s", keyboard_letters[dialog->layer][column]);
    else snprintf(label, 8, "%c", keyboard_layers[dialog->layer][row][column]);
}

static const char *keyboard_action(const Dialog *dialog, int action) {
    switch (action) {
        case 0: return dialog->layer == 1 ? "abc" : "ABC";
        case 1: return dialog->layer == 2 ? "abc" : "#+=";
        case 2: return T("Boşluk");
        case 3: return T("Sil");
        case 4: return !dialog->secret ? T("Temizle") : dialog->reveal ? T("Gizle") : T("Göster");
        default: return T("Tamam");
    }
}

static void share_form_open(Shell *shell, const Share *share);
static void draw_share_form(Shell *shell);
static bool share_form_key(Shell *shell, SDL_Keycode key);

static void draw_dialog(Shell *shell) {
    Dialog *dialog = &shell->dialog;
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, theme.veil);
    if (dialog->kind == DIALOG_KEYBOARD) {
        const int rows = keyboard_rows(dialog);
        const bool beside = phone_beside(shell);
        const float x = beside ? 52 : 188, y = rows > 4 ? 82 : 118;
        if (beside) draw_phone_beside(shell, x + 920, y);
        art_shape(&shell->art, SPRITE_PANEL, x, y, 904, 246 + 62.0f * rows, 24, theme.sheet_top, theme.sheet_bottom, 0, 1);
        text(shell, FONT_CLOCK, dialog->title, x + 34, y + 38, 0, 836, theme.strong, 1);
        text(shell, FONT_SMALL, dialog->text, x + 34, y + 68, 0, 836, theme.soft, 1);
        art_shape(&shell->art, SPRITE_PANEL, x + 32, y + 90, 840, 52, 12, theme.field, theme.field, 0, 1);
        char shown[sizeof(dialog->input) * 3 + 4] = "";
        size_t length = strlen(dialog->input), first = length > 58 ? length - 58 : 0;
        while (first && ((unsigned char)dialog->input[first] & 0xc0) == 0x80) ++first; /* Not in the middle of a letter. */
        if (dialog->secret && !dialog->reveal) for (size_t i = first; i < length; ++i) strcat(shown, ((unsigned char)dialog->input[i] & 0xc0) == 0x80 ? "" : "•");
        else snprintf(shown, sizeof(shown), "%s", dialog->input + first);
        float width = text(shell, FONT_BODY, shown, x + 50, y + 116, 0, 0, theme.strong, 1);
        fill(shell->renderer, (int)(x + 52 + width), (int)y + 104, 2, 24, theme.amber);
        for (int row = 0; row < rows; ++row)
            for (int column = 0; column < KEYBOARD_COLUMNS; ++column) {
                float kx = x + 32 + 84.0f * column, ky = y + 160 + 62.0f * row;
                bool current = dialog->row == row && dialog->column == column;
                char label[8];
                keyboard_label(dialog, row, column, label);
                panel(shell, kx + 2, ky, 80, 54, 12, current ? 1 : 0, 0, 1);
                text(shell, FONT_HEAD, label, kx + 42, ky + 27, 0.5f, 0, current ? ink : theme.strong, 1);
            }
        bool complete = (int)strlen(dialog->input) >= dialog->minimum;
        for (int i = 0; i < KEYBOARD_ACTIONS; ++i) {
            float kx = x + 32 + 140.0f * i, ky = y + 168 + 62.0f * rows;
            bool current = dialog->row == rows && dialog->column == i;
            panel(shell, kx + 2, ky, 136, 54, 12, current ? 1 : 0, 0, 1);
            text(shell, FONT_BODY, keyboard_action(dialog, i), kx + 70, ky + 27, 0.5f, 0,
                 current ? ink : i == 5 ? (complete ? theme.amber : theme.muted) : theme.strong, 1);
        }
        return;
    }
    if (dialog->kind == DIALOG_PIN) {
        draw_pin(shell);
        return;
    }
    if (dialog->kind == DIALOG_FORM) {
        draw_share_form(shell);
        return;
    }
    int visible = dialog->count > DIALOG_ROWS ? DIALOG_ROWS : dialog->count;
    int head = (dialog->text[0] ? 104 : 74) + dialog->picture, height = head + visible * 58 + 26;
    const int width = dialog->broad ? 980 : 580;
    float x = (float)(UI_WIDTH - width) / 2, y = (UI_HEIGHT - height) / 2.0f;
    art_shape(&shell->art, SPRITE_PANEL, x, y, width, height, 24, theme.sheet_top, theme.sheet_bottom, 0, 1);
    text(shell, FONT_CLOCK, dialog->title, UI_WIDTH / 2.0f, y + 42, 0.5f, width - 60, theme.strong, 1);
    text(shell, dialog->large ? FONT_TITLE : FONT_SMALL, dialog->text, UI_WIDTH / 2.0f, y + 74, 0.5f, width - 50, dialog->large ? theme.strong : theme.soft, 1);
    if (dialog->picture && dialog->id == SET_HISTORY_LINK) draw_history_code(shell, y + 104);
    else if (dialog->picture) draw_phone_code(shell, UI_WIDTH / 2 - (dialog->picture - 18) / 2, (int)y + 104, 7);
    for (int i = 0; i < visible; ++i) {
        int option = dialog->scroll + i;
        float ky = y + head + 58.0f * i;
        bool current = option == dialog->selected;
        panel(shell, x + 26, ky, width - 52, 50, 14, current ? 1 : 0, 0, 1);
        if (dialog->broad) text(shell, FONT_BODY, dialog->options[option], x + 78, ky + 25, 0, width - 140, current ? ink : theme.strong, 1);
        else text(shell, FONT_BODY, dialog->options[option], UI_WIDTH / 2.0f, ky + 25, 0.5f, 430, current ? ink : theme.strong, 1);
        if ((i == 0 && option > 0) || (i == visible - 1 && option + 1 < dialog->count))
            text(shell, FONT_SMALL, i ? "↓" : "↑", x + 50, ky + 25, 0.5f, 0, current ? quiet_ink : theme.muted, 1);
        if (option == dialog->active) art_icon(&shell->art, ICON_CHECK, x + width - 70, ky + 15, 20, current ? ink : theme.amber, 1);
    }
}

static Dialog *dialog_open(Shell *shell, DialogKind kind, int id, const char *title, const char *message) {
    static unsigned serial;
    Dialog *dialog = &shell->dialog;
    memset(dialog, 0, sizeof(*dialog));
    dialog->serial = ++serial;
    dialog->kind = kind;
    dialog->id = id;
    dialog->active = -1;
    dialog->row = kind == DIALOG_KEYBOARD ? 1 : 0;
    snprintf(dialog->title, sizeof(dialog->title), "%s", title);
    snprintf(dialog->text, sizeof(dialog->text), "%s", message);
    return dialog;
}

static void dialog_close(Shell *shell) {
    memset(&shell->dialog, 0, sizeof(shell->dialog)); /* Also wipes a typed password. */
}

static void dialog_option(Dialog *dialog, const char *name) {
    if (dialog->count < DIALOG_OPTIONS) snprintf(dialog->options[dialog->count++], sizeof(dialog->options[0]), "%.99s", name);
}

static void dialog_select(Dialog *dialog, int option) {
    dialog->selected = option;
    if (option < dialog->scroll) dialog->scroll = option;
    if (option >= dialog->scroll + DIALOG_ROWS) dialog->scroll = option - DIALOG_ROWS + 1;
}

static void dialog_confirm(Shell *shell, int id, const char *title, const char *message, const char *accept) {
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, id, title, message);
    dialog_option(dialog, T("Vazgeç"));
    dialog_option(dialog, accept);
}

static void dialog_secret(Shell *shell, const WifiNetwork *network) {
    WifiNetwork copy = *network;
    Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_SECRET, copy.name, T("Wi-Fi parolasını gir"));
    dialog->network = copy;
    dialog->secret = true;
    dialog->minimum = 8;
    dialog->limit = 64;
}

/* Actions */

static void refresh_continued(Shell *shell);

static int nearest_option(const int *values, int count, int value) {
    for (int i = 0; i < count; ++i) if (values[i] >= value) return i;
    return count - 1;
}

static void item_activate(Shell *shell, const Item *item) {
    Options *options = &shell->options;
    Dialog *dialog;
    char label[64];
    switch (item->id) {
        case SET_WIFI:
            options->wifi = !options->wifi;
            shell->wifi_since = SDL_GetTicks64();
            option_save(shell, "wifi", options->wifi);
            break;
        case SET_BLUETOOTH:
            options->bluetooth = !options->bluetooth;
            shell->bluetooth_since = SDL_GetTicks64();
            option_save(shell, "bluetooth", options->bluetooth);
            break;
        case SET_NETWORK: {
            const WifiNetwork *network = &shell->wifi_view.networks[item->index];
            if (shell->wifi_view.state == WIFI_JOINING) notice(shell, T("Önce süren bağlantının tamamlanmasını bekle."));
            else if (network->saved >= 0) {
                dialog = dialog_open(shell, DIALOG_LIST, SET_NETWORK, network->name, network->connected ? T("Bu ağa bağlısın") : T("Kayıtlı ağ"));
                dialog->network = *network;
                if (!network->connected && network->signal > -200) dialog_option(dialog, T("Bağlan"));
                if (network->secure && !network->unsupported && network->signal > -200) dialog_option(dialog, T("Parolayı Değiştir"));
                dialog_option(dialog, T("Ağı Unut"));
                dialog_option(dialog, T("Vazgeç"));
            } else if (network->unsupported) notice(shell, T("Kurumsal ve WEP ağları henüz desteklenmiyor."));
            else if (network->secure) dialog_secret(shell, network);
            else wifi_request(&shell->wifi, WIFI_JOIN, network, NULL);
            break;
        }
        case SET_COUNTRY:
            dialog = dialog_open(shell, DIALOG_LIST, SET_COUNTRY, T("Wi-Fi Bölgesi"), T("Bulunduğun ülke, izin verilen kanalları belirler"));
            for (int i = 0; i < COUNT_OF(countries); ++i) {
                dialog_option(dialog, T(countries[i].name));
                if (strcmp(countries[i].code, shell->wifi_view.country) == 0) dialog->active = i;
            }
            dialog_select(dialog, dialog->active < 0 ? 0 : dialog->active);
            break;
        case SET_REMOTE:
            shell->remote_until = shell->remote_until > SDL_GetTicks64() ? 0 : SDL_GetTicks64() + REMOTE_WAIT_MS;
            break;
        case SET_DEVICE: {
            const BluetoothDevice *device = &shell->bluetooth_view.devices[item->index];
            if (shell->bluetooth_view.busy) notice(shell, T("Önce süren bağlantının tamamlanmasını bekle."));
            else if (device->paired) {
                dialog = dialog_open(shell, DIALOG_LIST, SET_DEVICE, device->name, device->connected ? T("Bağlı") : T("Bağlı değil"));
                dialog->device = *device;
                dialog_option(dialog, device->connected ? T("Bağlantıyı Kes") : T("Bağlan"));
                dialog_option(dialog, T("Cihazı Kaldır"));
                dialog_option(dialog, T("Vazgeç"));
            } else {
                snprintf(shell->pairing, sizeof(shell->pairing), "%s", device->address);
                bluetooth_request(&shell->bluetooth, BLUETOOTH_PAIR, device, NULL);
            }
            break;
        }
        case SET_MUTE:
            shell->muted = !shell->muted;
            break;
        case SET_OUTPUT:
            dialog = dialog_open(shell, DIALOG_LIST, SET_OUTPUT, T("Ses Çıkışı"), "");
            dialog_option(dialog, T("Televizyon (HDMI)"));
            dialog->active = 0;
            for (int i = 0; i < shell->bluetooth_view.count && dialog->count < DIALOG_OPTIONS; ++i) {
                const BluetoothDevice *device = &shell->bluetooth_view.devices[i];
                if (!device->paired || !device->audio) continue;
                if (strcmp(device->address, options->speaker) == 0) dialog->active = dialog->count;
                snprintf(dialog->values[dialog->count], sizeof(dialog->values[0]), "%s", device->address);
                dialog_option(dialog, device->name);
            }
            dialog_select(dialog, dialog->active);
            if (dialog->count == 1) snprintf(dialog->text, sizeof(dialog->text), T("Hoparlör eklemek için Bluetooth sayfasını kullan"));
            break;
        case SET_SAVER:
            dialog = dialog_open(shell, DIALOG_LIST, SET_SAVER, T("Ekran Koruyucu"), T("Kullanılmadığında ekranı karartır"));
            for (int i = 0; i < COUNT_OF(saver_minutes); ++i) {
                minutes_label(saver_minutes[i], label, sizeof(label));
                dialog_option(dialog, label);
            }
            dialog->active = nearest_option(saver_minutes, COUNT_OF(saver_minutes), options->saver);
            dialog_select(dialog, dialog->active);
            break;
        case SET_SAVER_LOOK:
            dialog = dialog_open(shell, DIALOG_LIST, SET_SAVER_LOOK, T("Ekran Koruyucuda"), T("Fotoğraf yoksa saat görünür"));
            for (int i = 0; i < COUNT_OF(saver_looks); ++i) dialog_option(dialog, T(saver_looks[i]));
            dialog->active = options->saver_look;
            dialog_select(dialog, dialog->active);
            break;
        case SET_THEME:
            dialog = dialog_open(shell, DIALOG_LIST, SET_THEME, T("Görünüm"), T("Otomatik seçiminde gündüz açık, akşam koyu olur"));
            for (int i = 0; i < THEME_COUNT; ++i) dialog_option(dialog, T(themes[i]));
            dialog->active = options->theme;
            dialog_select(dialog, dialog->active);
            break;
        case SET_BACKDROP:
            dialog = dialog_open(shell, DIALOG_LIST, SET_BACKDROP, T("Arka Plan"), "");
            for (int i = 0; i < COUNT_OF(backdrops); ++i) dialog_option(dialog, T(backdrops[i]));
            dialog->active = options->backdrop;
            dialog_select(dialog, dialog->active);
            break;
        case SET_PERFORMANCE:
            dialog = dialog_open(shell, DIALOG_LIST, SET_PERFORMANCE, T("Performans Modu"), T("Hafif modda animasyonlar kapanır"));
            for (int i = 0; i < PERFORMANCE_COUNT; ++i) dialog_option(dialog, T(preferences[i]));
            dialog->active = (int)shell->preference;
            dialog_select(dialog, dialog->active);
            break;
        case SET_NAME:
            dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_NAME, T("Cihaz Adı"), T("Bluetooth cihazları bu adı görür"));
            snprintf(dialog->input, sizeof(dialog->input), "%s", options->name);
            dialog->minimum = 1;
            dialog->limit = 30;
            break;
        case SET_ZONE:
            dialog = dialog_open(shell, DIALOG_LIST, SET_ZONE, T("Saat Dilimi"), "");
            for (int i = 0; i < COUNT_OF(zones); ++i) dialog_option(dialog, T(zones[i].name));
            dialog->active = options->zone < 0 ? 0 : options->zone;
            dialog_select(dialog, dialog->active);
            break;
        case SET_CLOCK:
            options->clock12 = !options->clock12;
            option_save(shell, "clock12", options->clock12);
            break;
        case SET_LANGUAGE:
            if (shell->setup) {
                language_apply(shell, item->index);
                if (!settings_save_text("language", language_code_now())) notice(shell, T("Ayar kaydedilemedi."));
                setup_next(shell);
                break;
            }
            dialog = dialog_open(shell, DIALOG_LIST, SET_LANGUAGE, T("Dil"), "");
            for (int i = 0; i < LANGUAGE_COUNT; ++i) dialog_option(dialog, interface_languages[i].name);
            dialog->active = SDL_AtomicGet(&language_now);
            dialog_select(dialog, dialog->active);
            break;
        case SET_PROFILE:
        case SET_PROFILE_ADD:
        case SET_PIN:
        case SET_KIDS_PLACE: profile_activate(shell, item); break;
        case SET_SETUP: setup_open(shell, SETUP_LANGUAGE); break;
        case SET_SETUP_NEXT: setup_next(shell); break;
        case SET_RESUME:
            options->resume = !options->resume;
            option_save(shell, "resume_row", options->resume);
            refresh_continued(shell);
            break;
        case SET_MATCH:
            options->match = !options->match;
            option_save(shell, "match_rate", options->match);
#ifdef FOS_HAVE_GSTREAMER
            player_match = options->match;
#endif
            break;
        case SET_SOUNDS:
            options->sounds = !options->sounds;
            option_save(shell, "key_sounds", options->sounds);
            break;
        case SET_PHONE: phone_page_open(shell); break;
        case SET_INTRO:
            options->intro = !options->intro;
            option_save(shell, "intro_skip", options->intro);
            if (!options->intro) intros_clear(&shell->intros);
            break;
        case SET_SURROUND:
            options->surround = !options->surround;
            option_save(shell, "surround", options->surround);
            player_surround = options->surround;
            break;
        case SET_NEWS:
            options->news = !options->news;
            option_save(shell, "update_news", options->news);
            updates_watch(&shell->updates, options->news);
            break;
        case SET_CAST:
            options->cast = !options->cast;
            option_save(shell, "cast_always", options->cast);
            break;
        case SET_WEB:
            options->web = !options->web;
            option_save(shell, "film_web", options->web);
            /* The setup asks for both at once. Later the music has a setting of its own, in its app. */
            if (shell->setup) options->music_web = options->web;
            option_save(shell, "music_web", options->music_web);
            web_apply(shell);
            break;
        case SET_SHARE_ADDRESS: share_form_open(shell, NULL); break;
        case SET_SHARE:
            dialog = dialog_open(shell, DIALOG_LIST, SET_SHARE, shell->shares.list[item->index].name, T(share_states[shell->shares.states[item->index]]));
            dialog->number = item->index;
            dialog_option(dialog, T("Düzenle"));
            dialog_option(dialog, T("Klasörü Kaldır"));
            dialog_option(dialog, T("Vazgeç"));
            break;
        case SET_CLEAR_HISTORY:
            dialog_confirm(shell, SET_CLEAR_HISTORY, T("İzleme geçmişi silinsin mi?"), T("Kalınan yerler ve izlendi işaretleri silinir. Geri alınamaz."), T("Geçmişi Sil"));
            break;
        case SET_CLEAR_PICTURES:
            dialog_confirm(shell, SET_CLEAR_PICTURES, T("Küçük resimler silinsin mi?"), T("Gerektiğinde yeniden oluşturulurlar."), T("Temizle"));
            break;
        case SET_RESET:
            dialog_confirm(shell, SET_RESET, T("Ayarlar sıfırlansın mı?"), T("Ağların, Bluetooth cihazların, uygulamaların ve geçmişin korunur."), T("Sıfırla"));
            break;
        case SET_SLEEP:
            dialog = dialog_open(shell, DIALOG_LIST, SET_SLEEP, T("Uyku Zamanlayıcısı"), T("Süre dolunca cihaz kapanır"));
            for (int i = 0; i < COUNT_OF(sleep_minutes); ++i) {
                minutes_label(sleep_minutes[i], label, sizeof(label));
                dialog_option(dialog, label);
            }
            break;
        case SET_POWEROFF:
            dialog_confirm(shell, SET_POWEROFF, T("Cihaz kapatılsın mı?"), shell->tv.record.thread ? T("Süren kayıt burada biter.") : "", T("Kapat"));
            break;
        case SET_RESTART:
            dialog_confirm(shell, SET_RESTART, T("Cihaz yeniden başlatılsın mı?"), "", T("Yeniden Başlat"));
            break;
        default:
            if (item->id >= SET_WEATHER) weather_activate(shell, item);
            else if (item->id >= SET_USB) device_activate(shell, item);
            else if (item->id >= SET_APP_INSTALL) app_activate(shell, item);
            break;
    }
}

static void settings_reset(Shell *shell) {
    static const char *names[] = {"performance", "volume", "screensaver", "saver_look", "theme", "backdrop", "clock12", "resume_row", "zone", "device_name", "audio_output",
                                  "film_web", "music_web", "game_covers", "music_faces", "music_repeat", "music_lyrics", "key_sounds", "cast_always", "phone", "update_news", "weather", "weather_place", "weather_fahrenheit", "live_home", "intro_skip", "surround", "match_rate", "screen_margin", "display_mode", "sound_language", "subtitle_language", "subtitle_size", "home_order", "searches"};
    char path[PATH_MAX];
    phone_forget(shell);
    for (int i = 0; i < COUNT_OF(names); ++i)
        if (settings_place(names[i], path, sizeof(path), false)) unlink(path);
    SDL_setenv("TZ", "", 1);
    unsetenv("TZ");
    tzset();
    options_load(shell);
    theme_update(shell);
    shell->store.ordered = shell->find.past_known = false;
    tiles_collect(shell);
    shell->options.speaker[0] = '\0';
    web_apply(shell);
    updates_watch(&shell->updates, shell->options.news);
    weather_apply(shell);
    tv_home(shell);
    margin_apply(shell);
    shell->film.size = 1;
    shell->preference = PERFORMANCE_AUTO;
    shell->volume = 100;
    shell->muted = shell->volume_dirty = false;
    bluetooth_request(&shell->bluetooth, BLUETOOTH_RENAME, NULL, shell->options.name);
    apply_profile(shell);
    refresh_continued(shell);
    notice(shell, T("Ayarlar sıfırlandı."));
}

static void tv_accept(Shell *shell, const Dialog *done);
static void tv_typed(Shell *shell, int id, const char *value);
static void film_accept(Shell *shell, const Dialog *done);
static void film_typed(Shell *shell, int id, const char *value, uint64_t subject);
static void music_words(Shell *shell, int id, const char *value, uint64_t subject);
static void music_accept(Shell *shell, const Dialog *done);

/* Carry out the choice made in a list. */
static void dialog_accept(Shell *shell) {
    Dialog done = shell->dialog;
    Options *options = &shell->options;
    int choice = done.selected;
    const char *name = done.options[choice];
    dialog_close(shell);
    switch (done.id) {
        case SET_NETWORK:
            if (strcmp(name, T("Bağlan")) == 0) wifi_request(&shell->wifi, WIFI_JOIN, &done.network, NULL);
            else if (strcmp(name, T("Parolayı Değiştir")) == 0) dialog_secret(shell, &done.network);
            else if (strcmp(name, T("Ağı Unut")) == 0) wifi_request(&shell->wifi, WIFI_FORGET, &done.network, NULL);
            break;
        case SET_PHONE: phone_choice(shell, choice); break;
        case SET_PROFILE:
        case SET_PROFILE_ADD:
        case SET_PROFILE_REMOVE: profile_accept(shell, &done); break;
        case SET_COUNTRY: wifi_request(&shell->wifi, WIFI_COUNTRY, NULL, countries[choice].code); break;
        case SET_DEVICE:
            if (choice == 0) bluetooth_request(&shell->bluetooth, done.device.connected ? BLUETOOTH_DISCONNECT : BLUETOOTH_CONNECT, &done.device, NULL);
            else if (choice == 1) bluetooth_request(&shell->bluetooth, BLUETOOTH_REMOVE, &done.device, NULL);
            break;
        case SET_PAIRING: bluetooth_answer(&shell->bluetooth, choice == 0 && done.count == 2 ? "yes" : ""); break;
        case SET_OUTPUT:
            snprintf(options->speaker, sizeof(options->speaker), "%s", done.values[choice]);
            if (!settings_save_text("audio_output", options->speaker)) notice(shell, T("Ayar kaydedilemedi."));
            for (int i = 0; i < shell->bluetooth_view.count; ++i) {
                const BluetoothDevice *device = &shell->bluetooth_view.devices[i];
                if (options->speaker[0] && !device->connected && strcmp(device->address, options->speaker) == 0)
                    bluetooth_request(&shell->bluetooth, BLUETOOTH_CONNECT, device, NULL);
            }
            break;
        case SET_SAVER:
            options->saver = saver_minutes[choice];
            option_save(shell, "screensaver", options->saver);
            break;
        case SET_SAVER_LOOK:
            options->saver_look = choice;
            option_save(shell, "saver_look", choice);
            break;
        case SET_THEME:
            options->theme = choice;
            option_save(shell, "theme", choice);
            theme_update(shell);
            motion_start(shell);
            break;
        case SET_BACKDROP:
            options->backdrop = choice;
            option_save(shell, "backdrop", choice);
            motion_start(shell);
            break;
        case SET_PERFORMANCE:
            shell->preference = (PerformancePreference)choice;
            shell->adaptive_lite = false;
            shell->slow_frames = 0;
            if (!settings_save(shell->preference)) notice(shell, T("Ayar kaydedilemedi."));
            apply_profile(shell);
            break;
        case SET_LANGUAGE:
            language_apply(shell, choice);
            if (!settings_save_text("language", language_code_now())) notice(shell, T("Ayar kaydedilemedi."));
            break;
        case SET_ZONE:
            options->zone = choice;
            option_save(shell, "zone", choice);
            zone_apply(choice);
            tv_home(shell);
            break;
        case SET_CLEAR_HISTORY:
            if (choice != 1) break;
            shell->resume.count = 0;
            shell->film.watched.count = 0;
            shell->find.past_count = 0;
            history_forget(&shell->history, settings_profile);
            settings_save_text("searches", "");
            watched_set(&shell->film.watched, 0, true);
            watched_set(&shell->film.watched, 0, false);
            notice(shell, resume_save(&shell->resume) ? T("İzleme geçmişi silindi.") : T("İzleme geçmişi silinemedi."));
            refresh_continued(shell);
            break;
        case SET_CLEAR_PICTURES:
            if (choice != 1) break;
            pictures_visit(true);
            notice(shell, T("Küçük resimler temizlendi."));
            break;
        case SET_RESET:
            if (choice == 1) settings_reset(shell);
            break;
        case SET_SLEEP:
            shell->sleep_at = sleep_minutes[choice] ? SDL_GetTicks64() + (Uint64)sleep_minutes[choice] * 60000 : 0;
            shell->sleep_warned = false;
            break;
        case SET_POWEROFF:
        case SET_RESTART:
            if (choice != 1) break;
            shell->power_request = done.id == SET_POWEROFF ? FOS_EXIT_POWEROFF : FOS_EXIT_REBOOT;
            shell->running = false;
            break;
        case SET_DISC_KIND:
        case SET_DISC_PLACE:
        case SET_DISC_CANCEL: disc_accept(shell, &done); break;
        case SET_GAME_START:
        case SET_GAME_MENU: games_accept(shell, &done); break;
        case SET_MUSIC_SONG:
        case SET_MUSIC_ADD:
        case SET_MUSIC_LIST:
        case SET_MUSIC_LIST_REMOVE:
        case SET_MUSIC_RECENT: music_accept(shell, &done); break;
        default:
            if (done.id >= SET_WEATHER) weather_accept(shell, &done);
            else if (done.id >= SET_USB) device_accept(shell, &done);
            else if (done.id >= SET_APP_INSTALL) app_accept(shell, &done);
            else if (done.id >= SET_FILM_SEARCH) film_accept(shell, &done);
            else tv_accept(shell, &done);
            break;
    }
}

static void keyboard_accept(Shell *shell) {
    Dialog *dialog = &shell->dialog;
    Options *options = &shell->options;
    if ((int)strlen(dialog->input) < dialog->minimum || (dialog->id == SET_SECRET && !wifi_secret_valid(dialog->input))) {
        snprintf(dialog->text, sizeof(dialog->text), dialog->id == SET_SECRET ? T("Parola 8–63 karakter olmalı") : T("Bu alan boş bırakılamaz"));
        return;
    }
    if (dialog->id >= SET_LIVE_SEARCH) {
        char typed[sizeof(dialog->input)];
        int id = dialog->id;
        uint64_t subject = dialog->subject;
        snprintf(typed, sizeof(typed), "%s", dialog->input);
        dialog_close(shell);
        if (id == SET_WEATHER_NAME) weather_typed(shell, typed);
        else if (id == SET_DISC_NAME) disc_typed(shell, typed);
        else if (id >= SET_MUSIC_SEARCH) music_words(shell, id, typed, subject);
        else if (id >= SET_APP_INSTALL) app_typed(shell, id, typed, subject);
        else if (id >= SET_FILM_SEARCH) film_typed(shell, id, typed, subject);
        else tv_typed(shell, id, typed);
        memset(typed, 0, sizeof(typed));
        return;
    }
    if (dialog->id == SET_PROFILE_NAME) {
        Dialog done = *dialog;
        dialog_close(shell);
        profile_typed(shell, done.number, done.input);
        return;
    }
    if (dialog->id == SET_SECRET) {
        wifi_request(&shell->wifi, WIFI_JOIN, &dialog->network, dialog->input);
    } else if (dialog->id == SET_PAIRING) {
        bluetooth_answer(&shell->bluetooth, dialog->input);
    } else {
        snprintf(options->name, sizeof(options->name), "%.40s", dialog->input);
        if (!settings_save_text("device_name", options->name)) notice(shell, T("Ayar kaydedilemedi."));
        bluetooth_request(&shell->bluetooth, BLUETOOTH_RENAME, NULL, options->name);
    }
    dialog_close(shell);
}

static void keyboard_type(Dialog *dialog, const char *value) {
    size_t length = strlen(dialog->input);
    while (*value) {
        /* A letter can have several bytes. It goes in whole or not at all. */
        size_t size = 1;
        while (((unsigned char)value[size] & 0xc0) == 0x80) ++size;
        bool plain = *value >= 32 && *value < 127, letter = (unsigned char)*value >= 0xc2;
        if ((plain || (letter && size > 1 && !keyboard_plain(dialog))) && (int)(length + size) <= dialog->limit) {
            memcpy(dialog->input + length, value, size);
            length += size;
        }
        value += size;
    }
    dialog->input[length] = '\0';
}

static void keyboard_erase(Dialog *dialog) {
    size_t length = strlen(dialog->input);
    /* A letter can have several bytes. */
    while (length && ((unsigned char)dialog->input[--length] & 0xc0) == 0x80) {}
    dialog->input[length] = '\0';
}

static bool keyboard_key(Shell *shell, SDL_Keycode key) {
    Dialog *dialog = &shell->dialog;
    if (key == SDLK_BACKSPACE) keyboard_erase(dialog);
    else if (key == SDLK_UP || key == SDLK_DOWN) {
        int last = keyboard_rows(dialog), row = (dialog->row + (key == SDLK_UP ? last : 1)) % (last + 1);
        /* Six wide keys below ten narrow ones: keep the finger roughly in place. */
        if (row == last && dialog->row != last) dialog->column = dialog->column * KEYBOARD_ACTIONS / KEYBOARD_COLUMNS;
        else if (row != last && dialog->row == last) dialog->column = (dialog->column * 2 + 1) * KEYBOARD_COLUMNS / (KEYBOARD_ACTIONS * 2);
        dialog->row = row;
    } else if (key == SDLK_LEFT || key == SDLK_RIGHT) {
        int columns = dialog->row == keyboard_rows(dialog) ? KEYBOARD_ACTIONS : KEYBOARD_COLUMNS;
        dialog->column = (dialog->column + (key == SDLK_LEFT ? columns - 1 : 1)) % columns;
    } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
        if (dialog->row < keyboard_rows(dialog)) {
            char typed[8];
            keyboard_label(dialog, dialog->row, dialog->column, typed);
            keyboard_type(dialog, typed);
        } else switch (dialog->column) {
            case 0: dialog->layer = dialog->layer == 1 ? 0 : 1; break;
            case 1: dialog->layer = dialog->layer == 2 ? 0 : 2; break;
            case 2: keyboard_type(dialog, " "); break;
            case 3: keyboard_erase(dialog); break;
            case 4:
                if (dialog->secret) dialog->reveal = !dialog->reveal;
                else dialog->input[0] = '\0';
                break;
            default: keyboard_accept(shell); break;
        }
    } else return false;
    return true;
}

static bool dialog_key(Shell *shell, SDL_Keycode key) {
    Dialog *dialog = &shell->dialog;
    if (dialog->kind == DIALOG_FORM) return share_form_key(shell, key);
    if (key == SDLK_ESCAPE && dialog->id >= SET_SHARE_ADDRESS && dialog->id <= SET_SHARE_PASSWORD) {
        dialog_open(shell, DIALOG_FORM, SET_SHARE_FORM, "", ""); /* Back to the other fields. */
        return true;
    }
    if (key == SDLK_ESCAPE) {
        if (dialog->id == SET_PAIRING) bluetooth_answer(&shell->bluetooth, "");
        if (dialog->id == SET_SUBTITLE_WAIT || dialog->id == SET_SUBTITLE_PICK) subtitle_cancel(shell);
        else if (dialog->id == SET_HISTORY_LINK) history_link_close(shell);
        else dialog_close(shell);
        return true;
    }
    if (dialog->kind == DIALOG_KEYBOARD) return keyboard_key(shell, key);
    if (dialog->kind == DIALOG_PIN) return pin_key(shell, key);
    if (key == SDLK_UP && dialog->selected > 0) dialog_select(dialog, dialog->selected - 1);
    else if (key == SDLK_DOWN && dialog->selected + 1 < dialog->count) dialog_select(dialog, dialog->selected + 1);
    else if (is_enter(key)) dialog_accept(shell);
    else if (key == SDLK_BACKSPACE) return dialog_key(shell, SDLK_ESCAPE);
    else return false;
    return true;
}

static bool settings_leave_items(Shell *shell) {
    if (!shell->item_focus) return false;
    if (app_page_open(shell)) {
        app_detail_close(shell);
        return true;
    }
    shell->item_focus = false;
    shell->item_scroll = (Spring){0, 0};
    shell->section_changed = SDL_GetTicks64();
    motion_start(shell);
    return true;
}

static bool handle_settings(Shell *shell, SDL_Keycode key) {
    int step = key == SDLK_UP ? -1 : 1;
    if (!shell->item_focus) {
        if (key == SDLK_UP || key == SDLK_DOWN) {
            int next = shell->settings_tab + step;
            if (next < 0) {
                focus_move(shell, 0, tab_of(shell->page));
                return true;
            }
            if (next >= SETTINGS_COUNT) return false;
            settings_tab_open(shell, next);
            shell->old_row = shell->row;
            motion_start(shell);
            return true;
        }
        if (key != SDLK_RIGHT && !is_enter(key)) return false;
        for (int i = 0; i < shell->item_count && !shell->item_focus; ++i)
            if (item_focusable(&shell->items[i])) {
                shell->item = i;
                shell->item_focus = true;
            }
        shell->section_changed = SDL_GetTicks64();
        motion_start(shell);
        return shell->item_focus;
    }
    const Item item = shell->items[shell->item];
    if (key == SDLK_UP || key == SDLK_DOWN) {
        for (int i = shell->item + step; i >= 0 && i < shell->item_count; i += step)
            if (item_focusable(&shell->items[i])) {
                shell->item = i;
                motion_start(shell);
                return true;
            }
        return false;
    }
    if (item.kind == ITEM_SLIDER && (key == SDLK_LEFT || key == SDLK_RIGHT)) {
        if (item.id == SET_MARGIN) {
            int margin = SDL_clamp(shell->options.margin + (key == SDLK_LEFT ? -1 : 1), 0, MARGIN_LIMIT);
            if (margin == shell->options.margin) return false;
            shell->options.margin = margin;
            option_save(shell, "screen_margin", margin);
            margin_apply(shell);
            settings_build(shell);
            return true;
        }
        shell->volume += key == SDLK_LEFT ? -5 : 5;
        shell->volume = shell->volume < 0 ? 0 : shell->volume > 100 ? 100 : shell->volume;
        shell->muted = false;
        shell->volume_dirty = true;
        shell->volume_changed_at = SDL_GetTicks64();
    } else if (key == SDLK_LEFT) return settings_leave_items(shell);
    else if (is_enter(key) && item.id) item_activate(shell, &item);
    else return false;
    settings_build(shell);
    return true;
}

/*
 * At the first start, and after "add a remote", a remote that asks to be paired is taken without another
 * key press. When that fails, for example because its keys were let go too early, it is tried again.
 */
static bool remote_adopt(Shell *shell) {
    const BluetoothView *view = &shell->bluetooth_view;
    bool first = shell->setup == SETUP_REMOTE;
    Uint64 now = SDL_GetTicks64();
    if (!first && !shell->remote_until) return false;
    if (!first && (now > shell->remote_until || shell->page != PAGE_SETTINGS)) {
        shell->remote_until = 0;
        return true;
    }
    for (int i = 0; i < view->count; ++i) {
        const BluetoothDevice *device = &view->devices[i];
        if (!device->input) continue;
        if (device->paired) {
            if (first ? !device->connected : strcmp(device->address, shell->remote_address) != 0) continue;
            shell->remote_until = 0;
            shell->remote_address[0] = '\0';
            shell->saver = false;
            shell->last_input = now;
            if (first) setup_next(shell);
            return true;
        }
        if (view->busy || now < shell->remote_retry) continue;
        shell->remote_retry = now + 4000;
        snprintf(shell->remote_address, sizeof(shell->remote_address), "%s", device->address);
        bluetooth_request(&shell->bluetooth, BLUETOOTH_PAIR, device, NULL);
        return true;
    }
    return false;
}

/* Take over news from the network and Bluetooth threads. Returns true if anything changed. */
static bool services_sync(Shell *shell) {
    bool changed = apps_sync(shell);
    changed = device_sync(shell) || changed;
    changed = history_sync(shell) || changed;
    changed = weather_sync(shell) || changed;
    int version = SDL_AtomicGet(&shell->wifi.version);
    if (version != shell->wifi_version) {
        static WifiView next;
        SDL_LockMutex(shell->wifi.mutex);
        next = shell->wifi.view;
        SDL_UnlockMutex(shell->wifi.mutex);
        if (next.message[0] && strcmp(next.message, shell->wifi_view.message) != 0) notice(shell, next.message);
        if (next.state == WIFI_OFF && shell->wifi_view.state != WIFI_OFF) shell->wifi_since = SDL_GetTicks64();
        shell->wifi_view = next;
        shell->wifi_version = version;
        changed = true;
    }
    version = SDL_AtomicGet(&shell->bluetooth.version);
    if (version != shell->bluetooth_version) {
        static BluetoothView next;
        SDL_LockMutex(shell->bluetooth.mutex);
        next = shell->bluetooth.view;
        SDL_UnlockMutex(shell->bluetooth.mutex);
        if (next.message[0] && strcmp(next.message, shell->bluetooth_view.message) != 0) notice(shell, next.message);
        if (next.prompt_number != shell->bluetooth_view.prompt_number && next.prompt != PROMPT_NONE) {
            Dialog *dialog;
            if (next.prompt == PROMPT_ENTER) {
                dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_PAIRING, next.target, T("Cihazın kodunu gir"));
                dialog->minimum = 1;
                dialog->limit = 16;
                dialog->row = 0;
            } else {
                dialog = dialog_open(shell, DIALOG_LIST, SET_PAIRING, next.prompt == PROMPT_CONFIRM ? T("Kod aynı mı?") :
                                     T("Bu kodu klavyede yaz ve Enter'a bas"), next.code);
                dialog->large = true;
                if (next.prompt == PROMPT_CONFIRM) dialog_option(dialog, T("Eşleştir"));
                dialog_option(dialog, T("Vazgeç"));
            }
        } else if (next.prompt == PROMPT_NONE && shell->dialog.kind && shell->dialog.id == SET_PAIRING) {
            dialog_close(shell);
        }
        if (next.ready && !shell->bluetooth_view.ready)
            bluetooth_request(&shell->bluetooth, BLUETOOTH_RENAME, NULL, shell->options.name);
        if (!next.ready && shell->bluetooth_view.ready) shell->bluetooth_since = SDL_GetTicks64();
        shell->bluetooth_view = next;
        shell->bluetooth_version = version;
        /* A speaker that was just paired here becomes the audio output. */
        for (int i = 0; shell->pairing[0] && i < next.count; ++i) {
            const BluetoothDevice *device = &next.devices[i];
            if (strcmp(device->address, shell->pairing) != 0 || !device->paired || !device->connected) continue;
            shell->pairing[0] = '\0';
            if (!device->audio) break;
            snprintf(shell->options.speaker, sizeof(shell->options.speaker), "%s", device->address);
            settings_save_text("audio_output", shell->options.speaker);
        }
        changed = true;
    }
    changed = remote_adopt(shell) || changed;
    return changed;
}

/* Search for networks and devices only while their page is open. */
static void services_show(Shell *shell) {
    bool open = shell->page == PAGE_SETTINGS && !shell->player.active && !shell->saver;
    wifi_show(&shell->wifi, (open && shell->settings_tab == 0) || (shell->setup && !shell->saver));
    if (shell->bluetooth.thread) SDL_AtomicSet(&shell->bluetooth.visible, (open && shell->settings_tab == 1) || shell->setup == SETUP_REMOTE);
}

#endif
