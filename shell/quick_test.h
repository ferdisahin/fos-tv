#ifndef FOS_QUICK_TEST_H
#define FOS_QUICK_TEST_H

/* Checks for the panel of the power key. Included by profile_test.h, which has the profiles for it. */

#define QUICK_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at quick_test.h:%d\n", __LINE__); failed = true; } } while (0)

static QuickKind quick_test_at(const Shell *shell) {
    QuickItem items[QUICK_LIMIT];
    int who_y;
    quick_items(shell, items, &who_y);
    return items[shell->quick.at].kind;
}

static void quick_test_go(Shell *shell, QuickKind kind, int profile) {
    QuickItem items[QUICK_LIMIT];
    int who_y, count = quick_items(shell, items, &who_y);
    for (int i = 0; i < count; ++i) if (items[i].kind == kind && items[i].profile == profile) shell->quick.at = i;
}

/* Everything can be reached with the arrows, and nothing leaves the screen. */
static bool quick_test_reach(const Shell *shell) {
    QuickItem items[QUICK_LIMIT];
    bool seen[QUICK_LIMIT] = {true};
    int who_y, count = quick_items(shell, items, &who_y);
    for (int round = 0; round < count; ++round)
        for (int i = 0; i < count; ++i)
            for (int way = 0; way < 4 && seen[i]; ++way) seen[quick_next(items, count, i, way == 0 ? -1 : way == 1, way == 2 ? -1 : way == 3)] = true;
    for (int i = 0; i < count; ++i)
        if (!seen[i] || items[i].box.x < QUICK_X || items[i].box.x + items[i].box.w > PAGE_RIGHT || items[i].box.y + items[i].box.h > UI_HEIGHT) return false;
    return true;
}

/* With an adult who watches, a child as the second profile and the PIN 2580. */
static bool quick_test(Shell *shell) {
    bool failed = false;
    bool running = shell->running;
    page_open(shell, PAGE_HOME, 1);
    handle_key(shell, SDLK_POWER);
    QUICK_CHECK(shell->quick.open && !shell->dialog.kind && quick_test_at(shell) == QUICK_POWER && quick_test_reach(shell));
    draw(shell, NULL);
    handle_key(shell, SDLK_POWER);
    QUICK_CHECK(!shell->quick.open && !shell->power_request);
    handle_key(shell, SDLK_POWER);
    handle_key(shell, SDLK_RIGHT);
    QUICK_CHECK(quick_test_at(shell) == QUICK_NETWORK && shell->page == PAGE_HOME);
    handle_key(shell, SDLK_DOWN);
    QUICK_CHECK(quick_test_at(shell) == QUICK_SLEEP);
    /* The timer is a question above the panel, which is there again afterwards. */
    handle_key(shell, SDLK_RETURN);
    QUICK_CHECK(shell->dialog.id == SET_SLEEP);
    draw(shell, NULL);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    QUICK_CHECK(shell->sleep_at && shell->quick.open && !shell->dialog.kind);
    draw(shell, NULL);
    shell->sleep_at = 0;
    int theme_before = shell->options.theme;
    quick_test_go(shell, QUICK_THEME, 0);
    for (int i = 0; i < THEME_COUNT; ++i) {
        handle_key(shell, SDLK_RETURN);
        draw(shell, NULL);
    }
    QUICK_CHECK(shell->options.theme == theme_before && shell->quick.open);
    quick_test_go(shell, QUICK_RESTART, 0);
    handle_key(shell, SDLK_RETURN);
    QUICK_CHECK(shell->dialog.id == SET_RESTART && !shell->power_request);
    handle_key(shell, SDLK_ESCAPE);
    QUICK_CHECK(!shell->dialog.kind && shell->quick.open);
    quick_test_go(shell, QUICK_BLUETOOTH, 0);
    handle_key(shell, SDLK_RETURN);
    QUICK_CHECK(!shell->quick.open && shell->page == PAGE_SETTINGS && shell->settings_tab == 1);
    handle_key(shell, SDLK_POWER);
    quick_test_go(shell, QUICK_SEARCH, 0);
    handle_key(shell, SDLK_RETURN);
    QUICK_CHECK(!shell->quick.open && shell->page == PAGE_SEARCH);
    handle_key(shell, SDLK_POWER);
    QUICK_CHECK(!find_typing(shell));
    handle_key(shell, SDLK_HOME);
    QUICK_CHECK(!shell->quick.open && shell->page == PAGE_HOME);
    /* A held key must not open and close it in turn. */
    SDL_Event event = {.key = {.type = SDL_KEYDOWN, .state = SDL_PRESSED, .repeat = 1, .keysym = {.sym = SDLK_POWER}}};
    QUICK_CHECK(hold_key(shell, &event));

    /* To the child without a question, and back only with the PIN. */
    handle_key(shell, SDLK_POWER);
    quick_test_go(shell, QUICK_PROFILE, 1);
    draw(shell, NULL);
    handle_key(shell, SDLK_RETURN);
    QUICK_CHECK(profile_child && !shell->quick.open && shell->page == PAGE_HOME);
    handle_key(shell, SDLK_POWER);
    QuickItem items[QUICK_LIMIT];
    int who_y, count = quick_items(shell, items, &who_y);
    for (int i = 0; i < count; ++i)
        QUICK_CHECK(items[i].kind == QUICK_POWER || items[i].kind == QUICK_SLEEP || items[i].kind == QUICK_SAVER || items[i].kind == QUICK_PROFILE);
    QUICK_CHECK(quick_test_reach(shell));
    quick_test_go(shell, QUICK_PROFILE, 0);
    draw(shell, NULL);
    handle_key(shell, SDLK_RETURN);
    QUICK_CHECK(shell->dialog.kind == DIALOG_PIN && profile_child);
    handle_key(shell, SDLK_ESCAPE);
    if (shell->dialog.kind) dialog_close(shell);
    QUICK_CHECK(profile_child && shell->quick.open);
    handle_key(shell, SDLK_RETURN);
    who_test_type(shell, "2580");
    QUICK_CHECK(!profile_child && !shell->quick.open && !shell->dialog.kind);

    /* Power, then Enter. */
    handle_key(shell, SDLK_POWER);
    handle_key(shell, SDLK_RETURN);
    QUICK_CHECK(shell->power_request == FOS_EXIT_POWEROFF && !shell->running);
    shell->power_request = 0;
    shell->running = running;
    shell->quick.open = false;
    shell->quick.closed = 0;
    return failed;
}

#endif
