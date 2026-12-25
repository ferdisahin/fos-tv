#ifndef FOS_MUSIC_UI_H
#define FOS_MUSIC_UI_H

/*
 * The music, on the whole screen and with a menu of its own: albums, artists, songs and a search. What plays is
 * in a bar below and goes on behind the other pages of FOS TV, see listen.h. Included by main.c.
 */

#define MUSIC_SIDE 236
#define MUSIC_X 276
#define MUSIC_W 956
#define MUSIC_RIGHT (MUSIC_X + MUSIC_W)
#define MUSIC_COLUMNS 5
#define MUSIC_CARD 172
#define MUSIC_STEP 196
#define MUSIC_CARD_H 226
#define MUSIC_TRACK_H 56
#define MUSIC_BAR 96
#define MUSIC_SETTING_H 84
#define MUSIC_COVER 216

enum { MUSIC_ZONE_SIDE, MUSIC_ZONE_PAGE, MUSIC_ZONE_BAR };
enum { MUSIC_LINE_HEAD, MUSIC_LINE_ACTIONS, MUSIC_LINE_ALBUMS, MUSIC_LINE_ARTISTS, MUSIC_LINE_TRACK, MUSIC_LINE_EMPTY, MUSIC_LINE_SETTING, MUSIC_LINE_LISTS };
enum { MUSIC_SET_WEB, MUSIC_SET_LYRICS, MUSIC_SET_FACES, MUSIC_SET_RECENT, MUSIC_SET_COUNT };
enum { MUSIC_ACTION_PLAY, MUSIC_ACTION_SHUFFLE, MUSIC_ACTION_NAME, MUSIC_ACTION_ADD, MUSIC_ACTION_EDIT, MUSIC_ACTION_COUNT };
enum { MUSIC_BAR_OPEN, MUSIC_BAR_PREVIOUS, MUSIC_BAR_TOGGLE, MUSIC_BAR_NEXT, MUSIC_BAR_COUNT };

static const struct { const char *name; Icon icon; } music_menu[] = {
    {"Ana Sayfa", ICON_HOME}, {"Albümler", ICON_DISC}, {"Sanatçılar", ICON_PERSON}, {"Şarkılar", ICON_NOTE}, {"Listeler", ICON_LIST}, {"Ara", ICON_SEARCH}, {"Ayarlar", ICON_GEAR},
};

static const char *music_album_title(const MusicAlbum *album) {
    return album->title[0] ? album->title : T("Diğer Şarkılar");
}

static const char *music_artist_name(const char *name) {
    return !name[0] ? T("Bilinmeyen Sanatçı") : name[0] == MUSIC_VARIOUS[0] ? T("Çeşitli Sanatçılar") : name;
}

/* The settings are not for children. */
static int music_menu_count(void) {
    return COUNT_OF(music_menu) - (profile_child ? 1 : 0);
}

static MusicPlace *music_place(MusicUi *music) {
    return &music->places[music->depth];
}

static int music_album_find(const MusicData *data, uint64_t key) {
    for (int i = 0; data && i < data->album_count; ++i) if (data->albums[i].key == key) return i;
    return -1;
}

static int music_artist_find(const MusicData *data, const char *name) {
    for (int i = 0; data && i < data->artist_count; ++i) if (strcasecmp(data->artists[i].name, name) == 0) return i;
    return -1;
}

static void music_layout(Shell *shell);
static void music_ask_name(Shell *shell);
static void lyrics_toggle(Shell *shell);

/* The lists of the viewer */

static MusicLists *music_lists(Shell *shell) {
    MusicLists *lists = &shell->music.lists;
    if (lists->loaded) return lists;
    char path[PATH_MAX], empty[] = "";
    struct stat status;
    char *text = NULL;
    if (!shell->self_test && settings_place("music_lists", path, sizeof(path), false) && stat(path, &status) == 0 && status.st_size > 0) {
        text = live_read(path, 1 << 25, NULL);
        lists->locked = !text;
    }
    lists->loaded = true;
    music_lists_parse(lists, text ? text : empty);
    free(text);
    music_lists_match(lists, shell->music.data);
    return lists;
}

static MusicList *music_list_open(Shell *shell) {
    const MusicPlace *place = music_place(&shell->music);
    return place->view == MUSIC_LIST ? music_list_find(music_lists(shell), (int)place->key) : NULL;
}

static const char *music_list_name(const MusicList *list) {
    return list->id ? list->name : T("Beğenilen Şarkılar");
}

/* After every change. Returns false when it could not be saved. */
static bool music_lists_changed(Shell *shell) {
    MusicLists *lists = &shell->music.lists;
    char path[PATH_MAX];
    music_lists_match(lists, shell->music.data);
    if (shell->page == PAGE_MUSIC) music_layout(shell);
    motion_start(shell);
    if (shell->self_test) return true;
    char *text = lists->locked ? NULL : music_lists_text(lists);
    bool saved = text && settings_place("music_lists", path, sizeof(path), true) && settings_write(path, text);
    free(text);
    if (!saved) notice(shell, T("Liste kaydedilemedi."));
    return saved;
}

static bool music_liked(Shell *shell, const char *path) {
    return music_list_at(&music_lists(shell)->list[0], path) >= 0;
}

static void music_like(Shell *shell, const char *path) {
    MusicList *list = &music_lists(shell)->list[0];
    int at = music_list_at(list, path);
    if (at >= 0) music_list_take_out(list, at);
    else if (!music_list_insert(list, path, 0)) {
        notice(shell, T("Liste dolu."));
        return;
    }
    if (music_lists_changed(shell)) notice(shell, at >= 0 ? T("Beğenilenlerden çıkarıldı.") : T("Beğenilenlere eklendi."));
}

/* Remember songs until the viewer has chosen a list. */
static bool music_pick(MusicUi *music, const char *path, const MusicTrack *tracks, int count) {
    size_t size = path ? strlen(path) + 2 : 1, used = 0;
    for (int i = 0; i < count; ++i) size += strlen(tracks[i].path) + 1;
    free(music->picked);
    if (!(music->picked = calloc(1, size))) return false;
    if (path) used = (size_t)snprintf(music->picked, size, "%s\n", path);
    for (int i = 0; i < count; ++i) used += (size_t)snprintf(music->picked + used, size - used, "%s\n", tracks[i].path);
    return true;
}

static void music_picked_add(Shell *shell, MusicList *list) {
    char *next = shell->music.picked, line[160];
    int added = 0;
    bool full = false;
    for (char *path; next && (path = strsep(&next, "\n"));) {
        if (!path[0] || music_list_at(list, path) >= 0) continue;
        if (music_list_insert(list, path, list->count)) ++added;
        else full = true;
    }
    free(shell->music.picked);
    shell->music.picked = NULL;
    snprintf(line, sizeof(line), T("Listeye eklendi: %s"), music_list_name(list));
    if ((!added || music_lists_changed(shell))) notice(shell, full ? T("Liste dolu.") : added ? line : T("Zaten bu listede."));
}

static void music_ask_list_name(Shell *shell, const MusicList *list) {
    Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, list ? SET_MUSIC_LIST_NAME : SET_MUSIC_LIST_NEW, list ? T("Adını Değiştir") : T("Yeni Liste"), T("Listenin adı"));
    dialog->minimum = 1;
    dialog->limit = 32;
    if (list) {
        dialog->subject = (uint64_t)list->id;
        snprintf(dialog->input, sizeof(dialog->input), "%s", list->name);
    }
}

/* Which list the picked songs go to. */
static void music_ask_list(Shell *shell) {
    const MusicLists *lists = music_lists(shell);
    if (lists->count < 2) {
        music_ask_list_name(shell, NULL);
        return;
    }
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_MUSIC_ADD, T("Listeye Ekle"), "");
    for (int i = 1; i < lists->count; ++i) {
        snprintf(dialog->values[dialog->count], sizeof(dialog->values[0]), "%d", lists->list[i].id);
        dialog_option(dialog, lists->list[i].name);
    }
    if (lists->count < MUSIC_LISTS) {
        strcpy(dialog->values[dialog->count], "new");
        dialog_option(dialog, T("Yeni Liste"));
    }
    dialog_option(dialog, T("Vazgeç"));
}

static void music_song_option(Dialog *dialog, const char *value, const char *name) {
    SDL_strlcpy(dialog->values[dialog->count], value, sizeof(dialog->values[0]));
    dialog_option(dialog, name);
}

/* What can be done with a song. `list` is the one it is seen in, or NULL. */
static void music_song_menu(Shell *shell, const char *path, const char *title, const char *artist, const MusicList *list) {
    if (!music_pick(&shell->music, path, NULL, 0)) return;
    bool liked = music_liked(shell, path);
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_MUSIC_SONG, title, artist);
    music_song_option(dialog, "like", liked ? T("Beğenilenlerden Çıkar") : T("Beğen"));
    music_song_option(dialog, "add", T("Listeye Ekle"));
    if (list && list->id) {
        dialog->subject = (uint64_t)list->id;
        const char *first = shell->music.data->tracks[list->tracks[0]].path, *last = shell->music.data->tracks[list->tracks[list->shown - 1]].path;
        if (!music_list_same(first, path)) music_song_option(dialog, "up", T("Yukarı Taşı"));
        if (!music_list_same(last, path)) music_song_option(dialog, "down", T("Aşağı Taşı"));
        music_song_option(dialog, "out", T("Bu Listeden Çıkar"));
    }
    dialog_option(dialog, T("Vazgeç"));
}

/* Change places with the next song that is shown. The focus goes with it. */
static void music_song_move(Shell *shell, MusicList *list, const char *path, int step) {
    const MusicData *data = shell->music.data;
    for (int i = 0; data && i < list->shown; ++i) {
        if (!music_list_same(data->tracks[list->tracks[i]].path, path)) continue;
        if (i + step < 0 || i + step >= list->shown) return;
        int from = music_list_at(list, path), to = music_list_at(list, data->tracks[list->tracks[i + step]].path);
        if (from < 0 || to < 0) return;
        char *kept = list->paths[from];
        list->paths[from] = list->paths[to];
        list->paths[to] = kept;
        music_place(&shell->music)->line += step;
        music_lists_changed(shell);
        return;
    }
}

