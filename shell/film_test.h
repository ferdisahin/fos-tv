#ifndef FOS_FILM_TEST_H
#define FOS_FILM_TEST_H

/* Tests of the film archive. Included by main.c before core_test. */

#define FILM_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at film_test.h:%d\n", __LINE__); failed = true; } } while (0)

static bool film_write(const char *path, const char *text) {
    FILE *file = fopen(path, "w");
    if (!file) return false;
    fputs(text, file);
    return fclose(file) == 0;
}

static bool film_test_names(void) {
    bool failed = false;
    static const struct { const char *path; const char *name; int year, season, episode; const char *title; bool release; } cases[] = {
        {"/m/Some.Film.2024.1080p.BluRay.x264-GRP.mkv", "Some Film", 2024, 0, 0, "", true},
        {"/m/2012.2009.720p.mkv", "2012", 2009, 0, 0, "", true},
        {"/m/Hababam Sınıfı (1975).avi", "Hababam Sınıfı", 1975, 0, 0, "", true},
        {"/m/[GRP] Kış Masalı [1080p].mkv", "Kış Masalı", 0, 0, 0, "", false},
        {"/m/Mr. Test 1999.mkv", "Mr. Test", 1999, 0, 0, "", true},
        {"/m/Dizi.Adi.S02E13.Son.Gece.720p.mkv", "Dizi Adi", 0, 2, 13, "Son Gece", true},
        {"/m/Dizi Adı - 3x07 - Yeni Başlangıç.mp4", "Dizi Adı", 0, 3, 7, "Yeni Başlangıç", true},
        {"/m/Dizi Adı 2. Sezon 5. Bölüm.mp4", "Dizi Adı", 0, 2, 5, "", true},
        {"/m/Dizi.Adı.4.Bölüm.mkv", "Dizi Adı", 0, 1, 4, "", true},
        {"/m/Show Name/Season 2/03 - The Door.mkv", "Show Name", 0, 2, 3, "", true},
        {"/m/Show Name/Sezon 4/S04E09.mkv", "Show Name", 0, 4, 9, "", true},
        {"/m/Eski Film (1968)/film.mkv", "Eski Film", 1968, 0, 0, "", true},
        {"/m/Tatil Videosu.mp4", "Tatil Videosu", 0, 0, 0, "", false},
        {"/m/IMG_0042.mov", "IMG 0042", 0, 0, 0, "", false},
        {"/m/Clip 1920x1080.mp4", "Clip 1920x1080", 0, 0, 0, "", false},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        FilmName name;
        name_from_path(cases[i].path, "/m", &name);
        if (strcmp(name.name, cases[i].name) || name.year != cases[i].year || name.season != cases[i].season ||
            name.episode != cases[i].episode || strcmp(name.episode_name, cases[i].title) || name.release != cases[i].release) {
            fprintf(stderr, "name: %s -> \"%s\" %d s%d e%d \"%s\" %d\n", cases[i].path, name.name, name.year, name.season, name.episode, name.episode_name, name.release);
            failed = true;
        }
    }
    return failed;
}

