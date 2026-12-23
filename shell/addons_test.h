#ifndef FOS_ADDONS_TEST_H
#define FOS_ADDONS_TEST_H

/* Tests of the add-ons, without a network. Included by main.c before core_test. */

#define ADDON_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at addons_test.h:%d\n", __LINE__); failed = true; } } while (0)

static bool addons_test(Shell *shell) {
    bool failed = false;
    /* Requests */
    char body[] = "4\r\nWiki\r\n6;x=1\r\npedia \r\n0\r\n\r\n", cut[] = "4\r\nWiki\r\n6\r\nped", huge[] = "ffffffffffffffff\r\nab\r\n0\r\n\r\n", value[1400];
    size_t length = strlen(body);
    ADDON_CHECK(request_whole(body, length) && request_join(body, &length) && length == 10 && memcmp(body, "Wikipedia ", 10) == 0);
    length = strlen(cut);
    ADDON_CHECK(!request_whole(cut, length) && !request_join(cut, &length));
    length = strlen(huge);
    ADDON_CHECK(!request_whole(huge, length) && !request_join(huge, &length));
    RequestAddress address;
    ADDON_CHECK(request_address("https://a.org/b?c=d", &address) && address.secure && address.port == 443 && strcmp(address.host, "a.org") == 0 && strcmp(address.path, "/b?c=d") == 0);
    ADDON_CHECK(request_address("http://127.0.0.1:81", &address) && !address.secure && address.port == 81 && !address.path[0]);
    ADDON_CHECK(!request_address("https://a.org@b.org/", &address) && !request_address("ftp://a.org/", &address) && !request_address("https:///x", &address));
    ADDON_CHECK(!request_address("https://a.org/\r\nX: y", &address) && !request_address("https://a.org:0/", &address));
    ADDON_CHECK(request_header("HTTP/1.1 200 OK\r\nlocation:  /x\r\nB: c", "Location", value, sizeof(value)) && strcmp(value, "/x") == 0);
    request_quote("a\"b\\c\n", value, sizeof(value));
    ADDON_CHECK(strcmp(value, "a\\\"b\\\\c\\u000a") == 0);
    /* TMDB */
    ADDON_CHECK(tmdb_key_valid("0123456789abcdef0123456789abcdef") && !tmdb_key_valid("0123") && !tmdb_key_valid("0123456789abcdef0123456789abcde&"));
    ADDON_CHECK(tmdb_score("Spider-Man: Yepyeni Bir Gün", "Spider-Man: Brand New Day", "Spider Man", 2026, 2026, false, 0) >= 60);
    ADDON_CHECK(tmdb_score("Kızıl Ufuk", "Red Horizon", "Red Horizon", 2021, 2021, false, 3) >= 60);
    ADDON_CHECK(tmdb_score("Kızıl Ufuk", "Red Horizon", "Red Horizon", 1990, 2021, false, 0) < 60);
    ADDON_CHECK(tmdb_score("Something Else", "Something Else", "Red Horizon", 0, 0, false, 0) < 60);
    /* Subtitles */
    SubtitleWish wish = {.name = "Kızıl Ufuk", .year = 2021, .languages = {"tr", "zh", "en"}};
    opensubtitles_query(&wish, "0011223344556677", true, value, sizeof(value));
    ADDON_CHECK(strcmp(value, "/subtitles?languages=en,tr,zh-cn,zh-tw&moviehash=0011223344556677&query=k%C4%B1z%C4%B1l+ufuk&type=movie&year=2021") == 0);
    wish = (SubtitleWish){.name = "Show", .season = 2, .episode = 5, .tmdb = 77, .languages = {"en"}};
    opensubtitles_query(&wish, "", true, value, sizeof(value));
    ADDON_CHECK(strcmp(value, "/subtitles?episode_number=5&languages=en&parent_tmdb_id=77&season_number=2") == 0);
    SubtitleAnswer answer = {0};
    int count = opensubtitles_offers("{\"data\":[{\"attributes\":{\"language\":\"en\",\"download_count\":9,\"release\":\"A\",\"files\":[{\"file_id\":1}]}},"
        "{\"attributes\":{\"language\":\"tr\",\"download_count\":3,\"release\":\"B\",\"files\":[{\"file_id\":2}]}},"
        "{\"attributes\":{\"language\":\"tr\",\"moviehash_match\":true,\"release\":null,\"files\":[{\"file_id\":3,\"file_name\":\"C\"}]}},"
        "{\"attributes\":{\"language\":\"tr\",\"files\":[{\"file_id\":4},{\"file_id\":5}]}},{\"attributes\":{\"language\":\"tr\",\"files\":[]}}]}",
        &(SubtitleWish){.languages = {"tr", "en"}}, &answer);
    ADDON_CHECK(count == 3 && answer.offers[0].file == 3 && answer.offers[0].match && answer.offers[1].file == 2 && answer.offers[2].file == 1);
    ADDON_CHECK(strcmp(answer.offers[0].release, "C") == 0 && opensubtitles_offers("{\"data\":[", &wish, &answer) == 0);
    /* The page: remove an add-on and bring it back. */
    Options *options = &shell->options;
    int page = shell->page;
    options->tmdb = options->opensubtitles = ADDON_ON;
    strcpy(options->tmdb_key, "0123456789abcdef0123456789abcdef");
    settings_save_text("tmdb_key", options->tmdb_key);
    shell->item_count = 0;
    build_addons(shell);
    int full = shell->item_count;
    Dialog done = {.id = SET_TMDB_REMOVE};
    addon_accept(shell, &done);
    ADDON_CHECK(options->tmdb == ADDON_ON);
    done.selected = 1;
    addon_accept(shell, &done);
    ADDON_CHECK(options->tmdb == ADDON_REMOVED && !options->tmdb_key[0] && !settings_text("tmdb_key", value, sizeof(value)));
    shell->item_count = 0;
    build_addons(shell);
    ADDON_CHECK(shell->item_count < full && shell->items[shell->item_count - 2].id == SET_TMDB_ADD);
    addon_activate(shell, SET_TMDB_ADD);
    ADDON_CHECK(options->tmdb == ADDON_ON);
    addon_forget("addon_tmdb");
    shell->item_count = 0;
    ADDON_CHECK(shell->page == page && !shell->dialog.kind);
    return failed;
}

#endif
