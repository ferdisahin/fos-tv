#ifndef FOS_WEB_UI_H
#define FOS_WEB_UI_H

/*
 * The browser: a first page with an address field and the sites of the viewer, and above a page the menu, the
 * pointer and the controls of a film. The pages themselves come from an app, see app_screen.h.
 */

#define WEB_HOLD_MS 550
#define WEB_TILE_W 196
#define WEB_TILE_STEP 216
#define WEB_COLUMNS 5
#define WEB_SEARCH "https://duckduckgo.com/?q="

/* An app for one site has its address in app.json. It opens at once, and gets the keys as they are. Empty for the browser. */
static char web_site[300];

static void web_store_path(char *path, size_t size, const char *name) {
    char directory[PATH_MAX - 40];
    if (!settings_directory(directory, sizeof(directory), true) || snprintf(path, size, "%s/%s", directory, name) >= (int)size) path[0] = '\0';
}

static void web_sites_read(const char *name, WebSite *sites, int limit, int *count) {
    char path[PATH_MAX];
    web_store_path(path, sizeof(path), name);
    char *data = path[0] ? live_read(path, 64 << 10, NULL) : NULL, *rest = data;
    *count = 0;
    for (char *line; *count < limit && rest && (line = strsep(&rest, "\n"));) {
        char *url = strsep(&line, "\t");
        if (!line || !live_web(url)) continue;
        SDL_strlcpy(sites[*count].url, url, sizeof(sites[0].url));
        SDL_strlcpy(sites[*count].name, line, sizeof(sites[0].name));
        text_plain(sites[(*count)++].name);
    }
    free(data);
}

static void web_sites_write(const char *name, const WebSite *sites, int count) {
    char path[PATH_MAX], *data = NULL;
    size_t size = 0;
    web_store_path(path, sizeof(path), name);
    FILE *file = path[0] ? open_memstream(&data, &size) : NULL;
    if (!file) return;
    for (int i = 0; i < count; ++i) fprintf(file, "%s\t%s\n", sites[i].url, sites[i].name);
    if (fclose(file) == 0) live_write(path, data, size);
    free(data);
}

static void web_host(const char *url, char *host, size_t size) {
    const char *start = strstr(url, "://");
    start = start ? start + 3 : url;
    if (strncmp(start, "www.", 4) == 0) start += 4;
    SDL_strlcpy(host, start, SDL_min(size, strcspn(start, "/?#") + 1));
}

static int web_site_find(const WebSite *sites, int count, const char *url) {
    for (int i = 0; i < count; ++i) if (strcmp(sites[i].url, url) == 0) return i;
    return -1;
}

static void web_sites_remove(WebSite *sites, int *count, int index) {
    memmove(sites + index, sites + index + 1, (size_t)(--*count - index) * sizeof(sites[0]));
}

/* The page that is open goes to the front of the last ones. One for each site. */
static void web_remember(Shell *shell) {
    WebUi *web = &shell->web;
    char host[120], other[120];
    if (web_site[0]) return;
    if (!live_web(web->url) || !web->title[0]) return;
    web_host(web->url, host, sizeof(host));
    for (int i = web->recent_count - 1; i >= 0; --i) {
        web_host(web->recent[i].url, other, sizeof(other));
        if (strcmp(host, other) == 0) web_sites_remove(web->recent, &web->recent_count, i);
    }
    if (web->recent_count == WEB_RECENT) --web->recent_count;
    memmove(web->recent + 1, web->recent, (size_t)web->recent_count++ * sizeof(web->recent[0]));
    SDL_strlcpy(web->recent[0].url, web->url, sizeof(web->recent[0].url));
    SDL_strlcpy(web->recent[0].name, web->title, sizeof(web->recent[0].name));
    web_sites_write("web_recent", web->recent, web->recent_count);
}

/* What was typed: an address, or words to look for. */
static void web_address(const char *typed, char *url, size_t size) {
    while (*typed == ' ') ++typed;
    size_t length = strlen(typed);
    while (length && typed[length - 1] == ' ') --length;
    const char *dot = memchr(typed, '.', length);
    bool full = SDL_strncasecmp(typed, "https://", 8) == 0 || SDL_strncasecmp(typed, "http://", 7) == 0;
    bool address = full || (!memchr(typed, ' ', length) && ((dot && dot > typed && dot + 1 < typed + length) || strncmp(typed, "localhost", 9) == 0));
    if (address) {
        snprintf(url, size, "%s%.*s", full ? "" : "https://", (int)length, typed);
        return;
    }
    size_t used = (size_t)snprintf(url, size, "%s", WEB_SEARCH);
    for (size_t i = 0; i < length && used + 4 < size; ++i) {
        unsigned char letter = (unsigned char)typed[i];
        if (SDL_isalnum(letter) && letter < 128) url[used++] = (char)letter;
        else used += (size_t)snprintf(url + used, size - used, letter == ' ' ? "+" : "%%%02X", letter);
    }
    url[used] = '\0';
}

static bool web_engine(Shell *shell) {
    WebUi *web = &shell->web;
    if (web->screen.file >= 0) return true;
    int width = UI_WIDTH, height = UI_HEIGHT;
    bool plain = true;
    if (!shell->remote.enabled) SDL_GetRendererOutputSize(shell->renderer, &width, &height);
#ifdef FOS_HAVE_GSTREAMER
    plain = !gpu_video.ready;
#endif
    if (height > 1080) {
        width = 1920;
        height = 1080;
    }
    const char *device = shell->remote.enabled ? "" : player_audio_device[0] ? player_audio_device : getenv("FOS_ALSA_DEVICE");
    web->ended = !screen_start(&web->screen, web->app, width, height, height * 100 / UI_HEIGHT, plain, device, &shell->sounds, shell->muted ? 0 : shell->volume);
    web->started_at = SDL_GetTicks64();
    if (!web->ended && !web->ads) screen_do(&web->screen, "ads", "0");
    return !web->ended;
}