/* The menu of the song with the focus. */
static bool music_track_menu(Shell *shell) {
    MusicUi *music = &shell->music;
    const MusicLine *line = music->line_count ? &music->lines[music_place(music)->line] : NULL;
    if (!line || line->kind != MUSIC_LINE_TRACK) return false;
    const MusicTrack *track = &music->data->tracks[line->list ? line->list[line->first] : line->first];
    music_song_menu(shell, track->path, track->title, music_artist_name(track->artist), music_list_open(shell));
    return true;
}

static void music_player_key(Shell *shell, int button) {
    const AppEntry *entry = &shell->listen.list.entries[shell->listen.at];
    if (button == LISTEN_FAVORITE) music_like(shell, entry->url);
    else if (button == LISTEN_ADD) {
        if (music_pick(&shell->music, entry->url, NULL, 0)) music_ask_list(shell);
    } else if (button == LISTEN_REPEAT) {
        shell->options.repeat = (shell->options.repeat + 1) % (REPEAT_ONE + 1);
        option_save(shell, "music_repeat", shell->options.repeat);
    } else if (button == LISTEN_LYRICS) lyrics_toggle(shell);
    else music_song_menu(shell, entry->url, entry->title, entry->detail, NULL);
}

/* The buttons above the songs of a page. Returns how many. */
static int music_actions(Shell *shell, int *actions) {
    const MusicPlace *place = music_place(&shell->music);
    const MusicList *list = music_list_open(shell);
    int count = 0;
    if (!list || list->shown) {
        actions[count++] = MUSIC_ACTION_PLAY;
        actions[count++] = MUSIC_ACTION_SHUFFLE;
    }
    if (place->view == MUSIC_ALBUM) {
        actions[count++] = MUSIC_ACTION_ADD;
        actions[count++] = MUSIC_ACTION_NAME;
    }
    if (list && list->id) actions[count++] = MUSIC_ACTION_EDIT;
    return count;
}

static int music_bottom(const Shell *shell) {
    return listening(shell) ? UI_HEIGHT - MUSIC_BAR : UI_HEIGHT;
}

/* The lines of a page */

static void music_line(MusicUi *music, int kind, int first, int count, int *y, int height, const int *list, const char *name) {
    if (music->line_count == music->line_capacity) {
        int capacity = music->line_capacity ? music->line_capacity * 2 : 64;
        MusicLine *grown = realloc(music->lines, sizeof(*grown) * (size_t)capacity);
        if (!grown) return;
        music->lines = grown;
        music->line_capacity = capacity;
    }
    music->lines[music->line_count++] = (MusicLine){kind, first, count, *y, height, list, name};
    *y += height;
}

static void music_cards(MusicUi *music, int kind, int first, int count, int *y, const int *list) {
    for (int at = 0; at < count; at += MUSIC_COLUMNS) {
        music_line(music, kind, first + at, SDL_min(count - at, MUSIC_COLUMNS), y, MUSIC_CARD_H, list, "");
        *y += 14;
    }
}

static void music_search(MusicUi *music) {
    const MusicData *data = music->data;
    char wanted[80], name[256];
    music->found_count = music->hit_count = 0;
    text_fold(music->search, wanted, sizeof(wanted));
    for (int i = 0; data && wanted[0] && i < data->album_count && music->found_count < MUSIC_COLUMNS; ++i) {
        const MusicAlbum *album = &data->albums[data->titles[i]];
        char artist[200];
        text_fold(album->title, name, sizeof(name));
        text_fold(album->artist, artist, sizeof(artist));
        if (strstr(name, wanted) || strstr(artist, wanted)) music->found[music->found_count++] = data->titles[i];
    }
    for (int i = 0; data && wanted[0] && i < data->track_count && music->hit_count < MUSIC_HITS; ++i) {
        const MusicTrack *track = &data->tracks[data->songs[i]];
        text_fold(track->title, name, sizeof(name));
        if (!strstr(name, wanted)) {
            text_fold(track->artist, name, sizeof(name));
            if (!strstr(name, wanted)) continue;
        }
        music->hits[music->hit_count++] = data->songs[i];
    }
}

static bool music_focusable(const MusicLine *line) {
    return line->kind != MUSIC_LINE_HEAD;
}

static void music_layout(Shell *shell) {
    MusicUi *music = &shell->music;
    const MusicData *data = music->data;
    MusicPlace *place = music_place(music);
    int y = 124;
    music->line_count = 0;
    music->album = music->artist = -1;
    if (place->view == MUSIC_ALBUM) music->album = music_album_find(data, place->key);
    if (place->view == MUSIC_ARTIST) music->artist = music_artist_find(data, place->name);
    if ((place->view == MUSIC_ALBUM && music->album < 0) || (place->view == MUSIC_ARTIST && music->artist < 0)) {
        /* It is gone, with its drive. */
        music->depth = 0;
        place = music_place(music);
    }
    if (place->view == MUSIC_LIST && (!music_list_open(shell) || !data || !data->track_count)) {
        music->depth = 0;
        place = music_place(music);
    }
    if (place->view == MUSIC_SEARCH) music_search(music);
    if (place->view == MUSIC_SETTINGS) for (int i = 0; i < MUSIC_SET_COUNT; ++i) {
        music_line(music, MUSIC_LINE_SETTING, i, 1, &y, MUSIC_SETTING_H, NULL, "");
        y += 10;
    } else if (!data || !data->track_count) music_line(music, MUSIC_LINE_EMPTY, 0, 1, &y, 120, NULL, "");
    else switch (place->view) {
        case MUSIC_HOME: {
            music->recent_shown = 0;
            for (int i = 0; i < music->recent_count; ++i) {
                int album = music_album_find(data, music->recent[i]);
                if (album >= 0 && music->recent_shown < MUSIC_COLUMNS) music->recent_albums[music->recent_shown++] = album;
            }
            if (music->recent_shown) {
                music_line(music, MUSIC_LINE_HEAD, 0, 1, &y, 44, NULL, T("Son Çalınanlar"));
                music_cards(music, MUSIC_LINE_ALBUMS, 0, music->recent_shown, &y, music->recent_albums);
                y += 6;
            }
            music_line(music, MUSIC_LINE_HEAD, 0, 1, &y, 44, NULL, T("Son Eklenenler"));
            music_cards(music, MUSIC_LINE_ALBUMS, 0, SDL_min(data->album_count, 3 * MUSIC_COLUMNS), &y, data->latest);
            break;
        }
        case MUSIC_ALBUMS: music_cards(music, MUSIC_LINE_ALBUMS, 0, data->album_count, &y, data->titles); break;
        case MUSIC_ARTISTS: music_cards(music, MUSIC_LINE_ARTISTS, 0, data->artist_count, &y, NULL); break;
        case MUSIC_SONGS:
            music_line(music, MUSIC_LINE_ACTIONS, 0, 2, &y, 44, NULL, "");
            y += 18;
            for (int i = 0; i < data->track_count; ++i) music_line(music, MUSIC_LINE_TRACK, i, 1, &y, MUSIC_TRACK_H, data->songs, "");
            break;
        case MUSIC_LISTS_PAGE: {
            const MusicLists *lists = music_lists(shell);
            music_cards(music, MUSIC_LINE_LISTS, 0, lists->count + (lists->count < MUSIC_LISTS), &y, NULL); /* And one for a new list. */
            break;
        }
        case MUSIC_LIST: {
            const MusicList *list = music_list_open(shell);
            int actions[MUSIC_ACTION_COUNT], count = music_actions(shell, actions);
            y = 228;
            if (count) music_line(music, MUSIC_LINE_ACTIONS, 0, count, &y, 44, NULL, "");
            y = 304;
            for (int i = 0; i < list->shown; ++i) music_line(music, MUSIC_LINE_TRACK, i, 1, &y, MUSIC_TRACK_H, list->tracks, "");
            if (!list->shown) music_line(music, MUSIC_LINE_EMPTY, 0, 1, &y, 120, NULL, "");
            break;
        }
        case MUSIC_SEARCH:
            if (music->found_count) {
                music_line(music, MUSIC_LINE_HEAD, 0, 1, &y, 44, NULL, T("Albümler"));
                music_cards(music, MUSIC_LINE_ALBUMS, 0, music->found_count, &y, music->found);
            }
            if (music->hit_count) music_line(music, MUSIC_LINE_HEAD, 0, 1, &y, 44, NULL, T("Şarkılar"));
            for (int i = 0; i < music->hit_count; ++i) music_line(music, MUSIC_LINE_TRACK, i, 1, &y, MUSIC_TRACK_H, music->hits, "");
            if (!music->line_count) music_line(music, MUSIC_LINE_EMPTY, 0, 1, &y, 120, NULL, "");
            break;
        case MUSIC_ALBUM:
            y = 228;
            music_line(music, MUSIC_LINE_ACTIONS, 0, 4, &y, 44, NULL, "");
            y += 32;
            for (int i = 0; i < data->albums[music->album].count; ++i) music_line(music, MUSIC_LINE_TRACK, data->albums[music->album].first + i, 1, &y, MUSIC_TRACK_H, NULL, "");
            break;
        case MUSIC_ARTIST:
            y = 228;
            music_line(music, MUSIC_LINE_ACTIONS, 0, 2, &y, 44, NULL, "");
            y += 32;
            music_cards(music, MUSIC_LINE_ALBUMS, data->artists[music->artist].first, data->artists[music->artist].count, &y, NULL);
            break;
        default: break;
    }
    if (place->line >= music->line_count) place->line = music->line_count - 1;
    if (place->line < 0) place->line = 0;
    while (place->line + 1 < music->line_count && !music_focusable(&music->lines[place->line])) ++place->line;
    if (music->line_count && place->column >= music->lines[place->line].count) place->column = music->lines[place->line].count - 1;
    if (place->column < 0) place->column = 0;
}

