#ifndef FOS_HISTORY_UI_H
#define FOS_HISTORY_UI_H

/* The account of an app that records what was watched: its part of the page of the app, and the code for the phone. Included by main.c. */

static const char *history_name(const Shell *shell) {
    const AppFacts *app = app_find(&shell->store.installed, shell->history.app.id);
    return app ? app->name : "";
}

/* A film or an episode has come to its end. */
static void history_watched(Shell *shell, uint64_t key, double duration) {
    int file = film_find(shell, key);
    if (file < 0 || !shell->history.app.id[0]) return;
    const ArchiveFile *item = &shell->film.data->files[file];
    const Work *work = &shell->film.data->works[item->work];
    Uint64 now = SDL_GetTicks64();
    if (work->kind == WORK_VIDEO) return;
    /* The end of one playback is noted several times. */
    if (shell->history_key == key && now < shell->history_until) return;
    HistoryItem seen = {.series = work->kind == WORK_SERIES, .season = item->season, .episode = item->episode, .year = work->kind == WORK_SERIES ? 0 : work->year, .tmdb = work->tmdb};
    snprintf(seen.name, sizeof(seen.name), "%.199s", work->name);
    snprintf(seen.other, sizeof(seen.other), "%.199s", work->other ? work->other : "");
    text_trim(seen.name);
    text_trim(seen.other);
    if (!history_note(&shell->history, settings_profile, &seen, (long long)time(NULL))) return;
    shell->history_key = key;
    shell->history_until = now + (Uint64)(duration * 500);
}

static void history_items(Shell *shell, const AppFacts *app) {
    static HistoryView view;
    char value[24], title[160];
    History *history = &shell->history;
    if (strcmp(history->app.id, app->id) != 0) return;
    history_lock(history);
    char *account = history_account(app->id, settings_profile), *queue = history_queue(app->id, settings_profile);
    view = history->view;
    history_unlock(history);
    int waiting = history_lines(queue);
    bool ended = account && strcmp(account, HISTORY_ENDED) == 0;
    /* Each profile has an own account. */
    snprintf(title, sizeof(title), shell->who.all.count > 1 ? "%s  ·  %s" : "%s", T("Hesap"), profile_name(profile_now(shell)));
    item_add(shell, ITEM_SECTION, 0, 0, title, NULL);
    if (!account || ended) item_add(shell, ITEM_ACTION, SET_HISTORY_LINK, ICON_PERSON, ended ? T("Yeniden Bağlan") : T("Hesabı Bağla"), NULL);
    else {
        item_add(shell, ITEM_INFO, 0, ICON_CHECK, T("Durum"), T("Bağlı"));
        if (view.last[settings_profile][0]) item_add(shell, ITEM_INFO, 0, ICON_FILM, T("Son kayıt"), view.last[settings_profile]);
    }
    if (waiting) {
        snprintf(value, sizeof(value), "%d", waiting);
        item_add(shell, ITEM_INFO, 0, ICON_CLOCK, T("Gönderilmeyi bekleyen"), value);
    }
    if (account && !ended) item_add(shell, ITEM_ACTION, SET_HISTORY_LEAVE, ICON_TRASH, T("Bağlantıyı Kes"), NULL);
    AppError trouble = view.trouble[settings_profile];
    item_add(shell, ITEM_NOTE, 0, 0, ended ? T("Bağlantı sona erdi. İzlediklerin saklanıyor, yeniden bağlanınca gönderilir.") :
             account && waiting && trouble == APP_INACTIVE ? T("Bu uygulamanın bağlantısı henüz etkin değil.") :
             account && waiting && trouble == APP_QUOTA ? T("Hesabın sınırı doldu. Daha sonra yeniden denenir.") :
             account && waiting && trouble ? T("Hizmete ulaşılamadı. Kendiliğinden yeniden denenir.") :
             T("Kitaplıktaki film ve bölümler sonuna gelince kaydedilir. Canlı TV, tarayıcı ve yansıtma kaydedilmez."), NULL);
    if (account) memset(account, 0, strlen(account));
    free(account);
    free(queue);
}