static void web_go(Shell *shell, const char *url) {
    WebUi *web = &shell->web;
    if (web_site[0]) url = web_site;
    if (!live_web(url)) return;
    web->failed[0] = web->title[0] = web->blocked[0] = '\0';
    web->film = (WebFilm){0};
    web->full = web->grown = false;
    web->load = 5;
    web->on_page = true;
    web->fresh = true;
    web->bar_until = SDL_GetTicks64() + 4000;
    SDL_strlcpy(web->url, url, sizeof(web->url));
    if (!web_engine(shell)) return;
    if (web->screen.ready) {
        screen_do(&web->screen, "visible", "1");
        screen_do(&web->screen, "open", url);
    } /* Otherwise it is opened as soon as the engine is there. */
}

static void web_open(Shell *shell, const char *app) {
    WebUi *web = &shell->web;
    listen_stop(shell);
    memset(web, 0, sizeof(*web));
    web->screen.file = web->screen.frame = -1;
    SDL_strlcpy(web->app, app, sizeof(web->app));
    web->open = true;
    web->ads = settings_number("web_ads", 1, 0, 1);
    web->zoom = settings_number("web_zoom", 100, 50, 200);
    web->mouse = settings_number("web_pointer", 0, 0, 1);
    web->x = UI_WIDTH / 2;
    web->y = UI_HEIGHT / 2;
    char kept[8];
    web_sites_read("web_favorites", web->sites, WEB_SITES, &web->site_count);
    if (!settings_text("web_started", kept, sizeof(kept))) {
        static const WebSite first[] = {{"https://www.youtube.com/", "YouTube"}, {"https://archive.org/details/movies", "Internet Archive"}, {"https://www.wikipedia.org/", "Wikipedia"}};
        memcpy(web->sites, first, sizeof(first));
        web->site_count = 3;
        web_sites_write("web_favorites", web->sites, web->site_count);
        settings_save_text("web_started", "1");
    }
    web_sites_read("web_recent", web->recent, WEB_RECENT, &web->recent_count);
    char root[PATH_MAX - 64], about[PATH_MAX];
    char *data = apps_root(root, sizeof(root)) && snprintf(about, sizeof(about), "%s/%s/app.json", root, app) < (int)sizeof(about) ? live_read(about, APP_ABOUT, NULL) : NULL;
    if (!data || !json_skip(data) || !json_text(json_member(data, "address"), web_site, sizeof(web_site)) || !live_web(web_site)) web_site[0] = '\0';
    free(data);
    if (web_site[0]) {
        web->ads = web->mouse = false;
        web->zoom = 100;
        web_go(shell, web_site);
        return;
    }
    web_engine(shell); /* It is ready by the time the viewer has chosen. */
}

static void web_close(Shell *shell) {
    WebUi *web = &shell->web;
    if (!web->open) return;
    if (web->on_page) web_remember(shell);
    if (web->screen.frames) fprintf(stderr, "FOS_WEB_CLOSED pictures=%ld copied=%s\n", web->screen.frames, web->screen.buffers[0].memory ? "yes" : "no");
    screen_stop(&web->screen);
    web->open = false;
    if (shell->dialog.kind && shell->dialog.id >= SET_WEB_MENU && shell->dialog.id <= SET_WEB_CLEAR) dialog_close(shell);
}

static void web_leave_page(Shell *shell) {
    WebUi *web = &shell->web;
    if (web_site[0]) {
        web_close(shell);
        return;
    }
    web_remember(shell);
    screen_do(&web->screen, "full", "0");
    screen_do(&web->screen, "visible", "0");
    screen_do(&web->screen, "open", "about:blank");
    web->on_page = web->full = false;
    web->film = (WebFilm){0};
    if (web->row == 2) web->column = 0; /* It is the first of the last ones now. */
}

static bool web_playing(const Shell *shell) {
    return shell->web.open && shell->web.on_page && shell->web.film.state == WEB_PLAYING;
}

static bool web_controls(const Shell *shell) {
    const WebUi *web = &shell->web;
    return web->full && (web->film.state != WEB_PLAYING || SDL_GetTicks64() < web->controls_until);
}

/* Windows of the browser */

static void web_ask_address(Shell *shell) {
    Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_WEB_ADDRESS, T("Adres veya Arama"), T("Örnek: archive.org ya da bir film adı"));
    dialog->limit = 300;
}

static void web_menu(Shell *shell) {
    WebUi *web = &shell->web;
    char text[100];
    if (!web->on_page) {
        Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_WEB_MENU, T("Tarayıcı"), "");
        if (web->row == 1 && web->column < web->site_count) dialog_option(dialog, T("Bu Siteyi Kaldır"));
        dialog_option(dialog, T("Geçmişi ve Çerezleri Temizle"));
        dialog_option(dialog, T("Tarayıcıyı Kapat"));
        return;
    }
    web_host(web->url, text, sizeof(text));
    char heading[100];
    SDL_utf8strlcpy(heading, web->title[0] ? web->title : text, sizeof(heading));
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_WEB_MENU, heading, web->title[0] ? text : "");
    if (web->film.state) dialog_option(dialog, web->full ? T("Tam Ekrandan Çık") : T("Videoyu Tam Ekran İzle"));
    if (web->blocked[0]) dialog_option(dialog, T("Engellenen Sayfayı Aç"));
    dialog_option(dialog, T("Adres veya Arama"));
    dialog_option(dialog, web->mouse ? T("Bağlantıdan Bağlantıya Gez") : T("İmleçle Gez"));
    dialog_option(dialog, web_site_find(web->sites, web->site_count, web->url) >= 0 ? T("Favorilerden Çıkar") : T("Favorilere Ekle"));
    dialog_option(dialog, T("Sayfayı Yenile"));
    dialog_option(dialog, T("Yazıları Büyüt"));
    dialog_option(dialog, T("Yazıları Küçült"));
    dialog_option(dialog, web->ads ? T("Reklamları Engelleme") : T("Reklamları Engelle"));
    dialog_option(dialog, T("Açılış Sayfası"));
    dialog_option(dialog, T("Tarayıcıyı Kapat"));
}

