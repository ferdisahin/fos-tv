#ifndef FOS_APPS_UI_H
#define FOS_APPS_UI_H

/*
 * The page with all apps and the store, the page of one app with its settings, and the pages that an
 * app itself fills. Also the search for subtitles, which an app answers. Included by main.c.
 */

#define STORE_COLUMNS 2
#define CARD_W 577
#define CARD_H 104
#define CARD_STEP 591

/* Settings of an app. They are files like the other settings, named app.<id>.<field>. */

static void app_setting_name(const char *id, const char *field, char *name, size_t size) {
    snprintf(name, size, "app.%s.%s", id, field);
}

static void setting_forget(const char *name) {
    char path[PATH_MAX];
    if (settings_place(name, path, sizeof(path), false)) unlink(path);
}

static bool app_enabled(const char *id) {
    char name[80];
    app_setting_name(id, "off", name, sizeof(name));
    return !settings_number(name, 0, 0, 1);
}

/* What is needed to ask the app. Returns how many of its settings are filled in, or -1 when a necessary one is missing. */
static int app_handle(const AppFacts *app, AppHandle *handle) {
    static char value[402], quoted[2410];
    char name[80];
    size_t used = 0;
    int filled = 0;
    bool missing = false;
    memset(handle, 0, sizeof(*handle));
    strcpy(handle->id, app->id);
    for (int i = 0; i < app->field_count; ++i) {
        app_setting_name(app->id, app->fields[i].id, name, sizeof(name));
        if (!settings_text(name, value, sizeof(value))) {
            missing = missing || app->fields[i].required;
            continue;
        }
        request_quote(value, quoted, sizeof(quoted));
        int more = snprintf(handle->settings + used, sizeof(handle->settings) - used, "%s\"%s\":\"%s\"", filled ? "," : "", app->fields[i].id, quoted);
        if (more < 0 || used + (size_t)more >= sizeof(handle->settings)) {
            handle->settings[used] = '\0';
            missing = true;
            break;
        }
        used += (size_t)more;
        ++filled;
    }
    memset(value, 0, sizeof(value));
    memset(quoted, 0, sizeof(quoted));
    return missing ? -1 : filled;
}

/* The first app with an ability that is installed, on and ready. */
static bool app_for(const Shell *shell, AppAbility ability, AppHandle *handle) {
    for (int i = 0; i < shell->store.installed.count; ++i) {
        const AppFacts *app = &shell->store.installed.items[i];
        if ((app->abilities & ability) && app_enabled(app->id) && app_handle(app, handle) >= 0) return true;
    }
    memset(handle, 0, sizeof(*handle));
    return false;
}

static bool subtitles_offered(const Shell *shell) {
    return shell->store.subtitles;
}

static AppState *app_state(Shell *shell, const char *id) {
    for (int i = 0; i < shell->store.installed.count; ++i) if (strcmp(shell->store.installed.items[i].id, id) == 0) return &shell->store.states[i];
    return NULL;
}

/* Try the key or the account of an app, once all of it is entered. */
static void app_try(Shell *shell, const AppFacts *app) {
    AppHandle handle;
    AppState *state = app_state(shell, app->id);
    if (!state) return;
    *state = STATE_UNKNOWN;
    if ((app->abilities & APP_CHECK) && app->field_count && app_enabled(app->id) && app_handle(app, &handle) == app->field_count && apps_check(&shell->apps, &handle)) *state = STATE_WAITING;
    memset(&handle, 0, sizeof(handle));
}

/* What the order of the tiles is kept by: the app, or the page of FOS TV. */
static void tile_key(const Tile *tile, char key[APP_ID + 1]) {
    if (tile->id[0]) SDL_strlcpy(key, tile->id, APP_ID + 1);
    else snprintf(key, APP_ID + 1, "+%d", tile->page);
}

static int tile_find(const StoreUi *store, const char *key) {
    char own[APP_ID + 1];
    for (int i = 0; i < store->tile_count; ++i) {
        tile_key(&store->tiles[i], own);
        if (strcmp(own, key) == 0) return i;
    }
    return -1;
}

static void tiles_read(StoreUi *store) {
    char text[TILE_LIMIT * (APP_ID + 1) + 1], *rest = text, *key;
    store->ordered = true;
    store->order_count = 0;
    if (!settings_text("home_order", text, sizeof(text))) return;
    while ((key = strsep(&rest, ",")) && store->order_count < TILE_LIMIT)
        if (key[0] && strlen(key) <= APP_ID) strcpy(store->order[store->order_count++], key);
}

static bool tiles_write(const StoreUi *store) {
    char text[TILE_LIMIT * (APP_ID + 1) + 1];
    size_t used = 0;
    text[0] = '\0';
    for (int i = 0; i < store->order_count; ++i) used += (size_t)snprintf(text + used, sizeof(text) - used, "%s%s", i ? "," : "", store->order[i]);
    return settings_save_text("home_order", text);
}

/* Put the tiles in the order of the viewer. New ones go in front of the way to the apps when that is last, else to the end. */
static void tiles_sort(StoreUi *store) {
    static Tile sorted[TILE_LIMIT];
    bool used[TILE_LIMIT] = {false};
    int count = 0;
    if (!store->ordered) tiles_read(store);
    if (!store->order_count) return;
    /* The library and live TV became tiles later. An order from before that does not know them. */
    for (int i = 0; i < store->tile_count; ++i) {
        const Tile *tile = &store->tiles[i];
        char key[APP_ID + 1];
        bool known = tile->id[0] || (tile->page != PAGE_FILMS && tile->page != PAGE_TV);
        tile_key(tile, key);
        for (int j = 0; j < store->order_count; ++j) known = known || strcmp(store->order[j], key) == 0;
        if (known) continue;
        used[i] = true;
        sorted[count++] = *tile;
    }
    for (int i = 0; i < store->order_count; ++i) {
        int at = tile_find(store, store->order[i]);
        if (at < 0 || used[at]) continue;
        used[at] = true;
        sorted[count++] = store->tiles[at];
    }
    bool last = count && !sorted[count - 1].id[0] && sorted[count - 1].page == PAGE_APPS;
    Tile apps = count ? sorted[count - 1] : sorted[0];
    if (last) --count;
    for (int i = 0; i < store->tile_count; ++i) if (!used[i]) sorted[count++] = store->tiles[i];
    if (last) sorted[count++] = apps;
    memcpy(store->tiles, sorted, (size_t)count * sizeof(sorted[0]));
}

/* The page of apps leaves out the way to itself. */
static const Tile *tile_at(const Shell *shell, int index) {
    char key[APP_ID + 1];
    tile_key(&(Tile){.page = PAGE_APPS}, key);
    int own = shell->page == PAGE_APPS ? tile_find(&shell->store, key) : -1;
    return &shell->store.tiles[index + (own >= 0 && index >= own)];
}