static float music_scroll_target(const Shell *shell) {
    const MusicUi *music = &shell->music;
    const MusicPlace *place = &music->places[music->depth];
    if (shell->page != PAGE_MUSIC || !music->line_count || music->zone == MUSIC_ZONE_SIDE) return 0;
    const MusicLine *line = &music->lines[SDL_min(place->line, music->line_count - 1)], *last = &music->lines[music->line_count - 1];
    int room = music_bottom(shell), end = last->y + last->height + 28 - room;
    /* The line in the middle, but nothing empty above or below. */
    int target = SDL_min(line->y + line->height / 2 - room / 2 - 20, end);
    return (float)SDL_max(target, 0);
}

static void music_moved(Shell *shell) {
    shell->focus_changed = SDL_GetTicks64();
    motion_start(shell);
}

static void music_show(Shell *shell) {
    music_layout(shell);
    shell->music.scroll = (Spring){music_scroll_target(shell), 0};
    shell->page_changed = SDL_GetTicks64();
    music_moved(shell);
}

/* A page of the menu */
static void music_choose(Shell *shell, int item) {
    MusicUi *music = &shell->music;
    music->side = item;
    music->depth = 0;
    music->places[0] = (MusicPlace){.view = item};
    music_show(shell);
}

static void music_enter(Shell *shell, MusicPlace place) {
    MusicUi *music = &shell->music;
    if (music->depth + 1 >= COUNT_OF(music->places)) return;
    music->places[++music->depth] = place;
    music->zone = MUSIC_ZONE_PAGE;
    music_show(shell);
}

static void music_open(Shell *shell) {
    MusicUi *music = &shell->music;
    if (!music->known) {
        char text[MUSIC_RECENT * 20 + 1], *at = text;
        music->known = true;
        if (!shell->self_test && settings_text("music_recent", text, sizeof(text)))
            for (char *end; music->recent_count < MUSIC_RECENT && (music->recent[music->recent_count] = strtoull(at, &end, 16)) && end != at; at = end) ++music->recent_count;
    }
    music->zone = music->data && music->data->track_count ? MUSIC_ZONE_PAGE : MUSIC_ZONE_SIDE;
    music_choose(shell, MUSIC_HOME);
}

static void music_forget(MusicUi *music) {
    music_lists_clear(&music->lists);
    music->known = false;
    music->recent_count = 0;
}

/* Take over a new list. The viewer stays where they are. */
static void music_take(Shell *shell, MusicData *fresh) {
    MusicUi *music = &shell->music;
    bool empty = !music->data || !music->data->track_count;
    music_free(music->data);
    music->data = fresh;
    music->ready = true;
    if (music->lists.loaded) music_lists_match(&music->lists, fresh);
    if (shell->page != PAGE_MUSIC) return;
    music_layout(shell);
    if (empty && fresh->track_count && music->zone == MUSIC_ZONE_SIDE && music->side != MUSIC_SETTINGS) music->zone = MUSIC_ZONE_PAGE;
    motion_start(shell);
}

/* The albums that were found, to choose one. */
static void music_ask_hit(Shell *shell) {
    const MusicHits *hits = &shell->music.offers;
    const MusicAlbum *album = &shell->music.data->albums[shell->music.album];
    char note[160], line[240], artist[64], title[64], count[48];
    if (hits->count) snprintf(note, sizeof(note), T("Buradaki albümde %d şarkı var"), album->count);
    else snprintf(note, sizeof(note), "%s", hits->reached ? T("Başka bir yazımla deneyebilirsin") : hits->busy ? T("Arama sitesi şu anda çok yoğun, biraz sonra yeniden dene") : T("Şu anda internete ulaşılamadı"));
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_MUSIC_HIT, hits->count ? T("Hangi Albüm?") : T("Albüm Bulunamadı"), note);
    dialog->broad = true;
    dialog->subject = hits->key;
    for (int i = 0; i < hits->count; ++i) {
        const MusicHit *hit = &hits->list[i];
        SDL_utf8strlcpy(artist, hit->artist, 32);
        SDL_utf8strlcpy(title, hit->album, 40);
        snprintf(count, sizeof(count), T("%d şarkı"), hit->tracks);
        if (hit->year) snprintf(line, sizeof(line), "%s – %s · %d · %s", artist, title, hit->year, count);
        else snprintf(line, sizeof(line), "%s – %s · %s", artist, title, count);
        snprintf(dialog->values[dialog->count], sizeof(dialog->values[0]), "%d", i);
        dialog_option(dialog, line);
    }
    music_song_option(dialog, "again", T("Yeniden Ara"));
    music_song_option(dialog, "typed", T("Yazdığım Gibi Kaydet"));
    dialog_option(dialog, T("Vazgeç"));
}

static void music_hit_chosen(Shell *shell, const Dialog *done) {
    MusicUi *music = &shell->music;
    const char *value = done->values[done->selected];
    if (!value[0] || music->offers.key != done->subject) return;
    if (strcmp(value, "again") == 0) {
        if (music_place(music)->view == MUSIC_ALBUM && music->album >= 0) music_ask_name(shell);
        return;
    }
    bool typed = strcmp(value, "typed") == 0;
    music->asking = true;
    music_name(&shell->films, done->subject, typed ? MUSIC_WANT_TYPED : MUSIC_WANT_RELEASE, typed ? music->offers.typed : music->offers.list[SDL_clamp(atoi(value), 0, MUSIC_CHOICES - 1)].id);
    notice(shell, T("Ad kaydediliyor…"));
}

static void music_answered(Shell *shell, MusicAnswer answer) {
    static const char *const words[] = {"", "Albüm bulundu, adlar yazıldı.", "Sanatçı ve albüm yazıldı. Bu baskının şarkıları buradakilere uymuyor.", "Yazdığın ad kaydedildi.",
                                        "Şu anda internete ulaşılamadı, biraz sonra yeniden dene.", "Ad kaydedilemedi."};
    MusicUi *music = &shell->music;
    music->asking = false;
    if (answer == MUSIC_ANSWER_CHOOSE) {
        const MusicPlace *place = music_place(music);
        /* Not in the way of something else. The answer waits behind the button. */
        if (shell->page == PAGE_MUSIC && !shell->dialog.kind && place->view == MUSIC_ALBUM && place->key == music->offers.key) music_ask_hit(shell);
        else notice(shell, T("Albüm araması bitti. Sonuçlar için Albümü Bul'a bas."));
        return;
    }
    if (answer != MUSIC_ANSWER_OFFLINE && answer != MUSIC_ANSWER_FAILED) music->offers.key = 0;
    notice(shell, T(words[answer]));
}

static void music_unload(Shell *shell) {
    MusicUi *music = &shell->music;
    music_free(music->data);
    free(music->lines);
    free(music->rows);
    free(music->picked);
    music_lists_clear(&music->lists);
    lyrics_free(music->lyrics);
    if (music->soft) SDL_DestroyTexture(music->soft);
    memset(music, 0, sizeof(*music));
}

/* Playing */

static void music_note(Shell *shell, uint64_t key) {
    MusicUi *music = &shell->music;
    char text[MUSIC_RECENT * 20 + 1] = "";
    int at = 0;
    while (at < music->recent_count && music->recent[at] != key) ++at;
    if (at == music->recent_count) at = music->recent_count < MUSIC_RECENT ? music->recent_count++ : MUSIC_RECENT - 1;
    memmove(music->recent + 1, music->recent, (size_t)at * sizeof(music->recent[0]));
    music->recent[0] = key;
    for (int i = 0; i < music->recent_count; ++i) snprintf(text + strlen(text), sizeof(text) - strlen(text), "%llx ", (unsigned long long)music->recent[i]);
    if (!shell->self_test) settings_save_text("music_recent", text);
}

/* Play tracks in this order, or in any. `list` may be NULL for those from `first` on. */
static bool music_play(Shell *shell, const int *list, int first, int count, int chosen, bool shuffle) {
    const MusicData *data = shell->music.data;
    if (!data || count <= 0) return false;
    AppEntry *entries = calloc((size_t)count, sizeof(*entries));
    if (!entries) return false;
    for (int i = 0; i < count; ++i) {
        const MusicTrack *track = &data->tracks[list ? list[first + i] : first + i];
        const MusicAlbum *album = &data->albums[track->album];
        entries[i] = (AppEntry){.title = track->title, .detail = music_artist_name(track->artist), .picture = album->picture, .path = music_album_title(album), .url = track->path};
    }
    static Uint32 seed;
    if (!seed) seed = (Uint32)time(NULL) | 1;
    for (int i = count - 1; shuffle && i > 0; --i) {
        seed = seed * 1664525u + 1013904223u;
        int other = (int)((seed >> 4) % (Uint32)(i + 1));
        AppEntry kept = entries[i];
        entries[i] = entries[other];
        entries[other] = kept;
    }
    listen_start(shell, "", entries, count, shuffle ? 0 : chosen);
    shell->listen.open = false; /* It plays in the bar. */
    free(entries);
    if (!list) music_note(shell, data->albums[data->tracks[first + chosen].album].key);
    else if (!shuffle) music_note(shell, data->albums[data->tracks[list[first + chosen]].album].key);
    return true;
}

static bool music_playing(const Shell *shell, const char *path) {
    const ListenUi *listen = &shell->listen;
    return listening(shell) && !listen->app[0] && listen->list.count && strcmp(listen->list.entries[listen->at].url, path) == 0;
}

/* Keys */

static void music_ask_search(Shell *shell) {
    Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_MUSIC_SEARCH, T("Müzikte Ara"), T("Şarkı, albüm ya da sanatçı"));
    dialog->minimum = 1;
    dialog->limit = 40;
    snprintf(dialog->input, sizeof(dialog->input), "%s", shell->music.search);
}