static void web_pointer_show(Shell *shell) {
    WebUi *web = &shell->web;
    screen_send(&web->screen, SCREEN_POINTER, web->x, web->y, 0, 0, NULL);
}

static void web_menu_choose(Shell *shell, const char *name) {
    WebUi *web = &shell->web;
#define IS(text) (strcmp(name, text) == 0)
    if (IS(T("Adres veya Arama"))) web_ask_address(shell);
    else if (IS(T("Videoyu Tam Ekran İzle"))) {
        screen_do(&web->screen, "full", "1");
        screen_do(&web->screen, "sound", NULL);
        screen_do(&web->screen, "play", NULL);
        web->controls_until = SDL_GetTicks64() + 4000;
    } else if (IS(T("Tam Ekrandan Çık"))) screen_do(&web->screen, "full", "0");
    else if (IS(T("Engellenen Sayfayı Aç"))) {
        screen_do(&web->screen, "window", NULL);
        web->blocked[0] = '\0';
    } else if (IS(T("İmleçle Gez")) || IS(T("Bağlantıdan Bağlantıya Gez"))) {
        web->mouse = !web->mouse;
        settings_save_text("web_pointer", web->mouse ? "1" : "0");
        if (web->mouse) {
            screen_do(&web->screen, "plain", NULL);
            web_pointer_show(shell);
        }
    } else if (IS(T("Favorilere Ekle")) || IS(T("Favorilerden Çıkar"))) {
        int at = web_site_find(web->sites, web->site_count, web->url);
        if (at >= 0) web_sites_remove(web->sites, &web->site_count, at);
        else if (web->site_count == WEB_SITES) {
            notice(shell, T("Favoriler dolu. Önce birini kaldır."));
            return;
        } else {
            WebSite *site = &web->sites[web->site_count++];
            SDL_strlcpy(site->url, web->url, sizeof(site->url));
            if (web->title[0]) SDL_strlcpy(site->name, web->title, sizeof(site->name));
            else web_host(web->url, site->name, sizeof(site->name));
        }
        web_sites_write("web_favorites", web->sites, web->site_count);
        notice(shell, at >= 0 ? T("Favorilerden çıkarıldı.") : T("Favorilere eklendi."));
    } else if (IS(T("Sayfayı Yenile"))) {
        web->failed[0] = '\0';
        screen_do(&web->screen, "reload", NULL);
    } else if (IS(T("Yazıları Büyüt")) || IS(T("Yazıları Küçült"))) {
        char value[8];
        web->zoom = SDL_clamp(web->zoom + (IS(T("Yazıları Büyüt")) ? 25 : -25), 50, 200);
        snprintf(value, sizeof(value), "%d", web->zoom);
        screen_do(&web->screen, "zoom", value);
        settings_save_text("web_zoom", value);
    } else if (IS(T("Reklamları Engelle")) || IS(T("Reklamları Engelleme"))) {
        web->ads = !web->ads;
        settings_save_text("web_ads", web->ads ? "1" : "0");
        screen_do(&web->screen, "ads", web->ads ? "1" : "0");
        screen_do(&web->screen, "reload", NULL);
    } else if (IS(T("Açılış Sayfası"))) web_leave_page(shell);
    else if (IS(T("Tarayıcıyı Kapat"))) web_close(shell);
    else if (IS(T("Bu Siteyi Kaldır"))) {
        web_sites_remove(web->sites, &web->site_count, web->column);
        web_sites_write("web_favorites", web->sites, web->site_count);
        web->column = SDL_max(SDL_min(web->column, web->site_count - 1), 0);
        if (!web->site_count) web->row = 0;
    } else if (IS(T("Geçmişi ve Çerezleri Temizle")))
        dialog_confirm(shell, SET_WEB_CLEAR, T("Geçmiş ve çerezler silinsin mi?"), T("Sitelerdeki oturumların da kapanır."), T("Temizle"));
#undef IS
}

static void web_typed(Shell *shell, int id, const char *typed) {
    WebUi *web = &shell->web;
    char url[sizeof(web->url)];
    if (!web->open) return;
    if (id == SET_WEB_FIELD) screen_send(&web->screen, SCREEN_TYPE, 1, web->field_sends, 0, 0, typed);
    else if (id == SET_WEB_ADDRESS && typed[strspn(typed, " ")]) {
        web_address(typed, url, sizeof(url));
        web_go(shell, url);
    }
}

static void web_accept(Shell *shell, const Dialog *done) {
    WebUi *web = &shell->web;
    if (!web->open) return;
    if (done->id == SET_WEB_MENU) web_menu_choose(shell, done->options[done->selected]);
    else if (done->id == SET_WEB_CHOICE) {
        screen_do(&web->screen, "choose", done->values[done->selected]);
        web->asking = false;
    } else if (done->id == SET_WEB_CONFIRM) {
        screen_do(&web->screen, "answer", done->selected == 1 ? "1" : "0");
        web->asking = false;
    } else if (done->id == SET_WEB_CLEAR && done->selected == 1) {
        web->recent_count = 0;
        web_sites_write("web_recent", web->recent, 0);
        screen_do(&web->screen, "clear", NULL);
    }
}

/* News from the page */