/* The home page and the page of apps show the same tiles. */
static void tiles_collect(Shell *shell) {
    static const Tile first[] = {
        {"", "Kitaplık", ICON_FILM, {255, 150, 60, 255}, {240, 92, 44, 255}, PAGE_FILMS, 0},
        {"", "Canlı TV", ICON_TV, {70, 150, 255, 255}, {30, 98, 240, 255}, PAGE_TV, 0},
    }, own[] = {
        {"", "Müzik", ICON_NOTE, {255, 96, 122, 255}, {242, 40, 80, 255}, PAGE_MUSIC, 0},
        {"", "Fotoğraflar", ICON_PHOTO, {92, 206, 112, 255}, {38, 158, 82, 255}, PAGE_PHOTOS, 0},
        {"", "Dosyalar", ICON_FOLDER, {60, 206, 184, 255}, {18, 158, 150, 255}, PAGE_FILES, 0},
        {"", "Uygulamalar", ICON_STORE, {160, 112, 250, 255}, {114, 70, 228, 255}, PAGE_APPS, 0},
        {"", "Ayarlar", ICON_GEAR, {150, 152, 162, 255}, {104, 106, 118, 255}, PAGE_SETTINGS, 0},
    };
    StoreUi *store = &shell->store;
    store->tile_count = 0;
    /* The own pages with the apps that open pages among them, then what works for other pages. */
    for (int i = 0; i < COUNT_OF(first); ++i) store->tiles[store->tile_count++] = first[i];
    for (int i = 0; i < 2 * store->installed.count + 1; ++i) {
        if (i == store->installed.count) for (int j = 0; j < COUNT_OF(own); ++j) store->tiles[store->tile_count++] = own[j];
        if (i == 2 * store->installed.count) break;
        const AppFacts *app = &store->installed.items[i % store->installed.count];
        if (!(app->abilities & (APP_BROWSE | APP_SCREEN | APP_CAST | APP_DISC | APP_GAMES)) != (i >= store->installed.count) || !app_enabled(app->id)) continue;
        Tile *tile = &store->tiles[store->tile_count++];
        *tile = (Tile){"", "", app->icon, app->top, app->bottom, app->abilities & (APP_BROWSE | APP_SCREEN | APP_CAST | APP_DISC | APP_GAMES) ? PAGE_APP : PAGE_APPS, app->logo};
        strcpy(tile->id, app->id);
        SDL_strlcpy(tile->name, app->name, sizeof(tile->name));
    }
    if (profile_child) {
        int kept = 0;
        for (int i = 0; i < store->tile_count; ++i) if (kids_place(shell, &store->tiles[i])) store->tiles[kept++] = store->tiles[i];
        store->tile_count = kept;
    }
    tiles_sort(store);
    shell->find.stale = true;
    memset(store->shift, 0, sizeof(store->shift));
    /* Everything in the store, then what is installed but not listed there. */
    store->card_count = 0;
    for (int i = 0; i < store->offered.count; ++i) store->cards[store->card_count++] = &store->offered.items[i];
    for (int i = 0; i < store->installed.count; ++i)
        if (!app_find(&store->offered, store->installed.items[i].id)) store->cards[store->card_count++] = &store->installed.items[i];
}

static void tile_focus(Shell *shell, int index);

/* Tell the threads and the pages what is installed and what the settings say. */
static void apps_apply(Shell *shell) {
    AppHandle handle;
    bool films = app_for(shell, APP_FILMS, &handle);
    const AppFacts *facts = films ? app_find(&shell->store.installed, handle.id) : NULL;
    film_app_use(&shell->films, films ? &handle : NULL, facts && (facts->abilities & APP_SETS));
    shell->store.subtitles = app_for(shell, APP_SUBTITLES, &handle);
    app_for(shell, APP_HISTORY, &handle);
    history_use(&shell->history, handle.id[0] ? &handle : NULL);
    memset(&handle, 0, sizeof(handle));
    tiles_collect(shell);
    if (shell->page == PAGE_HOME || shell->page == PAGE_APPS || shell->page == PAGE_FILMS) layout(shell);
    int moving = shell->store.moving[0] ? tile_find(&shell->store, shell->store.moving) : -1;
    if (moving >= 0) tile_focus(shell, moving);
}

/* Keys that were entered before there were apps. The app comes from the store once, and gets them. */
static const struct { const char *app, *mark, *old[2], *field[2]; } app_heirs[] = {
    {"tmdb", "addon_tmdb", {"tmdb_key", NULL}, {"key", NULL}},
    {"opensubtitles", "addon_opensubtitles", {"opensubtitles_user", "opensubtitles_password"}, {"user", "password"}},
};

static void apps_inherit(Shell *shell) {
    char value[402], name[80];
    for (int i = 0; i < COUNT_OF(app_heirs); ++i) {
        bool found = false;
        for (int j = 0; j < 2 && app_heirs[i].old[j]; ++j) {
            if (!settings_text(app_heirs[i].old[j], value, sizeof(value))) continue;
            app_setting_name(app_heirs[i].app, app_heirs[i].field[j], name, sizeof(name));
            if (settings_save_text(name, value)) found = true;
        }
        if (found && settings_number(app_heirs[i].mark, 2, 0, 2) == 1) {
            app_setting_name(app_heirs[i].app, "off", name, sizeof(name));
            settings_save_number(name, 1);
        }
        shell->store.heir[i] = found;
        shell->store.heirs = shell->store.heirs || found;
    }
    memset(value, 0, sizeof(value));
}

static void apps_inherited(Shell *shell) {
    shell->store.heirs = false;
    for (int i = 0; i < COUNT_OF(app_heirs); ++i) {
        if (!shell->store.heir[i]) continue;
        const AppFacts *offer = app_find(&shell->store.offered, app_heirs[i].app);
        if (app_find(&shell->store.installed, app_heirs[i].app)) {
            for (int j = 0; j < 2 && app_heirs[i].old[j]; ++j) setting_forget(app_heirs[i].old[j]);
            setting_forget(app_heirs[i].mark);
            shell->store.heir[i] = false;
        } else {
            if (offer && shell->store.state == STORE_READY && !shell->store.heir_asked[i]) {
                apps_want(&shell->apps, offer);
                shell->store.heir_asked[i] = true;
            }
            shell->store.heirs = true;
        }
    }
}

/* The page of one app */

static bool app_page_open(const Shell *shell) {
    return shell->page == PAGE_APPS && shell->store.detail[0];
}

static void history_items(Shell *shell, const AppFacts *app);

static void build_app(Shell *shell) {
    const StoreUi *store = &shell->store;
    const AppFacts *offer = app_find(&store->offered, store->detail), *app = app_find(&store->installed, store->detail);
    char value[420], name[80];
    if (strcmp(store->installing, store->detail) == 0) {
        long size = store->installing_size, received = SDL_AtomicGet(&shell->apps.received);
        item_add(shell, ITEM_INFO, 0, ICON_DOWNLOAD, app ? T("Güncelleniyor…") : T("Yükleniyor…"), NULL)->level = size > 0 ? (int)SDL_min(received * 100 / size, 100) : 0;
    } else if (offer && (!app || offer->number > app->number)) {
        snprintf(value, sizeof(value), "%s  ·  %.1f MB", offer->version, SDL_max((double)offer->size / 1e6, 0.1));
        if (offer->format > APPS_FORMAT) item_add(shell, ITEM_NOTE, 0, 0, T("Bu uygulama FOS TV'nin daha yeni bir sürümünü istiyor."), NULL);
        else item_add(shell, ITEM_ACTION, SET_APP_INSTALL, ICON_DOWNLOAD, app ? T("Güncelle") : T("Yükle"), value);
    }
    if (app) {
        bool on = app_enabled(app->id);
        if ((app->abilities & (APP_BROWSE | APP_SCREEN | APP_CAST | APP_DISC | APP_GAMES)) && on) item_add(shell, ITEM_ACTION, SET_APP_OPEN, ICON_PLAY, T("Aç"), NULL);
        item_add(shell, ITEM_TOGGLE, SET_APP_ON, ICON_CHECK, T("Etkin"), NULL)->on = on;
        if ((app->abilities & APP_HISTORY) && on) history_items(shell, app);
        if (app->field_count) item_add(shell, ITEM_SECTION, 0, 0, T("Ayarlar"), NULL);
        bool missing = false;
        for (int i = 0; i < app->field_count; ++i) {
            const AppField *field = &app->fields[i];
            app_setting_name(app->id, field->id, name, sizeof(name));
            bool filled = settings_text(name, value, 402);
            missing = missing || (field->required && !filled);
            Item *item = item_add(shell, ITEM_ACTION, SET_APP_FIELD, field->secret ? ICON_LOCK : ICON_KEYBOARD, field->name, !filled ? T("Girilmedi") : field->secret ? "••••••••" : value);
            item->index = i;
            item->key = (uint64_t)i + 1;
        }
        memset(value, 0, sizeof(value));
        AppState state = store->states[app - store->installed.items];
        const char *status = !on ? "" : missing ? app->fields[0].hint : (app->abilities & APP_FILMS) && !shell->options.web ? T("Genel sayfasında film bilgilerini internetten alma kapalı.") :
            state == STATE_WAITING ? T("Bağlantı deneniyor…") : state == STATE_WORKS ? T("Bağlantı çalışıyor.") : state == STATE_REFUSED ? T("Bilgiler kabul edilmedi. Yeniden gir.") :
            state == STATE_INACTIVE ? T("Bu uygulamanın bağlantısı henüz etkin değil.") :
            state == STATE_UNREACHABLE ? T("Hizmete ulaşılamadı. İnternet bağlantısını kontrol et.") : app->field_count ? app->fields[0].hint : "";
        if (status[0]) item_add(shell, ITEM_NOTE, 0, 0, status, NULL);
        item_add(shell, ITEM_SECTION, 0, 0, T("Uygulama"), NULL);
        item_add(shell, ITEM_INFO, 0, ICON_INFO, T("Sürüm"), app->version);
        item_add(shell, ITEM_ACTION, SET_APP_REMOVE, ICON_TRASH, T("Kaldır"), NULL);
    }
}

