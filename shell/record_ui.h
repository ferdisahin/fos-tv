#ifndef FOS_RECORD_UI_H
#define FOS_RECORD_UI_H

/*
 * Pausing, going back and recording on live TV. Many broadcasters keep the last hours on
 * their own server, then nothing has to be stored here. For the others a copy starts with
 * the pause. Included by live_ui.h.
 */

#define TV_LATE 8          /* Seconds behind that still count as live. */
#define TV_SHORT_PAUSE 6   /* The player can go on after this without help. */
#define TV_FAR 7200        /* A server that keeps this much needs no copy for a pause. */
#define RECORD_LONGEST (8 * 3600)

enum { TV_BUTTON_HOLD, TV_BUTTON_RECORD, TV_BUTTON_LIVE, TV_BUTTONS };

static double tv_clock(void) {
    return (double)SDL_GetTicks64() / 1000;
}

/* How far the picture is behind the broadcast. */
static double tv_behind(const Shell *shell) {
    const LiveUi *tv = &shell->tv;
    if (!tv->started || (!tv->steady && !tv->shifted && tv->seek_to < 0)) return 0;
    double behind = tv_clock() - tv->base - (tv->seek_to >= 0 ? tv->seek_to : shell->player.position);
    return behind > 0 ? behind : 0;
}

static bool tv_late(const Shell *shell) {
    return shell->tv.held || shell->tv.shifted || tv_behind(shell) > TV_LATE;
}

/* The seconds that the server keeps. */
static double tv_window(Shell *shell) {
    double from, to;
    return player_window(&shell->player, &from, &to) ? to - from : 0;
}

static bool tv_recording(Shell *shell, uint64_t key) {
    return record_active(&shell->tv.record) && shell->tv.record.channel == key;
}

/* Forget the pause and its copy. */
static void tv_shift_end(Shell *shell) {
    LiveUi *tv = &shell->tv;
    tv->held = tv->shifted = false;
    tv->seek_to = -1;
    tv->copy = NULL;
    tv->button = TV_BUTTON_HOLD;
    if (!tv->shift.thread) return;
    record_end(&tv->shift);
    record_remove(tv->shift.folder);
}

static void tv_live(Shell *shell) {
    tv_switch(shell, shell->tv.selected, 0);
}

static bool tv_copy_begin(Shell *shell, Recorder *recorder, const char *name, bool keep, double back, int64_t until) {
    LiveUi *tv = &shell->tv;
    const Channel *channel = &tv->list->channels[tv->channel];
    char root[PATH_MAX - 64];
    if (!record_directory(root, sizeof(root))) return false;
    snprintf(recorder->folder, sizeof(recorder->folder), "%s/%s", root, name);
    record_remove(recorder->folder);
    snprintf(recorder->url, sizeof(recorder->url), "%s", channel->url);
    snprintf(recorder->agent, sizeof(recorder->agent), "%s", channel->agent[0] ? channel->agent : LIVE_AGENT);
    int width = UI_WIDTH, height = UI_HEIGHT;
    SDL_GetRendererOutputSize(shell->renderer, &width, &height);
    recorder->height = height > 1080 ? 1080 : height;
    recorder->channel = channel->key;
    recorder->keep = keep;
    recorder->back = back;
    recorder->until = until;
    recorder->news = &shell->live.version;
    return record_begin(recorder);
}