static void web_field(Shell *shell, const char *data) {
    WebUi *web = &shell->web;
    char name[128];
    if (!json_text(json_member(data, "name"), name, sizeof(name)) || !name[0]) SDL_strlcpy(name, T("Yazı"), sizeof(name));
    text_plain(name);
    Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_WEB_FIELD, name, "");
    dialog->secret = json_true(json_member(data, "secret"));
    dialog->limit = 400;
    json_text(json_member(data, "value"), dialog->input, 402);
    web->field_sends = json_true(json_member(data, "send"));
}

static void web_choices(Shell *shell, char *list) {
    WebUi *web = &shell->web;
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_WEB_CHOICE, T("Seç"), "");
    int count = 0, chosen = 0;
    /* The window holds only some, so begin a little before the chosen one. */
    for (const char *at = list, *line; (line = at); ++count) {
        const char *mark = strchr(line, ' ');
        if (mark && mark[1] == '1') chosen = count;
        at = strchr(line, '\n');
        if (at) ++at;
        if (!at) break;
    }
    int first = SDL_max(0, SDL_min(chosen - 3, count + 1 - DIALOG_OPTIONS)), index = 0;
    for (char *line; list && (line = strsep(&list, "\n")); ++index) {
        int number;
        char mark;
        int skip = 0;
        if (index < first || dialog->count >= DIALOG_OPTIONS || sscanf(line, "%d %c %n", &number, &mark, &skip) < 2 || mark == '-') continue;
        if (mark == '1') dialog->active = dialog->count;
        snprintf(dialog->values[dialog->count], sizeof(dialog->values[0]), "%d", number);
        text_plain(line + skip);
        dialog_option(dialog, line[skip] ? line + skip : "–");
    }
    if (!dialog->count) {
        dialog_close(shell);
        screen_do(&web->screen, "choose", "-1");
        return;
    }
    if (dialog->active > 0) dialog_select(dialog, dialog->active);
    web->asking = true;
    web->asking_menu = true;
}

static void web_film(Shell *shell, const char *value) {
    WebUi *web = &shell->web;
    static const char *const names[] = {"none", "playing", "paused", "waiting", "ended", "failed"};
    char state[16] = "";
    WebFilm film = {0};
    int full = 0, muted = 0;
    if (sscanf(value, "%15s %lf %lf %d %d %d %d", state, &film.position, &film.duration, &full, &film.width, &film.height, &muted) < 1) return;
    for (int i = 0; i < COUNT_OF(names); ++i) if (strcmp(state, names[i]) == 0) film.state = (WebFilmState)i;
    film.muted = muted != 0;
    bool began = film.state == WEB_PLAYING && web->film.state != WEB_PLAYING;
    if (film.state != web->film.state) web->controls_until = SDL_GetTicks64() + 3000;
    web->film = film;
    if (web->full != (full != 0)) web->controls_until = SDL_GetTicks64() + 4000;
    web->full = full != 0 && film.state;
    /* A film that the viewer has started fills the screen, once for each page. */
    if (!web_site[0] && began && !web->full && !web->grown && !film.muted && SDL_GetTicks64() - web->pressed_at < 15000 && web->pressed_at) {
        web->grown = true;
        screen_do(&web->screen, "full", "1");
    }
}

static void web_word(Shell *shell, char *text) {
    WebUi *web = &shell->web;
    char *value = strchr(text, ' ');
    if (value) *value++ = '\0';
    else value = text + strlen(text);
#define IS(name) (strcmp(text, name) == 0)
    if (IS("title")) {
        SDL_strlcpy(web->title, value, sizeof(web->title));
        text_plain(web->title);
    } else if (IS("url")) {
        if (live_web(value)) SDL_strlcpy(web->url, value, sizeof(web->url));
    } else if (IS("load")) web->load = SDL_clamp(atoi(value), 0, 100);
    else if (IS("busy")) web->busy = value[0] == '1'; /* The page has not answered a key yet. */
    else if (IS("page")) {
        web->failed[0] = '\0';
        web->grown = web->full = web->fresh = web->busy = false;
        web->bar_until = SDL_GetTicks64() + 2500;
        screen_do_number(&web->screen, "zoom", web->zoom);
    } else if (IS("state")) {
        int back = 0, forward = 0, secure = 0;
        sscanf(value, "%d %d %d", &back, &forward, &secure);
        web->back = back != 0;
        web->secure = secure != 0;
    } else if (IS("film")) web_film(shell, value);
    else if (IS("target")) sscanf(value, "%d %d", &web->x, &web->y);
    else if (IS("full")) {
        /* The page has its own full screen. A film in it gets the controls of FOS all the same. */
        if (value[0] == '1' && web->film.state) screen_do(&web->screen, "full", "1");
    } else if (!web->on_page || shell->dialog.kind) {
        /* Nothing of a page that is not in sight. */
        if (IS("menu")) screen_do(&web->screen, "choose", "-1");
        if (IS("confirm")) screen_do(&web->screen, "answer", "0");
    } else if (IS("field")) web_field(shell, value);
    else if (IS("menu")) web_choices(shell, value);
    else if (IS("confirm")) {
        char message[160];
        SDL_strlcpy(message, value, sizeof(message));
        text_plain(message);
        dialog_confirm(shell, SET_WEB_CONFIRM, T("Sayfa soruyor"), message, T("Tamam"));
        web->asking = true;
        web->asking_menu = false;
    } else if (IS("alert")) {
        char message[120];
        SDL_strlcpy(message, value, sizeof(message));
        text_plain(message);
        if (message[0]) notice(shell, message);
    } else if (IS("blocked")) {
        SDL_strlcpy(web->blocked, value, sizeof(web->blocked));
        /* Once in a while is enough: such pages try it with every key. */
        if (SDL_GetTicks64() - web->blocked_at > 20000 || !web->blocked_at) notice(shell, T("Açılmak istenen pencere engellendi. Açmak için menüye bak."));
        web->blocked_at = SDL_GetTicks64();
    } else if (IS("download")) notice(shell, T("Bu dosya burada açılamıyor."));
    else if (IS("refused")) notice(shell, T("Videoyu başlatmak için üzerindeyken OK tuşuna bas."));
    else if (IS("failed")) {
        SDL_strlcpy(web->failed, T("Sayfa açılamadı. Adresi ve internet bağlantısını kontrol et."), sizeof(web->failed));
        web->load = 100;
    } else if (IS("untrusted")) {
        SDL_strlcpy(web->failed, T("Bu sitenin güvenlik belgesi geçersiz. Bu yüzden açılmadı."), sizeof(web->failed));
        web->load = 100;
    } else if (IS("crash")) SDL_strlcpy(web->failed, T("Bu sayfa çok ağır geldi ve kapandı."), sizeof(web->failed));
    if (IS("closed") && web->asking && web->asking_menu) {
        web->asking = false;
        if (shell->dialog.id == SET_WEB_CHOICE) dialog_close(shell);
    }
#undef IS
}