static void app_detail_open(Shell *shell, const char *id) {
    StoreUi *store = &shell->store;
    /* The cards are counted from the end, because an installed app may add a row of tiles above them. */
    store->back_row = shell->rows[shell->row].kind == ROW_CARDS ? shell->row - shell->row_count : shell->row;
    store->back_column = shell->columns[shell->row];
    snprintf(store->detail, sizeof(store->detail), "%s", id);
    shell->item_count = 0;
    shell->item = 0;
    shell->item_focus = true;
    shell->item_scroll = shell->scroll = (Spring){0, 0};
    shell->page_changed = SDL_GetTicks64();
    layout(shell);
    shell->row = 1;
    settings_build(shell);
    motion_start(shell);
}

static void app_detail_close(Shell *shell) {
    StoreUi *store = &shell->store;
    store->detail[0] = '\0';
    shell->item_focus = false;
    shell->item_count = 0;
    shell->page_changed = SDL_GetTicks64();
    if (store->from_page_back) page_open(shell, store->from_page_back - 1, 1);
    layout(shell);
    shell->row = SDL_clamp(store->back_row < 0 ? shell->row_count + store->back_row : store->back_row, 0, shell->row_count - 1);
    shell->columns[shell->row] = SDL_clamp(store->back_column, 0, shell->rows[shell->row].count - 1);
    motion_start(shell);
}

static void apps_changed(Shell *shell, const char *id) {
    const AppFacts *app = app_find(&shell->store.installed, id);
    apps_apply(shell);
    if (app) app_try(shell, app);
}

static void app_run_open(Shell *shell, const char *id);
static void history_link_open(Shell *shell);
static void history_leave_ask(Shell *shell);
static void history_accept(Shell *shell, const Dialog *done);

static void app_remove_ask(Shell *shell, int id, const AppFacts *app) {
    char title[128];
    snprintf(title, sizeof(title), T("%s kaldırılsın mı?"), app->name);
    dialog_confirm(shell, id, title, T("Ayarları ve kayıtlı bilgileri de silinir. Mağazadan yeniden yükleyebilirsin."), T("Kaldır"));
}

static void app_activate(Shell *shell, const Item *item) {
    StoreUi *store = &shell->store;
    const AppFacts *offer = app_find(&store->offered, store->detail), *app = app_find(&store->installed, store->detail);
    char name[80];
    if (item->id == SET_APP_INSTALL && offer) apps_want(&shell->apps, offer);
    if (!app) return;
    if (item->id == SET_APP_OPEN) {
        Tile tile = {.icon = app->icon, .top = app->top, .bottom = app->bottom, .page = PAGE_APP, .logo = app->logo};
        SDL_strlcpy(tile.id, app->id, sizeof(tile.id));
        launch_open(shell, &tile, NULL);
    }
    else if (item->id == SET_APP_ON) {
        app_setting_name(app->id, "off", name, sizeof(name));
        if (app_enabled(app->id)) option_save(shell, name, 1);
        else setting_forget(name);
        if (!app_enabled(app->id) && strcmp(shell->listen.app, app->id) == 0) listen_stop(shell);
        apps_changed(shell, app->id);
    } else if (item->id == SET_APP_FIELD && item->index < app->field_count) {
        const AppField *field = &app->fields[item->index];
        Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_APP_FIELD, field->name, field->hint);
        dialog->limit = field->limit;
        dialog->secret = field->secret;
        dialog->subject = (uint64_t)item->index;
        app_setting_name(app->id, field->id, name, sizeof(name));
        if (!field->secret) settings_text(name, dialog->input, sizeof(dialog->input));
    } else if (item->id == SET_HISTORY_LINK) history_link_open(shell);
    else if (item->id == SET_HISTORY_LEAVE) history_leave_ask(shell);
    else if (item->id == SET_APP_REMOVE) app_remove_ask(shell, SET_APP_REMOVE, app);
}

static void favorites_load(Shell *shell, const char *id);

static void app_remove(Shell *shell, const char *id) {
    char directory[PATH_MAX], prefix[48];
    struct dirent *entry;
    snprintf(prefix, sizeof(prefix), "app.%s.", id);
    if (strcmp(shell->listen.app, id) == 0) listen_stop(shell);
    if (strcmp(shell->web.app, id) == 0) web_close(shell);
    if (strcmp(shell->games.app, id) == 0) games_close(shell);
    if (strcmp(shell->cast.app, id) == 0) cast_end(shell);
    if (strcmp(disc_feed_app, id) == 0) disc_end(shell);
    apps_remove(&shell->apps, id);
    DIR *settings = settings_directory(directory, sizeof(directory), false) ? opendir(directory) : NULL;
    while (settings && (entry = readdir(settings))) if (strncmp(entry->d_name, prefix, strlen(prefix)) == 0) setting_forget(entry->d_name);
    if (settings) closedir(settings);
    /* What each profile has of its own. */
    static const char *const own[] = {"favorites", "account", "queue"};
    history_lock(&shell->history);
    for (int i = 0; i < PROFILE_LIMIT; ++i) for (int j = 0; j < COUNT_OF(own); ++j) history_erase(id, i, own[j]);
    history_unlock(&shell->history);
}

static void app_search(Shell *shell, const char *query);
static void subtitle_wait(Shell *shell, const char *title);

static void tile_accept(Shell *shell, const Dialog *done);

static void app_accept(Shell *shell, const Dialog *done) {
    if (done->id >= SET_WEB_MENU && done->id <= SET_WEB_CLEAR) web_accept(shell, done);
    if (done->id == SET_TILE_MENU || done->id == SET_TILE_REMOVE) tile_accept(shell, done);
    if (done->id == SET_APP_REMOVE && done->selected == 1) app_remove(shell, shell->store.detail);
    if (done->id == SET_SUBTITLE_WAIT) subtitle_cancel(shell);
    if (done->id == SET_HISTORY_LINK || done->id == SET_HISTORY_LEAVE) history_accept(shell, done);
    if (done->id == SET_SUBTITLE_PICK && done->selected < shell->film.offer_count) {
        AppHandle handle;
        app_for(shell, APP_SUBTITLES, &handle);
        subtitle_wait(shell, T("Altyazı indiriliyor…"));
        shell->film.asked = asker_ask(&shell->asker, ASK_DOWNLOAD, &handle, NULL, &shell->film.wish, &shell->film.offers[done->selected]);
        memset(&handle, 0, sizeof(handle));
    }
}

