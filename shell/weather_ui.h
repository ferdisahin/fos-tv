#ifndef FOS_WEATHER_UI_H
#define FOS_WEATHER_UI_H

/* The weather beside the clock, on the screen saver and in the settings. Included by main.c after settings.h. */

static void degrees_text(const Shell *shell, double celsius, char *value, size_t size) {
    double shown = shell->options.fahrenheit ? celsius * 1.8 + 32 : celsius;
    snprintf(value, size, "%d°", (int)lround(shown));
}

/* Whether there is something to show that is not too old. */
static bool weather_known(const Shell *shell) {
    return shell->weather_seen.reported && SDL_GetTicks64() - shell->weather_seen.reported < WEATHER_OLD;
}

/* The sign and the temperature, to the left of x. Returns their width. */
static float draw_weather(Shell *shell, float x, float middle, SDL_Color color, float alpha) {
    char value[16];
    Icon icon;
    if (!weather_known(shell)) return 0;
    weather_words(shell->weather_seen.report.code, shell->weather_seen.report.day, &icon);
    degrees_text(shell, shell->weather_seen.report.now, value, sizeof(value));
    float width = text(shell, FONT_HEAD, value, x, middle, 1, 0, color, alpha);
    art_icon(&shell->art, icon, x - width - 32, middle - 12, 25, color, alpha);
    return width + 32;
}

static float weather_width(Shell *shell) {
    char value[16];
    if (!weather_known(shell)) return 0;
    degrees_text(shell, shell->weather_seen.report.now, value, sizeof(value));
    return text_width(shell, FONT_HEAD, value) + 32;
}

/* One line for the screen saver: sign, temperature, words and place. */
static void draw_weather_line(Shell *shell, float x, float middle, float anchor, SDL_Color color, bool shadow, float alpha) {
    char value[160], degrees[16];
    Icon icon;
    if (!weather_known(shell)) return;
    const char *words = T(weather_words(shell->weather_seen.report.code, shell->weather_seen.report.day, &icon));
    degrees_text(shell, shell->weather_seen.report.now, degrees, sizeof(degrees));
    snprintf(value, sizeof(value), "%s  %s  ·  %s", degrees, words, shell->weather_seen.place.name);
    float width = text_width(shell, FONT_HEAD, value) + 40;
    if (width > 700) width = 700;
    x -= width * anchor;
    static const SDL_Color black = {0, 0, 0, 255};
    for (int i = 0; shadow && i < 4; ++i) {
        float dx = i & 1 ? 1.5f : -1, dy = i & 2 ? 2 : 0;
        art_icon(&shell->art, icon, x + dx, middle - 14 + dy, 28, black, 0.28f * alpha);
        text(shell, FONT_HEAD, value, x + 40 + dx, middle + dy, 0, 660, black, 0.28f * alpha);
    }
    art_icon(&shell->art, icon, x, middle - 14, 28, color, alpha);
    text(shell, FONT_HEAD, value, x + 40, middle, 0, 660, color, alpha);
}

static void build_weather(Shell *shell) {
    char value[160], a[16], b[16], c[16], d[16];
    Icon icon = ICON_SUN_CLOUD;
    int mode = shell->options.weather;
    const char *name = shell->weather_seen.place.name;
    item_add(shell, ITEM_SECTION, 0, 0, T("Hava Durumu"), NULL);
    item_add(shell, ITEM_TOGGLE, SET_WEATHER, ICON_SUN_CLOUD, T("Hava Durumunu Göster"), NULL)->on = mode != WEATHER_OFF;
    if (mode == WEATHER_OFF) return;
    if (name[0] && weather_known(shell)) {
        degrees_text(shell, shell->weather_seen.report.now, a, sizeof(a));
        snprintf(value, sizeof(value), "%s  ·  %s", name, a);
    } else snprintf(value, sizeof(value), "%s", name[0] ? name : T("Aranıyor…"));
    item_add(shell, ITEM_ACTION, SET_WEATHER_PLACE, ICON_GLOBE, T("Yer"), value);
    item_add(shell, ITEM_TOGGLE, SET_WEATHER_UNIT, ICON_HEAT, T("Fahrenhayt Kullan"), NULL)->on = shell->options.fahrenheit;
    if (weather_known(shell)) {
        const WeatherReport *report = &shell->weather_seen.report;
        degrees_text(shell, report->high[0], a, sizeof(a));
        degrees_text(shell, report->low[0], b, sizeof(b));
        degrees_text(shell, report->high[1], c, sizeof(c));
        degrees_text(shell, report->low[1], d, sizeof(d));
        char tomorrow[64];
        snprintf(tomorrow, sizeof(tomorrow), "%s", T(weather_words(report->codes[1], true, &icon)));
        snprintf(value, sizeof(value), T("Bugün %s / %s. Yarın %s / %s, %s."), a, b, c, d, tomorrow);
        item_add(shell, ITEM_NOTE, 0, 0, value, NULL);
    }
    item_add(shell, ITEM_NOTE, 0, 0, mode == WEATHER_HERE ? T("Yer, internet bağlantından yaklaşık bulunur (GeoJS). Hava durumu: Open-Meteo.com.") :
             T("Hava durumu: Open-Meteo.com. Yalnızca seçtiğin yer sorulur."), NULL);
}