/* Returns true when the screen has to be drawn again. */
static bool web_tick(Shell *shell) {
    WebUi *web = &shell->web;
    static char text[SCREEN_TEXT];
    bool changed = false;
    if (!web->open) return false;
    bool was_ready = web->screen.ready;
    for (int i = 0; i < 40; ++i) {
        ScreenNews news = screen_next(&web->screen, text, sizeof(text));
        if (news == SCREEN_NOTHING) break;
        changed = changed || news != SCREEN_PICTURE || web->on_page;
        if (news == SCREEN_WORD) web_word(shell, text);
        if (news == SCREEN_PICTURE && !web->on_page) screen_update(&web->screen, shell->renderer);
        if (news == SCREEN_ENDED) {
            fprintf(stderr, "FOS_WEB_ENDED after_ms=%llu\n", (unsigned long long)(SDL_GetTicks64() - web->started_at));
            screen_stop(&web->screen);
            if (web_site[0] && !web->fresh && !web->failed[0]) {
                web_close(shell); /* The site has been left from its own menu. */
                return true;
            }
            web->ended = true;
            web->full = false;
            web->film = (WebFilm){0};
            break;
        }
    }
    if (web->screen.ready && !was_ready) {
        fprintf(stderr, "FOS_WEB_READY ms=%llu\n", (unsigned long long)(SDL_GetTicks64() - web->started_at));
        if (web->on_page) web_go(shell, web->url);
    }
    if (getenv("FOS_TEST_SCREEN")) {
        static Uint64 at;
        static long before;
        Uint64 now = SDL_GetTicks64();
        if (now - at >= 3000) {
            if (web->screen.frames > before + 30) fprintf(stderr, "FOS_WEB_RATE %.1f film=%.1f %dx%d draw_ms=%.1f\n", (double)(web->screen.frames - before) * 1000 / (double)(now - at), web->film.position, web->film.width, web->film.height, shell->last_frame_ms);
            at = now;
            before = web->screen.frames;
        }
    }
    SDL_AtomicSet(&web->screen.sound.volume, shell->muted ? 0 : shell->volume);
    /* A window that was closed without a choice is an answer as well. */
    if (web->asking && !shell->dialog.kind) {
        screen_do(&web->screen, web->asking_menu ? "choose" : "answer", web->asking_menu ? "-1" : "0");
        web->asking = false;
    }
    if (web->held == 1 && SDL_GetTicks64() - web->held_at >= WEB_HOLD_MS) {
        web->held = 2;
        web_menu(shell);
        changed = true;
    }
    bool controls = web_controls(shell), bar = SDL_GetTicks64() < web->bar_until;
    changed = changed || controls != web->had_controls || bar != web->had_bar;
    web->had_controls = controls;
    web->had_bar = bar;
    return changed;
}

/* Keys */

static void web_press(Shell *shell) {
    WebUi *web = &shell->web;
    web->pressed_at = SDL_GetTicks64();
    screen_send(&web->screen, SCREEN_POINTER, web->x, web->y, 0, 0, NULL);
    screen_send(&web->screen, SCREEN_POINTER, web->x, web->y, 1, 1, NULL);
    screen_send(&web->screen, SCREEN_POINTER, web->x, web->y, 0, 1, NULL);
}

static bool web_move(Shell *shell, SDL_Keycode key) {
    WebUi *web = &shell->web;
    Uint64 now = SDL_GetTicks64();
    int across = key == SDLK_LEFT ? -1 : key == SDLK_RIGHT ? 1 : 0, along = key == SDLK_UP ? -1 : key == SDLK_DOWN ? 1 : 0;
    if (!web->mouse) {
        screen_do(&web->screen, "jump", key == SDLK_LEFT ? "left" : key == SDLK_RIGHT ? "right" : key == SDLK_UP ? "up" : "down");
        return true;
    }
    /* Faster while the key stays down. */
    web->speed = key == web->last_key && now - web->moved_at < 220 ? SDL_min(web->speed + 3, 46) : 12;
    web->last_key = key;
    web->moved_at = now;
    int x = web->x + across * web->speed, y = web->y + along * web->speed;
    web->x = SDL_clamp(x, 4, UI_WIDTH - 4);
    web->y = SDL_clamp(y, 4, UI_HEIGHT - 4);
    if (x != web->x || y != web->y) screen_send(&web->screen, SCREEN_WHEEL, x != web->x ? -across * 90 : 0, y != web->y ? -along * 90 : 0, 0, 0, NULL);
    web_pointer_show(shell);
    return true;
}