static bool film_test_text(void) {
    bool failed = false;
    char value[200];
    static const char json[] = "{\"a\":{\"x\":[1,{\"n\":\"\\u0130z\\ud83d\\ude00 \\\"q\\\"\"}],\"b\":\"]}\"},\"c\":[ ],\"d\":7.5}";
    const char *list = json_member(json_member(json, "a"), "x"), *second = json_next(json_first(list));
    FILM_CHECK(json_number(json_first(list)) == 1);
    FILM_CHECK(json_text(json_member(second, "n"), value, sizeof(value)) && strcmp(value, "İz😀 \"q\"") == 0);
    FILM_CHECK(!json_next(second) && !json_first(json_member(json, "c")) && atof(json_member(json, "d")) == 7.5);
    FILM_CHECK(!json_member(json, "b") && !json_member(NULL, "a") && !json_member("{\"a\":", "b") && !json_member("{\"a\"", "a"));
    FILM_CHECK(!json_skip("[[[") && !json_first("[") && !json_skip("\"abc"));
    char markup[] = " <p>Tom &amp; <b>Ay&#351;e</b></p>\n geldi ";
    text_plain(markup);
    FILM_CHECK(strcmp(markup, "Tom & Ayşe geldi") == 0);
    FILM_CHECK(xml_text("<movie><title>A</title><plot><![CDATA[Bir <i>gün</i>]]></plot></movie>", "plot", value, sizeof(value)) && strcmp(value, "Bir gün") == 0);
    FILM_CHECK(!xml_text("<plot>open", "plot", value, sizeof(value)));

    /* The remake, the series and a part with a longer name must not win over the film itself. */
    int film = web_score("Yaşayan Ölülerin Gecesi", "", "Yaşayan Ölülerin Gecesi (Night of the Living Dead), 1968 ABD yapımı korku filmidir.", "Night of the Living Dead", 1968, false);
    int remake = web_score("Night of the Living Dead 3D", "", "Night of the Living Dead 3D, 2006 yapımı korku filmidir. 1968 yapımı filmin çevrimidir.", "Night of the Living Dead", 1968, false);
    FILM_CHECK(film >= 60 && remake < 60);
    FILM_CHECK(web_score("Hababam Sınıfı (film serisi)", "Türk film serisi", "Hababam Sınıfı, bir film serisidir.", "Hababam Sınıfı", 1975, false) < 60);
    FILM_CHECK(web_score("Spider-Man: Brand New Day", "2026 Marvel Studios film", "Spider-Man: Brand New Day is a 2026 American superhero film.", "Spider Man Brand New Day", 0, false) >= 85);
    FILM_CHECK(web_score("Schindler's List", "1993 film", "Schindler\u2019s List is a 1993 American film.", "Schindlers List", 1993, false) >= 100);
    FILM_CHECK(web_score("Am\u00e9lie", "2001 film", "Am\u00e9lie is a 2001 romantic film.", "Amelie", 2001, false) >= 100);
    FILM_CHECK(web_score("Fast & Furious", "2009 film", "Fast & Furious is a 2009 action film.", "Fast and Furious", 2009, false) >= 100);
    FILM_CHECK(web_score("WALL-E", "", "WALL-E, aynı adlı 2008 filme dayanan bir aksiyon-macera video oyunudur.", "WALL E", 2008, false) < 60);
    FILM_CHECK(web_score("Overkill", "2009 film", "Overkill is a 2009 film.", "Kill", 2009, false) == 0);
    FILM_CHECK(web_score("Kapadokya", "", "Kapadokya, Türkiye'de bir bölgedir.", "Kapadokya", 0, false) == 0);
    return failed;
}

