#ifndef FOS_SUBTITLE_UI_H
#define FOS_SUBTITLE_UI_H

/* The search for subtitles from the page of a film and from the player. An app does the work. */

static bool app_for(const Shell *shell, AppAbility ability, AppHandle *handle);

/* Continue a film that was only paused for the list. */
static void subtitle_release(Shell *shell) {
    if (shell->film.held && shell->player.active && shell->player.paused) player_toggle(&shell->player);
    shell->film.held = false;
}

/* Some services want their name beside their results. */
static const char *subtitle_notice(const Shell *shell) {
    for (int i = 0; i < shell->store.installed.count; ++i) if (shell->store.installed.items[i].abilities & APP_SUBTITLES) return shell->store.installed.items[i].notice;
    return "";
}

static void subtitle_wait(Shell *shell, const char *title) {
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_SUBTITLE_WAIT, title, subtitle_notice(shell));
    dialog_option(dialog, T("Vazgeç"));
}

static void subtitle_search(Shell *shell, int file) {
    const Archive *data = shell->film.data;
    SubtitleWish *wish = &shell->film.wish;
    char chosen[16];
    if (!data || file < 0 || file >= data->file_count) return;
    const ArchiveFile *item = &data->files[file];
    const Work *work = &data->works[item->work];
    memset(wish, 0, sizeof(*wish));
    snprintf(wish->path, sizeof(wish->path), "%s", item->path);
    snprintf(wish->name, sizeof(wish->name), "%.190s", work->name);
    text_trim(wish->name);
    wish->key = item->key;
    wish->year = work->kind == WORK_SERIES ? 0 : work->year;
    wish->season = item->season;
    wish->episode = item->episode;
    wish->tmdb = work->tmdb;
    /* The language chosen in the player, that of the interface, and English. */
    if (!settings_text("subtitle_language", chosen, sizeof(chosen))) chosen[0] = '\0';
    const char *codes[] = {language_code(chosen), language_code_now(), "en"};
    int count = 0;
    for (int i = 0; i < 3; ++i) {
        bool known = !codes[i][0];
        for (int j = 0; j < count; ++j) known = known || strcmp(wish->languages[j], codes[i]) == 0;
        if (!known) snprintf(wish->languages[count++], sizeof(wish->languages[0]), "%s", codes[i]);
    }
    if (shell->player.active) {
        shell->film.panel = false;
        if (!shell->player.paused && !shell->player.finished) {
            player_toggle(&shell->player);
            shell->film.held = true;
        }
    }
    subtitle_wait(shell, T("Altyazı aranıyor…"));
    AppHandle handle;
    app_for(shell, APP_SUBTITLES, &handle);
    shell->film.asked = asker_ask(&shell->asker, ASK_SEARCH, &handle, NULL, wish, NULL);
    memset(&handle, 0, sizeof(handle));
}

static void subtitle_offers(Shell *shell, const AppAnswer *answer) {
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_SUBTITLE_PICK, T("Altyazı Seç"), subtitle_notice(shell));
    dialog->broad = true;
    shell->film.offer_count = answer->count;
    for (int i = 0; i < answer->count; ++i) {
        const SubtitleOffer *offer = &answer->offers[i];
        shell->film.offers[i] = *offer;
        char label[100];
        const char *mark = offer->match ? T("bu dosya için") : offer->machine ? T("makine çevirisi") : "";
        /* What tells versions apart comes last, and the row is only so long. */
        snprintf(label, sizeof(label), "%s%s%s  ·  %.*s", T(language_name(offer->language)), mark[0] ? "  ·  " : "", mark, 56, offer->release);
        text_trim(label);
        dialog_option(dialog, label);
    }
    dialog_select(dialog, 0);
}

/* Show the downloaded file at once when its film is running. */
static void subtitle_arrived(Shell *shell, const AppAnswer *answer) {
    FilmUi *film = &shell->film;
    if (shell->player.active && shell->playing_key == film->wish.key) {
        subtitle_choose(shell, -1);
        film->file_count = subtitles_kept(shell->playing_key, film->files, subtitles_find(film->wish.path, film->files));
        for (int i = 0; i < film->file_count; ++i) if (strcmp(film->files[i].path, answer->path) == 0) subtitle_choose(shell, i);
        film->decided = true;
    }
    char message[120];
    if (answer->remaining >= 0) snprintf(message, sizeof(message), T("Altyazı indirildi. Bugün kalan hak: %d"), answer->remaining);
    else snprintf(message, sizeof(message), "%s", T("Altyazı indirildi."));
    notice(shell, message);
}

static void subtitle_answered(Shell *shell, const AppAnswer *answer) {
    if (answer->serial != shell->film.asked) return;
    bool waiting = shell->dialog.kind && shell->dialog.id == SET_SUBTITLE_WAIT;
    /* A finished download is of use even when nobody waited for it. */
    if (!waiting && (answer->kind != ASK_DOWNLOAD || answer->error)) return;
    shell->film.asked = 0;
    if (waiting) dialog_close(shell);
    if (!answer->error && answer->kind == ASK_SEARCH && answer->count) {
        subtitle_offers(shell, answer);
        return;
    }
    subtitle_release(shell);
    switch (answer->error) {
        case APP_FINE:
            if (answer->kind == ASK_DOWNLOAD) subtitle_arrived(shell, answer);
            else notice(shell, T("Bu video için altyazı bulunamadı."));
            break;
        case APP_BUSY: notice(shell, T("Altyazı hizmeti şu anda yoğun. Biraz sonra yeniden dene.")); break;
        case APP_QUOTA: notice(shell, T("Bugünkü indirme hakkı doldu. Uygulamalar sayfasından kendi hesabınla giriş yapabilirsin.")); break;
        case APP_REFUSED: notice(shell, T("Altyazı hesabı kabul edilmedi. Uygulamalar sayfasından düzelt.")); break;
        case APP_INACTIVE: notice(shell, T("Bu uygulamanın bağlantısı henüz etkin değil.")); break;
        case APP_UNREACHABLE: notice(shell, T("Altyazı hizmetine ulaşılamadı.")); break;
        default: notice(shell, T("Altyazı indirilemedi.")); break;
    }
}

/* Leaving the list or the wait. */
static void subtitle_cancel(Shell *shell) {
    shell->film.asked = 0;
    asker_ask(&shell->asker, ASK_NONE, NULL, NULL, NULL, NULL);
    dialog_close(shell);
    subtitle_release(shell);
}

#endif
