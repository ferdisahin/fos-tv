#ifndef FOS_APPS_TEST_H
#define FOS_APPS_TEST_H

/* Tests of the store and of the pages of apps, without a network. Included by main.c before core_test. */

#define APP_TEST(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at apps_test.h:%d\n", __LINE__); failed = true; } } while (0)

static bool apps_test(Shell *shell) {
    bool failed = false;
    /* Requests */
    char body[] = "4\r\nWiki\r\n6;x=1\r\npedia \r\n0\r\n\r\n", cut[] = "4\r\nWiki\r\n6\r\nped", huge[] = "ffffffffffffffff\r\nab\r\n0\r\n\r\n", value[1400];
    size_t length = strlen(body);
    APP_TEST(request_whole(body, length) && request_join(body, &length) && length == 10 && memcmp(body, "Wikipedia ", 10) == 0);
    length = strlen(cut);
    APP_TEST(!request_whole(cut, length) && !request_join(cut, &length));
    length = strlen(huge);
    APP_TEST(!request_whole(huge, length) && !request_join(huge, &length));
    RequestAddress address;
    APP_TEST(request_address("https://a.org/b?c=d", &address) && address.secure && address.port == 443 && strcmp(address.host, "a.org") == 0 && strcmp(address.path, "/b?c=d") == 0);
    APP_TEST(request_address("http://127.0.0.1:81", &address) && !address.secure && address.port == 81 && !address.path[0]);
    APP_TEST(!request_address("https://a.org@b.org/", &address) && !request_address("ftp://a.org/", &address) && !request_address("https:///x", &address));
    APP_TEST(!request_address("https://a.org/\r\nX: y", &address) && !request_address("https://a.org:0/", &address));
    APP_TEST(request_header("HTTP/1.1 200 OK\r\nlocation:  /x\r\nB: c", "Location", value, sizeof(value)) && strcmp(value, "/x") == 0);
    request_quote("a\"b\\c\n", value, sizeof(value));
    APP_TEST(strcmp(value, "a\\\"b\\\\c\\u000a") == 0);
    /* A list in a store, and what is taken from it. */
    static AppList list;
    APP_TEST(apps_catalog("{\"format\":1,\"apps\":[]}", APPS_FILES, &list) && list.count == 0);
    APP_TEST(!apps_catalog("{\"apps\":[", APPS_FILES, &list));
    #define DEMO(url, digest) "{\"apps\":[{\"id\":\"demo\",\"version\":\"1.0.0\",\"format\":1,\"name\":\"Demo\",\"size\":9,\"url\":\"" url "\",\"sha256\":\"" digest "\"}]}"
    #define DIGEST "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
    APP_TEST(apps_catalog(DEMO(APPS_FILES "x.tar", DIGEST), APPS_FILES, &list) && list.count == 1 && strcmp(list.items[0].digest, DIGEST) == 0);
    APP_TEST(apps_catalog(DEMO("https://example.org/x.tar", DIGEST), APPS_FILES, &list) && list.count == 0);
    APP_TEST(apps_catalog(DEMO(APPS_FILES "../x.tar", DIGEST), APPS_FILES, &list) && list.count == 0);
    APP_TEST(apps_catalog(DEMO(APPS_FILES "x.tar", "0123"), APPS_FILES, &list) && list.count == 0);
    #undef DEMO
    #undef DIGEST
    static AppFacts facts;
    APP_TEST(app_read("{\"id\":\"demo\",\"version\":\"1.2.0\",\"format\":1,\"name\":{\"tr\":\"Deneme\",\"en\":\"Demo\"},\"icon\":\"radio\",\"abilities\":[\"browse\",\"check\"],"
        "\"settings\":[{\"id\":\"key\",\"name\":\"Key\",\"secret\":true,\"required\":true,\"limit\":40}]}", &facts));
    APP_TEST(strcmp(facts.name, "Deneme") == 0 && facts.icon == ICON_RADIO && facts.abilities == (APP_BROWSE | APP_CHECK) && facts.field_count == 1 && facts.fields[0].required && facts.fields[0].secret);
    /* Dull colours become lively and keep their tone. Greys stay. */
    SDL_Color dull = {168, 72, 28, 255}, grey = {50, 50, 60, 255};
    app_lively(&dull, 250);
    app_lively(&grey, 250);
    APP_TEST(dull.r == 250 && dull.g == 107 && dull.b == 41 && grey.r == 50 && grey.b == 60);
    AppFacts bad;
    /* A logo of two by one pixels: red, then clear. Damaged ones leave the icon. */
    int logo = app_logo("\"cW9pZgAAAAIAAAABBAD+/wAA/wAAAAAAAAAAAAAAAAE\"");
    APP_TEST(logo && app_logo("\"cW9pZgAAAAIAAAABBAD+/wAA/wAAAAAAAAAAAAAAAAE\"") == logo);
    APP_TEST(logo && ((Uint32 *)app_logos[logo - 1].surface->pixels)[0] == 0xffff0000u && ((Uint32 *)app_logos[logo - 1].surface->pixels)[1] == 0);
    APP_TEST(!app_logo("\"cW9pZgAAAAIAAAABBAD+/wAA\"") && !app_logo("\"cW9pZgABAAIAAAABBAD+/wAA/wAAAAAAAAAAAAAAAAE\"") && !app_logo("7") && !app_logo(NULL));
    APP_TEST(!app_read("{\"id\":\"../x\",\"version\":\"1.0.0\",\"name\":\"X\"}", &bad) && !app_id_valid("a/b") && !app_id_valid("") && app_id_valid("radio"));
    /* A package from a folder of the device keeps every byte. */
    snprintf(value, sizeof(value), "%s/demo.tar", getenv("FOS_SETTINGS_DIR"));
    FILE *file = fopen(value, "wb");
    APP_TEST(file && fwrite("a\0b\0", 1, 4, file) == 4 && fclose(file) == 0);
    setenv("FOS_STORE_DIR", getenv("FOS_SETTINGS_DIR"), 1);
    Download package = store_get("http://127.0.0.1:1/demo.tar", 100, 2);
    APP_TEST(package.status == 200 && package.length == 4 && memcmp(package.data, "a\0b\0", 4) == 0);
    free(package.data);
    unsetenv("FOS_STORE_DIR");
    unlink(value);
    /* The browser: addresses and searches, its lists, and what a page says. */
    char web_url[200];
    web_address("archive.org/details/movies ", web_url, sizeof(web_url));
    APP_TEST(strcmp(web_url, "https://archive.org/details/movies") == 0);
    web_address("http://a.org", web_url, sizeof(web_url));
    APP_TEST(strcmp(web_url, "http://a.org") == 0);
    web_address(" son tren & göl", web_url, sizeof(web_url));
    APP_TEST(strcmp(web_url, WEB_SEARCH "son+tren+%26+g%C3%B6l") == 0);
    web_host("https://www.example.org/a?b", value, sizeof(value));
    APP_TEST(strcmp(value, "example.org") == 0);
    WebUi *web = &shell->web;
    memset(web, 0, sizeof(*web));
    web->screen.file = web->screen.frame = -1;
    web->open = web->on_page = true;
    for (int i = 0; i < 7; ++i) {
        snprintf(web->url, sizeof(web->url), "https://site%d.org/x", i % 6);
        snprintf(web->title, sizeof(web->title), "Site %d\t\n", i);
        web_remember(shell);
    }
    WebSite back[WEB_RECENT];
    int back_count = 0;
    APP_TEST(web->recent_count == WEB_RECENT && strcmp(web->recent[0].url, "https://site0.org/x") == 0 && strcmp(web->recent[1].url, "https://site5.org/x") == 0);
    web_sites_read("web_recent", back, WEB_RECENT, &back_count);
    APP_TEST(back_count == WEB_RECENT && strcmp(back[4].url, "https://site2.org/x") == 0);
    char film_word[] = "film playing 12.5 90.0 1 1280 720 0", live_word[] = "film waiting 3.0 0.0 0 0 0 1", bad_word[] = "film", list_word[] = "menu 0 0 Bir\n1 - Yok\n2 1 İki", junk_word[] = "menu ";
    web_word(shell, film_word);
    APP_TEST(web->full && web->film.state == WEB_PLAYING && web->film.duration == 90 && web_playing(shell) && !web->film.muted);
    web_word(shell, live_word);
    APP_TEST(!web->full && web->film.state == WEB_WAITING && web->film.muted);
    web_word(shell, bad_word);
    APP_TEST(web->film.state == WEB_WAITING);
    web_word(shell, list_word);
    APP_TEST(shell->dialog.id == SET_WEB_CHOICE && shell->dialog.count == 2 && shell->dialog.active == 1 && strcmp(shell->dialog.values[1], "2") == 0);
    dialog_close(shell);
    web_word(shell, junk_word);
    APP_TEST(!shell->dialog.kind);
    char field_word[] = "field {\"secret\":false,\"value\":\"g\u00f6l\",\"name\":\"Ara\",\"send\":true}";
    web_word(shell, field_word);
    APP_TEST(shell->dialog.kind == DIALOG_KEYBOARD && strcmp(shell->dialog.input, "göl") == 0 && web->field_sends);
    keyboard_erase(&shell->dialog);
    keyboard_erase(&shell->dialog);
    APP_TEST(strcmp(shell->dialog.input, "g") == 0);
    dialog_close(shell);
    /* Pictures of an app: a buffer in memory, and numbers and sizes that do not fit. */
    AppScreen *screen = &web->screen;
    ScreenPacket packet = {.kind = SCREEN_BUFFER, .a = 1, .b = 4, .c = 2};
    ScreenPlanes planes = {.strides = {16}};
    int memory = memfd_create("test", MFD_CLOEXEC);
    APP_TEST(memory >= 0 && ftruncate(memory, 32) == 0);
    memcpy(packet.text, &planes, sizeof(planes));
    APP_TEST(!screen_buffer_take(screen, &packet, SCREEN_HEAD + 3, &memory, 1) && !screen_buffer_take(screen, &packet, sizeof(packet), &memory, 0));
    packet.a = SCREEN_SLOTS;
    APP_TEST(!screen_buffer_take(screen, &packet, sizeof(packet), &memory, 1));
    packet.a = 1;
    packet.c = 3;
    APP_TEST(!screen_buffer_take(screen, &packet, sizeof(packet), &memory, 1));
    packet.c = 2;
    APP_TEST(screen_buffer_take(screen, &packet, sizeof(packet), &memory, 1));
    screen->frame = 1;
    screen_update(screen, shell->renderer);
    APP_TEST(screen->texture && screen->frames == 1);
    web_close(shell);
    APP_TEST(!web->open && !screen->texture && fcntl(memory, F_GETFD) < 0);
    /* Wi-Fi Direct: what comes through the air. */
    static Direct direct;
    char mac[18], knock[] = "<3>P2P-PROV-DISC-PBC-REQ 02:11:22:33:44:55 p2p_dev_addr=02:11:22:33:44:66 pri_dev_type=10-0050F204-5 name='A name='x' config_methods=0x188";
    char removed[] = "P2P-GROUP-REMOVED p2p-wlan0-0 GO reason=REQUESTED", started[] = "<3>P2P-GROUP-STARTED ../../x GO ssid=\"DIRECT\"";
    APP_TEST(direct_port("00000600111c4400320b00020001") == 7236 && direct_port("0b0002000100000600101bb80032") == 7096 && direct_port("0000") == 7236 && direct_port("00ffff001122") == 7236);
    APP_TEST(!direct_mac("02:11:22:33:44", mac) && !direct_mac("02:11:22:33:44:5g", mac) && direct_mac("02:11:22:33:44:55 x", mac) && strlen(mac) == 17);
    direct.ask.fd = direct.events.fd = -1;
    direct.ask.interface = "nowhere";
    direct.now.state = DIRECT_READY;
    direct_event(&direct, started);
    APP_TEST(direct.now.state == DIRECT_READY && !direct.group[0]);
    direct_event(&direct, knock);
    APP_TEST(direct.now.state == DIRECT_ASKING && strcmp(direct.peer, "02:11:22:33:44:66") == 0 && strcmp(direct.now.name, "A name='x") == 0 && direct.now.port == 7236);
    SDL_strlcpy(direct.group, "p2p-wlan0-0", sizeof(direct.group));
    direct_event(&direct, removed);
    APP_TEST(direct.now.state == DIRECT_READY && !direct.group[0] && !direct.peer[0]);
    /* FOS Cast: what the receiver says. Nothing of it is trusted. */
    CastUi *cast = &shell->cast;
    memset(cast, 0, sizeof(*cast));
    cast->screen.file = cast->screen.frame = -1;
    cast->open = true;
    char code_word[] = "code 0427", bad_code[] = "code 12345", name_word[] = "name Ay\u015fe\t(iPhone)", size_word[] = "video 886 1920", end_word[] = "video 0 0", odd_word[] = "video -4 9";
    char music_word[] = "sound 1", song_word[] = "song Bir\n\u0130ki", quiet_word[] = "sound 0", lost_word[] = "offline";
    cast_word(shell, code_word);
    cast_word(shell, bad_code);
    APP_TEST(strcmp(cast->code, "0427") == 0 && !cast_playing(shell));
    cast_word(shell, name_word);
    cast_word(shell, size_word);
    APP_TEST(!cast->code[0] && cast_playing(shell) && cast->height == 1920 && !strchr(cast->name, '\t'));
    cast_word(shell, odd_word);
    APP_TEST(cast->width == 886);
    cast_word(shell, end_word);
    APP_TEST(!cast_playing(shell));
    cast_word(shell, music_word);
    cast_word(shell, song_word);
    APP_TEST(cast_playing(shell) && strcmp(cast->song, "Bir") == 0 && cast->artist[0] && !cast->album[0]);
    cast_word(shell, quiet_word);
    APP_TEST(!cast_playing(shell) && !cast->song[0]);
    cast_word(shell, lost_word);
    APP_TEST(cast->state == CAST_OFFLINE && !cast->name[0]);
    cast_close(shell);
    APP_TEST(!cast->open);
    /* Behind another page. A code alone does not end a film, and a picture opens the page, which goes with it. */
    char known_word[] = "known", second_code[] = "code 0011", second_size[] = "video 1280 720", second_end[] = "video 0 0";
    cast->screen.file = cast->screen.frame = -1;
    cast->running = true;
    shell->web.open = true;
    cast_word(shell, second_code);
    APP_TEST(!cast_turn(shell) && !cast->open && cast_chip(shell));
    cast_word(shell, known_word);
    cast_word(shell, second_size);
    APP_TEST(cast_turn(shell) && cast->open && cast->guest && !shell->web.open && !cast_chip(shell));
    cast_word(shell, second_end);
    APP_TEST(!cast_turn(shell) && cast->open);
    cast->guest_until = 0;
    APP_TEST(cast_turn(shell) && !cast->open && cast->running);
    cast_end(shell);
    APP_TEST(!cast->running);
    settings_save_text("web_recent", "");
    setting_forget("web_recent");
    /* Its settings: nothing is asked while a necessary one is missing. */
    AppHandle handle;
    StoreUi *store = &shell->store;
    APP_TEST(app_handle(&facts, &handle) == -1);
    settings_save_text("app.demo.key", "a\"b");
    APP_TEST(app_handle(&facts, &handle) == 1 && strcmp(handle.settings, "\"key\":\"a\\\"b\"") == 0);
    store->installed.items[store->installed.count++] = facts;
    store->offered.items[store->offered.count++] = facts;
    store->offered.items[0].number = update_number("1.3.0");
    store->state = STORE_READY;
    tiles_collect(shell);
    APP_TEST(store->tile_count == 8 && store->tiles[0].page == PAGE_FILMS && strcmp(store->tiles[2].id, "demo") == 0 && store->tiles[7].page == PAGE_SETTINGS && store->card_count == 1);
    /* An app without pages of its own opens its settings from the home page, and leads back there. */
    store->installed.items[0].abilities = APP_FILMS;
    tiles_collect(shell);
    page_open(shell, PAGE_HOME, 1);
    draw(shell, NULL);
    APP_TEST(shell->row == HOME_ROW && shell->rows[HOME_ROW].kind == ROW_TILES && shell->rows[HOME_ROW + 1].count == 2 && tile_find(store, "demo") == 7);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    APP_TEST(app_page_open(shell) && strcmp(store->detail, "demo") == 0);
    handle_key(shell, SDLK_ESCAPE);
    APP_TEST(shell->page == PAGE_HOME && shell->row == HOME_ROW + 1 && !store->detail[0]);
    store->installed.items[0].abilities = facts.abilities;
    tiles_collect(shell);
    /* A long press opens the menu of a tile, and the arrow keys move it. The store page keeps the order. */
    #define ENTER(kind, held, again) (SDL_Event){.key = {.type = kind, .state = held ? SDL_PRESSED : SDL_RELEASED, .repeat = again, .keysym = {.sym = SDLK_RETURN}}}
    SDL_Event press = ENTER(SDL_KEYDOWN, true, false), release = ENTER(SDL_KEYUP, false, false), again = ENTER(SDL_KEYDOWN, true, true), brief = ENTER(SDL_KEYDOWN, false, false);
    #undef ENTER
    page_open(shell, PAGE_HOME, 1);
    APP_TEST(shell->row == HOME_ROW && shell->columns[HOME_ROW] == 0);
    shell->columns[HOME_ROW] = 2;
    APP_TEST(!hold_key(shell, &brief) && !store->held);
    APP_TEST(hold_key(shell, &press) && store->held == 1 && !hold_due(shell) && !hold_key(shell, &release) && release.type == SDL_KEYDOWN && !store->held);
    release.type = SDL_KEYUP;
    APP_TEST(hold_key(shell, &press) && hold_key(shell, &again));
    store->held_at -= TILE_HOLD_MS;
    APP_TEST(hold_due(shell) && shell->dialog.id == SET_TILE_MENU && shell->dialog.count == 4 && hold_key(shell, &again) && hold_key(shell, &release) && !store->held);
    draw(shell, NULL);
    APP_TEST(!hold_key(shell, &press)); /* In the menu it counts at once. */
    handle_key(shell, SDLK_RETURN);
    APP_TEST(hold_key(shell, &release) && !shell->dialog.kind && strcmp(store->moving, "demo") == 0);
    APP_TEST(!handle_key(shell, SDLK_UP) && handle_key(shell, SDLK_LEFT) && handle_key(shell, SDLK_LEFT) && !handle_key(shell, SDLK_LEFT) && handle_key(shell, SDLK_DOWN));
    draw(shell, NULL);
    APP_TEST(tile_find(store, "demo") == 6 && shell->row == HOME_ROW + 1 && shell->columns[HOME_ROW + 1] == 0 && store->tiles[0].page == PAGE_FILMS && store->tiles[5].page == PAGE_APPS);
    handle_key(shell, SDLK_ESCAPE);
    APP_TEST(!store->moving[0] && shell->page == PAGE_HOME && tile_find(store, "demo") == 2 && !settings_text("home_order", value, sizeof(value)));
    handle_key(shell, SDLK_MENU);
    handle_key(shell, SDLK_RETURN);
    for (int i = 0; i < 5; ++i) handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    APP_TEST(!store->moving[0] && settings_text("home_order", value, sizeof(value)));
    /* The tiles glide once. Moving the focus afterwards does not repeat it. */
    motion_step(shell, false);
    APP_TEST(store->shift[5].x != 0 && store->shift_ease < 1);
    SDL_Delay(180);
    handle_key(shell, SDLK_UP);
    motion_step(shell, false);
    APP_TEST(shell->focus_ease < 1 && store->shift_ease >= 1);
    store->ordered = false;
    tiles_collect(shell);
    APP_TEST(tile_find(store, "demo") == 7 && store->tiles[5].page == PAGE_APPS);
    page_open(shell, PAGE_APPS, 1);
    APP_TEST(tile_at(shell, 4)->page == PAGE_FILES && tile_at(shell, 5)->page == PAGE_SETTINGS && strcmp(tile_at(shell, 6)->id, "demo") == 0);
    /* Something new goes in front of the way to the apps when that is last, but the library and live TV are first. */
    snprintf(value, sizeof(value), "+%d,+%d", PAGE_FILES, PAGE_APPS);
    settings_save_text("home_order", value);
    store->ordered = false;
    tiles_collect(shell);
    APP_TEST(store->tile_count == 8 && store->tiles[0].page == PAGE_FILMS && store->tiles[1].page == PAGE_TV && store->tiles[2].page == PAGE_FILES && strcmp(store->tiles[3].id, "demo") == 0 && store->tiles[7].page == PAGE_APPS);
    setting_forget("home_order");
    store->ordered = false;
    tiles_collect(shell);
    APP_TEST(tile_find(store, "demo") == 2);
    /* The way back leads to the tile that was opened, and the Home key to the first one. */
    page_open(shell, PAGE_HOME, 1);
    tile_focus(shell, 5);
    handle_key(shell, SDLK_RETURN);
    APP_TEST(shell->page == PAGE_FILES);
    page_open(shell, PAGE_HOME, 1);
    APP_TEST(shell->row == HOME_ROW && shell->columns[HOME_ROW] == 5);
    handle_key(shell, SDLK_HOME);
    APP_TEST(shell->row == HOME_ROW && shell->columns[HOME_ROW] == 0);
    /* An app opens behind its tile, which grows first. Back calls it off, and other keys wait. */
    int music = 0;
    while (music < store->tile_count && store->tiles[music].page != PAGE_MUSIC) ++music;
    bool lite = shell->lite;
    for (int round = 0; round < 2; ++round) {
        tile_focus(shell, music);
        shell->lite = shell->self_test = false;
        handle_key(shell, SDLK_RETURN);
        APP_TEST(shell->launch.waiting && shell->page == PAGE_HOME && handle_key(shell, SDLK_DOWN) && shell->page == PAGE_HOME);
        draw(shell, NULL);
        if (round == 0) handle_key(shell, SDLK_ESCAPE);
        else {
            shell->launch.at -= LAUNCH_GROW;
            draw(shell, NULL);
            APP_TEST(shell->page == PAGE_HOME && shell->launch.covers);
            draw(shell, NULL);
            APP_TEST(shell->page == PAGE_MUSIC && !shell->launch.waiting && shell->launch.at);
            shell->launch.at -= LAUNCH_HOLD + LAUNCH_FADE;
            draw(shell, NULL);
        }
        shell->lite = lite;
        shell->self_test = true;
        APP_TEST(!shell->launch.at && !shell->launch.waiting && shell->page == (round ? PAGE_MUSIC : PAGE_HOME));
    }
    page_open(shell, PAGE_HOME, 1);
    /* The store and the page of the app */
    page_open(shell, PAGE_APPS, 1);
    draw(shell, NULL);
    APP_TEST(shell->row_count == 4 && shell->rows[1].kind == ROW_TILES && shell->rows[1].count == 6 && shell->rows[3].kind == ROW_CARDS);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    APP_TEST(app_page_open(shell) && shell->item_focus && shell->items[shell->item].id == SET_APP_INSTALL);
    for (int i = 0; i < 12; ++i) handle_key(shell, SDLK_DOWN);
    draw(shell, NULL);
    APP_TEST(shell->items[shell->item].id == SET_APP_REMOVE);
    handle_key(shell, SDLK_RETURN);
    APP_TEST(shell->dialog.id == SET_APP_REMOVE);
    handle_key(shell, SDLK_RETURN);
    APP_TEST(!shell->dialog.kind && settings_text("app.demo.key", value, sizeof(value)));
    handle_key(shell, SDLK_ESCAPE);
    APP_TEST(!app_page_open(shell) && shell->page == PAGE_APPS && shell->row == 3);
    /* Pages that an app fills */
    snprintf(store->running, sizeof(store->running), "demo");
    store->from_page = PAGE_HOME;
    favorites_load(shell, "demo");
    page_open(shell, PAGE_APP, 1);
    app_push(shell, "Demo", "", "");
    draw(shell, NULL);
    APP_TEST(shell->rows[1].kind == ROW_APP_WAIT && app_page_now(shell)->error == APP_FAILED);
    AppAnswer answer = {.kind = ASK_BROWSE, .serial = 7, .data = "{\"title\":\"Demo\",\"search\":\"Find\",\"sections\":[{\"title\":\"A\",\"items\":["
        "{\"kind\":\"audio\",\"title\":\"One\",\"url\":\"http://a.org/1\"},{\"kind\":\"audio\",\"title\":\"Bad\",\"url\":\"file:///etc/passwd\"},"
        "{\"kind\":\"later\",\"title\":\"New\",\"url\":\"http://a.org/2\"},{\"kind\":\"audio\",\"title\":\"Two\",\"detail\":\"d\",\"url\":\"http://a.org/3\"}]},"
        "{\"title\":\"B\",\"items\":[{\"kind\":\"folder\",\"title\":\"Jazz\",\"path\":\"tag/jazz\"}]},{\"title\":\"C\",\"items\":[]}]}"};
    store->asked = 7;
    app_page_arrived(shell, &answer);
    const AppPage *page = app_page_now(shell);
    APP_TEST(page->list.count == 3 && page->section_count == 2 && strcmp(page->list.entries[1].title, "Two") == 0 && page->list.entries[2].folder);
    APP_TEST(shell->row_count == 4 && shell->rows[1].kind == ROW_APP_SEARCH && shell->row == 2 && shell->rows[3].kind == ROW_SHELF);
    draw(shell, NULL);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_MENU);
    APP_TEST(store->favorites.count == 1 && strcmp(store->favorites.entries[0].title, "Two") == 0 && shell->row_count == 5);
    favorites_load(shell, "demo");
    APP_TEST(store->favorites.count == 1 && strcmp(store->favorites.entries[0].detail, "d") == 0);
    app_favorite_toggle(shell, "demo", &store->favorites.entries[0]);
    APP_TEST(store->favorites.count == 0);
    draw(shell, NULL);
    shell->row = 3;
    handle_key(shell, SDLK_RETURN);
    APP_TEST(store->depth == 2 && strcmp(app_page_now(shell)->path, "tag/jazz") == 0);
    handle_key(shell, SDLK_ESCAPE);
    APP_TEST(store->depth == 1 && shell->row == 3);
    handle_key(shell, SDLK_ESCAPE);
    APP_TEST(store->depth == 0 && shell->page == PAGE_HOME);
    snprintf(value, sizeof(value), "%s/app.demo.favorites", getenv("FOS_SETTINGS_DIR"));
    unlink(value);
    setting_forget("app.demo.key");
    memset(&store->installed, 0, sizeof(store->installed));
    memset(&store->offered, 0, sizeof(store->offered));
    store->state = STORE_NONE;
    shell->notice[0] = '\0';
    tiles_collect(shell);
    page_open(shell, PAGE_HOME, 1);
    return failed;
}

#endif