/* Play the copy from the place where the viewer paused. */
static bool tv_shift_play(Shell *shell) {
    LiveUi *tv = &shell->tv;
    char uri[PATH_MAX];
    if (!tv->copy || !record_address(tv->copy->folder, uri, sizeof(uri))) return false;
    SDL_LockMutex(tv->copy->mutex);
    double mark = tv->copy == &tv->shift ? tv->copy->first : tv->mark, target = tv->copy->target;
    SDL_UnlockMutex(tv->copy->mutex);
    double behind = tv_behind(shell), paused = tv_clock() - tv->held_at;
    /* What can be reached ends three files before the newest one. The copy may have seen one more: rather repeat than miss a part. */
    double place = mark - 4 * target - tv->lag + shell->player.position - tv->held_position;
    if (place < 0) place = 0;
    char name[256];
    snprintf(name, sizeof(name), "%s", tv->list->channels[tv->channel].name);
    int width = UI_WIDTH, height = UI_HEIGHT;
    SDL_GetRendererOutputSize(shell->renderer, &width, &height);
    player_stream_bitrate = 0;
    bool silent = playback_silent(shell);
    player_start(&shell->player, uri, name, silent, width, height, direct_video_fd(shell), drm_connector_id());
    shell->player.active = true;
    player_set_volume(&shell->player, shell->volume, true); /* Silent until it is at its place. */
    tv->shifted = true;
    tv->started = true;
    tv->steady = false;
    tv->seek_to = place;
    tv->base = tv_clock() - place - behind;
    tv->frames = 0;
    tv->position = 0;
    tv->changed_at = tv->playing_since = SDL_GetTicks64();
    fprintf(stderr, "FOS_SHIFT place=%.1f behind=%.1f paused=%.1f\n", place, behind, paused);
    return true;
}

/* Pause, or go on. */
static bool tv_hold(Shell *shell, bool on) {
    LiveUi *tv = &shell->tv;
    if (on == tv->held || !tv->started || !tv->steady || shell->player.failed || shell->player.finished) return false;
    double behind = tv_behind(shell), window = tv->shifted ? 0 : tv_window(shell);
    if (on) {
        if (!player_toggle(&shell->player)) return false;
        tv->held = true;
        tv->held_at = tv_clock();
        tv->held_position = shell->player.position;
        double from, to;
        tv->lag = !tv->shifted && player_window(&shell->player, &from, &to) ? to - tv->held_position : behind;
        if (tv->lag < 0) tv->lag = 0;
        if (tv->shifted || window >= behind + TV_FAR) return true;
        tv_shift_end(shell);
        tv->held = true;
        if (tv_recording(shell, tv->list->channels[tv->channel].key) && record_state(&tv->record) == RECORD_RUNNING) {
            tv->copy = &tv->record;
            SDL_LockMutex(tv->record.mutex);
            tv->mark = tv->record.seconds;
            SDL_UnlockMutex(tv->record.mutex);
        } else if (tv_copy_begin(shell, &tv->shift, ".shift", false, tv->lag, 0)) tv->copy = &tv->shift;
        return true;
    }
    double paused = tv_clock() - tv->held_at;
    if (tv->shifted || paused < TV_SHORT_PAUSE || window > behind + 60) {
        if (!player_toggle(&shell->player)) {
            tv_live(shell);
            return true;
        }
        if (!tv->shifted) tv_shift_end(shell);
        tv->held = false;
        tv->changed_at = SDL_GetTicks64();
        return true;
    }
    RecordState state = tv->copy ? record_state(tv->copy) : RECORD_FAILED;
    if (state != RECORD_OPENING && state != RECORD_FAILED && tv_shift_play(shell)) { /* A finished recording is idle. */
        tv->held = false;
        return true;
    }
    tv_live(shell);
    notice(shell, T("Bu kanal bekletilemiyor, canlı yayından devam ediliyor."));
    return true;
}

/* Open the channel, at the broadcast. */
static void tv_open(Shell *shell) {
    LiveUi *tv = &shell->tv;
    const Channel *channel = &tv->list->channels[tv->channel];
    int width = UI_WIDTH, height = UI_HEIGHT;
    SDL_GetRendererOutputSize(shell->renderer, &width, &height);
    player_stream_bitrate = tv->bitrate;
    snprintf(player_stream_agent, sizeof(player_stream_agent), "%s", channel->agent[0] ? channel->agent : LIVE_AGENT);
    bool silent = playback_silent(shell);
    player_start(&shell->player, channel->url, channel->name, silent, width, height, direct_video_fd(shell), drm_connector_id());
    shell->player.active = true;
    player_set_volume(&shell->player, shell->volume, shell->muted);
    tv->started = true;
    tv->steady = tv->past = false;
    tv->changed_at = tv->playing_since = SDL_GetTicks64();
    tv->frames = 0;
    tv->position = 0;
}