static void app_typed(Shell *shell, int id, const char *typed, uint64_t subject) {
    const AppFacts *app = app_find(&shell->store.installed, shell->store.detail);
    char name[80];
    if (id >= SET_WEB_MENU && id <= SET_WEB_CLEAR) {
        web_typed(shell, id, typed);
        return;
    }
    if (id == SET_APP_SEARCH) {
        if (typed[0]) app_search(shell, typed);
        return;
    }
    if (id != SET_APP_FIELD || !app || subject >= (uint64_t)app->field_count) return;
    app_setting_name(app->id, app->fields[subject].id, name, sizeof(name));
    if (!typed[0]) setting_forget(name);
    else if (!settings_save_text(name, typed)) notice(shell, T("Ayar kaydedilemedi."));
    apps_changed(shell, app->id);
}

/* Favourites of an app: one line for each, with tabs between the parts. */

static void favorites_load(Shell *shell, const char *id) {
    StoreUi *store = &shell->store;
    char name[80], path[PATH_MAX];
    entries_free(&store->favorites);
    snprintf(store->favorites_of, sizeof(store->favorites_of), "%s", id);
    app_setting_name(id, "favorites", name, sizeof(name));
    if (!settings_place(name, path, sizeof(path), false)) return;
    char *data = live_read(path, 512 << 10, NULL), *rest = data;
    static AppEntry found[APP_FAVORITES];
    int count = 0;
    for (char *line; count < APP_FAVORITES && rest && (line = strsep(&rest, "\n"));) {
        char *parts[4] = {0};
        for (int i = 0; i < 4 && line; ++i) parts[i] = strsep(&line, "\t");
        if (!parts[3] || !live_web(parts[1])) continue;
        found[count++] = (AppEntry){.title = parts[0], .url = parts[1], .picture = parts[2], .detail = parts[3], .path = ""};
    }
    if (count) entries_copy(&store->favorites, found, count);
    free(data);
}

static int favorite_find(const Shell *shell, const char *app, const AppEntry *entry) {
    const StoreUi *store = &shell->store;
    if (strcmp(store->favorites_of, app) != 0) return -1;
    for (int i = 0; i < store->favorites.count; ++i) if (strcmp(store->favorites.entries[i].url, entry->url) == 0) return i;
    return -1;
}

static bool app_favorite(const Shell *shell, const char *app, const AppEntry *entry) {
    return favorite_find(shell, app, entry) >= 0;
}

static void app_favorite_toggle(Shell *shell, const char *app, const AppEntry *entry) {
    StoreUi *store = &shell->store;
    static AppEntry next[APP_FAVORITES];
    char name[80], path[PATH_MAX];
    if (strcmp(store->favorites_of, app) != 0) favorites_load(shell, app);
    int found = favorite_find(shell, app, entry), count = 0;
    for (int i = 0; i < store->favorites.count; ++i) if (i != found) next[count++] = store->favorites.entries[i];
    if (found < 0) {
        if (count == APP_FAVORITES) return;
        next[count++] = *entry;
    }
    size_t size = 1, used = 0;
    for (int i = 0; i < count; ++i) size += strlen(next[i].title) + strlen(next[i].url) + strlen(next[i].picture) + strlen(next[i].detail) + 4;
    char *data = malloc(size);
    if (!data) return;
    data[0] = '\0';
    for (int i = 0; i < count; ++i) {
        const char *parts[] = {next[i].title, next[i].url, next[i].picture, next[i].detail};
        for (int j = 0; j < 4; ++j) {
            for (const char *at = parts[j]; *at; ++at) data[used++] = (unsigned char)*at < 32 ? ' ' : *at;
            data[used++] = j < 3 ? '\t' : '\n';
        }
    }
    app_setting_name(app, "favorites", name, sizeof(name));
    bool ok = settings_place(name, path, sizeof(path), true) && live_write(path, data, used);
    free(data);
    /* The entry may be one of the old list, so it is copied before that goes. */
    if (ok) entries_copy(&store->favorites, next, count);
    notice(shell, !ok ? T("Favoriler kaydedilemedi.") : found >= 0 ? T("Favorilerden çıkarıldı.") : T("Favorilere eklendi."));
    if (shell->page == PAGE_APP) layout(shell);
}

/* Pages of an app */

static AppPage *app_page_now(const Shell *shell) {
    return shell->store.depth ? shell->store.pages[shell->store.depth - 1] : NULL;
}

static void app_page_free(AppPage *page) {
    if (!page) return;
    entries_free(&page->list);
    free(page);
}

/* Read the answer of an app. Unknown kinds of entries are left out. */
static AppPage *app_page_read(const char *data) {
    AppPage *page = calloc(1, sizeof(*page));
    size_t size = strlen(data) + 64, used = 0;
    if (!page) return NULL;
    int capacity = 0;
    app_text(json_member(data, "title"), page->title, sizeof(page->title));
    app_text(json_member(data, "search"), page->search, sizeof(page->search));
    for (const char *section = json_first(json_member(data, "sections")); section; section = json_next(section))
        for (const char *entry = json_first(json_member(section, "items")); entry; entry = json_next(entry)) ++capacity;
    capacity = SDL_min(capacity, APP_ENTRIES);
    page->list.text = malloc(size + (size_t)capacity * 24);
    page->list.entries = calloc((size_t)capacity + 1, sizeof(AppEntry));
    if (!page->list.text || !page->list.entries) {
        app_page_free(page);
        return NULL;
    }
    size += (size_t)capacity * 24;
    for (const char *section = json_first(json_member(data, "sections")); section && page->section_count < APP_SECTIONS; section = json_next(section)) {
        AppSection *part = &page->sections[page->section_count];
        app_text(json_member(section, "title"), part->title, sizeof(part->title));
        part->first = page->list.count;
        for (const char *entry = json_first(json_member(section, "items")); entry && page->list.count < capacity; entry = json_next(entry)) {
            static const char *const names[] = {"title", "detail", "picture", "path", "url"};
            char kind[16];
            AppEntry *item = &page->list.entries[page->list.count];
            const char **places[] = {&item->title, &item->detail, &item->picture, &item->path, &item->url};
            size_t before = used;
            json_text(json_member(entry, "kind"), kind, sizeof(kind));
            item->folder = strcmp(kind, "folder") == 0;
            for (int i = 0; i < 5; ++i) {
                json_text(json_member(entry, names[i]), page->list.text + used, size - used);
                *places[i] = page->list.text + used;
                used += strlen(page->list.text + used) + 1;
            }
            bool good = item->title[0] && (item->folder ? item->path[0] != '\0' : strcmp(kind, "audio") == 0 && live_web(item->url));
            if (good) ++page->list.count;
            else used = before;
        }
        part->count = page->list.count - part->first;
        if (part->count) ++page->section_count;
    }
    return page;
}

/* Section `index` of the page on the screen. The favourites come first on the first page. */
static bool app_section(const Shell *shell, int index, const char **title, const AppEntry **entries, int *count) {
    const StoreUi *store = &shell->store;
    const AppPage *page = app_page_now(shell);
    if (!page || page->loading) return false;
    if (store->depth == 1 && store->favorites.count) {
        if (index == 0) {
            *title = T("Favorilerin");
            *entries = store->favorites.entries;
            *count = store->favorites.count;
            return true;
        }
        --index;
    }
    if (index < 0 || index >= page->section_count) return false;
    *title = page->sections[index].title;
    *entries = page->list.entries + page->sections[index].first;
    *count = page->sections[index].count;
    return true;
}