static void music_ask_name(Shell *shell) {
    const MusicAlbum *album = &shell->music.data->albums[shell->music.album];
    Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_MUSIC_NAME, T("Albümü Bul"), T("Sanatçının ya da albümün adını yaz, sonra listeden seç"));
    dialog->minimum = 1;
    dialog->limit = 120;
    dialog->subject = album->key;
    if (shell->music.offers.key == album->key) snprintf(dialog->input, sizeof(dialog->input), "%.119s", shell->music.offers.typed);
    else if (album->artist[0] && album->artist[0] != MUSIC_VARIOUS[0]) snprintf(dialog->input, sizeof(dialog->input), "%.55s - %.55s", album->artist, album->title);
}

static void music_words(Shell *shell, int id, const char *value, uint64_t subject) {
    MusicUi *music = &shell->music;
    if (id == SET_MUSIC_SEARCH) {
        SDL_utf8strlcpy(music->search, value, sizeof(music->search));
        music->zone = MUSIC_ZONE_PAGE;
        music_choose(shell, MUSIC_SEARCH);
    } else if (id == SET_MUSIC_LIST_NEW || id == SET_MUSIC_LIST_NAME) {
        MusicLists *lists = music_lists(shell);
        while (*value == ' ') ++value;
        if (!*value) return;
        MusicList *list = id == SET_MUSIC_LIST_NAME ? music_list_find(lists, (int)subject) : music_list_new(lists, value);
        if (!list) {
            if (id == SET_MUSIC_LIST_NEW) notice(shell, T("Başka liste için yer yok."));
            return;
        }
        if (id == SET_MUSIC_LIST_NAME) SDL_utf8strlcpy(list->name, value, sizeof(list->name));
        else if (music->picked) {
            music_picked_add(shell, list);
            return;
        }
        if (music_lists_changed(shell) && id == SET_MUSIC_LIST_NEW && shell->page == PAGE_MUSIC) music_enter(shell, (MusicPlace){.view = MUSIC_LIST, .key = (uint64_t)list->id});
    } else {
        music->asking = true;
        music->offers.key = 0;
        music_name(&shell->films, subject, shell->options.music_web ? MUSIC_WANT_SEARCH : MUSIC_WANT_TYPED, value);
        notice(shell, shell->options.music_web ? T("Albüm aranıyor…") : T("Ad kaydediliyor…"));
    }
}

static void music_set(Shell *shell, int setting) {
    MusicUi *music = &shell->music;
    Options *options = &shell->options;
    switch (setting) {
        case MUSIC_SET_WEB:
            options->music_web = !options->music_web;
            option_save(shell, "music_web", options->music_web);
            if (options->music_web) music->song = 0; /* Ask again for the words of what plays. */
            break;
        case MUSIC_SET_LYRICS:
            options->lyrics = !options->lyrics;
            option_save(shell, "music_lyrics", options->lyrics);
            break;
        case MUSIC_SET_FACES:
            options->faces = !options->faces;
            option_save(shell, "music_faces", options->faces);
            break;
        default:
            if (music->recent_count) dialog_confirm(shell, SET_MUSIC_RECENT, T("Son çalınanlar temizlensin mi?"), T("Müziklerin silinmez."), T("Temizle"));
            return;
    }
    web_apply(shell);
    motion_start(shell);
}

/* The choice from the menu of a song, or for a list. */
static void music_chosen(Shell *shell, const Dialog *done) {
    MusicUi *music = &shell->music;
    MusicLists *lists = music_lists(shell);
    MusicList *list = music_list_find(lists, (int)done->subject);
    const char *value = done->values[done->selected];
    if (done->id == SET_MUSIC_LIST) {
        if (!list || !list->id) return;
        if (done->selected == 0) music_ask_list_name(shell, list);
        else if (done->selected == 1) {
            dialog_confirm(shell, SET_MUSIC_LIST_REMOVE, T("Liste silinsin mi?"), T("Müziklerin silinmez."), T("Sil"));
            shell->dialog.subject = done->subject;
        }
        return;
    }
    if (done->id == SET_MUSIC_LIST_REMOVE) {
        if (done->selected != 1) return;
        music_list_remove(lists, (int)done->subject);
        if (music_lists_changed(shell)) notice(shell, T("Liste silindi."));
        return;
    }
    if (!value[0] || !music->picked) return;
    if (done->id == SET_MUSIC_ADD) {
        if (strcmp(value, "new") == 0) music_ask_list_name(shell, NULL);
        else if ((list = music_list_find(lists, atoi(value)))) music_picked_add(shell, list);
        return;
    }
    if (strcmp(value, "add") == 0) {
        music_ask_list(shell);
        return;
    }
    char path[PATH_MAX];
    SDL_strlcpy(path, music->picked, sizeof(path));
    path[strcspn(path, "\n")] = '\0';
    if (strcmp(value, "like") == 0) music_like(shell, path);
    else if (list && list->id && strcmp(value, "out") == 0) {
        int at = music_list_at(list, path);
        if (at >= 0) music_list_take_out(list, at);
        if (at >= 0 && music_lists_changed(shell)) notice(shell, T("Listeden çıkarıldı."));
    } else if (list && list->id) music_song_move(shell, list, path, strcmp(value, "up") == 0 ? -1 : 1);
}

static void music_accept(Shell *shell, const Dialog *done) {
    if (done->id == SET_MUSIC_HIT) {
        music_hit_chosen(shell, done);
        return;
    }
    if (done->id != SET_MUSIC_RECENT) {
        music_chosen(shell, done);
        return;
    }
    if (done->selected != 1) return;
    shell->music.recent_count = 0;
    if (!shell->self_test && !settings_save_text("music_recent", "")) notice(shell, T("Ayar kaydedilemedi."));
    else notice(shell, T("Son çalınanlar temizlendi."));
    motion_start(shell);
}

static bool music_activate(Shell *shell) {
    MusicUi *music = &shell->music;
    const MusicData *data = music->data;
    const MusicPlace *place = music_place(music);
    if (!music->line_count) return false;
    const MusicLine *line = &music->lines[place->line];
    int at = line->first + place->column, item = line->list ? line->list[at] : at;
    switch (line->kind) {
        case MUSIC_LINE_SETTING: music_set(shell, item); return true;
        case MUSIC_LINE_ALBUMS: music_enter(shell, (MusicPlace){.view = MUSIC_ALBUM, .key = data->albums[item].key}); return true;
        case MUSIC_LINE_ARTISTS: {
            MusicPlace next = {.view = MUSIC_ARTIST};
            SDL_strlcpy(next.name, data->artists[item].name, sizeof(next.name));
            music_enter(shell, next);
            return true;
        }
        case MUSIC_LINE_LISTS: {
            const MusicLists *lists = music_lists(shell);
            if (item < lists->count) music_enter(shell, (MusicPlace){.view = MUSIC_LIST, .key = (uint64_t)lists->list[item].id});
            else {
                free(music->picked);
                music->picked = NULL;
                music_ask_list_name(shell, NULL);
            }
            return true;
        }
        case MUSIC_LINE_ACTIONS: {
            int actions[MUSIC_ACTION_COUNT], action;
            const MusicList *open = music_list_open(shell);
            music_actions(shell, actions);
            action = actions[place->column];
            bool shuffle = action == MUSIC_ACTION_SHUFFLE;
            if (action == MUSIC_ACTION_EDIT) {
                Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_MUSIC_LIST, open->name, "");
                dialog->subject = (uint64_t)open->id;
                dialog_option(dialog, T("Adını Değiştir"));
                dialog_option(dialog, T("Listeyi Sil"));
                dialog_option(dialog, T("Vazgeç"));
                return true;
            }
            if (action == MUSIC_ACTION_ADD) {
                if (music_pick(music, NULL, data->tracks + data->albums[music->album].first, data->albums[music->album].count)) music_ask_list(shell);
                return true;
            }
            if (open) return music_play(shell, open->tracks, 0, open->shown, 0, shuffle);
            if (action == MUSIC_ACTION_NAME) {
                if (music->asking) notice(shell, T("Albüm aranıyor…"));
                else if (music->offers.key == data->albums[music->album].key) music_ask_hit(shell);
                else music_ask_name(shell);
                return true;
            }
            if (place->view == MUSIC_ALBUM) return music_play(shell, NULL, data->albums[music->album].first, data->albums[music->album].count, 0, shuffle);
            if (place->view == MUSIC_ARTIST) return music_play(shell, NULL, data->albums[data->artists[music->artist].first].first, data->artists[music->artist].tracks, 0, shuffle);
            return music_play(shell, data->songs, 0, data->track_count, 0, shuffle);
        }
        case MUSIC_LINE_TRACK:
            if (music_playing(shell, data->tracks[item].path)) {
                listen_open(shell);
                return true;
            }
            if (place->view == MUSIC_ALBUM) return music_play(shell, NULL, data->albums[music->album].first, data->albums[music->album].count, item - data->albums[music->album].first, false);
            return music_play(shell, line->list, 0, place->view == MUSIC_SEARCH ? music->hit_count : place->view == MUSIC_LIST ? music_list_open(shell)->shown : data->track_count, line->first, false);
        case MUSIC_LINE_EMPTY:
            if (place->view != MUSIC_SEARCH) return false;
            music_ask_search(shell);
            return true;
        default: return false;
    }
}

/* Back to the album that was open, which may have another place by now. */
static void music_return(Shell *shell, uint64_t key) {
    MusicUi *music = &shell->music;
    MusicPlace *place = music_place(music);
    const MusicLine *line = music->line_count ? &music->lines[place->line] : NULL;
    if (!line || line->kind != MUSIC_LINE_ALBUMS) return;
    int at = line->first + place->column;
    if (music->data->albums[line->list ? line->list[at] : at].key == key) return;
    for (int i = 0; i < music->line_count; ++i)
        for (int c = 0; music->lines[i].kind == MUSIC_LINE_ALBUMS && c < music->lines[i].count; ++c) {
            at = music->lines[i].first + c;
            if (music->data->albums[music->lines[i].list ? music->lines[i].list[at] : at].key != key) continue;
            place->line = i;
            place->column = c;
            music->scroll = (Spring){music_scroll_target(shell), 0};
            return;
        }
}

