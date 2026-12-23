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
    APP_TEST(store->tile_count == 7 && store->tiles[0].page == PAGE_FILMS && strcmp(store->tiles[2].id, "demo") == 0 && store->tiles[6].page == PAGE_SETTINGS && store->card_count == 1);
    /* An app without pages of its own opens its settings from the home page, and leads back there. */
    store->installed.items[0].abilities = APP_FILMS;
    tiles_collect(shell);
    page_open(shell, PAGE_HOME, 1);
    draw(shell, NULL);
    APP_TEST(shell->row == HOME_ROW && shell->rows[HOME_ROW].kind == ROW_TILES && shell->rows[HOME_ROW + 1].count == 1 && tile_find(store, "demo") == 6);
    handle_key(shell, SDLK_DOWN);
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
    APP_TEST(tile_find(store, "demo") == 6 && shell->row == HOME_ROW + 1 && shell->columns[HOME_ROW + 1] == 0 && store->tiles[0].page == PAGE_FILMS && store->tiles[5].page == PAGE_SETTINGS);
    handle_key(shell, SDLK_ESCAPE);
    APP_TEST(!store->moving[0] && shell->page == PAGE_HOME && tile_find(store, "demo") == 2 && !settings_text("home_order", value, sizeof(value)));
    handle_key(shell, SDLK_MENU);
    handle_key(shell, SDLK_RETURN);
    for (int i = 0; i < 4; ++i) handle_key(shell, SDLK_RIGHT);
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
    APP_TEST(tile_find(store, "demo") == 6 && store->tiles[4].page == PAGE_APPS);
    page_open(shell, PAGE_APPS, 1);
    APP_TEST(tile_at(shell, 3)->page == PAGE_FILES && tile_at(shell, 4)->page == PAGE_SETTINGS && strcmp(tile_at(shell, 5)->id, "demo") == 0);
    /* Something new goes in front of the way to the apps when that is last, but the library and live TV are first. */
    snprintf(value, sizeof(value), "+%d,+%d", PAGE_FILES, PAGE_APPS);
    settings_save_text("home_order", value);
    store->ordered = false;
    tiles_collect(shell);
    APP_TEST(store->tile_count == 7 && store->tiles[0].page == PAGE_FILMS && store->tiles[1].page == PAGE_TV && store->tiles[2].page == PAGE_FILES && strcmp(store->tiles[3].id, "demo") == 0 && store->tiles[6].page == PAGE_APPS);
    setting_forget("home_order");
    store->ordered = false;
    tiles_collect(shell);
    APP_TEST(tile_find(store, "demo") == 2);
    /* The way back leads to the tile that was opened, and the Home key to the first one. */
    page_open(shell, PAGE_HOME, 1);
    tile_focus(shell, 4);
    handle_key(shell, SDLK_RETURN);
    APP_TEST(shell->page == PAGE_FILES);
    page_open(shell, PAGE_HOME, 1);
    APP_TEST(shell->row == HOME_ROW && shell->columns[HOME_ROW] == 4);
    handle_key(shell, SDLK_HOME);
    APP_TEST(shell->row == HOME_ROW && shell->columns[HOME_ROW] == 0);
    /* The store and the page of the app */
    page_open(shell, PAGE_APPS, 1);
    draw(shell, NULL);
    APP_TEST(shell->row_count == 3 && shell->rows[1].kind == ROW_TILES && shell->rows[1].count == 6 && shell->rows[2].kind == ROW_CARDS);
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
    APP_TEST(!app_page_open(shell) && shell->page == PAGE_APPS && shell->row == 2);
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