/*
 * Go back, or on towards the broadcast. What the server keeps is opened anew for that: a channel begins in a small size and
 * gets a second decoder for the large one, and to empty the two of them at once stops the decoder of the Pi for good.
 */
static bool tv_skip(Shell *shell, int seconds) {
    LiveUi *tv = &shell->tv;
    Player *player = &shell->player;
    if (!tv->started || player->failed || player->finished) return false;
    if (tv->seek_to >= 0) { /* More of the same key, before the last one is done. */
        if (seconds > 0 && tv_behind(shell) - seconds < TV_LATE) tv_live(shell);
        else tv->seek_to = tv->seek_to + seconds < 2 ? 2 : tv->seek_to + seconds;
        return true;
    }
    if (!tv->steady) return false;
    double behind = tv_behind(shell), from = 0, to = 0;
    if (seconds > 0 && !tv_late(shell)) return false;
    if (seconds > 0 && behind - seconds < TV_LATE) {
        tv_live(shell);
        return true;
    }
    if (tv->shifted) {
        SDL_LockMutex(tv->copy->mutex);
        to = tv->copy->seconds - 3 * tv->copy->target;
        SDL_UnlockMutex(tv->copy->mutex);
    }
    double low = 0;
    bool known = player_window(player, &low, tv->shifted ? &from : &to);
    if (!known || (!tv->shifted && to - low < 60)) {
        notice(shell, T("Bu kanalda yalnızca durdurduğun andan sonrası geri sarılabilir."));
        return true;
    }
    double place = player->position + seconds, before = player->position;
    if (place < low + 2) place = low + 2;
    if (place > to && seconds > 0) {
        tv_live(shell);
        return true;
    }
    if (!tv->shifted) {
        tv_open(shell);
        tv->past = true;
        tv->held = false;
        player_set_volume(player, shell->volume, true); /* Silent until it is at its place. */
        tv->seek_to = place - low; /* What the server keeps begins at 0 again. */
        tv->base = tv_clock() - tv->seek_to - behind + (place - before);
        return true;
    }
    if (!player_seek_to(player, place)) return false;
    tv->changed_at = SDL_GetTicks64();
    return true;
}

/* Called for every pass while a channel plays from its place in the past. */
static bool tv_shift_tick(Shell *shell) {
    LiveUi *tv = &shell->tv;
    Player *player = &shell->player;
    if (tv->shifted && tv->copy) {
        SDL_LockMutex(tv->copy->mutex);
        tv->copy->watched = tv->seek_to >= 0 ? tv->seek_to : player->position;
        SDL_UnlockMutex(tv->copy->mutex);
    }
    if (tv->seek_to < 0 || player->failed || !(player->frames > 0 || player->position > 0.3)) return false;
    double place = tv->seek_to;
    tv->seek_to = -1;
    player_seek_to(player, place);
    player_set_volume(player, shell->volume, shell->muted);
    tv->frames = player->frames;
    tv->position = place;
    tv->changed_at = SDL_GetTicks64();
    return true;
}

/* Recordings */

static void tv_recordings_load(Shell *shell) {
    LiveUi *tv = &shell->tv;
    if (!tv->recordings) tv->recordings = calloc(RECORDINGS, sizeof(*tv->recordings));
    if (tv->recordings) tv->recording_count = record_list(tv->recordings, RECORDINGS, record_active(&tv->record) ? tv->record.folder : NULL);
}

