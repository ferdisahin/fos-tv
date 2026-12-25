#ifndef FOS_MUSIC_TEST_H
#define FOS_MUSIC_TEST_H

/* Checks for the music. Included by main.c. */

#define MUSIC_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at music_test.h:%d\n", __LINE__); failed = true; } } while (0)

/* Two albums of one artist, and a CD that nobody knows. */
static MusicData *music_test_data(void) {
    static Gallery files;
    static MusicTags tags[7];
    static Music music;
    static const struct { const char *path, *title, *artist, *album; double seconds; int number; } items[] = {
        {"/m/A/2.flac", "Zeytin", "Ada", "Kıyı", 180, 2}, {"/m/A/1.flac", "İnci", "Ada", "Kıyı", 200, 1},
        {"/m/B/1.flac", "Çakıl", "Ada", "Açık", 100, 1}, {"/m/Benefit/01 Parça 1.flac", "Parça 1", "", "", 204, 1},
        {"/m/Benefit/02 Parça 2.flac", "Parça 2", "", "", 243 + 1 / 75.0, 2}, {"/m/Benefit/03 Parça 3.flac", "Parça 3", "", "", 233, 3},
        {"/m/Benefit/10 Parça 10.flac", "Parça 10", "", "", 209, 4},
    };
    memset(&files, 0, sizeof(files));
    memset(tags, 0, sizeof(tags));
    memset(&music, 0, sizeof(music));
    char root[PATH_MAX], path[PATH_MAX];
    library_root(root, sizeof(root));
    for (int i = 0; i < COUNT_OF(items); ++i) {
        snprintf(path, sizeof(path), "%.3000s%s", root, items[i].path);
        gallery_add(&files, path, 1000 + i, catalog_key(path, 0));
    }
    for (int i = 0; i < files.count; ++i)
        for (int k = 0; k < COUNT_OF(items); ++k)
            if (strstr(files.photos[i].path, items[k].path))
                tags[i] = (MusicTags){.key = music_tag_key(&files.photos[i]), .seconds = items[k].seconds, .number = items[k].number, .title = (char *)items[k].title,
                                      .artist = (char *)items[k].artist, .album = (char *)items[k].album, .band = ""};
    qsort(tags, COUNT_OF(tags), sizeof(*tags), music_tag_compare);
    music.tags = tags;
    music.tag_count = music.tag_capacity = COUNT_OF(tags);
    MusicData *data = music_build(&music, &files);
    gallery_free(&files);
    return data;
}