static bool film_test_subtitles(const char *directory) {
    bool failed = false;
    char path[PATH_MAX], other[PATH_MAX], video[PATH_MAX], text[200];
    Subtitles subtitles;
    snprintf(video, sizeof(video), "%s/Film.2024.mkv", directory);
    snprintf(path, sizeof(path), "%s/Film.2024.tr.srt", directory);
    snprintf(other, sizeof(other), "%s/Film.2024.eng.srt", directory);
    /* Windows-1254, carriage returns, markup and two cues at the same time. */
    film_write(path, "\xef\xbb\xbf" "1\r\n00:00:01,000 --> 00:00:03,500\r\n<i>G\xfcnayd\xfdn</i>\r\nikinci\r\n\r\n2\r\n00:00:03,000 --> 00:00:05,000\r\n{\\an8}\xddstanbul\r\n\r\n3\r\n00:01:00,000 --> 00:00:59,000\r\nters\r\n");
    film_write(other, "WEBVTT\n\n00:02.000 --> 00:04.000 align:start\nA &amp; B\n");
    SubtitleFile files[SUBTITLE_FILES];
    FILM_CHECK(subtitles_find(video, files) == 2 && strcmp(files[0].language, "tr") == 0 && strcmp(files[1].language, "en") == 0);
    FILM_CHECK(subtitles_load(path, &subtitles) && subtitles.count == 2);
    subtitles_at(&subtitles, 1.5, text, sizeof(text));
    FILM_CHECK(strstr(text, "Günaydın\nikinci") != NULL);
    subtitles_at(&subtitles, 3.2, text, sizeof(text));
    FILM_CHECK(strstr(text, "ikinci\nİstanbul") != NULL);
    subtitles_at(&subtitles, 6, text, sizeof(text));
    FILM_CHECK(!text[0]);
    subtitles_free(&subtitles);
    FILM_CHECK(subtitles_load(other, &subtitles) && subtitles.count == 1);
    subtitles_at(&subtitles, 2, text, sizeof(text));
    FILM_CHECK(strcmp(text, "A & B") == 0);
    subtitles_free(&subtitles);
    film_write(other, "[Script Info]\n[Events]\nFormat: x\nDialogue: 0,0:00:01.00,0:00:02.50,Default,,0,0,0,,{\\b1}Bir, iki\\Nüç\n");
    FILM_CHECK(subtitles_load(other, &subtitles) && subtitles.count == 1 && strcmp(subtitles.cues[0].text, "Bir, iki\nüç") == 0);
    subtitles_free(&subtitles);
    film_write(other, "not a subtitle");
    FILM_CHECK(!subtitles_load(other, &subtitles) && !subtitles.data);
    unlink(path);
    unlink(other);
    FILM_CHECK(strcmp(language_code("tur"), "tr") == 0 && strcmp(language_code("en-US"), "en") == 0 && !language_code("xx")[0]);
    return failed;
}

/* A Blu-ray packet: a box of 4 by 2 with two colours, and damaged copies of it. */
static bool film_test_pictures(void) {
    static const uint8_t packet[] = {
        0x16, 0, 19, 7, 128, 4, 56, 0x10, 0, 1, 0x80, 0, 0, 1, 0, 5, 0, 0, 3, 32, 3, 232,
        0x14, 0, 12, 0, 0, 1, 235, 128, 128, 255, 2, 16, 128, 128, 128,
        0x15, 0, 21, 0, 5, 0, 0xc0, 0, 0, 14, 0, 4, 0, 2, 0, 0x84, 1, 0, 0, 2, 0, 0x83, 1, 0, 0, 0x80, 0, 0};
    static const uint8_t empty[] = {0x16, 0, 11, 7, 128, 4, 56, 0x10, 0, 2, 0, 0, 0, 0, 0x80, 0, 0};
    PictureStore *store = calloc(1, sizeof(*store));
    PictureSubtitle picture;
    if (!store) return true;
    picture_add(store, "a", 10, packet, sizeof(packet));
    picture_add(store, "b", 11, packet, sizeof(packet));
    picture_add(store, "a", 12, empty, sizeof(empty));
    bool failed = picture_at(store, "a", 9.9) || picture_at(store, "a", 12.1) || !picture_at(store, "b", 12.1) || picture_at(store, "b", 80);
    const PicturePacket *shown = picture_at(store, "a", 11);
    if (!shown || !picture_decode(store, shown, &picture)) failed = true;
    else {
        const SDL_Surface *surface = picture.parts[0].surface;
        const uint32_t *first = surface->pixels, *second = (const uint32_t *)((const uint8_t *)surface->pixels + surface->pitch);
        failed = failed || picture.count != 1 || surface->w != 4 || surface->h != 2 || picture.parts[0].x != 800 || picture.parts[0].y != 1000 ||
            first[0] >> 24 != 255 || (first[3] & 255) < 250 || second[0] != 0x80000000u || (second[3] & 255) < 250;
        picture_free(&picture);
    }
    picture_clear(store);
    uint32_t random = 7;
    for (int i = 0; i < 4000; ++i) {
        uint8_t broken[sizeof(packet)];
        memcpy(broken, packet, sizeof(packet));
        for (int k = 0; k < 3; ++k) {
            random = random * 1664525u + 1013904223u;
            broken[(random >> 8) % sizeof(broken)] = (uint8_t)(random >> 24);
        }
        picture_add(store, "a", i, broken, 1 + (random >> 4) % sizeof(broken));
        shown = picture_at(store, "a", i);
        if (shown) picture_decode(store, shown, &picture), picture_free(&picture);
    }
    picture_clear(store);
    failed = failed || store->bytes != 0;
    free(store);
    if (failed) fprintf(stderr, "Blu-ray subtitle test failed\n");
    return failed;
}