static bool web_film_key(Shell *shell, SDL_Keycode key) {
    WebUi *web = &shell->web;
    web->controls_until = SDL_GetTicks64() + 4000;
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE || key == SDLK_AUDIOSTOP) {
        if (key == SDLK_AUDIOSTOP) screen_do(&web->screen, "pause", NULL);
        screen_do(&web->screen, "full", "0");
    } else if (is_enter(key)) screen_do(&web->screen, "toggle", NULL);
    else if (key == SDLK_AUDIOPLAY) screen_do(&web->screen, "toggle", NULL);
    else if (key == SDLK_PAUSE) screen_do(&web->screen, "pause", NULL);
    else if (key == SDLK_LEFT || key == SDLK_RIGHT) screen_do_number(&web->screen, "seek", key == SDLK_LEFT ? -10 : 10);
    else if (key == SDLK_AUDIOREWIND || key == SDLK_AUDIOFASTFORWARD) screen_do_number(&web->screen, "seek", key == SDLK_AUDIOREWIND ? -30 : 30);
    else return key == SDLK_UP || key == SDLK_DOWN;
    return true;
}

static int web_row_count(const WebUi *web, int row) {
    return row == 0 ? 1 : row == 1 ? web->site_count : web->recent_count;
}

static bool web_start_key(Shell *shell, SDL_Keycode key) {
    WebUi *web = &shell->web;
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        web_close(shell);
        return true;
    }
    if (is_enter(key)) {
        if (web->row == 0) web_ask_address(shell);
        else web_go(shell, web->row == 1 ? web->sites[web->column].url : web->recent[web->column].url);
        return true;
    }
    int row = web->row, column = web->column, count = web_row_count(web, row);
    if (key == SDLK_LEFT && column % WEB_COLUMNS > 0) --column;
    else if (key == SDLK_RIGHT && column + 1 < count && (column + 1) % WEB_COLUMNS) ++column;
    else if (key == SDLK_DOWN) {
        if (row == 1 && column / WEB_COLUMNS < (count - 1) / WEB_COLUMNS) column = SDL_min(column + WEB_COLUMNS, count - 1);
        else {
            int next = row + 1;
            while (next < 3 && !web_row_count(web, next)) ++next;
            if (next == 3) return false;
            row = next;
            column = SDL_min(column % WEB_COLUMNS, web_row_count(web, next) - 1);
        }
    } else if (key == SDLK_UP && row) {
        if (row == 1 && column >= WEB_COLUMNS) column -= WEB_COLUMNS;
        else {
            do --row; while (row && !web_row_count(web, row));
            count = web_row_count(web, row);
            if (row == 1) column = SDL_min((count - 1) / WEB_COLUMNS * WEB_COLUMNS + column % WEB_COLUMNS, count - 1);
            else column = 0;
        }
    } else return false;
    web->row = row;
    web->column = column;
    return true;
}

/* The keys as X11 calls them. */
static bool web_site_key(Shell *shell, SDL_Keycode key) {
    static const struct { SDL_Keycode key; int symbol; } keys[] = {
        {SDLK_LEFT, 0xff51}, {SDLK_UP, 0xff52}, {SDLK_RIGHT, 0xff53}, {SDLK_DOWN, 0xff54}, {SDLK_ESCAPE, 0xff1b}, {SDLK_BACKSPACE, 0xff1b},
        {SDLK_AUDIOPLAY, 0x1008ff14}, {SDLK_PAUSE, 0x1008ff14}, {SDLK_AUDIOSTOP, 0x1008ff15}, {SDLK_AUDIOREWIND, 0x1008ff3e}, {SDLK_AUDIOFASTFORWARD, 0x1008ff97}};
    WebUi *web = &shell->web;
    if (web->failed[0] || web->ended || web->fresh) {
        if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) web_close(shell);
        else if (is_enter(key) && !web->fresh) web_go(shell, web_site);
        return true;
    }
    int symbol = is_enter(key) ? 0xff0d : 0;
    for (int i = 0; i < COUNT_OF(keys); ++i) if (keys[i].key == key) symbol = keys[i].symbol;
    if (symbol) screen_send(&web->screen, SCREEN_KEY, symbol, 0, 0, 0, NULL);
    return true;
}

static bool web_key(Shell *shell, SDL_Keycode key) {
    WebUi *web = &shell->web;
    if (web_site[0]) return web_site_key(shell, key);
    if (key == SDLK_AC_SEARCH) {
        web_ask_address(shell);
        return true;
    }
    if (key == SDLK_MENU) {
        web_menu(shell);
        return true;
    }
    if (!web->on_page) return web_start_key(shell, key);
    if (web->full) return web_film_key(shell, key);
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        if (web->failed[0]) web->failed[0] = '\0';
        if (web->back && !web->ended && !web->fresh) screen_do(&web->screen, "back", NULL);
        else web_leave_page(shell);
        return true;
    }
    if (web->failed[0] || web->ended) {
        if (!is_enter(key)) return false;
        char url[sizeof(web->url)];
        SDL_strlcpy(url, web->url, sizeof(url));
        web_go(shell, url);
        return true;
    }
    if (key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP || key == SDLK_DOWN) return web_move(shell, key);
    if (is_enter(key)) web_press(shell);
    else if ((key == SDLK_AUDIOPLAY || key == SDLK_PAUSE) && web->film.state) screen_do(&web->screen, "toggle", NULL);
    else if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) screen_send(&web->screen, SCREEN_WHEEL, 0, key == SDLK_PAGEUP ? 420 : -420, 0, 0, NULL);
    else if (key == SDLK_F5) screen_do(&web->screen, "reload", NULL);
    else return false;
    return true;
}