static bool music_test(Shell *shell) {
    bool failed = false;
    MUSIC_CHECK(music_words_compare("Parça 9", "Parça 10") < 0 && music_words_compare("Çakıl", "Deniz") < 0 && music_words_compare("", "Z") > 0 && music_words_compare("a1b", "a01c") < 0);
    MUSIC_CHECK(music_placeholder("Parça 12") && music_placeholder("Track 03") && music_placeholder("07") && !music_placeholder("Parçalı Bulutlu") && !music_placeholder("99 Luftballons"));

    MusicData *data = music_test_data();
    MUSIC_CHECK(data && data->track_count == 7 && data->album_count == 3 && data->artist_count == 2);
    if (!data || data->track_count != 7 || data->album_count != 3) return true;
    const MusicAlbum *coast = NULL, *disc = NULL;
    for (int i = 0; i < 3; ++i) {
        if (strcmp(data->albums[i].title, "Kıyı") == 0) coast = &data->albums[i];
        if (strcmp(data->albums[i].title, "Benefit") == 0) disc = &data->albums[i];
    }
    MUSIC_CHECK(coast && coast->count == 2 && !coast->unnamed && strcmp(data->tracks[coast->first].title, "İnci") == 0);
    MUSIC_CHECK(disc && disc->count == 4 && disc->unnamed && !disc->artist[0]);
    MUSIC_CHECK(strcmp(data->tracks[data->songs[6]].title, "Zeytin") == 0 && strcmp(data->tracks[data->songs[5]].title, "Parça 10") == 0);

    /* What is asked for a CD, and what is taken from the answer. */
    char contents[1200];
    MUSIC_CHECK(disc && music_contents(data, disc, contents, sizeof(contents)) && strcmp(contents, "1+4+66826+150+15450+33676+51151") == 0);
    static const char release[] = "{\"id\":\"11111111-2222-3333-4444-555555555555\",\"title\":\"Ad\",\"date\":\"1999-02\",\"artist-credit\":[{\"name\":\"Grup\"}],"
        "\"cover-art-archive\":{\"front\":true},\"media\":[{\"tracks\":[{\"title\":\"Bir\",\"length\":%d},{\"title\":\"İki\",\"length\":243500},{\"title\":\"Üç\",\"length\":233100},{\"title\":\"Dört\",\"length\":209000}]}]}";
    char answer[800];
    double seconds[MUSIC_NAMED];
    MusicNames *names = calloc(1, sizeof(*names));
    music_seconds(data, disc, seconds);
    snprintf(answer, sizeof(answer), release, 214000);
    MUSIC_CHECK(names && music_release(answer, seconds, 4, -1, names) < 0 && !names->count);
    snprintf(answer, sizeof(answer), release, 204200);
    MUSIC_CHECK(names && music_release(answer, seconds, 4, -1, names) >= 0 && names->count == 4 && names->year == 1999);
    MUSIC_CHECK(names && strcmp(names->artist, "Grup") == 0 && strcmp(names->tracks[3].title, "Dört") == 0 && strstr(names->cover, "/release/11111111-"));
    /* The viewer chose a release that is longer, and one with another number of tracks. */
    snprintf(answer, sizeof(answer), release, 214000);
    if (names) music_chosen_release(answer, seconds, 4, names);
    MUSIC_CHECK(names && names->count == 4 && strcmp(names->tracks[0].title, "Bir") == 0);
    if (names) music_chosen_release(answer, seconds, 3, names);
    MUSIC_CHECK(names && names->state == MUSIC_FOUND && !names->count && strcmp(names->artist, "Grup") == 0 && strcmp(names->album, "Ad") == 0);
    free(names);
    char query[1200];
    MUSIC_CHECK(music_query("Ada - Kıyı (OR)", 4, false, query, sizeof(query)) && strcmp(query, "+(artist:ada OR release:ada) +(artist:kıyı OR release:kıyı) +(artist:or OR release:or) tracksmedium:4") == 0);
    MUSIC_CHECK(music_query("ada benefit", 4, true, query, sizeof(query)) && strcmp(query, "(artist:ada OR release:ada) (artist:benefit~ OR release:benefit~) tracksmedium:4") == 0 && !music_query(" -()", 4, false, query, sizeof(query)));
    static const char releases[] = "{\"releases\":[{\"id\":\"a\",\"title\":\"Tek\",\"artist-credit\":[{\"name\":\"Ada\"}],\"media\":[{\"track-count\":2}]},"
        "{\"id\":\"b\",\"title\":\"Uzun\",\"date\":\"2004\",\"artist-credit\":[{\"name\":\"Ada\"}],\"media\":[{\"track-count\":9},{\"track-count\":4}]},"
        "{\"id\":\"c\",\"title\":\"uzun\",\"date\":\"1999-01\",\"artist-credit\":[{\"name\":\"Ada\"}],\"media\":[{\"track-count\":4}]}]}";
    MusicHits hits = {.reached = true, .typed = "ada uzun"};
    music_hits_take(releases, 4, &hits);
    MUSIC_CHECK(hits.count == 2 && strcmp(hits.list[0].id, "b") == 0 && hits.list[0].tracks == 4 && hits.list[0].year == 1999 && strcmp(hits.list[1].id, "a") == 0 && hits.list[1].tracks == 2);

    /* The words of a song: with times, in any order and more than once, or without. */
    Lyrics words = {0};
    MUSIC_CHECK(lyrics_parse(&words, "\xef\xbb\xbf[ar:Ada]\n[offset:+500]\n[00:20.50]\u0130kinci\r\n[00:10.5][01:00.00] Nakarat\n[00:30.00]\n") && words.timed && words.count == 4);
    MUSIC_CHECK(words.count == 4 && strcmp(words.lines[0].text, "Nakarat") == 0 && words.lines[0].at == 10 && strcmp(words.lines[1].text, "\u0130kinci") == 0 && !words.lines[2].text[0] && words.lines[3].at == 59.5);
    MUSIC_CHECK(lyrics_at(&words, 9.9) == -1 && lyrics_at(&words, 10) == 0 && lyrics_at(&words, 25) == 1 && lyrics_at(&words, 500) == 3);
    free(words.text);
    free(words.lines);
    words = (Lyrics){0};
    MUSIC_CHECK(lyrics_parse(&words, "\n\nBir\n\n\n\u0130ki\n\n") && !words.timed && words.count == 3);
    free(words.text);
    free(words.lines);
    words = (Lyrics){0};
    MUSIC_CHECK(!lyrics_parse(&words, "[00:10.00]\n[00:20.00]\n"));
    free(words.text);
    free(words.lines);
    static const char found[] = "{\"trackName\":\"\u0130nci\",\"artistName\":\"Ada\",\"duration\":201.0,\"instrumental\":false,\"plainLyrics\":\"Bir\\n\u0130ki\",\"syncedLyrics\":\"[00:01.00] Bir\"}";
    LyricsSong song = {.seconds = 200, .artist = "Ada", .title = "\u0130nci (Remastered 2011)"};
    MUSIC_CHECK(lyrics_score(found, &song) == 1);
    char *taken = lyrics_take(found, &song);
    MUSIC_CHECK(taken && strcmp(taken, "ready\n[00:01.00] Bir") == 0);
    free(taken);
    song.seconds = 210; /* The times would be off, the words are still right. */
    taken = lyrics_take(found, &song);
    MUSIC_CHECK(lyrics_score(found, &song) > 100 && taken && strcmp(taken, "ready\nBir\n\u0130ki") == 0);
    free(taken);
    strcpy(song.artist, "Deniz");
    MUSIC_CHECK(lyrics_score(found, &song) < 0);
    lyrics_title(song.title, answer, sizeof(answer));
    MUSIC_CHECK(strcmp(answer, "\u0130nci") == 0);
    MUSIC_CHECK(music_called("{\"name\":\"SEZEN Aksu\"}", "Sezen Aksu") && !music_called("{\"name\":\"Sezen\"}", "Sezen Aksu"));

    /* The app: its menu on the left, an album and back to the same place. */
    MusicUi *music = &shell->music;
    MusicData *kept = music->data;
    music->data = NULL;
    page_open(shell, PAGE_MUSIC, 1);
    MUSIC_CHECK(music->zone == MUSIC_ZONE_SIDE);
    music_take(shell, data);
    MUSIC_CHECK(music->zone == MUSIC_ZONE_PAGE && music->lines[music_place(music)->line].kind == MUSIC_LINE_ALBUMS);
    handle_key(shell, SDLK_RIGHT);
    uint64_t opened = data->albums[data->latest[1]].key;
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(music_place(music)->view == MUSIC_ALBUM && music->album >= 0 && data->albums[music->album].key == opened);
    MUSIC_CHECK(music->lines[music_place(music)->line].kind == MUSIC_LINE_ACTIONS);
    /* A list that comes in the meantime changes nothing for the viewer. */
    data = music_test_data();
    music_take(shell, data);
    MUSIC_CHECK(music_place(music)->view == MUSIC_ALBUM && data->albums[music->album].key == opened);
    /* What was found for it is a list. Leaving it changes nothing, and it can be opened again. */
    music->offers = hits;
    music->offers.key = opened;
    music->asking = true;
    music_answered(shell, MUSIC_ANSWER_CHOOSE);
    MUSIC_CHECK(!music->asking && shell->dialog.id == SET_MUSIC_HIT && shell->dialog.count == 5 && strcmp(shell->dialog.values[1], "1") == 0);
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    MUSIC_CHECK(!shell->dialog.kind && music->offers.key == opened && !music->asking);
    music_ask_hit(shell);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(shell->dialog.id == SET_MUSIC_NAME && strcmp(shell->dialog.input, "ada uzun") == 0);
    dialog_close(shell);
    music->offers.key = 0;
    handle_key(shell, SDLK_ESCAPE);
    MUSIC_CHECK(music->depth == 0 && music_place(music)->column == 1);
    handle_key(shell, SDLK_LEFT);
    handle_key(shell, SDLK_LEFT);
    MUSIC_CHECK(music->zone == MUSIC_ZONE_SIDE);
    for (int i = 0; i < 3; ++i) handle_key(shell, SDLK_DOWN);
    MUSIC_CHECK(music->side == MUSIC_SONGS && music->line_count == 1 + 7);
    music_words(shell, SET_MUSIC_SEARCH, "ada", 0);
    MUSIC_CHECK(music->side == MUSIC_SEARCH && music->found_count == 2 && music->hit_count == 3);
    music_words(shell, SET_MUSIC_SEARCH, "yok böyle", 0);
    MUSIC_CHECK(music->line_count == 1 && music->lines[0].kind == MUSIC_LINE_EMPTY);
    /* Liked songs and lists, which outlive a drive that is gone or has another name. */
    MusicLists *lists = music_lists(shell);
    MUSIC_CHECK(music_list_same("/m/USB/sda1/a.mp3", "/m/USB/sdb1/a.mp3") && !music_list_same("/m/USB/sda1/a.mp3", "/m/USB/sda1/b.mp3") && !music_list_same("/m/a.mp3", "/m/b.mp3"));
    music_choose(shell, MUSIC_SONGS);
    music->zone = MUSIC_ZONE_PAGE;
    handle_key(shell, SDLK_DOWN);
    const char *song_path = data->tracks[data->songs[0]].path;
    handle_key(shell, SDLK_RIGHT);
    MUSIC_CHECK(shell->dialog.id == SET_MUSIC_SONG && shell->dialog.count == 3);
    draw(shell, NULL);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(!shell->dialog.kind && music_liked(shell, song_path) && lists->list[0].shown == 1 && lists->liked[data->songs[0]]);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(shell->dialog.id == SET_MUSIC_LIST_NEW);
    dialog_close(shell);
    music_words(shell, SET_MUSIC_LIST_NEW, "Yol", 0);
    MUSIC_CHECK(lists->count == 2 && lists->list[1].count == 1 && strcmp(lists->list[1].name, "Yol") == 0);
    music_pick(music, NULL, data->tracks, data->track_count);
    music_picked_add(shell, &lists->list[1]);
    MUSIC_CHECK(lists->list[1].count == 7 && lists->list[1].shown == 7);
    music_choose(shell, MUSIC_LISTS_PAGE);
    MUSIC_CHECK(music->line_count == 1 && music->lines[0].count == 3);
    draw(shell, NULL);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(music_place(music)->view == MUSIC_LIST && music->line_count == 8 && music->lines[0].count == 3);
    draw(shell, NULL);
    /* The first song goes down, then out. */
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RIGHT);
    MUSIC_CHECK(shell->dialog.count == 5 && strcmp(shell->dialog.values[2], "down") == 0);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(music_place(music)->line == 2 && music_list_same(lists->list[1].paths[1], song_path));
    handle_key(shell, SDLK_RIGHT);
    MUSIC_CHECK(shell->dialog.count == 6);
    for (int i = 0; i < 4; ++i) handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(lists->list[1].count == 6 && music_list_at(&lists->list[1], song_path) < 0 && music_liked(shell, song_path));
    /* What is written is read again. */
    MusicLists *again = calloc(1, sizeof(*again));
    char *written = music_lists_text(lists), *second = NULL;
    if (again && written) {
        char *copy = strdup(written);
        music_lists_parse(again, copy);
        free(copy);
        second = music_lists_text(again);
        MUSIC_CHECK(again->count == 2 && second && strcmp(written, second) == 0);
        music_lists_match(again, NULL);
        MUSIC_CHECK(again->list[1].shown == 0 && again->list[1].count == 6);
        music_lists_clear(again);
    }
    free(again);
    free(written);
    free(second);
    /* Away with it, from its own page. */
    for (int i = 0; i < 8; ++i) handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(shell->dialog.id == SET_MUSIC_LIST);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(shell->dialog.id == SET_MUSIC_LIST_REMOVE);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(lists->count == 1 && music->depth == 0 && music_place(music)->view == MUSIC_LISTS_PAGE);
    music_lists_clear(lists);
    /* Its own settings, which children do not see. */
    Options options = shell->options;
    music_choose(shell, MUSIC_SEARCH);
    music->zone = MUSIC_ZONE_SIDE;
    profile_child = true;
    handle_key(shell, SDLK_DOWN);
    MUSIC_CHECK(music->side == MUSIC_SEARCH);
    profile_child = false;
    handle_key(shell, SDLK_DOWN);
    MUSIC_CHECK(music->side == MUSIC_SETTINGS && music->line_count == MUSIC_SET_COUNT);
    handle_key(shell, SDLK_RIGHT);
    int web = shell->options.web;
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(shell->options.music_web == !options.music_web && SDL_AtomicGet(&shell->films.music_web) == shell->options.music_web && shell->options.web == web);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(shell->options.faces == !options.faces && shell->options.lyrics == options.lyrics);
    handle_key(shell, SDLK_DOWN);
    int recent = music->recent_count;
    music->recent_count = 0;
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(!shell->dialog.kind);
    music->recent[0] = 1;
    music->recent_count = 1;
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(shell->dialog.id == SET_MUSIC_RECENT);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(!shell->dialog.kind && music->recent_count == 0);
    music->recent_count = recent;
    draw(shell, NULL);
    shell->options = options;
    web_apply(shell);
    /* The drive is pulled out while an album is open. */
    music_choose(shell, MUSIC_ALBUMS);
    handle_key(shell, SDLK_RETURN);
    MUSIC_CHECK(music->depth == 1);
    music_take(shell, calloc(1, sizeof(MusicData)));
    MUSIC_CHECK(music->depth == 0 && music->line_count == 1);
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    MUSIC_CHECK(shell->page == PAGE_HOME);
    music_free(music->data);
    music->data = kept;
    music->search[0] = '\0';
    return failed;
}

#endif