static bool film_test_shares(void) {
    bool failed = false;
    Share share = {0}, loaded[SHARE_LIMIT];
    FILM_CHECK(share_parse("192.168.1.20/Filmler", &share) && strcmp(share.host, "192.168.1.20") == 0 && strcmp(share.folder, "Filmler") == 0);
    FILM_CHECK(share_parse("smb://nas/Video/Yeni/", &share) && strcmp(share.folder, "Video/Yeni") == 0 && strcmp(share.name, "Yeni (nas)") == 0);
    FILM_CHECK(share_parse("\\\\nas\\Video", &share) && strcmp(share.host, "nas") == 0);
    FILM_CHECK(!share_parse("nas", &share) && !share_parse("nas/../x", &share) && !share_parse("a b/c", &share));
    share_parse("nas/Video", &share);
    strcpy(share.password, "a,b c");
    char options[100] = "x";
    share_option(options, sizeof(options), "pass", share.password);
    FILM_CHECK(strcmp(options, "x,pass=a,,b c") == 0);
    FILM_CHECK(shares_save(&share, 1) && shares_load(loaded) == 1 && strcmp(loaded[0].password, "a,b c") == 0 && !loaded[0].user[0]);
    char path[PATH_MAX];
    if (shares_path(path, sizeof(path))) unlink(path);
    return failed;
}

static void film_wait(Shell *shell, int works) {
    for (int i = 0; i < 500; ++i) {
        films_sync(shell);
        if (shell->film.data && shell->film.data->work_count == works && !SDL_AtomicGet(&shell->films.working)) break;
        SDL_Delay(10);
    }
    films_sync(shell);
}