static void tv_recordings_again(Shell *shell) {
    LiveUi *tv = &shell->tv;
    if (tv->section != TV_SECTION_RECORDINGS || tv->playing) return;
    int selected = tv->selected;
    tv_recordings_load(shell);
    tv_filter(shell, 0);
    tv_select(shell, selected);
    if (!tv->shown_count) tv->side = false;
    shell->list_y = (Spring){list_target(shell), 0};
}

static void tv_record_stop(Shell *shell) {
    LiveUi *tv = &shell->tv;
    if (!tv->record.thread) return;
    bool playing = tv->copy == &tv->record;
    record_end(&tv->record);
    if (tv->record.state == RECORD_FAILED) {
        record_remove(tv->record.folder);
        notice(shell, tv->record.message[0] ? tv->record.message : T("Kayıt başlatılamadı."));
        if (playing) tv_live(shell);
    } else notice(shell, tv->record.message[0] ? tv->record.message : T("Kayıt tamamlandı. Canlı TV > Kayıtlar bölümünde."));
    tv_recordings_again(shell);
}

/* A recording that ended by itself. */
static void tv_record_news(Shell *shell) {
    RecordState state = record_state(&shell->tv.record);
    if (state == RECORD_DONE || state == RECORD_FAILED) tv_record_stop(shell);
}

static void tv_record_start(Shell *shell, int64_t until) {
    LiveUi *tv = &shell->tv;
    if (!tv->playing || tv->record.thread) return;
    const Channel *channel = &tv->list->channels[tv->channel];
    const Programme *programme = live_programme(tv->guide, tv->channel, (int64_t)time(NULL), NULL);
    char name[40];
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    if (!local || !strftime(name, sizeof(name), "%Y%m%d-%H%M%S", local)) return;
    if (!tv_copy_begin(shell, &tv->record, name, true, 0, until)) {
        notice(shell, T("Kayıt başlatılamadı."));
        return;
    }
    Recording item = {.key = channel->key, .at = (int64_t)now};
    snprintf(item.folder, sizeof(item.folder), "%s", tv->record.folder);
    snprintf(item.channel, sizeof(item.channel), "%.120s", channel->name);
    if (programme) snprintf(item.title, sizeof(item.title), "%.240s", tv->guide->text + programme->title);
    for (char *c = item.channel; *c; ++c) if (*c == '\n') *c = ' ';
    for (char *c = item.title; *c; ++c) if (*c == '\n') *c = ' ';
    if (record_info_save(&item)) notice(shell, T("Kayıt başladı. Kanal değişse de sürer."));
    else {
        record_end(&tv->record);
        record_remove(item.folder);
        notice(shell, T("Kayıt başlatılamadı."));
    }
}

static void tv_record_ask(Shell *shell) {
    LiveUi *tv = &shell->tv;
    if (tv_recording(shell, tv->list->channels[tv->channel].key)) {
        tv_record_stop(shell);
        return;
    }
    if (tv->record.thread) {
        dialog_confirm(shell, SET_LIVE_RECORD_END, T("Başka bir kanal kaydediliyor"), T("Aynı anda tek kanal kaydedilebilir."), T("O Kaydı Bitir"));
        return;
    }
    const Programme *programme = live_programme(tv->guide, tv->channel, (int64_t)time(NULL), NULL);
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_LIVE_RECORD, T("Ne kadar kaydedilsin?"), T("Canlı yayın, şu andan başlayarak"));
    char value[100], to[24];
    if (programme) {
        time_text(shell, (time_t)programme->stop, to, sizeof(to));
        snprintf(value, sizeof(value), T("Program bitene kadar (%s)"), to);
        dialog_option(dialog, value);
        dialog->subject = (uint64_t)programme->stop;
    }
    dialog_option(dialog, T("30 dakika"));
    dialog_option(dialog, T("1 saat"));
    dialog_option(dialog, T("2 saat"));
    dialog_option(dialog, T("Ben durdurana kadar"));
    dialog_option(dialog, T("Vazgeç"));
}