static void history_link_open(Shell *shell) {
    char title[128];
    snprintf(title, sizeof(title), T("%s Hesabını Bağla"), history_name(shell));
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_HISTORY_LINK, title, T("Kod isteniyor…"));
    dialog_option(dialog, T("Vazgeç"));
    history_connect(&shell->history, settings_profile);
}

static void history_link_close(Shell *shell) {
    history_cancel(&shell->history);
    dialog_close(shell);
}

static void history_leave_ask(Shell *shell) {
    char title[128];
    snprintf(title, sizeof(title), T("%s bağlantısı kesilsin mi?"), history_name(shell));
    dialog_confirm(shell, SET_HISTORY_LEAVE, title, T("Hesabında kayıtlı olanlar silinmez."), T("Bağlantıyı Kes"));
}

static void history_accept(Shell *shell, const Dialog *done) {
    if (done->id == SET_HISTORY_LINK) history_cancel(&shell->history);
    else if (done->selected == 1) history_disconnect(&shell->history, settings_profile);
}

#define HISTORY_PICTURE (6 * PHONE_TV_MODULES + 100)

/* Under the text of the window: the code to scan, the address for those who type it, and the code to enter. */
static void draw_history_code(Shell *shell, float y) {
    const int side = 6 * PHONE_TV_MODULES;
    const char *address = shell->history_view.address;
    if (shell->history_coded) draw_code(shell, &shell->history_qr, (UI_WIDTH - side) / 2, (int)y, 6);
    text(shell, FONT_SMALL, strncmp(address, "https://", 8) == 0 ? address + 8 : address, UI_WIDTH / 2.0f, y + side + 26, 0.5f, 530, theme.soft, 1);
    text(shell, FONT_TITLE, shell->history_view.code, UI_WIDTH / 2.0f, y + side + 62, 0.5f, 530, theme.strong, 1);
}

/* Take over what the thread has done. Returns true if anything changed. */
static bool history_sync(Shell *shell) {
    History *history = &shell->history;
    int version = SDL_AtomicGet(&history->version);
    char message[160];
    if (version == shell->history_version || !history->mutex) return false;
    shell->history_version = version;
    history_lock(history);
    shell->history_view = history->view;
    history->view.ended = false;
    if (history->view.state == LINK_DONE || history->view.state == LINK_FAILED) history->view.state = LINK_NONE;
    history_unlock(history);
    const HistoryView *view = &shell->history_view;
    if (view->ended) {
        snprintf(message, sizeof(message), T("%s bağlantısı sona erdi. Uygulamalar sayfasından yeniden bağlan."), history_name(shell));
        notice(shell, message);
    }
    if (!shell->dialog.kind || shell->dialog.id != SET_HISTORY_LINK) return true;
    if (view->state == LINK_CODE && !shell->dialog.picture) {
        shell->history_coded = qr_make(&shell->history_qr, view->address);
        shell->dialog.picture = HISTORY_PICTURE;
        snprintf(shell->dialog.text, sizeof(shell->dialog.text), "%s", T("Telefonunla okut, giriş yap ve bu kodu yaz"));
    } else if (view->state == LINK_DONE || view->state == LINK_FAILED) {
        dialog_close(shell);
        if (view->state == LINK_DONE) snprintf(message, sizeof(message), T("%s hesabı bağlandı."), history_name(shell));
        else snprintf(message, sizeof(message), "%s", view->error == APP_REFUSED ? T("Kodun süresi doldu ya da bağlantı reddedildi.") :
                      view->error == APP_INACTIVE ? T("Bu uygulamanın bağlantısı henüz etkin değil.") : view->error == APP_BUSY ? T("Hizmet şu anda yoğun. Biraz sonra yeniden dene.") :
                      T("Hizmete ulaşılamadı. İnternet bağlantısını kontrol et."));
        notice(shell, message);
    }
    return true;
}

#endif