/* Sets of films and genres, with a library that is only in memory. */
static bool film_test_sets(Shell *shell) {
    bool failed = false;
    static const struct { const char *name, *genres; int year; uint64_t set; WorkKind kind; } works[] = {
        {"Part Three", "Aksiyon, Gerilim", 2006, 7, WORK_FILM}, {"Alone", "Korku, Bilim-Kurgu", 2010, 0, WORK_FILM}, {"Part One", "Aksiyon", 1996, 7, WORK_FILM},
        {"Only One", "Korku, Gerilim", 1979, 9, WORK_FILM}, {"Show", "Aksiyon & Bilim Kurgu", 2001, 0, WORK_SERIES}, {"Part Two", "Aksiyon", 2000, 7, WORK_FILM},
        {"Clip", "", 0, 0, WORK_VIDEO}};
    static const char *const long_text = "Uzun bir bölüm açıklaması, tek satıra sığmayacak kadar uzun olmalı ki odak gelince satır genişlesin ve hepsi okunabilsin. "
        "Bunun için iki cümle daha yazıyoruz, böylece en az üç satır tutar. Ekip geri dönmenin bir yolunu ararken yeni bir işaret alır ve yola çıkar.";
    const int count = COUNT_OF(works);
    FilmUi *film = &shell->film;
    Archive *data = calloc(1, sizeof(*data));
    data->works = calloc((size_t)count, sizeof(Work));
    data->files = calloc((size_t)count + 1, sizeof(ArchiveFile));
    for (int i = 0; i < count; ++i) {
        int first = data->file_count;
        for (int e = 0; e < (works[i].kind == WORK_SERIES ? 2 : 1); ++e)
            data->files[data->file_count++] = (ArchiveFile){"/none", "", works[i].kind == WORK_SERIES ? long_text : "", 1000 + (uint64_t)data->file_count, 0, i, works[i].kind == WORK_SERIES, works[i].kind == WORK_SERIES ? e + 1 : 0};
        data->works[i] = (Work){.key = 500 + (uint64_t)i, .name = works[i].name, .other = "", .overview = "", .genres = works[i].genres, .source = "", .poster = "", .backdrop = "",
            .director = "", .cast = "", .set = works[i].set, .set_name = works[i].set ? "Parts" : "", .set_poster = "", .kind = works[i].kind, .year = works[i].year, .first = first, .count = data->file_count - first};
    }
    data->work_count = count;
    film->version = SDL_AtomicGet(&shell->films.version); /* Nothing from the thread of the test before. */
    film->full = data;
    film_show(shell);
    page_open(shell, PAGE_FILMS, 1);
    draw(shell, NULL);
    /* One film of a set stays a film. */
    FILM_CHECK(film->set_count == 1 && film->sets[0].count == 3 && film->grid_count == 5 && film->series == 1 && film->films == 3);
    FILM_CHECK(film->grid[3] == -1 && film_cell_work(film, film->grid[3]) == 2);
    /* Everything, series, films, and the genres by how often they occur. */
    FILM_CHECK(film->filter_count == 7 && strcmp(film->filters[3], "Aksiyon") == 0 && strcmp(film->filters[4], "Bilim-Kurgu") == 0 && strcmp(film->filters[5], "Gerilim") == 0 && strcmp(film->filters[6], "Korku") == 0);
    FILM_CHECK(shell->rows[2].kind == ROW_FILTERS && shell->rows[2].count == 7);
    handle_key(shell, SDLK_DOWN);
    for (int i = 0; i < 3; ++i) handle_key(shell, SDLK_RIGHT);
    draw(shell, NULL);
    FILM_CHECK(shell->row == 2 && film->filter == 3 && film->grid_count == 2 && film->series == 1 && film->films == 1);
    /* Into the set, into a film, and back again. */
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    FILM_CHECK(focused_work(shell) == 2 && kids_wall(shell) < 0);
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    FILM_CHECK(film->set == 7 && !film->open && film->grid_count == 3 && film->grid[0] == 2 && film->grid[1] == 5 && film->grid[2] == 0 && shell->rows[shell->row].kind == ROW_POSTERS);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    FILM_CHECK(film->open && film->work == 5);
    handle_key(shell, SDLK_ESCAPE);
    FILM_CHECK(!film->open && film->set == 7 && shell->columns[shell->row] == 1);
    handle_key(shell, SDLK_ESCAPE);
    draw(shell, NULL);
    FILM_CHECK(shell->page == PAGE_FILMS && !film->set && film->filter == 3 && shell->row == 4 && shell->columns[2] == 3 && focused_work(shell) == 2);
    /* The choice stays with new data, and ends when the page is left. */
    film_show(shell);
    FILM_CHECK(film->filter == 3 && film->grid_count == 2);
    /* The focus makes room for the whole summary of an episode. */
    film_open(shell, 4);
    FILM_CHECK(shell->rows[3].kind == ROW_EPISODE && !film_row_extra(shell, 1));
    shell->row = 3;
    int extra = film_row_extra(shell, 3);
    FILM_CHECK(extra > 20 && film_row_shift(shell, 3, extra, 0) == 0 && film_row_shift(shell, 4, extra, 0) > 0);
    draw(shell, NULL);
    handle_key(shell, SDLK_DOWN);
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    FILM_CHECK(shell->page == PAGE_HOME && !film->filter && film->grid_count == 5);
    /* A set in the file of another program, and a number from the app. */
    WorkInfo info = {0};
    FILM_CHECK(!info_set(&info));
    strcpy(info.set_name, "Parts");
    uint64_t named = info_set(&info);
    info.set = 7;
    FILM_CHECK(named && info_set(&info) != named);
    info.tmdb = 5;
    snprintf(info.language, sizeof(info.language), "%s", language_code_now());
    FILM_CHECK(!info_stale(&info, WORK_FILM, 2));
    info.set = 0;
    FILM_CHECK(info_stale(&info, WORK_FILM, 2) && !info_stale(&info, WORK_FILM, 1) && !info_stale(&info, WORK_SERIES, 2));
    film_free(shell);
    return failed;
}