/* The next line that can have the focus, or -1. */
static int music_next(const MusicUi *music, int from, int step) {
    for (int i = from + step; i >= 0 && i < music->line_count; i += step) if (music_focusable(&music->lines[i])) return i;
    return -1;
}

static bool music_key(Shell *shell, SDL_Keycode key) {
    MusicUi *music = &shell->music;
    MusicPlace *place = music_place(music);
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        if (music->zone == MUSIC_ZONE_BAR) music->zone = MUSIC_ZONE_PAGE;
        else if (music->depth) {
            uint64_t from = place->view == MUSIC_ALBUM ? place->key : 0;
            --music->depth;
            music->zone = MUSIC_ZONE_PAGE;
            music_show(shell);
            if (from) music_return(shell, from);
            return true;
        } else if (music->zone == MUSIC_ZONE_PAGE) music->zone = MUSIC_ZONE_SIDE;
        else {
            page_open(shell, PAGE_HOME, 1);
            return true;
        }
        music_moved(shell);
        return true;
    }
    if (music->zone == MUSIC_ZONE_BAR && !listening(shell)) music->zone = MUSIC_ZONE_PAGE;
    if (music->zone == MUSIC_ZONE_SIDE) {
        if (key == SDLK_UP && music->side > 0) music_choose(shell, music->side - 1);
        else if (key == SDLK_DOWN && music->side + 1 < music_menu_count()) music_choose(shell, music->side + 1);
        else if (key == SDLK_DOWN && listening(shell)) {
            music->zone = MUSIC_ZONE_BAR;
            music->button = MUSIC_BAR_TOGGLE;
        } else if (is_enter(key) && music->side == MUSIC_SEARCH) music_ask_search(shell);
        else if ((key == SDLK_RIGHT || is_enter(key)) && music->line_count) music->zone = MUSIC_ZONE_PAGE;
        else return false;
        music_moved(shell);
        return true;
    }
    if (music->zone == MUSIC_ZONE_BAR) {
        if (key == SDLK_MENU && listen_music(shell)) {
            music_player_key(shell, LISTEN_BUTTONS);
            return true;
        }
        if (key == SDLK_UP) music->zone = MUSIC_ZONE_PAGE;
        else if (key == SDLK_LEFT && music->button > 0) --music->button;
        else if (key == SDLK_RIGHT && music->button + 1 < MUSIC_BAR_COUNT) ++music->button;
        else if (is_enter(key)) {
            if (music->button == MUSIC_BAR_OPEN) listen_open(shell);
            else if (music->button == MUSIC_BAR_TOGGLE) listen_toggle(shell);
            else listen_step(shell, music->button == MUSIC_BAR_PREVIOUS ? -1 : 1);
        } else return false;
        music_moved(shell);
        return true;
    }
    if (is_enter(key)) return music_activate(shell);
    if (key == SDLK_MENU) return music_track_menu(shell);
    if (!music->line_count) return false;
    if (key == SDLK_LEFT) {
        if (place->column > 0) --place->column;
        else music->zone = MUSIC_ZONE_SIDE;
    } else if (key == SDLK_RIGHT) {
        if (music->lines[place->line].kind == MUSIC_LINE_TRACK) return music_track_menu(shell);
        if (place->column + 1 >= music->lines[place->line].count) return false;
        ++place->column;
    } else if (key == SDLK_UP || key == SDLK_DOWN || key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
        int step = key == SDLK_UP || key == SDLK_PAGEUP ? -1 : 1, next = place->line;
        for (int i = 0; i < (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN ? 6 : 1); ++i) {
            int found = music_next(music, next, step);
            if (found < 0) break;
            next = found;
        }
        if (next == place->line) {
            if (key != SDLK_DOWN || !listening(shell)) return false;
            music->zone = MUSIC_ZONE_BAR;
            music->button = MUSIC_BAR_TOGGLE;
        } else {
            int from = music->lines[place->line].kind, to = music->lines[next].kind;
            if (from != to) place->column = 0;
            place->line = next;
            place->column = SDL_min(place->column, music->lines[next].count - 1);
        }
    } else return false;
    music_moved(shell);
    return true;
}

/* Drawing */

/* A cover, or a note on the colour of the app. */
static void music_cover_at(Shell *shell, const char *picture, float x, float y, int size, int radius, Icon icon, float focus) {
    /* A slot keeps two sizes, so the lists share theirs with the bar. */
    int drawn = SDL_max(size, 64), round = radius * drawn / size;
    float grow = 0.05f * focus;
    PictureSlot *slot = picture[0] ? film_picture(shell, catalog_key(picture, 0), PICTURE_COVER, picture) : NULL;
    SDL_Texture *card = film_texture(shell, slot, drawn, drawn, round, false);
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, size, size, radius, theme.glow, theme.glow, grow, focus);
    if (card) {
        SDL_FRect target = {x - size * grow / 2, y - size * grow / 2, size * (1 + grow), size * (1 + grow)};
        SDL_RenderCopyF(shell->renderer, card, NULL, &target);
    } else {
        art_shape(&shell->art, SPRITE_PANEL, x, y, size, size, radius, (SDL_Color){255, 96, 122, 255}, (SDL_Color){206, 28, 74, 255}, grow, 1);
        art_glyph_icon(&shell->art, icon, x + size / 2.0f, y + size / 2.0f, size * 46 / 100, grow, white, 1);
    }
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, size, size, radius, white, white, grow, focus);
}

/* A photo of the artist, or a cover when there is none. */
static const char *music_artist_picture(Shell *shell, const MusicArtist *artist) {
    if (!artist->photo[0] || !shell->options.faces) return artist->picture;
    const PictureSlot *slot = film_picture(shell, catalog_key(artist->photo, 0), PICTURE_COVER, artist->photo);
    return slot && slot->done && !slot->surface ? artist->picture : artist->photo;
}

/* The cover of its first song that has one. */
static const char *music_list_picture(const MusicData *data, const MusicList *list) {
    for (int i = 0; data && i < list->shown; ++i) {
        const char *picture = data->albums[data->tracks[list->tracks[i]].album].picture;
        if (picture[0]) return picture;
    }
    return "";
}

static void music_card(Shell *shell, const MusicLine *line, int column, float y, float focus) {
    const MusicData *data = shell->music.data;
    int at = line->first + column, item = line->list ? line->list[at] : at;
    float x = MUSIC_X + (float)MUSIC_STEP * column;
    char detail[64];
    const char *name, *under;
    if (line->kind == MUSIC_LINE_LISTS) {
        const MusicLists *lists = music_lists(shell);
        if (item < lists->count) {
            const MusicList *list = &lists->list[item];
            name = music_list_name(list);
            snprintf(detail, sizeof(detail), T("%d şarkı"), list->shown);
            music_cover_at(shell, list->id ? music_list_picture(data, list) : "", x, y, MUSIC_CARD, 12, list->id ? ICON_LIST : ICON_HEART, focus);
        } else {
            name = T("Yeni Liste");
            detail[0] = '\0';
            panel(shell, x, y, MUSIC_CARD, MUSIC_CARD, 12, focus, 0.05f, 0.62f);
            art_icon(&shell->art, ICON_PLUS, x + 62, y + 62, 48, focus > 0.5f ? ink : theme.soft, 1);
        }
        under = detail;
    } else if (line->kind == MUSIC_LINE_ARTISTS) {
        const MusicArtist *artist = &data->artists[item];
        name = music_artist_name(artist->name);
        snprintf(detail, sizeof(detail), T("%d şarkı"), artist->tracks);
        under = detail;
        music_cover_at(shell, music_artist_picture(shell, artist), x, y, MUSIC_CARD, MUSIC_CARD / 2, ICON_PERSON, focus);
    } else {
        const MusicAlbum *album = &data->albums[item];
        name = music_album_title(album);
        under = music_artist_name(album->artist);
        music_cover_at(shell, album->picture, x, y, MUSIC_CARD, 12, ICON_NOTE, focus);
    }
    float anchor = line->kind == MUSIC_LINE_ARTISTS ? 0.5f : 0, place = anchor > 0 ? x + MUSIC_CARD / 2.0f : x + 2;
    text(shell, FONT_BODY, name, place, y + MUSIC_CARD + 21 + 5 * focus, anchor, MUSIC_CARD - 4, focus > 0.5f ? theme.strong : theme.soft, 1);
    text(shell, FONT_SMALL, under, place, y + MUSIC_CARD + 43 + 5 * focus, anchor, MUSIC_CARD - 4, theme.muted, 1);
}

