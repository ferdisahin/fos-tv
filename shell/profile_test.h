#ifndef FOS_PROFILE_TEST_H
#define FOS_PROFILE_TEST_H

/* Checks for the profiles and the child lock. Included by main.c, after the tests of films and channels. */

#define WHO_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at profile_test.h:%d\n", __LINE__); failed = true; } } while (0)

static void who_test_type(Shell *shell, const char *digits) {
    for (; *digits; ++digits) handle_key(shell, SDLK_0 + (*digits - '0'));
}

#include "quick_test.h"

static bool profile_test(Shell *shell) {
    bool failed = false;
    WhoUi *who = &shell->who;
    FilmUi *film = &shell->film;
    char names[64] = "", path[PATH_MAX], value[64], saved[PATH_MAX] = "", folder[] = "/tmp/fos-who-XXXXXX";
    /* A folder of its own, so that nothing of the other tests is changed. */
    if (SDL_getenv("FOS_SETTINGS_DIR")) SDL_strlcpy(saved, SDL_getenv("FOS_SETTINGS_DIR"), sizeof(saved));
    WHO_CHECK(mkdtemp(folder));
    SDL_setenv("FOS_SETTINGS_DIR", folder, 1);

    names_turn(names, sizeof(names), "radio");
    names_turn(names, sizeof(names), "+5");
    WHO_CHECK(strcmp(names, "radio,+5") == 0 && names_have(names, "+5") && !names_have(names, "radi") && !names_have(names, "+"));
    names_turn(names, sizeof(names), "radio");
    WHO_CHECK(strcmp(names, "+5") == 0);

    WHO_CHECK(settings_personal("resume") && settings_personal("music_recent") && settings_personal("music_lists") && settings_personal("app.radio.favorites") && settings_personal("app.trakt.account") && settings_personal("app.trakt.queue") && !settings_personal("app.queue") && !settings_personal("volume") && !settings_personal("app.radio.key") && !settings_personal("app..favorite"));
    settings_profile = 2;
    WHO_CHECK(settings_place("resume", path, sizeof(path), false) && strstr(path, "/profiles/2/resume"));
    WHO_CHECK(settings_place("volume", path, sizeof(path), false) && !strstr(path, "profiles"));
    WHO_CHECK(settings_save_text("searches", "x") && settings_text("searches", value, sizeof(value)));
    settings_profile = 0;
    WHO_CHECK(!settings_text("searches", value, sizeof(value)));

    /* The list. A new profile finds nothing of the one before. */
    profiles_load(&who->all);
    WHO_CHECK(who->all.count == 1 && !profiles_children(&who->all) && nav_count(shell) == TAB_COUNT);
    WHO_CHECK(profile_add(&who->all, "Ay\u015fe", false) == 1 && profile_add(&who->all, "Can", true) == 2);
    settings_profile = 2;
    WHO_CHECK(!settings_text("searches", value, sizeof(value)));
    settings_profile = 0;
    ProfileList again;
    profiles_load(&again);
    WHO_CHECK(again.count == 3 && strcmp(again.list[1].name, "Ay\u015fe") == 0 && again.list[2].child && again.list[2].id == 2 && !again.list[0].child);
    WHO_CHECK(!profile_remove(&who->all, 0) && profile_remove(&who->all, 1) && who->all.count == 2 && who->all.list[1].id == 2);
    WHO_CHECK(profile_add(&who->all, "Ali", false) == 2 && who->all.list[2].id == 1);
    char letter[8];
    profile_letter("\u015feyma", letter);
    WHO_CHECK(strcmp(letter, "\u015e") == 0);

    /* The PIN */
    WHO_CHECK(!pin_known() && !pin_matches("") && !pin_matches("1234"));
    pin_open(shell, PIN_NEW, 0);
    draw(shell, NULL);
    who_test_type(shell, "2580");
    WHO_CHECK(shell->dialog.kind == DIALOG_PIN && shell->dialog.number == PIN_AGAIN);
    who_test_type(shell, "2581");
    WHO_CHECK(shell->dialog.number == PIN_NEW && !pin_known());
    who_test_type(shell, "2580");
    /* The second time with the arrows: 2, 5, 8, 0. */
    handle_key(shell, SDLK_UP);
    for (int i = 0; i < 4; ++i) {
        handle_key(shell, SDLK_RETURN);
        handle_key(shell, SDLK_DOWN);
    }
    WHO_CHECK(!shell->dialog.kind && pin_known() && pin_matches("2580") && !pin_matches("2581") && !pin_matches("258"));
    settings_text("profile_pin", value, sizeof(value));
    WHO_CHECK(!strstr(value, "2580"));

    /* Three works to choose from: a film, a series with two episodes and another film. */
    Archive *archive = calloc(1, sizeof(*archive));
    if (!archive) return true;
    archive->files = calloc(4, sizeof(*archive->files));
    archive->works = calloc(3, sizeof(*archive->works));
    if (!archive->files || !archive->works) return true;
    archive->file_count = 4;
    archive->work_count = 3;
    for (int i = 0, at = 0; i < 3; ++i) {
        static const char *const titles[] = {"Bir", "Dizi", "Zor"};
        archive->works[i] = (Work){.key = (uint64_t)i + 71, .name = titles[i], .other = "", .overview = "", .genres = "", .source = "", .poster = "", .backdrop = "",
                                   .director = "", .cast = "", .kind = i == 1 ? WORK_SERIES : WORK_FILM, .first = at, .count = 1 + (i == 1)};
        for (int j = 0; j <= (i == 1); ++j, ++at)
            archive->files[at] = (ArchiveFile){.path = "/yok.mkv", .title = titles[i], .overview = "", .key = (uint64_t)at + 171, .work = i, .season = i == 1, .episode = i == 1 ? j + 1 : 0};
    }
    film_free(shell);
    film->full = film->data = archive;
    film->ready = true;
    film_show(shell);

    /* What a child sees: nothing at first, then one film. */
    uint64_t allowed = film->data && film->data->work_count > 1 ? film->data->works[1].key : 0;
    int all = film->data ? film->data->work_count : 0;
    WHO_CHECK(allowed && kids_known(shell));
    memset(&who->films, 0, sizeof(who->films));
    memset(&who->channels, 0, sizeof(who->channels));
    who->places[0] = '\0';
    who_choose(shell, 1);
    WHO_CHECK(profile_child && settings_profile == 2 && film->data->work_count == 0 && film->full->work_count == all && !kids_known(shell));
    for (int page = 0; page < 5; ++page) {
        static const int pages[] = {PAGE_HOME, PAGE_FILMS, PAGE_TV, PAGE_SEARCH, PAGE_MUSIC};
        page_open(shell, pages[page], 1);
        draw(shell, NULL);
    }
    static const int closed[] = {PAGE_SETTINGS, PAGE_FILES, PAGE_APPS, PAGE_MUSIC, PAGE_PHOTOS};
    for (int i = 0; i < COUNT_OF(closed); ++i) {
        page_open(shell, closed[i], 1);
        WHO_CHECK(shell->page == PAGE_HOME);
    }
    handle_key(shell, SDLK_F14);
    handle_key(shell, SDLK_F15);
    WHO_CHECK(shell->page == PAGE_HOME && shell->tv.shown_count == 0 && tv_section_count(shell) == TV_SECTION_LISTS);
    for (int i = 0; i < shell->store.tile_count; ++i) WHO_CHECK(shell->store.tiles[i].page == PAGE_FILMS || shell->store.tiles[i].page == PAGE_TV);
    /* Along the bar: no settings, and the profile last. */
    focus_move(shell, 0, TAB_HOME);
    for (int i = 0; i < 6; ++i) handle_key(shell, SDLK_RIGHT);
    WHO_CHECK(nav_tab(shell, shell->columns[0]) == TAB_PROFILE && shell->page == PAGE_FILMS);
    draw(shell, NULL);
    find_open(shell);
    find_type(shell, "ayar");
    draw(shell, NULL);
    WHO_CHECK(shell->find.place_count == 0);

    /* Out again only with the PIN, and not by trying all of them. */
    page_open(shell, PAGE_HOME, 0);
    who_open(shell, false);
    draw(shell, NULL);
    handle_key(shell, SDLK_LEFT);
    handle_key(shell, SDLK_RETURN);
    WHO_CHECK(shell->dialog.kind == DIALOG_PIN && profile_child);
    for (int i = 0; i < PIN_TRIES; ++i) who_test_type(shell, "0000");
    who_test_type(shell, "2580");
    WHO_CHECK(shell->dialog.kind == DIALOG_PIN && profile_child);
    who->wait_until = 0;
    who_test_type(shell, "2580");
    WHO_CHECK(!shell->dialog.kind && !who->open && !profile_child && settings_profile == 0 && film->data == film->full);

    if (quick_test(shell)) failed = true;

    /* Allow a film on the wall, and look again. */
    kids_turn(shell, true, allowed);
    shell->notice[0] = '\0';
    who_choose(shell, 1);
    WHO_CHECK(film->data->file_count == 2 && film->data->files[1].episode == 2);
    WHO_CHECK(film->data->work_count == 1 && film->data->works[0].key == allowed && film->data->file_count == film->data->works[0].count);
    for (int i = 0; i < film->data->file_count; ++i) WHO_CHECK(film->data->files[i].work == 0);
    page_open(shell, PAGE_FILMS, 1);
    draw(shell, NULL);
    film_open(shell, 0);
    draw(shell, NULL);
    int actions[ACTION_COUNT], count = film_actions(shell, actions);
    for (int i = 0; i < count; ++i) WHO_CHECK(actions[i] != ACTION_NAME && actions[i] != ACTION_KIDS);

    /* Left alone: an adult is asked for the PIN, a child is not. */
    shell->saver = true;
    who_due(shell);
    shell->saver = false;
    WHO_CHECK(!who_due(shell) && !who->open);
    who->must = false;
    who_choose(shell, 0);
    who_test_type(shell, "2580");
    WHO_CHECK(!profile_child);
    shell->saver = true;
    who_due(shell);
    shell->saver = false;
    WHO_CHECK(who_due(shell) && who->open && who->must);
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_HOME);
    WHO_CHECK(who->open);
    handle_key(shell, SDLK_RETURN);
    who_test_type(shell, "2580");
    WHO_CHECK(!who->open && !profile_child);

    /* Leave all as it was. */
    static const char *const files[] = {"profile_list", "profile_pin", "kids_films", "kids_channels", "profile"};
    for (int i = 0; i < PROFILE_LIMIT; ++i) profile_erase(i);
    for (int i = 0; i < COUNT_OF(files); ++i) if (profile_file(path, sizeof(path), files[i])) unlink(path);
    memset(who, 0, sizeof(*who));
    who->all.count = 1;
    if (saved[0]) SDL_setenv("FOS_SETTINGS_DIR", saved, 1);
    else unsetenv("FOS_SETTINGS_DIR");
    snprintf(path, sizeof(path), "rm -rf %s", folder);
    if (strncmp(folder, "/tmp/fos-who-", 13) == 0 && system(path) != 0) failed = true;
    film_free(shell);
    page_open(shell, PAGE_HOME, 1);
    return failed;
}

#endif
