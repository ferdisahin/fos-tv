#ifndef FOS_GAMES_TEST_H
#define FOS_GAMES_TEST_H

/* Checks for the game center. No game runs here. Included by main.c. */

#define GAMES_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at games_test.h:%d\n", __LINE__); failed = true; } } while (0)

static bool games_test_title(const char *file, const char *expected) {
    char title[100];
    game_title(file, title, sizeof(title));
    if (strcmp(title, expected) == 0) return false;
    fprintf(stderr, "FOS_CORE_TEST title of %s is %s\n", file, title);
    return true;
}

static void far_test_word(Shell *shell, const char *line) {
    char text[200];
    SDL_strlcpy(text, line, sizeof(text));
    far_word(shell, text);
}

/* The computers, with the words of a program that is not there. */
static bool far_test(Shell *shell) {
    GamesUi *games = &shell->games;
    FarUi *far = &games->far;
    bool failed = false;
    int tiles = games_tiles(games), at = games->at;
    far->screen.file = far->screen.frame = -1;
    far_test_word(shell, "host 00000000000000aa 1 0 0 First");
    far_test_word(shell, "host 00000000000000bb 1 1 7 Second one");
    far_test_word(shell, "host 00000000000000zz 1 1 0 Wrong");
    far_test_word(shell, "host x");
    far_test_word(shell, "");
    GAMES_CHECK(far->host_count == 2 && games_tiles(games) == tiles + 1 && games_host(games, GAME_RAIL) == &far->hosts[1] && !games_host(games, GAME_RAIL - 1) && !games_host(games, GAME_RAIL + 1));
    GAMES_CHECK(strcmp(far->hosts[1].name, "Second one") == 0 && far->hosts[1].current == 7);
    games->at = games->before = GAME_RAIL;
    draw(shell, NULL);
    handle_key(shell, SDLK_RETURN);
    GAMES_CHECK(far->open && strcmp(far->chosen, "00000000000000bb") == 0);
    far->started = true;
    SDL_strlcpy(far->listed, "00000000000000bb", sizeof(far->listed));
    for (int i = 1; i <= 9; ++i) {
        char line[80];
        snprintf(line, sizeof(line), "app 00000000000000bb %d Game %d", i, i);
        far_test_word(shell, line);
    }
    far_test_word(shell, "app 00000000000000aa 99 Of another one");
    far_test_word(shell, "listed 00000000000000bb 9");
    GAMES_CHECK(far->count == 9 && strcmp(far->games[8].name, "Game 9") == 0);
    draw(shell, NULL);
    handle_key(shell, SDLK_DOWN);
    for (int i = 0; i < 4; ++i) handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_DOWN);
    GAMES_CHECK(far->row == 2 && far->column == 2 && far_focus(far) && far_focus(far)->id == 9);
    draw(shell, NULL);
    handle_key(shell, SDLK_RETURN);
    GAMES_CHECK(far->state == FAR_BEGINS && far->id == 9);
    draw(shell, NULL);
    far_test_word(shell, "busy 00000000000000bb 7");
    far_test_word(shell, "ended busy");
    GAMES_CHECK(far->state == FAR_IDLE && shell->dialog.id == SET_FAR_BUSY);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    GAMES_CHECK(far->next == 9 && !shell->dialog.kind);
    far_test_word(shell, "closed 00000000000000bb 1");
    GAMES_CHECK(far->state == FAR_BEGINS && far->id == 9 && !far->next);
    far_test_word(shell, "playing");
    GAMES_CHECK(far->state == FAR_RUNS && far_live(shell));
    handle_key(shell, SDLK_ESCAPE);
    GAMES_CHECK(shell->dialog.id == SET_FAR_MENU && shell->dialog.count == 6 && !far_live(shell));
    draw(shell, NULL);
    for (int i = 0; i < 4; ++i) handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    GAMES_CHECK(far->leaving && far->state == FAR_RUNS);
    far_test_word(shell, "ended over");
    GAMES_CHECK(far->state == FAR_IDLE && !far->leaving && far->open);
    /* Pairing: the digits are shown, and giving up closes them. */
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_LEFT);
    draw(shell, NULL);
    far_test_word(shell, "pin 00000000000000aa 1234");
    GAMES_CHECK(shell->dialog.id == SET_FAR_PIN && strcmp(shell->dialog.text, "1 2 3 4") == 0 && strcmp(far->pairing, "00000000000000aa") == 0);
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    far_tick(shell);
    GAMES_CHECK(!shell->dialog.kind && !far->pairing[0]);
    far_test_word(shell, "gone 00000000000000aa");
    GAMES_CHECK(far->host_count == 1 && strcmp(far->chosen, "00000000000000bb") == 0);
    handle_key(shell, SDLK_RIGHT);
    GAMES_CHECK(!far->chosen[0]);
    draw(shell, NULL);
    handle_key(shell, SDLK_RETURN);
    GAMES_CHECK(shell->dialog.kind == DIALOG_KEYBOARD && shell->dialog.id == SET_FAR_ADD);
    handle_key(shell, SDLK_ESCAPE);
    far_test_word(shell, "gone 00000000000000bb");
    /* A child sees none of it. */
    profile_child = true;
    GAMES_CHECK(games_tiles(games) == tiles - 1 && games_extra(games, tiles - 4) == GAME_EXTRA_LIBRARY && games_extra(games, tiles - 3) == GAME_EXTRA_ADD);
    profile_child = false;
    handle_key(shell, SDLK_ESCAPE);
    GAMES_CHECK(!far->open && games->open && games_tiles(games) == tiles);
    far->started = false;
    games->at = games->before = at;
    games_look(shell);
    return failed;
}