static bool app_shelves(const Shell *shell) {
    const AppPage *page = app_page_now(shell);
    return page && (page->section_count > 1 || shell->store.depth == 1);
}

static void app_layout(Shell *shell) {
    const AppPage *page = app_page_now(shell);
    const AppEntry *entries;
    const char *title;
    int count, y = 200;
    if (page && page->search[0]) add_row(shell, ROW_APP_SEARCH, 1, 110, 44, 0);
    for (int i = 0; i < APP_SECTIONS + 1 && app_section(shell, i, &title, &entries, &count); ++i) {
        bool folders = entries[0].folder;
        int height = folders ? FOLDER_H : PLATE_H + 50;
        if (title[0]) y += 34;
        if (app_shelves(shell)) {
            add_row(shell, ROW_SHELF, count, y, height, i);
            y += height + (folders ? 28 : 18);
        } else for (int first = 0; first < count; first += GRID_COLUMNS) {
            add_row(shell, ROW_SHEET, SDL_min(count - first, GRID_COLUMNS), y, height, first);
            y += height + 18;
        }
    }
    if (shell->row_count < 2 || (shell->row_count == 2 && page && page->search[0])) add_row(shell, ROW_APP_WAIT, 1, 234, 110, 0);
}

/* The entry under the focus. */
static const AppEntry *app_focused(const Shell *shell, const AppEntry **entries, int *count, int *index) {
    const Row *row = &shell->rows[shell->row];
    const char *title;
    if (row->kind != ROW_SHELF && row->kind != ROW_SHEET) return NULL;
    if (!app_section(shell, row->kind == ROW_SHELF ? row->first : 0, &title, entries, count)) return NULL;
    *index = shell->columns[shell->row] + (row->kind == ROW_SHEET ? row->first : 0);
    return *index < *count ? &(*entries)[*index] : NULL;
}

static void app_focus_first(Shell *shell) {
    const AppPage *page = app_page_now(shell);
    layout(shell);
    memset(shell->columns + 1, 0, sizeof(shell->columns) - sizeof(shell->columns[0]));
    memset(shell->shelf_x, 0, sizeof(shell->shelf_x));
    shell->row = page && page->search[0] && shell->row_count > 2 ? 2 : 1;
    shell->scroll = (Spring){0, 0};
    shell->old_row = -1;
    shell->focus_changed = shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

/* Ask for the page on top. */
static void app_page_ask(Shell *shell) {
    StoreUi *store = &shell->store;
    AppPage *page = app_page_now(shell);
    const AppFacts *app = app_find(&store->installed, store->running);
    AppHandle handle;
    char path[900], query[500], fields[1600], country[4];
    if (!page || !app) return;
    app_handle(app, &handle);
    request_quote(page->path, path, sizeof(path));
    request_quote(page->query, query, sizeof(query));
    snprintf(country, sizeof(country), "%.2s", shell->wifi_view.country);
    if (strlen(country) != 2 || strcmp(country, "00") == 0) strcpy(country, setup_places[SDL_AtomicGet(&language_now)].country);
    snprintf(fields, sizeof(fields), "\"path\":\"%s\",\"query\":\"%s\",\"country\":\"%s\"", path, query, country);
    page->loading = true;
    page->error = APP_FINE;
    store->asked = asker_ask(&shell->asker, ASK_BROWSE, &handle, fields, NULL, NULL);
    if (!store->asked) {
        page->loading = false;
        page->error = APP_FAILED;
    }
    memset(&handle, 0, sizeof(handle));
}

static void app_push(Shell *shell, const char *title, const char *path, const char *query) {
    StoreUi *store = &shell->store;
    if (store->depth == APP_DEPTH) return;
    AppPage *page = calloc(1, sizeof(*page));
    if (!page) return;
    if (store->depth) {
        store->pages[store->depth - 1]->row = shell->row;
        store->pages[store->depth - 1]->column = shell->columns[shell->row];
    }
    snprintf(page->title, sizeof(page->title), "%s", title);
    snprintf(page->path, sizeof(page->path), "%s", path);
    snprintf(page->query, sizeof(page->query), "%s", query);
    store->pages[store->depth++] = page;
    app_page_ask(shell);
    app_focus_first(shell);
}

static void app_leave(Shell *shell) {
    StoreUi *store = &shell->store;
    while (store->depth) {
        app_page_free(store->pages[--store->depth]);
        store->pages[store->depth] = NULL;
    }
    if (store->asked) asker_ask(&shell->asker, ASK_NONE, NULL, NULL, NULL, NULL);
    store->asked = 0;
}

static void app_run_open(Shell *shell, const char *id) {
    StoreUi *store = &shell->store;
    const AppFacts *app = app_find(&store->installed, id);
    if (!app) return;
    if (app->abilities & APP_SCREEN) {
        web_open(shell, app->id);
        return;
    }
    if (app->abilities & APP_CAST) {
        cast_open(shell, app->id);
        return;
    }
    if (app->abilities & APP_GAMES) {
        games_open(shell, app->id);
        return;
    }
    if (app->abilities & APP_DISC) {
        disc_open_app(shell);
        return;
    }
    app_leave(shell);
    store->from_page = shell->page == PAGE_APPS || shell->page == PAGE_SEARCH ? shell->page : PAGE_HOME;
    store->from_row = shell->row;
    store->from_column = shell->columns[shell->row];
    store->from_detail = app_page_open(shell);
    snprintf(store->running, sizeof(store->running), "%s", app->id);
    favorites_load(shell, app->id);
    page_open(shell, PAGE_APP, 1);
    app_push(shell, app->name, "", "");
}

static void app_search(Shell *shell, const char *query) {
    /* A search from the results of another one takes its place. */
    if (shell->store.depth > 1 && app_page_now(shell)->query[0]) app_page_free(shell->store.pages[--shell->store.depth]);
    app_push(shell, query, "", query);
}

static bool app_back(Shell *shell) {
    StoreUi *store = &shell->store;
    if (store->depth > 1) {
        app_page_free(store->pages[--store->depth]);
        if (store->asked) asker_ask(&shell->asker, ASK_NONE, NULL, NULL, NULL, NULL);
        store->asked = 0;
        AppPage *page = app_page_now(shell);
        int row = page->row, column = page->column;
        if (page->error || page->loading) app_page_ask(shell);
        app_focus_first(shell);
        if (row < shell->row_count) {
            shell->row = row;
            shell->columns[row] = SDL_clamp(column, 0, shell->rows[row].count - 1);
        }
        return true;
    }
    int row = store->from_row, column = store->from_column;
    app_leave(shell);
    page_open(shell, store->from_page, 1);
    if (!store->from_detail && row < shell->row_count && row > 0) {
        shell->row = row;
        shell->columns[row] = SDL_clamp(column, 0, shell->rows[row].count - 1);
    }
    return true;
}

/* The page on the screen got its answer. */
static void app_page_arrived(Shell *shell, AppAnswer *answer) {
    StoreUi *store = &shell->store;
    AppPage *page = app_page_now(shell), *fresh = answer->data ? app_page_read(answer->data) : NULL;
    if (!page || answer->serial != store->asked) {
        app_page_free(fresh);
        return;
    }
    store->asked = 0;
    page->loading = false;
    page->error = answer->error ? answer->error : fresh ? APP_FINE : APP_FAILED;
    if (fresh) {
        char path[sizeof(page->path)], query[sizeof(page->query)];
        strcpy(path, page->path);
        strcpy(query, page->query);
        if (!fresh->title[0]) strcpy(fresh->title, page->title);
        entries_free(&page->list);
        *page = *fresh;
        strcpy(page->path, path);
        strcpy(page->query, query);
        free(fresh);
    }
    if (shell->page == PAGE_APP) {
        bool top = shell->row == 0;
        app_focus_first(shell);
        if (top) shell->row = 0;
    }
}

static bool app_enter(Shell *shell) {
    StoreUi *store = &shell->store;
    const Row *row = &shell->rows[shell->row];
    if (row->kind == ROW_APP_SEARCH) {
        Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_APP_SEARCH, app_page_now(shell)->search, "");
        dialog->limit = 60;
        return true;
    }
    if (row->kind == ROW_APP_WAIT) {
        const AppPage *page = app_page_now(shell);
        if (!page || page->loading) return false;
        app_page_ask(shell);
        layout(shell);
        return true;
    }
    const AppEntry *entries;
    int count, index;
    const AppEntry *entry = app_focused(shell, &entries, &count, &index);
    if (!entry) return false;
    if (entry->folder) app_push(shell, entry->title, entry->path, "");
    else {
        /* A mixed list plays only what follows without a folder in between. */
        int first = index, last = index;
        while (first > 0 && !entries[first - 1].folder) --first;
        while (last + 1 < count && !entries[last + 1].folder) ++last;
        listen_start(shell, store->running, entries + first, last - first + 1, index - first);
    }
    return true;
}