/* A small library in the media directory of core_test, without the web. */
static bool film_test(Shell *shell, const char *directory) {
    bool failed = film_test_names();
    failed = film_test_text() || failed;
    failed = film_test_subtitles(directory) || failed;
    failed = film_test_pictures() || failed;
    failed = film_test_shares() || failed;

    char root[PATH_MAX - 100], path[PATH_MAX], cache[PATH_MAX], command[PATH_MAX * 2];
    FilmUi *film = &shell->film;
    snprintf(root, sizeof(root), "%s/Arsiv", directory);
    snprintf(cache, sizeof(cache), "%s/.cache", directory);
    mkdir(root, 0755);
    SDL_setenv("FOS_MEDIA_DIR", root, 1);
    SDL_setenv("FOS_CACHE_DIR", cache, 1);
    static const char *const files[] = {"Bir.Film.2020.mkv", "Zor.Film.1999.mkv", "Gezi.mp4", "Dizi.S01E01.mkv", "Dizi.S01E02.mkv", "Dizi.S02E01.mkv"};
    for (int i = 0; i < 6; ++i) {
        snprintf(path, sizeof(path), "%s/%s", root, files[i]);
        film_write(path, files[i]);
    }
    snprintf(path, sizeof(path), "%s/Bir.Film.2020.nfo", root);
    film_write(path, "<movie><title>Özgün Ad</title><plot>Kısa özet.</plot><genre>Dram</genre><rating>7.25</rating><set>\n<name>Bir Dizi Film</name><overview>x</overview></set><actor><name>Y</name></actor></movie>");
    SDL_AtomicSet(&shell->films.web, 0);
    FILM_CHECK(films_start(&shell->films));
    film_wait(shell, 4);
    FILM_CHECK(film->data && film->data->work_count == 4 && film->data->file_count == 6);
    if (!film->data || film->data->work_count != 4) return true;
    FILM_CHECK(film->series == 1 && film->films == 2 && film->grid_count == 4 && film->recent_count == 4);
    const Work *first = &film->data->works[film->grid[1]];
    FILM_CHECK(strcmp(first->name, "Bir Film") == 0 && strcmp(first->overview, "Kısa özet.") == 0 && strcmp(first->genres, "Dram") == 0 && first->looked);
    FILM_CHECK(strcmp(first->set_name, "Bir Dizi Film") == 0 && first->set && !film->set_count);

    /* The home page has nothing but the bar and the tiles, however many films there are. */
    page_open(shell, PAGE_HOME, 1);
    draw(shell, NULL);
    FILM_CHECK(shell->row == HOME_ROW && shell->row_count > HOME_ROW && focused_work(shell) < 0 && !film->back_key);
    for (int i = HOME_ROW; i < shell->row_count; ++i) FILM_CHECK(shell->rows[i].kind == ROW_TILES);

    /* Down the wall: buttons, series, films, other videos. */
    page_open(shell, PAGE_FILMS, 1);
    draw(shell, NULL);
    FILM_CHECK(shell->row_count == 6 && shell->rows[2].kind == ROW_FILTERS && shell->rows[3].kind == ROW_POSTERS && shell->rows[5].kind == ROW_GRID);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    FILM_CHECK(film->open && film->season_count == 2 && shell->rows[1].kind == ROW_ACTIONS && shell->rows[1].count == 3);
    FILM_CHECK(shell->row_count == 5 && shell->rows[3].kind == ROW_EPISODE);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RIGHT);
    FILM_CHECK(film->season == 1 && shell->row_count == 4);
    handle_key(shell, SDLK_DOWN);
    draw(shell, NULL);
    FILM_CHECK(shell->rows[shell->row].kind == ROW_EPISODE);

    /* The next episode follows the last one that was seen, and an open one comes first. */
    int work = film->work, start = film->data->works[work].first;
    FILM_CHECK(film_target(shell, work) == start);
    watched_set(&film->watched, film->data->files[start].key, true);
    FILM_CHECK(film_target(shell, work) == start + 1);
    resume_note(&shell->resume, film->data->files[start + 2].key, 100, 900);
    FILM_CHECK(film_target(shell, work) == start + 2);
    refresh_continued(shell);
    FILM_CHECK(film->continue_count == 1 && shell->rows[1].count == 4);
    shell->playing_key = film->data->files[start].key;
    FILM_CHECK(film_next(shell) == start + 1);
    shell->playing_key = film->data->files[start + 2].key;
    FILM_CHECK(film_next(shell) == -1);
    shell->playing_key = 0;
    WatchedList again = {0};
    watched_load(&again);
    FILM_CHECK(again.count == 1);
    watched_set(&film->watched, film->data->files[start].key, false);
    shell->resume.count = 0;
    handle_key(shell, SDLK_ESCAPE);
    FILM_CHECK(!film->open && shell->row == 3 && shell->page == PAGE_FILMS);

    /* Search by the original name, without marks, and go into the page of the film and back. */
    find_open(shell);
    FILM_CHECK(shell->page == PAGE_SEARCH && shell->row == 1 && !shell->find.film_count);
    find_type(shell, "ozgun");
    draw(shell, NULL);
    FILM_CHECK(shell->find.film_count == 1 && shell->row == 1 && shell->rows[FIND_FIRST].kind == ROW_FOUND && shell->rows[FIND_FIRST].first == SHELF_FILMS);
    handle_key(shell, SDLK_DOWN);
    FILM_CHECK(shell->row == 2);
    for (int i = 0; i < 2; ++i) handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    FILM_CHECK(shell->page == PAGE_FILMS && film->open);
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    FILM_CHECK(shell->page == PAGE_SEARCH && shell->row == FIND_FIRST && strcmp(shell->find.text, "ozgun") == 0);
    draw(shell, NULL);
    find_type(shell, " yok boyle");
    draw(shell, NULL);
    FILM_CHECK(find_nothing(&shell->find) && shell->row == FIND_FIRST - 1);
    handle_key(shell, SDLK_ESCAPE);
    page_open(shell, PAGE_FILMS, 1);
    FILM_CHECK(film->grid_count == 4 && !film->open);

    /* A corrected name turns a home video into a film. */
    uint64_t key = film->data->works[film->grid[3]].key;
    FILM_CHECK(film->data->works[film->grid[3]].kind == WORK_VIDEO);
    film_typed(shell, SET_FILM_NAME, "Yeni Ad 2001", key);
    for (int i = 0; i < 300 && film->films != 3; ++i) {
        films_sync(shell);
        SDL_Delay(10);
    }
    FILM_CHECK(film->films == 3);
    for (int i = 0; i < film->data->work_count; ++i)
        if (film->data->works[i].key == key) FILM_CHECK(strcmp(film->data->works[i].name, "Yeni Ad") == 0 && film->data->works[i].year == 2001);

    /* What was found moves with the film, unless the name was corrected since. */
    {
        Archive *data = film->data;
        int series = film->grid[0], one = film->grid[1], home = film->grid[3];
        char nfo[PATH_MAX], poster[PATH_MAX];
        WorkInfo info = {.year = 2020, .found = true}, back = {0};
        strcpy(info.other, "Dizi & <Ad>");
        strcpy(info.overview, "Bir özet.");
        strcpy(info.source, "Kaynak: Vikipedi");
        strcpy(info.set_name, "Set & Co");
        strcpy(info.set_poster, "https://example.org/s.jpg");
        info.set = 87;
        EpisodeInfo *episode = info_episode(&info, 1, 2);
        strcpy(episode->name, "İkinci");
        snprintf(path, sizeof(path), "%s/Zor.Film.1999.mkv", root);
        for (int i = 0; i < data->work_count; ++i) if (strcmp(data->files[data->works[i].first].path, path) == 0) home = i;
        FILM_CHECK(!kept_paths(data, series, root, nfo, poster)); /* Episodes lie among other films. */
        FILM_CHECK(kept_paths(data, home, root, nfo, poster) && strstr(nfo, "/.Zor.Film.1999.nfo"));
        kept_write(&shell->films, data, home, root, &info);
        local_info(data, home, root, &back);
        FILM_CHECK(back.kept && back.year == 2020 && strcmp(back.other, info.other) == 0 && strcmp(back.overview, info.overview) == 0);
        FILM_CHECK(back.set == 87 && strcmp(back.set_name, "Set & Co") == 0 && strcmp(back.set_poster, info.set_poster) == 0);
        FILM_CHECK(strcmp(back.source, info.source) == 0 && back.episode_count == 1 && strcmp(back.episodes[0].name, "İkinci") == 0);
        info_free(&back);
        data->works[home].named = true;
        data->works[home].year = 1998;
        local_info(data, home, root, &back);
        FILM_CHECK(!back.kept && !back.found);
        info_free(&back);
        /* The viewer's own file is never replaced. */
        local_info(data, one, root, &back);
        FILM_CHECK(back.beside && !back.kept);
        kept_write(&shell->films, data, one, root, &back);
        kept_paths(data, one, root, path, poster);
        FILM_CHECK(access(path, F_OK) != 0);
        info_free(&back);
        info_free(&info);
    }

    /* A removed file closes its page. */
    film_open(shell, film->grid[0]);
    for (int i = 3; i < 6; ++i) {
        snprintf(path, sizeof(path), "%s/%s", root, files[i]);
        unlink(path);
    }
    films_reload(&shell->films);
    film_wait(shell, 3);
    draw(shell, NULL);
    FILM_CHECK(!film->open && film->grid_count == 3 && !film->series);

    /* The panel over a playing video. */
    shell->player.active = true;
    film->panel = true;
    film->choice = -1;
    draw(shell, NULL);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    int size = film->size;
    handle_key(shell, SDLK_RIGHT);
    FILM_CHECK(film->size == size + 1);
    handle_key(shell, SDLK_ESCAPE);
    FILM_CHECK(!film->panel);
    shell->player.active = false;

    films_stop(&shell->films);
    film_free(shell);
    failed = film_test_sets(shell) || failed;
    shell->page = PAGE_HOME;
    shell->row = HOME_ROW;
    layout(shell);
    page_open(shell, PAGE_HOME, 1);
    static const char *const settings[] = {"film_names", "watched", "subtitle_size", "resume"};
    for (int i = 0; i < 4; ++i) {
        snprintf(path, sizeof(path), "%s/%s", directory, settings[i]);
        unlink(path);
    }
    snprintf(command, sizeof(command), "rm -rf '%s' '%s'", root, cache);
    if (system(command) != 0) failed = true;
    SDL_setenv("FOS_MEDIA_DIR", directory, 1);
    return failed;
}

#endif
