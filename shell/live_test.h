#ifndef FOS_LIVE_TEST_H
#define FOS_LIVE_TEST_H

/* Lists, the guide and the live TV page, without a network. Part of --self-test. */
static int live_test(Shell *shell) {
    int result = 0;
    static const char text[] =
        "\xef\xbb\xbf#EXTM3U x-tvg-url=\"http://guide.test/a.xml,file:///etc/passwd\"\r\n"
        "#EXTINF:-1 tvg-id=\"bir.tr\" tvg-logo=\"http://logo.test/1.png\" group-title=\"Ulusal;HD\",Kanal, Bir\r\nhttp://a.test/1\r\n"
        "#EXTINF:-1 tvg-name=\"İki\",\n#EXTGRP:Spor\n#EXTVLCOPT:http-user-agent=Test/1\nhttps://a.test/2|User-Agent=Kodi&x=1\n"
        "#EXTINF:-1,Yerel\nfile:///etc/passwd\nrtmp://a.test/3\nhttp://a.test/4\n"
        "#EXTINF:-1 group-title=\"Ulusal\",Şehir TV HD\nhttp://a.test/5\n#EXTINF:-1,Son";
    LiveList *list = calloc(1, sizeof(*list));
    live_parse(list, 0, strdup(text), "Liste", "http://a.test/list", "TR");
    if (list->count != 4 || list->guide_count != 1 || list->group_count != 3) return test_failed(__LINE__);
    const Channel *c = list->channels;
    if (strcmp(c[0].name, "Kanal, Bir") || strcmp(c[0].group, "Ulusal") || strcmp(c[0].guide, "bir.tr") ||
        strcmp(c[0].logo, "http://logo.test/1.png") || strcmp(c[0].url, "http://a.test/1")) result = test_failed(__LINE__);
    if (strcmp(c[1].name, "İki") || strcmp(c[1].group, "Spor") || strcmp(c[1].agent, "Kodi") || strcmp(c[1].url, "https://a.test/2"))
        result = test_failed(__LINE__);
    if (strcmp(c[2].url, "http://a.test/4") || strcmp(c[3].name, "Şehir TV HD") || c[3].group_index != c[0].group_index)
        result = test_failed(__LINE__);

    /* The address of one stream becomes a list with one channel. */
    LiveList *single = calloc(1, sizeof(*single));
    live_parse(single, 0, strdup("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=1\nvideo.m3u8\n#EXT-X-VERSION:3\n"), "Tek", "http://a.test/x.m3u8", "TR");
    if (single->count != 1 || strcmp(single->channels[0].url, "http://a.test/x.m3u8") || strcmp(single->channels[0].name, "Tek"))
        result = test_failed(__LINE__);
    live_list_free(single);
    LiveList *countries_list = calloc(1, sizeof(*countries_list));
    live_parse(countries_list, 0, strdup("#EXTM3U\n#EXTINF:-1 group-title=\"DE\",A\nhttp://a/1\n#EXTINF:-1 fos-home=\"1\" group-title=\"DE\",B\nhttp://a/2\n"
               "#EXTINF:-1 group-title=\"CN\",C\nhttp://a/3\n#EXTINF:-1 fos-home=\"1\" group-title=\"TR\",D\nhttp://a/4\n#EXTINF:-1 group-title=\"XX own\",E\nhttp://a/5\n"
               "#EXTINF:-1 group-title=\"DE\",F\nhttp://a/6\n"), "Dünya", NULL, "TR");
    live_arrange(countries_list, "TR");
    char arranged[16] = "";
    for (int i = 0; i < countries_list->count; ++i) strncat(arranged, countries_list->channels[i].name, 1);
    if (strcmp(arranged, "EDAFC") != 0 || countries_list->group_count != 4 || strcmp(countries_list->groups[1], "TR") != 0 ||
        countries_list->channels[4].group_index != 3 || country_name("tr") || country_name("TURKEY") || !country_name("XK")) result = test_failed(__LINE__);
    live_list_free(countries_list);
    for (size_t i = 1; i < sizeof(world) / sizeof(world[0]); ++i) if (strcmp(world[i - 1].code, world[i].code) >= 0) result = test_failed(__LINE__);
    if (strcmp(live_day("#EXTM3U\n# 2026-12-23\n"), "2026-12-23\n") != 0 || live_day("#EXTM3U\n#EXTINF")[0] || live_day(NULL)[0]) result = test_failed(__LINE__);
    char *turkish = live_utf8(strdup("\xde" "ehir \xfd\xf0"), 8);
    if (!turkish || strcmp(turkish, "Şehir ığ") != 0) result = test_failed(__LINE__);
    free(turkish);

    static const char master[] = "#EXTM3U\n#EXT-X-STREAM-INF:AVERAGE-BANDWIDTH=1,BANDWIDTH=900,RESOLUTION=640x360\na\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=2500,RESOLUTION=1280x720\nb\n#EXT-X-STREAM-INF:BANDWIDTH=9000,RESOLUTION=2560x1440\nc\n";
    if (live_quality(master, 720) != 2500 || live_quality(master, 1080) != 2500 || live_quality(master, 240) != 900 ||
        live_quality(master, 2160) != 0 || live_quality("#EXTM3U", 720) != 0) result = test_failed(__LINE__);
#ifdef FOS_HAVE_GSTREAMER
    char playlist[] = "#EXTM3U\r\n#EXT-X-MEDIA:TYPE=SUBTITLES,URI=\"s\"\n#EXT-X-MEDIA:TYPE=AUDIO\n"
        "#EXT-X-STREAM-INF:AVERAGE-BANDWIDTH=9999,BANDWIDTH=10,SUBTITLES=\"x\"\nSUBTITLES\n#EXT-X-STREAM-INF:BANDWIDTH=2501\nb";
    player_edit_playlist(playlist, 2500);
    if (strcmp(playlist, "#EXTM3U\r\n#-XT-X-MEDIA:TYPE=SUBTITLES,URI=\"s\"\n#EXT-X-MEDIA:TYPE=AUDIO\n"
               "#EXT-X-STREAM-INF:AVERAGE-BANDWIDTH=9999,BANDWIDTH=10,XUBTITLES=\"x\"\nSUBTITLES\n#-XT-X-STREAM-INF:BANDWIDTH=2501\nb") != 0)
        result = test_failed(__LINE__);
    char separate[] = "#EXT-X-MEDIA:TYPE=AUDIO,URI=\"a\"\n#EXT-X-STREAM-INF:BANDWIDTH=1\na\n#EXT-X-STREAM-INF:BANDWIDTH=2\nb\n#EXT-X-STREAM-INF:BANDWIDTH=3\nc";
    player_edit_playlist(separate, 2);
    if (strcmp(separate, "#EXT-X-MEDIA:TYPE=AUDIO,URI=\"a\"\n#-XT-X-STREAM-INF:BANDWIDTH=1\na\n#EXT-X-STREAM-INF:BANDWIDTH=2\nb\n#-XT-X-STREAM-INF:BANDWIDTH=3\nc") != 0)
        result = test_failed(__LINE__);
#endif
    const int64_t now = 1797958800;
    if (live_time("20261222200000 +0300") != now || live_time("202612221700") != now) result = test_failed(__LINE__);

    char path[1][PATH_MAX];
    const char *temporary = getenv("TMPDIR");
    snprintf(path[0], sizeof(path[0]), "%s/fos-guide-%d", temporary && *temporary ? temporary : "/tmp", (int)getpid());
    FILE *file = fopen(path[0], "w");
    if (!file) return test_failed(__LINE__);
    fputs("<?xml version=\"1.0\"?><tv><channel id=\"BIR.tr\"><display-name>Bir</display-name></channel>"
          "<channel id=\"99\"><display-name lang=\"tr\">Şehir TV</display-name></channel>\n", file);
    /* Enough foreign programmes to cross several read windows. */
    for (int i = 0; i < 30000; ++i)
        fprintf(file, "<programme start=\"20261222160000 +0000\" stop=\"20261222180000 +0000\" channel=\"x%d\"><title>Yok %d</title></programme>\n", i, i);
    fputs("<programme start=\"20261222210000 +0300\" stop=\"20261222220000 +0300\" channel=\"bir.tr\"><title>Sonra</title></programme>"
          "<programme start=\"20261222193000 +0300\" stop=\"20261222210000 +0300\" channel=\"bir.tr\"><title lang=\"en\">News</title>"
          "<title lang=\"tr\">Haber &amp; Hava &#231;ok\n  iyi</title><desc>Uzun</desc></programme>"
          "<programme start=\"20261222190000 +0300\" stop=\"20261222203000 +0300\" channel=\"99\"><title>Sinema</title></programme></tv>", file);
    fclose(file);
    Guide *guide = live_guide_build(&shell->live, list, path, 1, now);
    unlink(path[0]);
    if (!guide || guide->count != 3) return test_failed(__LINE__);
    const Programme *next, *programme = live_programme(guide, 0, now, &next);
    if (!programme || !next || strcmp(guide->text + programme->title, "Haber & Hava çok iyi") != 0 ||
        strcmp(guide->text + programme->detail, "Uzun") != 0 || strcmp(guide->text + next->title, "Sonra") != 0) result = test_failed(__LINE__);
    programme = live_programme(guide, 3, now, &next);
    if (!programme || next || strcmp(guide->text + programme->title, "Sinema") != 0) result = test_failed(__LINE__);
    if (live_programme(guide, 1, now, NULL) || live_programme(guide, 0, now + 90000, NULL)) result = test_failed(__LINE__);

    /* Browse: sections, search, favourites and the channel menu. */
    LiveUi *tv = &shell->tv;
    tv->list = list;
    tv->guide = guide;
    tv->shown = calloc((size_t)list->count, sizeof(int));
    page_open(shell, PAGE_TV, 1);
    tv_section(shell, TV_SECTION_ALL);
    draw(shell, NULL);
    if (tv->shown_count != 4) result = test_failed(__LINE__);
    handle_key(shell, SDLK_DOWN);
    if (tv->section != TV_SECTION_LISTS || tv->shown_count) result = test_failed(__LINE__);
    handle_key(shell, SDLK_DOWN);
    if (tv->shown_count != 2 || tv->shown[1] != 3) result = test_failed(__LINE__);
    tv_typed(shell, SET_LIVE_SEARCH, "sehir");
    draw(shell, NULL);
    if (tv->shown_count != 1 || tv->shown[0] != 3 || !tv->side) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RIGHT);
    draw(shell, NULL);
    handle_key(shell, SDLK_RETURN);
    if (!tv_favorite(shell, list->channels[3].key)) result = test_failed(__LINE__);
    tv->favorite_count = 0;
    tv_favorites_load(shell);
    if (tv->favorite_count != 1) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    if (shell->dialog.id != SET_LIVE_VIEW || !shell->dialog.count) result = test_failed(__LINE__);
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    if (tv->side || shell->page != PAGE_TV) result = test_failed(__LINE__);
    for (int i = 0; i < 12; ++i) handle_key(shell, SDLK_DOWN);
    if (tv->section != TV_SECTION_GROUPS + 2) result = test_failed(__LINE__);
    draw(shell, NULL);
    while (tv->section > TV_SECTION_LISTS) handle_key(shell, SDLK_UP);
    draw(shell, NULL);
    handle_key(shell, SDLK_RETURN);
    if (shell->dialog.id != SET_LIVE_LISTS || shell->dialog.number != 1) result = test_failed(__LINE__);
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    LiveSource sources[LIVE_SOURCES] = {{SOURCE_BUILTIN, "Test", "builtin"}, {SOURCE_WEB, "a.test", "http://a.test/list?u=1&p=2"}};
    if (!live_sources_save(sources, 2) || live_sources_load(sources) != 2 || strcmp(sources[1].location, "http://a.test/list?u=1&p=2") != 0)
        result = test_failed(__LINE__);
    char stored[PATH_MAX];
    if (live_path(stored, sizeof(stored), "sources")) unlink(stored);
    if (live_path(stored, sizeof(stored), "favorites")) unlink(stored);
    if (live_directory(stored, sizeof(stored))) rmdir(stored);
    tv_free(shell);
    notice(shell, "");
    page_open(shell, PAGE_HOME, 1);
    draw(shell, NULL);
    return result;
}

#endif