static bool app_favorite_key(Shell *shell) {
    const AppEntry *entries;
    int count, index;
    const AppEntry *entry = app_focused(shell, &entries, &count, &index);
    if (!entry || entry->folder) return false;
    app_favorite_toggle(shell, shell->store.running, entry);
    return true;
}

/* Tiles of the home page and of the page of apps */

/* The page of one app, over the home page or the page of apps. */
static void tile_settings(Shell *shell, const char *name) {
    int from = shell->page == PAGE_HOME || shell->page == PAGE_SEARCH ? shell->page + 1 : 0;
    int row = shell->row, column = shell->columns[shell->row];
    char id[APP_ID];
    SDL_strlcpy(id, name, sizeof(id));
    if (from) page_open(shell, PAGE_APPS, 1);
    app_detail_open(shell, id);
    shell->store.from_page_back = from;
    shell->store.back_row = row;
    shell->store.back_column = column;
}

static void tile_open(Shell *shell, int index) {
    const Tile *tile = tile_at(shell, index);
    if (tile->page != PAGE_APP && tile->id[0]) { /* An app that works for other pages. */
        tile_settings(shell, tile->id);
        return;
    }
    const Row *row = &shell->rows[shell->row];
    int column = shell->columns[shell->row];
    bool here = row->kind == ROW_TILES && row->first + column == index;
    /* The tile under the focus is a little larger, see draw_tile. */
    SDL_FRect from = {PAGE_X + TILE_STEP * (float)column - TILE_W * 0.065f, (float)row->y - shell->scroll.value - TILE_H * 0.065f, TILE_W * 1.13f, TILE_H * 1.13f};
    launch_open(shell, tile, here ? &from : NULL);
}

/* The menu of a tile on the home page, and moving it */

enum { TILE_MOVE, TILE_OPEN, TILE_SETTINGS, TILE_REMOVE, TILE_CHOICES };

/* Which choices a tile has, in this order. */
static int tile_choices(const Tile *tile, int choices[TILE_CHOICES]) {
    int count = 0;
    choices[count++] = TILE_MOVE;
    choices[count++] = TILE_OPEN;
    if (profile_child) return count;
    if (tile->id[0] && tile->page == PAGE_APP) choices[count++] = TILE_SETTINGS;
    if (tile->id[0]) choices[count++] = TILE_REMOVE;
    return count;
}

static bool tile_menu(Shell *shell) {
    static const char *names[] = {"Taşı", "Aç", "Uygulama Ayarları", "Kaldır"};
    const Row *row = &shell->rows[shell->row];
    int choices[TILE_CHOICES];
    if (row->kind != ROW_TILES) return false;
    const Tile *tile = &shell->store.tiles[row->first + shell->columns[shell->row]];
    int count = tile_choices(tile, choices);
    tile_key(tile, shell->store.menu);
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_TILE_MENU, tile->id[0] ? tile->name : T(tile->name), "");
    for (int i = 0; i < count; ++i) dialog_option(dialog, T(names[choices[i]]));
    return true;
}

static void tile_focus(Shell *shell, int index) {
    for (int r = 1; r < shell->row_count; ++r)
        if (shell->rows[r].kind == ROW_TILES && index >= shell->rows[r].first && index < shell->rows[r].first + shell->rows[r].count) {
            focus_move(shell, r, index - shell->rows[r].first);
            shell->old_row = -1;
            return;
        }
}

static void tile_move_start(Shell *shell) {
    StoreUi *store = &shell->store;
    if (tile_find(store, store->menu) < 0) return;
    memcpy(store->before, store->order, sizeof(store->before));
    store->before_count = store->order_count;
    strcpy(store->moving, store->menu);
    motion_start(shell);
}

static void tile_move_end(Shell *shell, bool keep) {
    StoreUi *store = &shell->store;
    if (!keep) {
        memcpy(store->order, store->before, sizeof(store->order));
        store->order_count = store->before_count;
        tiles_collect(shell);
        layout(shell);
        tile_focus(shell, SDL_max(tile_find(store, store->moving), 0));
    } else if (!tiles_write(store)) notice(shell, T("Ayar kaydedilemedi."));
    store->moving[0] = '\0';
}

/* Take the tile out and put it in at another place. The ones between make room. */
static void tile_move(Shell *shell, int from, int to) {
    StoreUi *store = &shell->store;
    SDL_FPoint shift[TILE_LIMIT];
    float left = 1 - art_ease(store->shift_changed, 170.0f);
    for (int i = 0; i < store->tile_count; ++i) {
        int target = i == from ? to : i > from && i <= to ? i - 1 : i < from && i >= to ? i + 1 : i;
        tile_key(&store->tiles[i], store->order[target]);
        shift[target] = (SDL_FPoint){store->shift[i].x * left + TILE_STEP * (float)(i % TILE_COLUMNS - target % TILE_COLUMNS),
                                     store->shift[i].y * left + (float)(TILE_ROW * (i / TILE_COLUMNS - target / TILE_COLUMNS))};
    }
    store->order_count = store->tile_count;
    tiles_collect(shell);
    memcpy(store->shift, shift, (size_t)store->tile_count * sizeof(shift[0]));
    store->shift_changed = SDL_GetTicks64();
    tile_focus(shell, to);
}

static bool tile_move_key(Shell *shell, SDL_Keycode key) {
    StoreUi *store = &shell->store;
    int at = tile_find(store, store->moving), to = at;
    if (at < 0 || is_enter(key) || key == SDLK_MENU || key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        tile_move_end(shell, at < 0 || is_enter(key) || key == SDLK_MENU);
        return true;
    }
    if (key == SDLK_LEFT) to = at - 1;
    else if (key == SDLK_RIGHT) to = at + 1;
    else if (key == SDLK_UP) to = at - TILE_COLUMNS;
    else if (key == SDLK_DOWN) to = at / TILE_COLUMNS < (store->tile_count - 1) / TILE_COLUMNS ? SDL_min(at + TILE_COLUMNS, store->tile_count - 1) : -1;
    if (to < 0 || to >= store->tile_count || to == at) return false;
    tile_move(shell, at, to);
    return true;
}

