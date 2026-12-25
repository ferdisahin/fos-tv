#ifndef FOS_KEYBOARD_TEST_H
#define FOS_KEYBOARD_TEST_H

/* Checks for the keyboard on the screen. Included by main.c. */

#define BOARD_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at keyboard_test.h:%d\n", __LINE__); failed = true; } } while (0)

/* Move to a key by what it types, as a viewer would, and press it. False when the board does not have it. */
static bool board_press(Shell *shell, const char *label) {
    Dialog *dialog = &shell->dialog;
    BoardKey keys[BOARD_KEYS];
    for (int row = 0; row < BOARD_ROWS; ++row) {
        int count = keyboard_row(dialog, row, keys);
        for (int i = 0; i < count; ++i) {
            if (strcmp(keys[i].label, label) != 0) continue;
            while (dialog->row != row) handle_key(shell, SDLK_DOWN);
            while (dialog->column != i) handle_key(shell, SDLK_RIGHT);
            return handle_key(shell, SDLK_RETURN);
        }
    }
    return false;
}

static bool board_go(Shell *shell, BoardKind kind) {
    Dialog *dialog = &shell->dialog;
    BoardKey keys[BOARD_KEYS];
    for (int row = 0; row < BOARD_ROWS; ++row) {
        int count = keyboard_row(dialog, row, keys);
        for (int i = 0; i < count; ++i)
            if (keys[i].kind == kind) {
                dialog->row = row, dialog->column = i;
                return true;
            }
    }
    return false;
}