static void tv_recording_play(Shell *shell, const Recording *item) {
    char uri[PATH_MAX], title[400];
    bool grows = record_active(&shell->tv.record) && strcmp(shell->tv.record.folder, item->folder) == 0;
    if ((grows && !record_snapshot(item->folder)) || !record_address(item->folder, uri, sizeof(uri))) {
        notice(shell, T("Kayıt açılamadı."));
        return;
    }
    if (grows) {
        char *name = strrchr(uri, '/');
        char last[24];
        snprintf(last, sizeof(last), "%.20s", name + 1);
        snprintf(name + 1, sizeof(uri) - (size_t)(name + 1 - uri), "now-%s", last);
    }
    snprintf(title, sizeof(title), "%s%s%s", item->channel, item->title[0] ? " · " : "", item->title);
    player_stream_bitrate = 0;
    playback_start(shell, uri, title, true, live_hash(strrchr(item->folder, '/')));
}

/* The answers of the dialogs. True if it was one of them. */
static bool tv_record_accept(Shell *shell, const Dialog *done) {
    LiveUi *tv = &shell->tv;
    int64_t now = (int64_t)time(NULL);
    if (done->id == SET_LIVE_RECORD) {
        int choice = done->selected + (done->subject ? 0 : 1);
        static const int lengths[] = {0, 1800, 3600, 7200, RECORD_LONGEST};
        if (choice == 0) tv_record_start(shell, (int64_t)done->subject + 60);
        else if (choice < COUNT_OF(lengths)) tv_record_start(shell, now + lengths[choice]);
    } else if (done->id == SET_LIVE_RECORD_END) {
        if (done->selected == 1) tv_record_stop(shell);
    } else if (done->id == SET_LIVE_RECORDING || done->id == SET_LIVE_RECORDING_REMOVE) {
        const Recording *item = NULL;
        for (int i = 0; i < tv->recording_count; ++i) if (live_hash(tv->recordings[i].folder) == done->subject) item = &tv->recordings[i];
        if (!item) return true;
        bool grows = record_active(&tv->record) && strcmp(tv->record.folder, item->folder) == 0;
        if (done->id == SET_LIVE_RECORDING_REMOVE) {
            if (done->selected != 1) return true;
            if (!record_remove(item->folder)) notice(shell, T("Kayıt silinemedi."));
            else notice(shell, T("Kayıt silindi."));
            tv_recordings_again(shell);
        } else if (done->selected == 0) tv_recording_play(shell, item);
        else if (done->selected == 1 && grows) tv_record_stop(shell);
        else if (done->selected == 1 && done->count == 3) {
            dialog_confirm(shell, SET_LIVE_RECORDING_REMOVE, T("Kayıt silinsin mi?"), done->title, T("Sil"));
            shell->dialog.subject = done->subject;
        }
    } else return false;
    return true;
}

static void tv_recording_menu(Shell *shell, const Recording *item) {
    LiveUi *tv = &shell->tv;
    char title[120];
    snprintf(title, sizeof(title), "%.110s", item->title[0] ? item->title : item->channel);
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_LIVE_RECORDING, title, item->title[0] ? item->channel : "");
    dialog->subject = live_hash(item->folder);
    dialog_option(dialog, T("İzle"));
    if (!profile_child) dialog_option(dialog, record_active(&tv->record) && strcmp(tv->record.folder, item->folder) == 0 ? T("Kaydı Bitir") : T("Kaydı Sil"));
    dialog_option(dialog, T("Vazgeç"));
}

/* Drawing */

static const SDL_Color record_red = {214, 52, 52, 255};