/* A long press on OK opens the menu, so a short one counts when the key is released. True when the event is used up. */
static bool web_hold(Shell *shell, SDL_Event *event) {
    WebUi *web = &shell->web;
    bool down = event->type == SDL_KEYDOWN;
    if (!web->open || (shell->dialog.kind && down) || !is_enter(event->key.keysym.sym)) return false;
    if (web_site[0]) return down && event->key.repeat;
    if (!down) {
        bool tap = web->held == 1;
        web->held = 0;
        if (tap) event->type = SDL_KEYDOWN;
        return !tap;
    }
    if (event->key.repeat && web->held) return true;
    web->held = 0;
    if (event->key.state != SDL_PRESSED) return false; /* This key will not say when it is released. */
    if (event->key.repeat) return true;
    web->held = 1;
    web->held_at = SDL_GetTicks64();
    return true;
}

/* Drawing */

static void draw_web_site(Shell *shell, const WebSite *site, float x, float y, float focus) {
    static const SDL_Color plates[][2] = {
        {{226, 84, 66, 255}, {166, 44, 44, 255}}, {{66, 118, 232, 255}, {38, 74, 176, 255}}, {{38, 160, 136, 255}, {20, 104, 100, 255}}, {{224, 142, 50, 255}, {178, 92, 28, 255}},
        {{144, 92, 218, 255}, {92, 54, 160, 255}}, {{88, 96, 116, 255}, {54, 60, 76, 255}}, {{212, 74, 130, 255}, {150, 40, 92, 255}}};
    char host[100], letter[8] = "";
    uint32_t hash = 2166136261u;
    web_host(site->url, host, sizeof(host));
    for (const char *at = host; *at; ++at) hash = (hash ^ (unsigned char)*at) * 16777619u;
    for (const char *at = site->name; *at; ++at) hash = (hash ^ (unsigned char)*at) * 16777619u;
    const SDL_Color *plate = plates[(hash >> 8) % COUNT_OF(plates)];
    const char *start = site->name[0] ? site->name : host;
    SDL_utf8strlcpy(letter, start, 5);
    for (int i = 1; letter[i]; ++i) if (((unsigned char)letter[i] & 0xc0) != 0x80) letter[i] = '\0';
    if (letter[0] >= 'a' && letter[0] <= 'z') letter[0] = (char)(letter[0] - 32);
    float grow = 0.05f * focus;
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, WEB_TILE_W, 110, 18, theme.glow, theme.glow, grow, focus);
    art_shape(&shell->art, SPRITE_PANEL, x, y, WEB_TILE_W, 110, 18, plate[0], plate[1], grow, 1);
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, WEB_TILE_W, 110, 18, white, white, grow, focus);
    text(shell, FONT_HERO, letter, x + WEB_TILE_W / 2.0f, y + 55, 0.5f, 0, theme.strong, 1);
    text(shell, FONT_SMALL, start, x + WEB_TILE_W / 2.0f, y + 134, 0.5f, WEB_TILE_W, focus > 0.5f ? theme.strong : theme.soft, 1);
}

static void draw_web_start(Shell *shell) {
    WebUi *web = &shell->web;
    int lines = web->site_count ? (web->site_count - 1) / WEB_COLUMNS + 1 : 0;
    /* Move up so far that the chosen row is in sight. */
    float below = web->row == 0 ? 0 : web->row == 1 ? 280 + (float)(web->column / WEB_COLUMNS) * 160 + 150 : 254 + (float)lines * 160 + (lines ? 52 : 0) + 74;
    float up = SDL_max(below - (UI_HEIGHT - 16), 0), y = 150 - up;
    art_quiet(&shell->art, 0, quiet_dim(shell), 1);
    text(shell, FONT_HERO, T("Tarayıcı"), PAGE_X - 2, 84 - up, 0, 0, theme.strong, 1);
    panel(shell, PAGE_X, y, PAGE_W, 64, 32, web->row == 0 ? 1 : 0, 0.01f, 1);
    art_icon(&shell->art, ICON_SEARCH, PAGE_X + 26, y + 20, 24, web->row == 0 ? ink : theme.strong, 1);
    text(shell, FONT_HEAD, T("Adres yaz ya da ara"), PAGE_X + 68, y + 32, 0, 0, web->row == 0 ? quiet_ink : theme.soft, 1);
    y += 104;
    if (web->site_count) {
        text(shell, FONT_HEAD, T("Favoriler"), PAGE_X, y, 0, 0, theme.strong, 1);
        y += 26;
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < web->site_count; ++i) {
                bool current = web->row == 1 && i == web->column;
                if (current == (pass == 1)) draw_web_site(shell, &web->sites[i], PAGE_X + (float)(WEB_TILE_STEP * (i % WEB_COLUMNS)), y + (float)(i / WEB_COLUMNS * 160), current ? 1 : 0);
            }
        y += (float)((web->site_count - 1) / WEB_COLUMNS + 1) * 160 + 26;
    }
    if (web->recent_count) {
        text(shell, FONT_HEAD, T("Son Gezilenler"), PAGE_X, y, 0, 0, theme.strong, 1);
        y += 24;
        for (int i = 0; i < web->recent_count; ++i) {
            char host[100];
            float x = PAGE_X + (float)(WEB_TILE_STEP * i);
            bool current = web->row == 2 && i == web->column;
            web_host(web->recent[i].url, host, sizeof(host));
            panel(shell, x, y, WEB_TILE_W, 64, 14, current ? 1 : 0, 0.03f, 1);
            text(shell, FONT_BODY, web->recent[i].name, x + 16, y + 23, 0, WEB_TILE_W - 32, current ? ink : theme.strong, 1);
            text(shell, FONT_SMALL, host, x + 16, y + 45, 0, WEB_TILE_W - 32, current ? quiet_ink : theme.muted, 1);
        }
    }
    if (web->ended) text(shell, FONT_SMALL, T("Tarayıcı başlatılamadı."), PAGE_RIGHT, 88 - up, 1, 0, theme.amber, 1);
    else text(shell, FONT_SMALL, T("Menü için OK tuşunu basılı tut"), PAGE_RIGHT, 88 - up, 1, 0, theme.muted, 1);
}