static bool keyboard_test(Shell *shell) {
    bool failed = false;
    const int language = SDL_AtomicGet(&language_now);
    BoardKey keys[BOARD_KEYS];
    Dialog *dialog;
    /* The keys of every board fill their rows without gaps, and the large letters stand where the small ones do. */
    for (int layout = 1; layout < BOARD_COUNT; ++layout)
        for (int kind = 0; kind < 6; ++kind) {
            static const int ids[] = {SET_FILM_SEARCH, SET_SECRET, SET_LIVE_ADDRESS};
            shell->options.keyboard = layout;
            dialog = dialog_open(shell, DIALOG_KEYBOARD, ids[kind % 3], "Test", "");
            dialog->limit = 200;
            BOARD_CHECK(dialog->layout == layout && dialog->row == 2 && keyboard_now(dialog).kind == BOARD_LETTER);
            dialog->signs = kind > 2;
            for (int row = 0; row < BOARD_ROWS; ++row) {
                int count = keyboard_row(dialog, row, keys);
                BOARD_CHECK(count >= 6 && count <= BOARD_KEYS && keys[0].x > -0.1f && keys[count - 1].x + keys[count - 1].width < BOARD_W + 0.1f);
                for (int i = 0; i < count; ++i) {
                    BOARD_CHECK(keys[i].width > 50 && (!i || fabsf(keys[i - 1].x + keys[i - 1].width - keys[i].x) < 0.1f));
                    BOARD_CHECK((keys[i].kind == BOARD_LETTER || keys[i].kind == BOARD_WORD) == (keys[i].label[0] != '\0'));
                }
                dialog->shift = 1;
                BOARD_CHECK(keyboard_row(dialog, row, keys) == count);
                dialog->shift = 0;
            }
            draw(shell, NULL);
            /* A Wi-Fi password can have any of these. */
            for (char letter = '!'; letter <= '~'; ++letter) {
                char label[2] = {letter, '\0'};
                dialog->input[0] = '\0';
                dialog->signs = !isalnum((unsigned char)letter);
                dialog->shift = isupper((unsigned char)letter) ? 2 : 0;
                BOARD_CHECK(board_press(shell, label) && strcmp(dialog->input, label) == 0);
            }
        }
    /* The language decides, until the viewer does. */
    shell->options.keyboard = BOARD_AUTO;
    SDL_AtomicSet(&language_now, LANGUAGE_DE);
    BOARD_CHECK(board_chosen(BOARD_AUTO) == BOARD_GERMAN && board_chosen(BOARD_FRENCH) == BOARD_FRENCH && board_chosen(99) == BOARD_GERMAN);
    SDL_AtomicSet(&language_now, LANGUAGE_ZH);
    BOARD_CHECK(board_chosen(BOARD_AUTO) == BOARD_ENGLISH);
    SDL_AtomicSet(&language_now, LANGUAGE_TR);
    /* A name begins large. Shift counts once, twice it stays. */
    dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_NAME, "Test", "");
    dialog->minimum = 1;
    dialog->limit = 12;
    BOARD_CHECK(board_press(shell, "İ") && board_press(shell, "ı") && strcmp(dialog->input, "İı") == 0);
    keyboard_shift(dialog);
    BOARD_CHECK(board_press(shell, "I") && !board_press(shell, "I"));
    keyboard_shift(dialog);
    keyboard_shift(dialog);
    BOARD_CHECK(board_press(shell, "Ş") && board_press(shell, "Ğ") && strcmp(dialog->input, "İıIŞĞ") == 0);
    keyboard_shift(dialog);
    BOARD_CHECK(!dialog->shift && !keyboard_large(dialog));
    draw(shell, NULL);
    /* The cursor goes over whole letters. What is typed and deleted is before it. */
    board_go(shell, BOARD_LEFT);
    for (int i = 0; i < 4; ++i) BOARD_CHECK(handle_key(shell, SDLK_RETURN));
    handle_key(shell, SDLK_BACKSPACE);
    keyboard_type(dialog, "q\x01");
    BOARD_CHECK(strcmp(dialog->input, "qıIŞĞ") == 0);
    draw(shell, NULL);
    handle_key(shell, SDLK_RETURN);
    BOARD_CHECK(!handle_key(shell, SDLK_RETURN));
    handle_key(shell, SDLK_BACKSPACE);
    BOARD_CHECK(strcmp(dialog->input, "qıIŞĞ") == 0);
    /* Clear, and Enter after typing elsewhere. */
    board_go(shell, BOARD_CLEAR);
    handle_key(shell, SDLK_RETURN);
    BOARD_CHECK(!dialog->input[0] && !dialog->behind);
    keyboard_type(dialog, "qa");
    keyboard_ready(dialog);
    BOARD_CHECK(keyboard_now(dialog).kind == BOARD_DONE);
    handle_key(shell, SDLK_RETURN);
    BOARD_CHECK(!shell->dialog.kind && strcmp(shell->options.name, "qa") == 0);
    /* Whole letters or none, up to the limit, and only plain ones where nothing else works. */
    dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_FILM_SEARCH, "Test", "");
    dialog->limit = 5;
    keyboard_type(dialog, "çğ");
    keyboard_type(dialog, "\xc4\u0131\u015f\xff");
    BOARD_CHECK(strcmp(dialog->input, "çğ") == 0);
    keyboard_type(dialog, "ab");
    BOARD_CHECK(strcmp(dialog->input, "çğa") == 0);
    /* Down over a wide key and up again leads back to the same letter. */
    dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_FILM_SEARCH, "Test", "");
    dialog->limit = 100;
    BOARD_CHECK(board_press(shell, "u"));
    for (int i = 0; i < 3; ++i) handle_key(shell, SDLK_DOWN);
    BOARD_CHECK(keyboard_now(dialog).kind == BOARD_SPACE);
    for (int i = 0; i < 3; ++i) handle_key(shell, SDLK_UP);
    BOARD_CHECK(strcmp(keyboard_now(dialog).label, "u") == 0);
    /* A long press: the letter is there at once, and another form takes its place. */
    #define ENTER_KEY(what, again) (SDL_Event){.key = {.type = what, .state = SDL_PRESSED, .repeat = again, .keysym = {.sym = SDLK_RETURN}}}
    SDL_Event press = ENTER_KEY(SDL_KEYDOWN, 0), repeat = ENTER_KEY(SDL_KEYDOWN, 1), release = ENTER_KEY(SDL_KEYUP, 0);
    #undef ENTER_KEY
    BOARD_CHECK(!hold_key(shell, &press) && handle_key(shell, SDLK_RETURN) && strcmp(dialog->input, "uu") == 0 && hold_key(shell, &repeat) && !hold_due(shell));
    shell->store.held_at = SDL_GetTicks64() - TILE_HOLD_MS;
    BOARD_CHECK(hold_due(shell) && dialog->popup && hold_key(shell, &repeat) && hold_key(shell, &release) && release.type == SDL_KEYUP);
    draw(shell, NULL);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    BOARD_CHECK(strcmp(dialog->input, "uû") == 0 && !dialog->popup);
    /* Back only closes the other forms. */
    dialog->pressed = 1;
    keyboard_held(dialog);
    handle_key(shell, SDLK_ESCAPE);
    BOARD_CHECK(dialog->kind == DIALOG_KEYBOARD && !dialog->popup && strcmp(dialog->input, "uû") == 0);
    /* Delete goes on while it is held, a letter does not. */
    BOARD_CHECK(hold_key(shell, &repeat) && board_go(shell, BOARD_ERASE) && !hold_key(shell, &repeat));
    /* A long text, a password, and an address that needs no typing of its beginning. */
    for (int i = 0; i < 60; ++i) keyboard_type(dialog, "ş");
    draw(shell, NULL);
    for (int i = 0; i < 20; ++i) keyboard_step(dialog, true);
    draw(shell, NULL);
    dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_SECRET, "Test", "");
    dialog->limit = 64;
    dialog->secret = true;
    keyboard_type(dialog, "a\u015f" "b");
    BOARD_CHECK(strcmp(dialog->input, "ab") == 0 && !board_press(shell, "ş") && board_go(shell, BOARD_CLEAR));
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    BOARD_CHECK(dialog->reveal && strcmp(dialog->input, "ab") == 0);
    dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_LIVE_ADDRESS, "Test", "");
    dialog->limit = 100;
    BOARD_CHECK(board_press(shell, "http://") && board_press(shell, "a") && board_press(shell, ".com") && board_press(shell, "/") && strcmp(dialog->input, "http://a.com/") == 0);
    dialog_close(shell);
    SDL_AtomicSet(&language_now, language);
    return failed;
}

#endif