static void tile_accept(Shell *shell, const Dialog *done) {
    StoreUi *store = &shell->store;
    int choices[TILE_CHOICES], at = tile_find(store, store->menu);
    if (at < 0) return;
    const Tile *tile = &store->tiles[at];
    const AppFacts *app = app_find(&store->installed, tile->id);
    if (done->id == SET_TILE_REMOVE) {
        if (done->selected == 1 && app) app_remove(shell, tile->id);
        return;
    }
    if (done->selected >= tile_choices(tile, choices)) return;
    int choice = choices[done->selected];
    if (choice == TILE_MOVE) tile_move_start(shell);
    else if (choice == TILE_OPEN) tile_open(shell, at);
    else if (choice == TILE_SETTINGS) tile_settings(shell, tile->id);
    else if (app) app_remove_ask(shell, SET_TILE_REMOVE, app);
}

static void apps_layout(Shell *shell) {
    const StoreUi *store = &shell->store;
    if (store->detail[0]) {
        add_row(shell, ROW_SETTINGS, 1, 122, 0, 0);
        return;
    }
    int y = 192, tiles = store->tile_count - 1; /* Not the way to this page itself. */
    for (int first = 0; first < tiles; first += TILE_COLUMNS) {
        add_row(shell, ROW_TILES, SDL_min(tiles - first, TILE_COLUMNS), y, TILE_H, first);
        y += TILE_ROW;
    }
    y += 56;
    for (int first = 0; first < store->card_count; first += STORE_COLUMNS) {
        add_row(shell, ROW_CARDS, SDL_min(store->card_count - first, STORE_COLUMNS), y, CARD_H, first);
        y += CARD_H + 14;
    }
}

static void draw_card(Shell *shell, const AppFacts *app, float x, float y, float focus) {
    const StoreUi *store = &shell->store;
    const AppFacts *own = app_find(&store->installed, app->id);
    bool bright = focus > 0.5f;
    SDL_Color color = bright ? ink : theme.strong;
    panel(shell, x, y, CARD_W, CARD_H, 18, focus, 0.012f, 0.85f);
    art_shape(&shell->art, SPRITE_PANEL, x + 14, y + 14, 76, 76, 18, app->top, app->bottom, 0, 1);
    draw_logo(shell, app->logo, app->icon, x + 25, y + 25, 54, plate_ink(app->top), 1);
    char value[40];
    bool installing = strcmp(store->installing, app->id) == 0, update = own && app->number > own->number;
    long received = SDL_AtomicGet(&shell->apps.received);
    if (installing) snprintf(value, sizeof(value), T("%%%d"), store->installing_size > 0 ? (int)SDL_min(received * 100 / store->installing_size, 100) : 0);
    else snprintf(value, sizeof(value), "%s", !own ? T("Yükle") : update ? T("Güncelle") : app_enabled(app->id) ? T("Yüklü") : T("Kapalı"));
    bool offer = !installing && (!own || update);
    int width = (int)text_width(shell, FONT_SMALL, value) + (offer ? 32 : 8);
    float right = x + CARD_W - 18;
    SDL_Color plate = bright ? (SDL_Color){32, 32, 38, 255} : theme.chip;
    if (offer) art_shape(&shell->art, SPRITE_PANEL, right - (float)width, y + 36, width, 32, 16, plate, plate, 0, 1);
    text(shell, FONT_SMALL, value, right - (float)width / 2, y + 52, 0.5f, 0, offer ? bright ? white : theme.strong : bright ? quiet_ink : theme.muted, 1);
    int room = CARD_W - 108 - width - 34;
    text(shell, FONT_HEAD, app->name, x + 106, y + 28, 0, room, color, 1);
    paragraph(shell, FONT_SMALL, app->summary, x + 106, y + 54, room, 2, bright ? quiet_ink : theme.soft, 1);
}

static void draw_apps(Shell *shell) {
    const StoreUi *store = &shell->store;
    float top = -shell->scroll.value;
    int last = 0;
    text(shell, FONT_HERO, T("Uygulamalar"), PAGE_X - 2, top + 132, 0, 0, theme.strong, 1);
    for (int pass = 0; pass < 2; ++pass)
        for (int r = 1; r < shell->row_count; ++r) {
            const Row *row = &shell->rows[r];
            if (row->kind == ROW_TILES) last = row->y + row->height;
            if ((r == shell->row) != (pass == 1)) continue;
            for (int i = 0; i < row->count; ++i) {
                if (row->kind == ROW_TILES) draw_tile(shell, tile_at(shell, row->first + i), PAGE_X + TILE_STEP * (float)i, row->y + top, focus_of(shell, r, i), 1, true);
                else draw_card(shell, store->cards[row->first + i], PAGE_X + (float)CARD_STEP * i, row->y + top, focus_of(shell, r, i));
            }
        }
    float y = (float)last + top + 82;
    text(shell, FONT_HEAD, T("Mağaza"), PAGE_X, y, 0, 0, theme.strong, 1);
    const char *state = store->state == STORE_READING ? T("Mağaza okunuyor…") : store->state == STORE_UNREACHABLE ? T("Mağazaya ulaşılamadı. İnternet bağlantısını kontrol et.") : "";
    text(shell, FONT_SMALL, state, PAGE_RIGHT, y, 1, 0, theme.muted, 1);
    if (!store->card_count && store->state == STORE_READY) text(shell, FONT_BODY, T("Mağazada henüz uygulama yok."), PAGE_X, y + 46, 0, 0, theme.soft, 1);
}

static void draw_app_detail(Shell *shell) {
    const StoreUi *store = &shell->store;
    const AppFacts *offer = app_find(&store->offered, store->detail), *app = offer ? offer : app_find(&store->installed, store->detail);
    if (!app) return;
    art_shape(&shell->art, SPRITE_PANEL, PAGE_X, 122, 132, 132, 30, app->top, app->bottom, 0, 1);
    draw_logo(shell, app->logo, app->icon, PAGE_X + 18, 140, 96, plate_ink(app->top), 1);
    text(shell, text_width(shell, FONT_TITLE, app->name) > SIDE_X - PAGE_X - 24 ? FONT_CLOCK : FONT_TITLE, app->name, PAGE_X, 296, 0, SIDE_X - PAGE_X - 24, theme.strong, 1);
    float y = 334 + paragraph(shell, FONT_BODY, app->summary, PAGE_X + 2, 336, SIDE_X - PAGE_X - 40, 6, theme.soft, 1) + 14;
    paragraph(shell, FONT_SMALL, app->notice, PAGE_X + 2, y, SIDE_X - PAGE_X - 40, 4, theme.muted, 1);
    draw_items(shell);
}