static void music_track(Shell *shell, const MusicLine *line, float y, float focus, bool album) {
    const MusicData *data = shell->music.data;
    const MusicTrack *track = &data->tracks[line->list ? line->list[line->first] : line->first];
    const MusicAlbum *of = &data->albums[track->album];
    bool on = focus > 0.5f, playing = music_playing(shell, track->path);
    SDL_Color color = on ? ink : playing ? theme.amber : theme.strong, quiet = on ? quiet_ink : theme.muted;
    char value[32];
    if (focus > 0.01f) panel(shell, MUSIC_X - 12, y + 1, MUSIC_W + 24, MUSIC_TRACK_H - 2, 14, focus, 0, focus);
    float x = MUSIC_X + 52;
    if (playing) art_icon(&shell->art, shell->listen.player.paused ? ICON_PAUSE : ICON_SPEAKER, MUSIC_X + 6, y + 17, 22, on ? ink : theme.amber, 1);
    if (album) {
        snprintf(value, sizeof(value), "%d", track->number);
        if (!playing) text(shell, FONT_BODY, value, MUSIC_X + 17, y + 28, 0.5f, 0, quiet, 1);
    } else {
        if (!playing) music_cover_at(shell, of->picture, MUSIC_X, y + 8, 40, 5, ICON_NOTE, 0);
        x += 4;
    }
    bool two = !album || strcasecmp(track->artist, of->artist) != 0;
    text(shell, FONT_BODY, track->title, x, y + (two ? 19 : 28), 0, album ? 760 : 460, color, 1);
    if (two) text(shell, FONT_SMALL, music_artist_name(track->artist), x, y + 40, 0, 460, quiet, 1);
    if (!album) text(shell, FONT_SMALL, music_album_title(of), MUSIC_X + 560, y + 28, 0, 256, quiet, 1);
    /* Right opens the menu of the song. */
    float right = MUSIC_RIGHT - 4 - (on ? 26 : 0);
    if (on) art_icon(&shell->art, ICON_CHEVRON, MUSIC_RIGHT - 16, y + 21, 14, quiet, 1);
    const bool *liked = music_lists(shell)->liked;
    if (liked && liked[track - data->tracks]) art_icon(&shell->art, ICON_HEART, right - 82, y + 19, 18, on ? (SDL_Color){206, 28, 74, 255} : (SDL_Color){255, 96, 122, 255}, 1);
    format_time(track->seconds, value, sizeof(value));
    if (track->seconds > 0) text(shell, FONT_SMALL, value, right, y + 28, 1, 0, quiet, 1);
}

static void music_setting(Shell *shell, int setting, float y, float focus) {
    static const Icon icons[] = {ICON_GLOBE, ICON_LYRICS, ICON_PERSON, ICON_CLOCK};
    const Options *options = &shell->options;
    const bool on[] = {options->music_web, options->lyrics, options->faces}, covered = focus > 0.5f;
    const char *titles[] = {T("Müzik Bilgilerini İnternetten Al"), T("Şarkı Sözlerini Göster"), T("Sanatçı Fotoğraflarını Göster"), T("Son Çalınanları Temizle")};
    const char *details[] = {
        T("Sanatçı, albüm ve şarkı adları MusicBrainz, LRCLIB ve Wikidata sitelerinde aranır."), T("Çalan şarkının ekranında. Müziğin yanındaki .lrc dosyaları da okunur."),
        T("Fotoğraflar Wikimedia Commons sitesinden gelir. Kapalıyken albüm kapağı görünür."), shell->music.recent_count ? T("Ana Sayfa'daki liste boşalır, müziklerin silinmez.") : T("Liste boş."),
    };
    SDL_Color color = covered ? ink : theme.strong;
    panel(shell, MUSIC_X, y, MUSIC_W, MUSIC_SETTING_H, 16, focus, 0.008f, covered ? 1 : 0.62f);
    art_icon(&shell->art, icons[setting], MUSIC_X + 26, y + 29, 26, color, 1);
    text(shell, FONT_BODY, titles[setting], MUSIC_X + 76, y + 30, 0, 760, color, 1);
    text(shell, FONT_SMALL, details[setting], MUSIC_X + 76, y + 57, 0, 760, covered ? quiet_ink : theme.muted, 1);
    if (setting < MUSIC_SET_RECENT) draw_toggle(shell, MUSIC_RIGHT - 78, y + 28, on[setting], covered);
    else if (shell->music.recent_count) art_icon(&shell->art, ICON_CHEVRON, MUSIC_RIGHT - 42, y + 34, 16, covered ? quiet_ink : theme.soft, 1);
}

static void draw_music_bar(Shell *shell) {
    MusicUi *music = &shell->music;
    ListenUi *listen = &shell->listen;
    const Player *player = &listen->player;
    const AppEntry *entry = &listen->list.entries[listen->at];
    float y = UI_HEIGHT - MUSIC_BAR;
    bool here = music->zone == MUSIC_ZONE_BAR;
    char song[360];
    listen_song(shell, song, sizeof(song));
    fill(shell->renderer, 0, (int)y, UI_WIDTH, MUSIC_BAR, theme.sheet_bottom);
    fill(shell->renderer, 0, (int)y, UI_WIDTH, 1, theme.track);
    if (here && music->button == MUSIC_BAR_OPEN) panel(shell, 14, y + 8, 440, MUSIC_BAR - 16, 14, 1, 0, 1);
    bool open = here && music->button == MUSIC_BAR_OPEN;
    music_cover_at(shell, listen->app[0] ? "" : entry->picture, 24, y + 16, 64, 8, listen->app[0] ? ICON_RADIO : ICON_NOTE, 0);
    text(shell, FONT_BODY, entry->title, 104, y + 36, 0, 336, open ? ink : theme.strong, 1);
    text(shell, FONT_SMALL, player->failed ? T("Bu dosya çalınamadı.") : song[0] ? song : entry->detail, 104, y + 60, 0, 336, open ? quiet_ink : theme.muted, 1);
    static const Icon icons[] = {ICON_CHEVRON, ICON_PREVIOUS, ICON_PLAY, ICON_NEXT};
    for (int i = MUSIC_BAR_PREVIOUS; i < MUSIC_BAR_COUNT; ++i) {
        bool current = here && music->button == i;
        float x = 480 + 62.0f * (float)(i - 1);
        panel(shell, x, y + 21, 54, 54, 27, current ? 1 : 0, 0.04f, 1);
        art_icon(&shell->art, i == MUSIC_BAR_TOGGLE && !player->paused && !player->failed ? ICON_PAUSE : icons[i], x + 16, y + 37, 22, current ? ink : theme.strong, 1);
    }
    if (listen->app[0]) {
        text(shell, FONT_SMALL, T("CANLI YAYIN"), UI_WIDTH - 32, y + 48, 1, 0, theme.muted, 1);
        return;
    }
    char from[24], to[24];
    format_time(player->position, from, sizeof(from));
    format_time(player->duration, to, sizeof(to));
    text(shell, FONT_SMALL, from, 734, y + 48, 1, 0, theme.muted, 1);
    progress(shell, 750, y + 47, 440, player->duration > 0 ? player->position / player->duration : 0, theme.strong);
    text(shell, FONT_SMALL, to, 1206, y + 48, 0, 0, theme.muted, 1);
}

