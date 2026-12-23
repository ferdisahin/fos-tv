#ifndef FOS_HISTORY_TEST_H
#define FOS_HISTORY_TEST_H

/* Checks for the list of what was watched. The app and its service are not needed. Included by main.c. */

#define HISTORY_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at history_test.h:%d\n", __LINE__); failed = true; } } while (0)

static bool history_test(void) {
    bool failed = false;
    static History history;
    char saved[PATH_MAX] = "", folder[] = "/tmp/fos-history-XXXXXX", path[PATH_MAX], last[200];
    struct stat status;
    if (SDL_getenv("FOS_SETTINGS_DIR")) SDL_strlcpy(saved, SDL_getenv("FOS_SETTINGS_DIR"), sizeof(saved));
    HISTORY_CHECK(mkdtemp(folder));
    SDL_setenv("FOS_SETTINGS_DIR", folder, 1);
    memset(&history, 0, sizeof(history));
    AppHandle app = {.id = "demo"};
    HistoryItem film = {.year = 2021, .name = "Red\tHorizon", .other = "K\u0131z\u0131l \"Ufuk\""}, episode = {.series = true, .season = 2, .episode = 3, .tmdb = 7, .name = "D"}, vague = {.name = "Tatil"};
    /* Nothing without an app, without an account, or without a clear name. */
    HISTORY_CHECK(!history_note(&history, 2, &film, 1800000000));
    history_use(&history, &app);
    HISTORY_CHECK(!history_note(&history, 2, &film, 1800000000));
    HISTORY_CHECK(history_account_save("demo", 2, "a b 1") && !history_account_save("demo", 2, "a\nb"));
    HISTORY_CHECK(history_file("demo", 2, "account", path, sizeof(path), false) && strstr(path, "/profiles/2/") && stat(path, &status) == 0 && (status.st_mode & 0777) == 0600);
    HISTORY_CHECK(!history_note(&history, 2, &vague, 1800000000) && !history_note(&history, 0, &film, 1800000000));
    HISTORY_CHECK(history_note(&history, 2, &film, 1800000000) && history_note(&history, 2, &episode, 5));
    char *queue = history_queue("demo", 2);
    HISTORY_CHECK(queue && history_lines(queue) == 2 && strncmp(queue, "1800000000\t0\t0\t0\t0\t0\t2021\t0\tRed Horizon\t", 40) == 0);
    if (queue) {
        size_t length = history_part(queue, 1);
        HISTORY_CHECK(length < strlen(queue) && history_part(queue, 9) == strlen(queue));
        char *fields = history_question("a b 1", queue, strlen(queue), last), input[2000];
        snprintf(input, sizeof(input), "{%s}", fields ? fields : "");
        const char *item = json_first(json_member(input, "items"));
        char value[200];
        HISTORY_CHECK(json_skip(input) && item && json_text(json_member(item, "other"), value, sizeof(value)) && strcmp(value, "K\u0131z\u0131l \"Ufuk\"") == 0);
        item = item ? json_next(item) : NULL;
        HISTORY_CHECK(item && json_number(json_member(item, "at")) == 0 && json_number(json_member(item, "episode")) == 3 && json_number(json_member(item, "tmdb")) == 7 && strcmp(last, "D  2. 3") == 0);
        free(fields);
        /* Tried, then refused until it is given up. */
        char *marked = history_mark(queue, length, false);
        HISTORY_CHECK(marked && strncmp(marked, "1800000000\t1\t0\t0\t", 17) == 0 && strlen(marked) == length);
        for (int i = 0; marked && i < HISTORY_TRIES; ++i) {
            HISTORY_CHECK(marked[0]);
            char *next = history_mark(marked, strlen(marked), true);
            free(marked);
            marked = next;
        }
        HISTORY_CHECK(marked && !marked[0]);
        free(marked);
    }
    free(queue);
    history_disconnect(&history, 2);
    HISTORY_CHECK(stat(path, &status) != 0 && !history_queue("demo", 2) && history.leave && strcmp(history.leave, "a b 1") == 0);
    free(history.leave);
    memset(&history, 0, sizeof(history));
    app_erase(folder);
    if (saved[0]) SDL_setenv("FOS_SETTINGS_DIR", saved, 1);
    else unsetenv("FOS_SETTINGS_DIR");
    return !failed;
}

#endif