static void weather_apply(Shell *shell) {
    char saved[160];
    WeatherPlace place;
    if (shell->options.weather == WEATHER_CHOSEN && !(settings_text("weather_place", saved, sizeof(saved)) && weather_place_read(saved, &place))) shell->options.weather = WEATHER_HERE;
    weather_follow(&shell->weather, shell->options.weather, &place, language_code_now());
    memset(&shell->weather_seen, 0, sizeof(shell->weather_seen));
    if (shell->options.weather == WEATHER_CHOSEN) shell->weather_seen.place = place;
}

static void weather_mode(Shell *shell, int mode) {
    shell->options.weather = mode;
    option_save(shell, "weather", mode);
    weather_apply(shell);
}

static void weather_ask(Shell *shell) {
    Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_WEATHER_NAME, T("Şehir Ara"), T("Şehrin veya ilçenin adını yaz"));
    dialog->minimum = 2;
    dialog->limit = 60;
}

static void weather_typed(Shell *shell, const char *name) {
    weather_search(&shell->weather, name, language_code_now());
    notice(shell, T("Aranıyor…"));
}

static void weather_activate(Shell *shell, const Item *item) {
    if (item->id == SET_WEATHER) weather_mode(shell, shell->options.weather == WEATHER_OFF ? WEATHER_HERE : WEATHER_OFF);
    else if (item->id == SET_WEATHER_UNIT) {
        shell->options.fahrenheit = !shell->options.fahrenheit;
        option_save(shell, "weather_fahrenheit", shell->options.fahrenheit);
    } else {
        Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_WEATHER_PLACE, T("Hava Durumu Yeri"), T("Otomatik yer, bağlantına göre yakındaki başka bir şehir çıkabilir"));
        dialog_option(dialog, T("Otomatik"));
        dialog_option(dialog, T("Şehir Ara"));
        dialog->active = shell->options.weather == WEATHER_HERE ? 0 : 1;
        dialog_select(dialog, dialog->active);
    }
}

static void weather_accept(Shell *shell, const Dialog *done) {
    if (done->id == SET_WEATHER_PLACE) {
        if (done->selected == 1) weather_ask(shell);
        else if (shell->options.weather != WEATHER_HERE) weather_mode(shell, WEATHER_HERE);
        return;
    }
    if (done->selected >= shell->weather_seen.found_count) {
        weather_ask(shell);
        return;
    }
    const WeatherPlace *place = &shell->weather_seen.found[done->selected];
    char saved[160];
    snprintf(saved, sizeof(saved), "%.2f %.2f %s", place->latitude, place->longitude, place->name);
    if (!settings_save_text("weather_place", saved)) notice(shell, T("Ayar kaydedilemedi."));
    else weather_mode(shell, WEATHER_CHOSEN);
}

/* Take over what the weather thread has found. Returns true if it can be seen. */
static bool weather_sync(Shell *shell) {
    Weather *weather = &shell->weather;
    bool fresh = weather_known(shell), changed = fresh != shell->weather_fresh;
    shell->weather_fresh = fresh;
    int version = SDL_AtomicGet(&weather->version);
    if (!weather->thread || version == shell->weather_version) return changed;
    shell->weather_version = version;
    SDL_LockMutex(weather->mutex);
    WeatherSearch search = weather->search;
    shell->weather_seen.place = weather->place;
    shell->weather_seen.report = weather->report;
    shell->weather_seen.reported = weather->reported;
    if (search > WEATHER_SEARCHING) {
        weather->search = WEATHER_QUIET;
        memcpy(shell->weather_seen.found, weather->found, sizeof(weather->found));
        shell->weather_seen.found_count = weather->found_count;
    }
    SDL_UnlockMutex(weather->mutex);
    shell->weather_fresh = weather_known(shell);
    if (search <= WEATHER_SEARCHING || shell->page != PAGE_SETTINGS || shell->dialog.kind) return true;
    if (search == WEATHER_NOWHERE) notice(shell, T("Bu adla bir yer bulunamadı."));
    else if (search == WEATHER_UNREACHABLE) notice(shell, T("Hava durumu hizmetine ulaşılamadı."));
    else {
        shell->notice[0] = '\0';
        Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_WEATHER_PICK, T("Hangisi?"), "");
        dialog->broad = true;
        for (int i = 0; i < shell->weather_seen.found_count; ++i) {
            const WeatherPlace *place = &shell->weather_seen.found[i];
            char label[240];
            snprintf(label, sizeof(label), "%s%s%s", place->name, place->region[0] ? "  ·  " : "", place->region);
            if (strlen(label) > 99) { /* An option holds that much. Do not cut a letter in two. */
                size_t end = 99;
                while (((unsigned char)label[end] & 0xc0) == 0x80) --end;
                label[end] = '\0';
            }
            dialog_option(dialog, label);
        }
        dialog_option(dialog, T("Yeniden Ara"));
    }
    return true;
}

#endif