static void draw_music(Shell *shell) {
    MusicUi *music = &shell->music;
    const MusicData *data = music->data;
    const MusicPlace *place = music_place(music);
    int bottom = music_bottom(shell);
    float top = -music->scroll.value;
    char detail[200], span[40];
    art_quiet(&shell->art, 0, quiet_dim(shell), 1);
    SDL_RenderSetClipRect(shell->renderer, &(SDL_Rect){MUSIC_SIDE, 0, UI_WIDTH - MUSIC_SIDE, bottom});
    if (place->view == MUSIC_ALBUM && music->album >= 0) {
        const MusicAlbum *album = &data->albums[music->album];
        const float x = MUSIC_X + MUSIC_COVER + 32;
        music_cover_at(shell, album->picture, MUSIC_X, 56 + top, MUSIC_COVER, 14, ICON_NOTE, 0);
        const char *title = music_album_title(album);
        text(shell, text_width(shell, FONT_HERO, title) > 700 ? FONT_TITLE : FONT_HERO, title, x - 2, 92 + top, 0, 700, theme.strong, 1);
        text(shell, FONT_HEAD, music_artist_name(album->artist), x, 142 + top, 0, 700, theme.soft, 1);
        format_span(album->seconds, span, sizeof(span));
        if (album->year) snprintf(detail, sizeof(detail), "%d  ·  ", album->year);
        else detail[0] = '\0';
        snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail), T("%d şarkı"), album->count);
        if (album->seconds > 0) snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail), "  ·  %s", span);
        text(shell, FONT_BODY, music->asking ? T("Albüm aranıyor…") : album->unnamed ? T("Şarkı adları bilinmiyor. Albümü Bul ile yazabilirsin.") : detail, x, 178 + top, 0, 700, album->unnamed ? theme.amber : theme.muted, 1);
    } else if (place->view == MUSIC_LIST && music_list_open(shell)) {
        const MusicList *list = music_list_open(shell);
        const float x = MUSIC_X + MUSIC_COVER + 32;
        const char *title = music_list_name(list);
        music_cover_at(shell, list->id ? music_list_picture(data, list) : "", MUSIC_X, 56 + top, MUSIC_COVER, 14, list->id ? ICON_LIST : ICON_HEART, 0);
        text(shell, text_width(shell, FONT_HERO, title) > 700 ? FONT_TITLE : FONT_HERO, title, x - 2, 112 + top, 0, 700, theme.strong, 1);
        snprintf(detail, sizeof(detail), T("%d şarkı"), list->shown);
        format_span(list->seconds, span, sizeof(span));
        if (list->seconds > 0) snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail), "  ·  %s", span);
        text(shell, FONT_BODY, detail, x, 164 + top, 0, 700, theme.muted, 1);
        if (list->count > list->shown) {
            snprintf(detail, sizeof(detail), T("%d şarkının sürücüsü bağlı değil."), list->count - list->shown);
            text(shell, FONT_SMALL, detail, x, 192 + top, 0, 700, theme.amber, 1);
        }
    } else if (place->view == MUSIC_ARTIST && music->artist >= 0) {
        const MusicArtist *artist = &data->artists[music->artist];
        const float x = MUSIC_X + MUSIC_COVER + 32;
        const char *title = music_artist_name(artist->name), *picture = music_artist_picture(shell, artist);
        music_cover_at(shell, picture, MUSIC_X, 56 + top, MUSIC_COVER, MUSIC_COVER / 2, ICON_PERSON, 0);
        text(shell, text_width(shell, FONT_HERO, title) > 700 ? FONT_TITLE : FONT_HERO, title, x - 2, 112 + top, 0, 700, theme.strong, 1);
        snprintf(detail, sizeof(detail), T("%d albüm"), artist->count);
        snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail), "  ·  ");
        snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail), T("%d şarkı"), artist->tracks);
        text(shell, FONT_BODY, detail, x, 164 + top, 0, 700, theme.muted, 1);
        if (picture == artist->photo && picture[0]) {
            snprintf(detail, sizeof(detail), T("Fotoğraf: %s"), "Wikimedia Commons");
            text(shell, FONT_SMALL, detail, x, 192 + top, 0, 700, theme.muted, 1);
        }
    } else {
        const char *title = place->view == MUSIC_HOME ? T("Müzik") :
                            place->view == MUSIC_SEARCH && music->search[0] ? music->search : T(music_menu[SDL_min(place->view, MUSIC_SETTINGS)].name);
        text(shell, FONT_HERO, title, MUSIC_X - 2, 72 + top, 0, 700, theme.strong, 1);
        if (data && data->track_count && place->view < MUSIC_LISTS_PAGE) {
            int count = place->view == MUSIC_ALBUMS ? data->album_count : place->view == MUSIC_ARTISTS ? data->artist_count : data->track_count;
            snprintf(detail, sizeof(detail), place->view == MUSIC_ALBUMS ? T("%d albüm") : place->view == MUSIC_ARTISTS ? T("%d sanatçı") : T("%d şarkı"), count);
            text(shell, FONT_BODY, detail, MUSIC_RIGHT, 78 + top, 1, 0, theme.muted, 1);
        }
    }
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < music->line_count; ++i) {
            const MusicLine *line = &music->lines[i];
            float y = (float)line->y + top;
            bool current = music->zone == MUSIC_ZONE_PAGE && i == place->line;
            if (current != (pass == 1) || y > bottom + 20 || y + line->height < -20) continue;
            if (line->kind == MUSIC_LINE_HEAD) text(shell, FONT_LABEL, line->name, MUSIC_X, y + 14, 0, 0, theme.strong, 1);
            else if (line->kind == MUSIC_LINE_SETTING) music_setting(shell, line->first, y, current ? shell->focus_ease : 0);
            else if (line->kind == MUSIC_LINE_TRACK) music_track(shell, line, y, current ? shell->focus_ease : 0, place->view == MUSIC_ALBUM);
            else if (line->kind == MUSIC_LINE_ACTIONS) {
                float x = place->view >= MUSIC_ALBUM ? MUSIC_X + MUSIC_COVER + 32 : MUSIC_X;
                static const Icon icons[] = {ICON_PLAY, ICON_SHUFFLE, ICON_SEARCH, ICON_PLUS, ICON_LIST};
                const char *names[] = {T("Çal"), T("Karışık Çal"), T("Albümü Bul"), T("Listeye Ekle"), T("Düzenle")};
                int actions[MUSIC_ACTION_COUNT];
                music_actions(shell, actions);
                for (int c = 0; c < line->count; ++c) {
                    x += button(shell, icons[actions[c]], names[actions[c]], x, y, current && c == place->column ? shell->focus_ease : 0, 1) + 14;
                }
            } else if (line->kind == MUSIC_LINE_EMPTY) {
                float focus = current ? shell->focus_ease : 0;
                bool search = place->view == MUSIC_SEARCH && data && data->track_count;
                const MusicList *open = music_list_open(shell);
                SDL_Color color = focus > 0.5f ? ink : theme.strong;
                panel(shell, MUSIC_X, y, MUSIC_W, 120, 18, focus, 0.008f, 1);
                art_icon(&shell->art, search ? ICON_SEARCH : open ? open->id ? ICON_LIST : ICON_HEART : ICON_NOTE, MUSIC_X + 32, y + 40, 40, color, 1);
                text(shell, FONT_HEAD, search ? music->search[0] ? T("Sonuç bulunamadı") : T("Müziklerinde ara") : open ? open->count ? T("Şarkılar şu anda burada değil") : T("Henüz şarkı yok") : music->ready ? T("Henüz müzik yok") : T("Medya taranıyor"), MUSIC_X + 100, y + 47, 0, 0, color, 1);
                text(shell, FONT_SMALL, search ? T("Aramak için Tamam tuşuna bas.") : open ? open->count ? T("Sürücüyü takınca yeniden görünürler.") : T("Bir şarkının üstündeyken sağ tuşa basınca ekleyebilirsin.") : T("USB bellekteki, ağ klasörlerindeki ve CD'den kopyaladığın müzikler burada görünür."), MUSIC_X + 100, y + 75, 0, MUSIC_W - 130, focus > 0.5f ? quiet_ink : theme.muted, 1);
            } else for (int order = 0; order <= line->count; ++order) {
                /* The one with the focus lies above its neighbours. */
                int c = order < line->count ? order : place->column;
                if ((order < line->count) == (current && c == place->column) || (order == line->count && !current)) continue;
                music_card(shell, line, c, y, current && c == place->column ? shell->focus_ease : 0);
            }
        }
    SDL_RenderSetClipRect(shell->renderer, NULL);
    if (shell->page_ease < 1) art_quiet_part(&shell->art, (SDL_Rect){MUSIC_SIDE, 0, UI_WIDTH - MUSIC_SIDE, bottom}, quiet_dim(shell), 1 - shell->page_ease);
    /* The menu */
    fill(shell->renderer, 0, 0, MUSIC_SIDE, bottom, theme_light ? (SDL_Color){255, 255, 255, 110} : (SDL_Color){0, 0, 0, 90});
    art_shape(&shell->art, SPRITE_PANEL, 28, 40, 44, 44, 12, (SDL_Color){255, 96, 122, 255}, (SDL_Color){242, 40, 80, 255}, 0, 1);
    art_glyph_icon(&shell->art, ICON_NOTE, 50, 62, 28, 0, white, 1);
    text(shell, FONT_CLOCK, T("Müzik"), 86, 62, 0, 140, theme.strong, 1);
    for (int i = 0; i < music_menu_count(); ++i) {
        float y = 124 + 56.0f * (float)i;
        bool chosen = i == music->side, on = chosen && music->zone == MUSIC_ZONE_SIDE;
        if (on) panel(shell, 16, y, MUSIC_SIDE - 32, 48, 14, 1, 0, 1);
        else if (chosen) art_shape(&shell->art, SPRITE_PANEL, 16, y, MUSIC_SIDE - 32, 48, 14, theme.chosen, theme.chosen, 0, 1);
        art_icon(&shell->art, music_menu[i].icon, 32, y + 13, 22, on ? ink : chosen ? theme.strong : theme.soft, 1);
        text(shell, FONT_BODY, T(music_menu[i].name), 68, y + 24, 0, 144, on ? ink : chosen ? theme.strong : theme.soft, 1);
    }
    if (listening(shell)) draw_music_bar(shell);
}

/* The words of what plays */

#define LYRICS_X 600
#define LYRICS_W 600
#define LYRICS_MIDDLE 320
#define LYRICS_STEP 38

static bool lyrics_shown(const Shell *shell) {
    const MusicUi *music = &shell->music;
    return shell->options.lyrics && music->lyrics && music->lyrics->state == LYRICS_READY && music->lyrics->song == music->song && music->row_count;
}

static double lyrics_moment(const Shell *shell) {
    const Player *player = &shell->listen.player;
    return player->position + (player->paused || !player->last_query ? 0 : SDL_min((double)(SDL_GetTicks64() - player->last_query) / 1000, 0.6));
}

/* The sung line in the middle. Words without times move along with the song. */
static float lyrics_scroll_target(const Shell *shell) {
    const MusicUi *music = &shell->music;
    const Player *player = &shell->listen.player;
    if (!music->lyrics || !music->row_count) return 0;
    if (!music->lyrics->timed) {
        float last = music->rows[music->row_count - 1].y;
        return player->duration > 0 ? last * (float)SDL_clamp(player->position / player->duration, 0, 1) : 0;
    }
    int from = -1, to = -1;
    for (int i = 0; i < music->row_count; ++i) if (music->rows[i].line == SDL_max(music->sung, 0)) {
        if (from < 0) from = i;
        to = i;
    }
    return from < 0 ? music->words_scroll.value : (music->rows[from].y + music->rows[to].y) / 2;
}

/* Break the lines for the screen. */
static void lyrics_rows(Shell *shell) {
    MusicUi *music = &shell->music;
    const Lyrics *lyrics = music->lyrics;
    int room = 0;
    float y = 0;
    free(music->rows);
    music->rows = NULL;
    music->row_count = 0;
    for (int i = 0; i < lyrics->count; ++i) room += 1 + (int)strlen(lyrics->lines[i].text) / 2;
    if (!room || !(music->rows = calloc((size_t)room, sizeof(*music->rows)))) return;
    for (int i = 0; i < lyrics->count; ++i) {
        const char *value = lyrics->lines[i].text;
        do {
            const char *end = line_end(shell, FONT_LABEL, value, LYRICS_W);
            if (end == value && *value) ++end;
            music->rows[music->row_count++] = (LyricsRow){i, (int)(end - value), value, y};
            y += *value || !lyrics->timed ? LYRICS_STEP : LYRICS_STEP / 2;
            value = end;
            while (*value == ' ') ++value;
        } while (*value && music->row_count < room);
        if (lyrics->timed) y += 14;
    }
}