static void draw_entry(Shell *shell, const AppEntry *entry, float x, float y, float focus) {
    float grow = 0.045f * focus;
    if (x > UI_WIDTH + 30 || x + POSTER_W < -30 || y > UI_HEIGHT + 30 || y + PLATE_H + 60 < 0) return;
    if (entry->folder) {
        static const SDL_Color shades[][2] = {
            {{124, 52, 58, 255}, {70, 28, 38, 255}}, {{46, 78, 130, 255}, {26, 44, 82, 255}}, {{36, 102, 94, 255}, {18, 58, 58, 255}},
            {{92, 58, 134, 255}, {52, 32, 82, 255}}, {{132, 82, 38, 255}, {80, 46, 22, 255}}, {{62, 68, 88, 255}, {36, 40, 54, 255}},
        };
        const SDL_Color *shade = shades[live_hash(entry->path) % 6];
        if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, POSTER_W, FOLDER_H, 16, theme.glow, theme.glow, grow, focus);
        art_shape(&shell->art, SPRITE_PANEL, x, y, POSTER_W, FOLDER_H, 16, shade[0], shade[1], grow, 1);
        if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, POSTER_W, FOLDER_H, 16, white, white, grow, focus);
        text(shell, FONT_HEAD, entry->title, x + POSTER_W / 2.0f, y + FOLDER_H / 2.0f, 0.5f, POSTER_W - 20, white, 1);
        return;
    }
    Channel station = {.name = entry->title, .group = entry->title, .logo = entry->picture};
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, POSTER_W, PLATE_H, 16, theme.glow, theme.glow, grow, focus);
    tv_logo(shell, &station, x, y, POSTER_W, PLATE_H, grow);
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, POSTER_W, PLATE_H, 16, white, white, grow, focus);
    const ListenUi *listen = &shell->listen;
    if (listening(shell) && listen->app[0] && strcmp(listen->list.entries[listen->at].url, entry->url) == 0) {
        art_shape(&shell->art, SPRITE_PANEL, x + POSTER_W - 38, y + 8, 30, 30, 15, (SDL_Color){20, 20, 24, 220}, (SDL_Color){20, 20, 24, 220}, 0, 1);
        art_icon(&shell->art, ICON_SPEAKER, x + POSTER_W - 32, y + 14, 18, theme.amber, 1);
    }
    text(shell, FONT_SMALL, entry->title, x + POSTER_W / 2.0f, y + PLATE_H + 18 + 5 * focus, 0.5f, POSTER_W - 4, focus > 0.5f ? theme.strong : theme.soft, 1);
    text(shell, FONT_SMALL, entry->detail, x + POSTER_W / 2.0f, y + PLATE_H + 38 + 5 * focus, 0.5f, POSTER_W - 4, theme.muted, 1);
}

static void draw_app(Shell *shell) {
    const AppPage *page = app_page_now(shell);
    if (!page) return;
    float top = -shell->scroll.value;
    text(shell, FONT_HERO, page->title, PAGE_X - 2, top + 132, 0, 860, theme.strong, 1);
    for (int pass = 0; pass < 2; ++pass)
        for (int r = 1; r < shell->row_count; ++r) {
            const Row *row = &shell->rows[r];
            float y = row->y + top;
            if ((r == shell->row) != (pass == 1) || y > UI_HEIGHT + 60 || y + row->height < 0) continue;
            if (row->kind == ROW_APP_SEARCH) {
                float width = text_width(shell, FONT_HEAD, page->search) + 76;
                button(shell, ICON_SEARCH, page->search, PAGE_RIGHT - width, y, focus_of(shell, r, 0), 1);
                continue;
            }
            if (row->kind == ROW_APP_WAIT) {
                const char *title = page->loading ? T("Yükleniyor…") : page->error == APP_UNREACHABLE ? T("Hizmete ulaşılamadı") : page->error ? T("Bir sorun oluştu") : T("Sonuç bulunamadı");
                const char *detail = page->loading ? "" : page->error ? T("Yeniden denemek için Enter'a bas.") : T("Başka bir ad yazmayı dene.");
                float focus = page->loading ? 0 : focus_of(shell, r, 0);
                panel(shell, PAGE_X, y, PAGE_W, 110, 18, focus, 0.008f, 0.8f);
                text(shell, FONT_HEAD, title, PAGE_X + 36, y + (detail[0] ? 42 : 55), 0, 0, focus > 0.5f ? ink : theme.strong, 1);
                text(shell, FONT_SMALL, detail, PAGE_X + 36, y + 70, 0, 0, focus > 0.5f ? quiet_ink : theme.muted, 1);
                continue;
            }
            const AppEntry *entries;
            const char *title;
            int count;
            bool shelf = row->kind == ROW_SHELF;
            if (!app_section(shell, shelf ? row->first : 0, &title, &entries, &count)) continue;
            if (shelf || row->first == 0) text(shell, FONT_HEAD, title, PAGE_X, y - 24, 0, 0, theme.strong, 1);
            float slide = shelf ? shell->shelf_x[row->first].value : 0;
            for (int order = 0; order <= row->count; ++order) {
                /* The focused entry comes after the others. */
                int i = order < row->count ? order : shell->columns[r];
                if ((order < row->count) == (r == shell->row && i == shell->columns[r])) continue;
                draw_entry(shell, &entries[(shelf ? 0 : row->first) + i], PAGE_X + (float)POSTER_STEP * i - slide, y, focus_of(shell, r, i));
            }
        }
}

/* Take over what the threads have done. Returns true if anything changed. */
static bool apps_sync(Shell *shell) {
    static AppAnswer answer;
    StoreUi *store = &shell->store;
    Apps *apps = &shell->apps;
    int version = SDL_AtomicGet(&apps->version), asked = SDL_AtomicGet(&shell->asker.version), received = SDL_AtomicGet(&apps->received) >> 16;
    bool changed = store->installing[0] && received != store->received;
    store->received = received;
    if (version != store->version && apps->mutex) {
        char finished[APP_ID], checked[APP_ID];
        store->version = version;
        changed = true;
        SDL_LockMutex(apps->mutex);
        AppList before = store->installed;
        AppState states[APP_LIMIT];
        memcpy(states, store->states, sizeof(states));
        store->installed = apps->installed;
        store->offered = apps->offered;
        store->state = apps->store;
        strcpy(store->installing, apps->installing);
        store->installing_size = apps->installing_size;
        strcpy(finished, apps->finished);
        strcpy(checked, apps->checked);
        InstallState result = apps->result;
        AppState check = apps->check_result;
        apps->finished[0] = apps->checked[0] = '\0';
        SDL_CondBroadcast(apps->condition);
        SDL_UnlockMutex(apps->mutex);
        for (int i = 0; i < store->installed.count; ++i) {
            const AppFacts *old = app_find(&before, store->installed.items[i].id);
            store->states[i] = old ? states[old - before.items] : STATE_UNKNOWN;
        }
        apps_apply(shell);
        for (int i = 0; i < store->installed.count; ++i)
            if (!app_find(&before, store->installed.items[i].id) || strcmp(finished, store->installed.items[i].id) == 0) app_try(shell, &store->installed.items[i]);
        if (store->heirs) apps_inherited(shell);
        AppState *state = checked[0] ? app_state(shell, checked) : NULL;
        if (state) *state = check;
        const AppFacts *app = finished[0] ? app_find(&store->offered, finished) : NULL;
        if (app) {
            char message[160];
            const char *form = result == INSTALL_DONE ? T("%s yüklendi.") : result == INSTALL_UNREACHABLE ? T("%s indirilemedi. İnternet bağlantısını kontrol et.") :
                               result == INSTALL_DAMAGED ? T("%s paketi doğrulanamadı, yüklenmedi.") : T("%s yüklenemedi.");
            snprintf(message, sizeof(message), form, app->name);
            notice(shell, message);
        }
        /* The app on the screen may be gone. */
        if (app_page_open(shell) && !app_find(&store->offered, store->detail) && !app_find(&store->installed, store->detail)) app_detail_close(shell);
        if (shell->page == PAGE_APP && !app_find(&store->installed, store->running)) {
            app_leave(shell);
            page_open(shell, PAGE_HOME, 1);
        }
    }
    if (asked == store->asked_version) return changed;
    store->asked_version = asked;
    if (!asker_take(&shell->asker, &answer)) return changed;
    if (answer.kind == ASK_BROWSE) app_page_arrived(shell, &answer);
    else subtitle_answered(shell, &answer);
    free(answer.data);
    answer.data = NULL;
    return true;
}

static void apps_free(Shell *shell) {
    app_leave(shell);
    entries_free(&shell->store.favorites);
    player_stop(&shell->listen.player);
    entries_free(&shell->listen.list);
}

#endif
