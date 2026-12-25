#ifndef FOS_SEARCH_TEST_H
#define FOS_SEARCH_TEST_H

/* Checks for the search over everything. Included by main.c. */

#define FIND_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at search_test.h:%d\n", __LINE__); failed = true; } } while (0)

static bool search_test(Shell *shell) {
    bool failed = false;
    char folded[40];
    find_fold("Selvi Boylum, Al Yazmal\u0131m!", folded, sizeof(folded));
    FIND_CHECK(strcmp(folded, "selvi boylum al yazmalim") == 0);
    find_fold("  \u0130\u015eTE - Bu\u2019dur  ", folded, sizeof(folded));
    FIND_CHECK(strcmp(folded, "iste budur") == 0);
    find_fold("\u4e2d\u56fd \u7535\u5f71 \u4e2d\u56fd\u7535\u5f71\u4e2d\u56fd\u7535\u5f71\u4e2d\u56fd\u7535\u5f71", folded, 17);
    FIND_CHECK(strlen(folded) < 17 && strncmp(folded, "\u4e2d\u56fd \u7535", 10) == 0);
    FIND_CHECK(find_score("spider man homecoming", "spider") == 4 && find_score("spider man homecoming", "man home") == 3);
    FIND_CHECK(find_score("spider man homecoming", "home spi") == 2 && find_score("spider man homecoming", "spiderman") == 1);
    FIND_CHECK(find_score("spider man", "ider") == 1 && find_score("spider man", "id") == 0 && find_score("spider man", "") == 0 && find_score("", "a") == 0);
    FIND_CHECK(find_score("trt1 hd", "trt 1") == 1 && find_score("a b", "abc") == 0);

    Found best[3];
    int count = 0;
    static const int scores[] = {1, 3, 0, 2, 3, 4};
    for (int i = 0; i < 6; ++i) find_keep(best, &count, 3, i, scores[i]);
    FIND_CHECK(count == 3 && best[0].index == 5 && best[1].index == 1 && best[2].index == 4);

    /* Typing on the row of letters. The settings are found by what is in them. */
    int page = shell->page, row = shell->row;
    page_open(shell, PAGE_MUSIC, 1);
    handle_key(shell, SDLK_AC_SEARCH);
    FIND_CHECK(shell->page == PAGE_SEARCH && shell->row == 1 && shell->columns[1] == 0 && shell->columns[0] == TAB_SEARCH);
    handle_key(shell, SDLK_LEFT);
    FIND_CHECK(shell->columns[1] == 16);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    FIND_CHECK(strcmp(shell->find.text, "w") == 0);
    handle_key(shell, SDLK_BACKSPACE);
    FIND_CHECK(!shell->find.text[0] && shell->page == PAGE_SEARCH);
    find_type(shell, " wi  fi");
    FIND_CHECK(strcmp(shell->find.text, "wi fi") == 0 && shell->find.place_count == 1 && shell->find.places[0].kind == FIND_SETTING);
    draw(shell, NULL);
    /* From the last letter over the digits to Clear, then to what was found. */
    handle_key(shell, SDLK_RIGHT);
    for (int i = 0; i < 2; ++i) handle_key(shell, SDLK_LEFT);
    handle_key(shell, SDLK_LEFT);
    FIND_CHECK(shell->row == 1 && shell->columns[1] == 16);
    draw(shell, NULL);
    handle_key(shell, SDLK_DOWN);
    FIND_CHECK(shell->row == 2 && shell->columns[2] == 15);
    handle_key(shell, SDLK_DOWN);
    FIND_CHECK(shell->row == 3 && shell->columns[3] == 11);
    handle_key(shell, SDLK_UP);
    FIND_CHECK(shell->row == 2 && shell->columns[2] >= 14);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    FIND_CHECK(shell->row == FIND_FIRST);
    handle_key(shell, SDLK_RETURN);
    FIND_CHECK(shell->page == PAGE_SETTINGS && shell->settings_tab == 0);
    /* It is remembered, and Back goes to where the viewer came from. */
    page_open(shell, PAGE_MUSIC, 1);
    find_open(shell);
    FIND_CHECK(shell->find.past_count == 1 && shell->rows[FIND_FIRST].kind == ROW_PAST);
    draw(shell, NULL);
    focus_move(shell, FIND_FIRST, 0);
    handle_key(shell, SDLK_RETURN);
    FIND_CHECK(strcmp(shell->find.text, "wi fi") == 0 && shell->row == FIND_FIRST);
    for (int i = 0; i < 30; ++i) find_type(shell, "\u015fx");
    FIND_CHECK(strlen(shell->find.text) < FIND_TEXT);
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    FIND_CHECK(shell->page == PAGE_MUSIC);
    /* A letter key is not a shortcut while the field is there. */
    find_open(shell);
    int volume = shell->volume;
    FIND_CHECK(!handle_key(shell, SDLK_MINUS) && shell->volume == volume && !handle_key(shell, SDLK_m) && !shell->muted);
    shell->find.text[0] = '\0';
    shell->find.past_count = 0;
    page_open(shell, page, row);
    shell->row = row;
    return failed;
}

#endif