static void tv_recording_row(Shell *shell, const Recording *item, float y, bool covered) {
    LiveUi *tv = &shell->tv;
    SDL_Color color = covered ? ink : theme.strong, quiet = covered ? quiet_ink : theme.soft;
    bool grows = record_active(&tv->record) && strcmp(tv->record.folder, item->folder) == 0;
    if (grows) art_shape(&shell->art, SPRITE_PANEL, SIDE_X + 31, y + 19, 14, 14, 7, record_red, record_red, 0, 1);
    else art_icon(&shell->art, ICON_PLAY, SIDE_X + 28, y + 16, 20, quiet, 1);
    time_t at = (time_t)item->at;
    struct tm *local = localtime(&at);
    char value[96], day[24] = "", hour[24], length[32];
    if (local) strftime(day, sizeof(day), "%d.%m.%Y", local);
    time_text(shell, at, hour, sizeof(hour));
    double seconds = item->seconds;
    if (grows) {
        SDL_LockMutex(tv->record.mutex);
        seconds = tv->record.seconds;
        SDL_UnlockMutex(tv->record.mutex);
    }
    format_time(seconds, length, sizeof(length));
    float right = SIDE_X + SIDE_W - 20;
    right -= text(shell, FONT_BODY, grows ? T("Kaydediliyor") : length, right, y + 17, 1, 0, color, 1) + 0;
    if (grows) snprintf(value, sizeof(value), "%s", length);
    else if (item->bytes >= 1e9) snprintf(value, sizeof(value), "%.1f GB", item->bytes / 1e9);
    else snprintf(value, sizeof(value), "%.0f MB", item->bytes / 1e6);
    text(shell, FONT_SMALL, value, SIDE_X + SIDE_W - 20, y + 38, 1, 0, quiet, 1);
    int room = (int)(right - SIDE_X - 90);
    text(shell, FONT_BODY, item->title[0] ? item->title : item->channel, SIDE_X + 70, y + 17, 0, room, color, 1);
    snprintf(value, sizeof(value), "%.50s%s%s  %s", item->title[0] ? item->channel : "", item->title[0] ? "  ·  " : "", day, hour);
    text(shell, FONT_SMALL, value, SIDE_X + 70, y + 38, 0, room, quiet, 1);
}

static int tv_button_count(const Shell *shell) {
    return tv_late(shell) ? TV_BUTTONS : TV_BUTTONS - 1;
}

/* A child may pause, but not fill the disk. */
static bool tv_button_shown(const Shell *shell, int button) {
    return button < tv_button_count(shell) && (button != TV_BUTTON_RECORD || !profile_child);
}

static void draw_tv_buttons(Shell *shell) {
    LiveUi *tv = &shell->tv;
    float x = PAGE_RIGHT - 24;
    for (int i = TV_BUTTONS - 1; i >= 0; --i) {
        if (!tv_button_shown(shell, i)) continue;
        bool on = i == TV_BUTTON_RECORD && tv_recording(shell, tv->list->channels[tv->channel].key), chosen = i == tv->button;
        const char *name = i == TV_BUTTON_HOLD ? tv->held ? T("Devam Et") : T("Durdur") : i == TV_BUTTON_RECORD ? on ? T("Kaydı Bitir") : T("Kaydet") : T("Canlıya Dön");
        float width = text_width(shell, FONT_BODY, name) + 62;
        x -= width;
        SDL_Color plate = chosen ? white : (SDL_Color){62, 62, 72, 255}, color = chosen ? (SDL_Color){18, 18, 22, 255} : (SDL_Color){240, 240, 244, 255};
        art_shape(&shell->art, SPRITE_PANEL, x, 646, (int)width, 36, 18, plate, plate, 0, 1);
        if (i == TV_BUTTON_RECORD) art_shape(&shell->art, SPRITE_PANEL, x + 18, 657, 14, 14, on ? 3 : 7, record_red, record_red, 0, 1);
        else art_icon(&shell->art, i == TV_BUTTON_HOLD ? tv->held ? ICON_PLAY : ICON_PAUSE : ICON_TV, x + 15, 654, 20, color, 1);
        text(shell, FONT_BODY, name, x + 44, 664, 0, 0, color, 1);
        x -= 10;
    }
}

#endif