static void lyrics_arrived(Shell *shell, Lyrics *lyrics) {
    MusicUi *music = &shell->music;
    if (lyrics->song != music->song) {
        lyrics_free(lyrics); /* Another track plays by now. */
        return;
    }
    lyrics_free(music->lyrics);
    music->lyrics = lyrics;
    music->song_retry = lyrics->state == LYRICS_OFFLINE ? SDL_GetTicks64() + 60000 : 0;
    music->row_count = 0;
    if (lyrics->state == LYRICS_READY) lyrics_rows(shell);
    music->sung = lyrics->timed ? lyrics_at(lyrics, lyrics_moment(shell)) : -1;
    music->words_scroll = (Spring){lyrics_scroll_target(shell), 0};
    if (shell->listen.open) shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

/* Ask for the words of the song on the screen and follow them. Returns true when the line changed. */
static bool lyrics_tick(Shell *shell) {
    MusicUi *music = &shell->music;
    ListenUi *listen = &shell->listen;
    if (!listen->open || !shell->options.lyrics || !listen_music(shell)) return false;
    const AppEntry *entry = &listen->list.entries[listen->at];
    uint64_t key = catalog_key(entry->url, 0);
    if (music->song != key || (music->song_retry && SDL_GetTicks64() >= music->song_retry)) {
        LyricsSong song = {.key = key, .seconds = listen->player.duration};
        /* The names from the list, without what only stands for a missing one. */
        for (int i = 0; music->data && i < music->data->track_count; ++i) {
            const MusicTrack *track = &music->data->tracks[i];
            if (strcmp(track->path, entry->url) != 0) continue;
            if (track->seconds > 0) song.seconds = track->seconds;
            if (track->artist[0] != MUSIC_VARIOUS[0] && !music_placeholder(track->title)) {
                SDL_utf8strlcpy(song.artist, track->artist, sizeof(song.artist));
                SDL_utf8strlcpy(song.title, track->title, sizeof(song.title));
            }
            break;
        }
        SDL_strlcpy(song.path, entry->url, sizeof(song.path));
        bool fresh = music->song != key;
        music->song = key;
        music->song_retry = 0;
        if (fresh) {
            lyrics_free(music->lyrics);
            music->lyrics = NULL;
            music->row_count = 0;
        }
        lyrics_want(&shell->films, &song);
        return true;
    }
    if (!lyrics_shown(shell)) return false;
    if (!music->lyrics->timed) {
        if (listen->player.ticked) motion_start(shell);
        return false;
    }
    int sung = lyrics_at(music->lyrics, lyrics_moment(shell) + 0.15);
    if (sung == music->sung) return false;
    music->sung = sung;
    motion_start(shell);
    return true;
}

static void lyrics_toggle(Shell *shell) {
    shell->options.lyrics = !shell->options.lyrics;
    option_save(shell, "music_lyrics", shell->options.lyrics);
    shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

static void draw_lyrics(Shell *shell) {
    const MusicUi *music = &shell->music;
    char line[256];
    for (int i = 0; i < music->row_count; ++i) {
        const LyricsRow *row = &music->rows[i];
        float y = LYRICS_MIDDLE + row->y - music->words_scroll.value, edge = fminf(y - 40, 640 - y) / 90;
        if (edge <= 0 || !row->length) continue;
        bool sung = music->lyrics->timed && row->line == music->sung;
        snprintf(line, sizeof(line), "%.*s", row->length, row->text);
        text(shell, FONT_LABEL, line, LYRICS_X, y, 0, 0, theme.strong, fminf(edge, 1) * (sung ? 1 : music->lyrics->timed ? 0.42f : 0.86f));
    }
    if (music->lyrics->own) return;
    snprintf(line, sizeof(line), T("Sözler: %s"), "LRCLIB");
    text(shell, FONT_SMALL, line, UI_WIDTH - 40, 688, 1, 0, theme.soft, 0.8f);
}

/* What plays, on the whole screen: the cover, and its colours behind everything. */
static void draw_music_player(Shell *shell) {
    MusicUi *music = &shell->music;
    ListenUi *listen = &shell->listen;
    Player *player = &listen->player;
    const AppEntry *entry = &listen->list.entries[listen->at];
    const float x = 560;
    uint64_t key = entry->picture[0] ? catalog_key(entry->picture, 0) : 0;
    PictureSlot *slot = key ? film_picture(shell, key, PICTURE_COVER, entry->picture) : NULL;
    if (music->soft && music->soft_key != key) {
        SDL_DestroyTexture(music->soft);
        music->soft = NULL;
    }
    if (!music->soft && slot && slot->surface) {
        music->soft = photo_soft(shell, slot->surface);
        music->soft_key = key;
    }
    art_quiet(&shell->art, 0, quiet_dim(shell), 1);
    if (music->soft) {
        SDL_SetTextureColorMod(music->soft, 96, 96, 96);
        SDL_RenderCopyF(shell->renderer, music->soft, NULL, &(SDL_FRect){-40, -60, UI_WIDTH + 80, UI_HEIGHT + 120});
    }
    bool words = lyrics_shown(shell);
    const Lyrics *lyrics = music->lyrics;
    const char *title = entry->title;
    char from[24], to[24], place[48];
    /* With the words, everything else moves to the left. */
    const float left = words ? 104 : x, bar = words ? 540 : 372, below = words ? 604 : 446;
    const int width = words ? 400 : 616;
    if (words) {
        music_cover_at(shell, entry->picture, 104, 56, 340, 18, ICON_NOTE, 0);
        text(shell, FONT_LABEL, title, left, 436, 0, width, theme.strong, 1);
        text(shell, FONT_BODY, entry->detail, left, 472, 0, width, theme.summary, 1);
        text(shell, FONT_SMALL, entry->path, left, 502, 0, width, theme.soft, 1);
        draw_lyrics(shell);
    } else {
        music_cover_at(shell, entry->picture, 104, 160, 400, 20, ICON_NOTE, 0);
        text(shell, text_width(shell, FONT_HERO, title) > 640 ? FONT_TITLE : FONT_HERO, title, x - 2, 214, 0, 640, theme.strong, 1);
        text(shell, FONT_CLOCK, entry->detail, x, 268, 0, 640, theme.summary, 1);
        text(shell, FONT_BODY, entry->path, x, 306, 0, 640, theme.soft, 1);
    }
    format_time(player->position, from, sizeof(from));
    format_time(player->duration, to, sizeof(to));
    progress(shell, left, bar, width, player->duration > 0 ? player->position / player->duration : 0, theme.strong);
    text(shell, FONT_SMALL, from, left, bar + 26, 0, 0, theme.soft, 1);
    text(shell, FONT_SMALL, player->failed ? T("Bu dosya çalınamadı.") : to, left + (float)width, bar + 26, 1, 0, theme.soft, 1);
    const Icon icons[] = {ICON_PREVIOUS, player->paused || player->failed ? ICON_PLAY : ICON_PAUSE, ICON_NEXT, ICON_HEART, ICON_PLUS, shell->options.repeat == REPEAT_ONE ? ICON_REPEAT_ONE : ICON_REPEAT, ICON_LYRICS};
    const bool liked = music_liked(shell, entry->url);
    const char *names[] = {
        T("Önceki"), player->paused || player->failed ? T("Çal") : T("Duraklat"), T("Sonraki"), liked ? T("Beğenilenlerden Çıkar") : T("Beğen"), T("Listeye Ekle"),
        shell->options.repeat == REPEAT_ONE ? T("Bu Şarkı Tekrarlanıyor") : shell->options.repeat == REPEAT_ALL ? T("Hepsi Tekrarlanıyor") : T("Tekrarlama Kapalı"),
        shell->options.lyrics ? T("Sözleri Gizle") : T("Şarkı Sözlerini Göster"),
    };
    const int size = words ? 52 : 68, step = words ? 58 : 91, inside = words ? 24 : 28;
    for (int i = 0; i < COUNT_OF(icons); ++i) {
        bool current = i == listen->button, on = i == LISTEN_LYRICS ? shell->options.lyrics : i == LISTEN_REPEAT ? shell->options.repeat != REPEAT_OFF : i == LISTEN_FAVORITE && liked;
        float at = left + (float)(step * i);
        panel(shell, at, below, size, size, size / 2, current ? 1 : 0, 0.04f, 1);
        art_icon(&shell->art, icons[i], at + (float)(size - inside) / 2, below + (float)(size - inside) / 2, inside, on ? current ? (SDL_Color){196, 104, 24, 255} : theme.amber : current ? ink : theme.strong, 1);
    }
    /* The name of the button below it, but not further out than the row. */
    const int chosen = SDL_clamp(listen->button, 0, COUNT_OF(names) - 1);
    const float half = text_width(shell, FONT_SMALL, names[chosen]) / 2, middle = left + (float)(step * chosen) + (float)size / 2;
    text(shell, FONT_SMALL, names[chosen], SDL_clamp(middle, left + half, SDL_max(left + (float)width - half, left + half)), below + (float)size + 22, 0.5f, 0, theme.summary, 1);
    if (words) return;
    snprintf(place, sizeof(place), "%d / %d", listen->at + 1, listen->list.count);
    text(shell, FONT_SMALL, place, x + 616, 580, 1, 0, theme.soft, 1);
    int following = listen->at + 1 < listen->list.count ? listen->at + 1 : shell->options.repeat == REPEAT_ALL ? 0 : -1;
    if (shell->options.repeat == REPEAT_ONE) following = listen->at;
    if (following >= 0) {
        char line[400];
        snprintf(line, sizeof(line), "%s: %s", T("Sıradaki"), listen->list.entries[following].title);
        text(shell, FONT_SMALL, line, x, 580, 0, 520, theme.soft, 1);
    }
    if (shell->options.lyrics && (shell->options.music_web || !lyrics || lyrics->state == LYRICS_WORDLESS)) {
        const char *state = !lyrics ? T("Sözler aranıyor…") : lyrics->state == LYRICS_WORDLESS ? T("Bu şarkı sözsüz.") :
                            lyrics->state == LYRICS_OFFLINE ? T("Şarkı sözlerine şu anda ulaşılamıyor.") : T("Bu şarkının sözleri bulunamadı.");
        text(shell, FONT_SMALL, state, x, 608, 0, 616, theme.soft, 1);
    }
    text(shell, FONT_SMALL, T("Geri tuşuna basınca menüde çalmaya devam eder."), UI_WIDTH / 2.0f, 676, 0.5f, 0, theme.soft, 1);
}

#endif