static bool games_test(Shell *shell) {
    GamesUi *games = &shell->games;
    bool failed = false;
    failed |= games_test_title("Super Game, The (Europe) (Disc 2) [!].cue", "The Super Game – 2");
    failed |= games_test_title("my_little_game.nes", "my little game");
    failed |= games_test_title("(Demo).gb", "(Demo)");
    GAMES_CHECK(game_system("a.NES") == GAME_NES && game_system("a.gbc") == GAME_BOY && game_system("a.gg") == GAME_MASTER && game_system("a.cue") == GAME_PS1);
    GAMES_CHECK(!game_system("a.ne") && !game_system("a.nesx") && !game_system("nes") && !game_system("a.") && !game_system("a.bin"));
    GAMES_CHECK(game_title_compare("Part 2", "part 10") < 0 && game_title_compare("Part 10", "Part 10 b") < 0 && game_title_compare("b", "A") > 0 && !game_title_compare("X 01", "x 1"));
    const char *list = "FILE \"Track 1.bin\" BINARY\n  TRACK 01 MODE2/2352\nFILE \"../secret\" BINARY\nFILE plain.bin BINARY\n";
    char name[256];
    GAMES_CHECK(game_cue_next(&list, name, sizeof(name)) && strcmp(name, "Track 1.bin") == 0);
    GAMES_CHECK(game_cue_next(&list, name, sizeof(name)) && strcmp(name, "plain.bin") == 0 && !game_cue_next(&list, name, sizeof(name)));
    /* Xbox goes by letters, Sony by places. In the menus of Nintendo the right button is the one that chooses. */
    GAMES_CHECK(pad_menu_key(PAD_DOWN_BUTTON, false) == SDLK_RETURN && pad_menu_key(PAD_RIGHT_BUTTON, false) == SDLK_ESCAPE && pad_menu_key(PAD_RIGHT_BUTTON, true) == SDLK_RETURN);
    Pad pad = {0};
    pad.low[ABS_X] = 0, pad.high[ABS_X] = 255, pad.axis[ABS_X] = 130;
    pad.left_trigger = pad.right_trigger = -1;
    GAMES_CHECK(pad_axis(&pad, ABS_X) == 0 && !pad_state(&pad));
    pad.axis[ABS_X] = 0;
    GAMES_CHECK(pad_axis(&pad, ABS_X) == -32767 && pad_state(&pad) == PAD_BIT(PAD_LEFT));

    /* Covers are found by the words of a name, and the best of them wins. */
#define WORDS(name) cover_words(name, strlen(name))
    GAMES_CHECK(WORDS("Super Game II, The (USA)") == WORDS("The Super Game 2 [!]") && WORDS("Tom & Jerry's Day") == WORDS("Tom and Jerrys Day") && WORDS("Game 2") != WORDS("Game 3") && !WORDS("(USA)"));
#undef WORDS
    GAMES_CHECK(cover_worth("A & B (Europe).md", "A _ B (Europe)", true) == 1000 && cover_worth("A (E) [!].md", "A (Europe)", true) > cover_worth("A (E) [!].md", "A (USA)", true));
    GAMES_CHECK(cover_worth("A.md", "A (USA)", true) > cover_worth("A.md", "A (Japan)", true) && cover_worth("A.md", "A (Japan)", true) > cover_worth("A.md", "A (USA) (Beta)", true));
    {
        GameCovers covers = {0};
        GameCover shelf[3] = {{.file = (char *)"Hero (Europe).md", .system = GAME_MEGA}, {.file = (char *)"Hero.nes", .system = GAME_NES}, {.file = (char *)"Unknown.md", .system = GAME_MEGA}};
        char names[] = "@nes\tN_-_E\tab12\nbs\tHero (USA)\n@md\tS_-_M\tcd34\nb\tHero (Japan)\nb\tHeld ~ Hero (Europe)\tHeld & Co (Europe)\ns\tHero (USA)\n@md\t../x\tcd34\nb\tUnknown\n";
        covers.covers = shelf;
        covers.count = 3;
        covers_match(&covers, names);
        GAMES_CHECK(shelf[0].address[COVER_BOX] && strcmp(shelf[0].address[COVER_BOX], "S_-_M/cd34/Named_Boxarts/Held%20%26%20Co%20%28Europe%29.png") == 0);
        GAMES_CHECK(shelf[0].address[COVER_SCENE] && strcmp(shelf[0].address[COVER_SCENE], "S_-_M/cd34/Named_Snaps/Hero%20%28USA%29.png") == 0);
        GAMES_CHECK(shelf[1].address[COVER_BOX] && strncmp(shelf[1].address[COVER_BOX], "N_-_E/ab12/", 11) == 0 && !shelf[2].address[COVER_BOX]);
        for (int i = 0; i < 3; ++i) for (int k = 0; k < COVER_PICTURES; ++k) free(shelf[i].address[k]);
    }

    /* The pages, with games that are not there. */
    int page = shell->page;
    memset(games, 0, sizeof(*games));
    games->open = games->searched = true;
    SDL_strlcpy(games->app, "games", sizeof(games->app));
    games->opened = games->changed = 1;
    games_own(&games->list);
    games_collect(games, NULL);
    GAMES_CHECK(games->order_count == 2 && games_tiles(games) == 5 && games->at == 0);
    draw(shell, NULL);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RIGHT);
    GAMES_CHECK(games->at == 4 && !games_focus(games) && games_extra(games, 3) == GAME_EXTRA_ADD && games_extra(games, 2) == GAME_EXTRA_FAR);
    int wanted = shell->options.covers;
    handle_key(shell, SDLK_RETURN);
    GAMES_CHECK(shell->options.covers == !wanted && !games->covers.thread);
    shell->options.covers = wanted;
    draw(shell, NULL);
    handle_key(shell, SDLK_DOWN);
    GAMES_CHECK(games->row != 2);
    for (int i = 1; i <= 20; ++i) {
        char path[64];
        snprintf(path, sizeof(path), "/nowhere/Test %d (Europe).%s", i, i % 2 ? "nes" : "gba");
        games_add(&games->list, path, i % 2 ? GAME_NES : GAME_ADVANCE, 1000 + i);
    }
    qsort(games->list.games, (size_t)games->list.count, sizeof(Game), games_compare);
    games->at = games->before = games->row = 0;
    games_collect(games, NULL);
    GAMES_CHECK(games_rail(games) == GAME_RAIL && games_tiles(games) == GAME_RAIL + 4 && games_tile(games, 0)->system == GAME_NES && strcmp(games_tile(games, 1)->title, "Test 3") == 0);
    /* What was played is first, with all its time, and nothing is listed twice. */
    char key[32];
    SDL_strlcpy(key, games_tile(games, 5)->key, sizeof(key));
    games_recent_add(shell, key, 100);
    games_recent_add(shell, "gone", 5);
    games_recent_add(shell, key, 60);
    games_collect(games, key);
    GAMES_CHECK(games->recent_count == 2 && games->recent[0].seconds == 160 && games->order_count == games->list.count && games->at == 0 && strcmp(games_tile(games, 0)->key, key) == 0);
    draw(shell, NULL);
    /* A game of the third row in the library is still a tile here, and not a button. */
    games->row = 1;
    games_collect(games, games->list.games[14].key);
    GAMES_CHECK(games->row == 1);
    games_collect(games, key);
    /* Without a kept state there is one button. */
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RIGHT);
    GAMES_CHECK(games->row == 2 && !games->button);
    games->kept = true;
    handle_key(shell, SDLK_RIGHT);
    GAMES_CHECK(games->button == 1);
    draw(shell, NULL);
    handle_key(shell, SDLK_RETURN);
    GAMES_CHECK(shell->dialog.kind && shell->dialog.id == SET_GAME_START && shell->dialog.selected == 0);
    handle_key(shell, SDLK_RETURN);
    GAMES_CHECK(!shell->dialog.kind && games->open && !games->running);
    handle_key(shell, SDLK_ESCAPE);
    GAMES_CHECK(games->open && games->row == 1);
    failed |= far_test(shell);
    for (int i = 0; i < GAME_RAIL; ++i) handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    GAMES_CHECK(games->library && games->shown_count == 22);
    for (int i = 0; i < 6; ++i) handle_key(shell, SDLK_DOWN);
    GAMES_CHECK(games->row == 4 && games_focus(games));
    draw(shell, NULL);
    for (int i = 0; i < 6; ++i) handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_RIGHT);
    GAMES_CHECK(!games->row && games->shown_count == 2);
    handle_key(shell, SDLK_RIGHT);
    GAMES_CHECK(games->shown_count == 10);
    handle_key(shell, SDLK_ESCAPE);
    GAMES_CHECK(games->open && !games->library);
    handle_key(shell, SDLK_ESCAPE);
    GAMES_CHECK(!games->open && !games->list.count && shell->page == page);
    return failed;
}

#endif