static void draw_web_film(Shell *shell) {
    const WebUi *web = &shell->web;
    const WebFilm *film = &web->film;
    char value[40];
    /* Dark only where there are words. */
    for (int i = 0; i < 60; ++i) {
        fill(shell->renderer, 0, i * 2, UI_WIDTH, 2, (SDL_Color){0, 0, 0, (Uint8)(186 - i * 3)});
        fill(shell->renderer, 0, UI_HEIGHT - 180 + i * 3, UI_WIDTH, 3, (SDL_Color){0, 0, 0, (Uint8)(i * 215 / 60)});
    }
    text(shell, FONT_CLOCK, web->title, PAGE_X, 46, 0, 1100, theme.strong, 1);
    bool live = film->duration <= 0;
    Icon icon = film->state == WEB_PLAYING || film->state == WEB_WAITING ? ICON_PAUSE : ICON_PLAY;
    art_shape(&shell->art, SPRITE_PANEL, PAGE_X, 628, 52, 52, 26, bright_top, bright_bottom, 0, 1);
    art_icon(&shell->art, icon, PAGE_X + 15, 643, 22, ink, 1);
    const float x = PAGE_X + 76;
    const int width = (int)(PAGE_RIGHT - x);
    fill(shell->renderer, (int)x, 640, width, 5, (SDL_Color){255, 255, 255, 70});
    if (!live) fill(shell->renderer, (int)x, 640, (int)(width * SDL_clamp(film->position / film->duration, 0, 1)), 5, theme.strong);
    format_time(film->position, value, sizeof(value));
    text(shell, FONT_BODY, live ? T("CANLI YAYIN") : value, x, 668, 0, 0, live ? theme.amber : theme.strong, 1);
    const char *state = film->state == WEB_WAITING ? T("Yükleniyor…") : film->state == WEB_FAILED ? T("Bu video oynatılamadı.") : film->state == WEB_PAUSED ? T("Duraklatıldı") : film->muted ? T("Sessiz") : "";
    text(shell, FONT_BODY, state, x + (float)width / 2, 668, 0.5f, 0, theme.soft, 1);
    format_time(film->duration, value, sizeof(value));
    if (!live) text(shell, FONT_BODY, value, PAGE_RIGHT, 668, 1, 0, theme.soft, 1);
}

static void draw_web(Shell *shell) {
    WebUi *web = &shell->web;
    if (!web->on_page) {
        draw_web_start(shell);
        return;
    }
    screen_update(&web->screen, shell->renderer);
    bool empty = !web->screen.texture || web->failed[0] || web->ended || web->fresh;
    if (empty) {
        char host[100];
        art_quiet(&shell->art, 0, quiet_dim(shell), 1);
        web_host(web->url, host, sizeof(host));
        if (web->failed[0] || web->ended) {
            text(shell, FONT_TITLE, host, UI_WIDTH / 2.0f, 310, 0.5f, 1000, theme.strong, 1);
            text(shell, FONT_BODY, web->failed[0] ? web->failed : T("Tarayıcı kapandı."), UI_WIDTH / 2.0f, 364, 0.5f, 1100, theme.soft, 1);
            text(shell, FONT_SMALL, T("Yeniden denemek için OK, çıkmak için Geri tuşuna bas."), UI_WIDTH / 2.0f, 408, 0.5f, 0, theme.muted, 1);
        } else {
            text(shell, FONT_TITLE, host, UI_WIDTH / 2.0f, 330, 0.5f, 1000, theme.strong, 1);
            text(shell, FONT_BODY, T("Açılıyor…"), UI_WIDTH / 2.0f, 380, 0.5f, 0, theme.soft, 1);
        }
    } else SDL_RenderCopy(shell->renderer, web->screen.texture, NULL, &(SDL_Rect){0, 0, UI_WIDTH, UI_HEIGHT});
    if (web->full) {
        if (web_controls(shell)) draw_web_film(shell);
        return;
    }
    if ((!web_site[0] || empty) && web->load < 100 && !web->failed[0] && !web->ended) {
        fill(shell->renderer, 0, 0, UI_WIDTH, 4, (SDL_Color){0, 0, 0, 90});
        fill(shell->renderer, 0, 0, UI_WIDTH * SDL_max(web->load, 5) / 100, 4, theme.amber);
    }
    if (!empty && !web_site[0] && (web->busy || web->load < 100 || SDL_GetTicks64() < web->bar_until)) {
        static const SDL_Color glass = {20, 20, 26, 232};
        char host[100], label[180];
        web_host(web->url, host, sizeof(host));
        snprintf(label, sizeof(label), "%s", web->busy ? T("Sayfa meşgul, bekleniyor…") : host);
        int width = SDL_min((int)text_width(shell, FONT_SMALL, label), 460) + 74;
        float x = (UI_WIDTH - (float)width) / 2;
        art_shape(&shell->art, SPRITE_PANEL, x, 18, width, 40, 20, glass, glass, 0, 1);
        art_icon(&shell->art, web->secure ? ICON_LOCK : ICON_GLOBE, x + 20, 29, 18, web->secure ? theme.strong : theme.amber, 1);
        text(shell, FONT_SMALL, label, x + 50, 38, 0, 460, theme.strong, 1);
    }
    if (web->mouse && !empty) {
        static const SDL_Color edge = {0, 0, 0, 170};
        art_shape(&shell->art, SPRITE_PANEL, (float)web->x - 13, (float)web->y - 13, 26, 26, 13, edge, edge, 0, 1);
        art_shape(&shell->art, SPRITE_PANEL, (float)web->x - 10, (float)web->y - 10, 20, 20, 10, theme.strong, theme.strong, 0, 1);
    }
}

#endif
