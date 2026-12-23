#ifndef FOS_ADDONS_UI_H
#define FOS_ADDONS_UI_H

/*
 * The add-ons page of the settings, and the search for subtitles. An add-on is a part of the program
 * that needs an outside service. Removing one takes it off the pages and deletes its key or account.
 */

typedef enum { ADDON_REMOVED, ADDON_OFF, ADDON_ON } AddonState;

static bool subtitles_offered(const Shell *shell) {
    return shell->options.opensubtitles == ADDON_ON && opensubtitles_key()[0];
}

/* Tell the threads what the settings say. */
static void addons_apply(Shell *shell) {
    const Options *options = &shell->options;
    bool on = options->opensubtitles == ADDON_ON;
    tmdb_use(&shell->films, options->tmdb == ADDON_ON ? options->tmdb_key : "");
    addons_account(&shell->addons, on ? options->subtitle_user : "", on ? options->subtitle_password : "");
}

static void addons_load(Options *options) {
    options->tmdb = settings_number("addon_tmdb", ADDON_ON, ADDON_REMOVED, ADDON_ON);
    options->opensubtitles = settings_number("addon_opensubtitles", ADDON_ON, ADDON_REMOVED, ADDON_ON);
    settings_text("tmdb_key", options->tmdb_key, sizeof(options->tmdb_key));
    settings_text("opensubtitles_user", options->subtitle_user, sizeof(options->subtitle_user));
    settings_text("opensubtitles_password", options->subtitle_password, sizeof(options->subtitle_password));
}

static void addon_forget(const char *name) {
    char directory[PATH_MAX], path[PATH_MAX];
    if (settings_directory(directory, sizeof(directory), false) && snprintf(path, sizeof(path), "%s/%s", directory, name) < (int)sizeof(path)) unlink(path);
}

static void addon_set(Shell *shell, int id, AddonState state) {
    Options *options = &shell->options;
    bool tmdb = id == SET_TMDB;
    *(tmdb ? &options->tmdb : &options->opensubtitles) = state;
    option_save(shell, tmdb ? "addon_tmdb" : "addon_opensubtitles", state);
    if (state == ADDON_REMOVED && tmdb) {
        memset(options->tmdb_key, 0, sizeof(options->tmdb_key));
        addon_forget("tmdb_key");
    } else if (state == ADDON_REMOVED) {
        memset(options->subtitle_user, 0, sizeof(options->subtitle_user));
        memset(options->subtitle_password, 0, sizeof(options->subtitle_password));
        addon_forget("opensubtitles_user");
        addon_forget("opensubtitles_password");
    }
    addons_apply(shell);
    if (tmdb && state == ADDON_ON && options->tmdb_key[0]) addons_check(&shell->addons);
}

static void build_addons(Shell *shell) {
    const Options *options = &shell->options;
    char value[80];
    if (options->tmdb != ADDON_REMOVED) {
        int state = SDL_AtomicGet(&shell->films.tmdb_state);
        const char *status = !options->tmdb_key[0] ? T("Afiş, özet ve puanlar için themoviedb.org hesabındaki ücretsiz API anahtarını gir.") :
            options->tmdb == ADDON_OFF ? T("Kapalı. Bilgiler Vikipedi ve TVmaze sitelerinden alınır.") :
            !options->web ? T("Genel sayfasında film bilgilerini internetten alma kapalı.") :
            state == TMDB_REFUSED ? T("Anahtar kabul edilmedi. Yeniden gir.") : state == TMDB_WORKS ? T("Anahtar çalışıyor.") :
            state == TMDB_UNREACHABLE ? T("TMDB'ye ulaşılamadı. İnternet bağlantısını kontrol et.") : T("Anahtar deneniyor…");
        item_add(shell, ITEM_SECTION, 0, 0, "TMDB", NULL);
        item_add(shell, ITEM_TOGGLE, SET_TMDB, ICON_FILM, T("Film ve Dizi Bilgileri"), NULL)->on = options->tmdb == ADDON_ON;
        snprintf(value, sizeof(value), options->tmdb_key[0] ? "•••• %s" : "%s", options->tmdb_key[0] ? options->tmdb_key + SDL_max((int)strlen(options->tmdb_key) - 4, 0) : T("Girilmedi"));
        item_add(shell, ITEM_ACTION, SET_TMDB_KEY, ICON_LOCK, T("API Anahtarı"), value);
        item_add(shell, ITEM_NOTE, 0, 0, status, NULL);
        item_add(shell, ITEM_ACTION, SET_TMDB_REMOVE, ICON_RESTART, T("Eklentiyi Kaldır"), NULL);
        item_add(shell, ITEM_NOTE, 0, 0, TMDB_NOTICE, NULL);
    }
    if (options->opensubtitles != ADDON_REMOVED) {
        SDL_LockMutex(shell->addons.mutex);
        AccountState state = shell->addons.account;
        SDL_UnlockMutex(shell->addons.mutex);
        const char *status = !opensubtitles_key()[0] ? T("Bu sürümde OpenSubtitles bağlantısı henüz etkin değil.") :
            options->opensubtitles == ADDON_OFF ? T("Kapalı.") :
            !options->subtitle_user[0] || !options->subtitle_password[0] ? T("Hesapsız günde 5 altyazı indirilebilir. Ücretsiz hesapla daha fazlası.") :
            state == ACCOUNT_REFUSED ? T("Kullanıcı adı veya parola yanlış.") : state == ACCOUNT_WORKS ? T("Giriş yapıldı.") :
            state == ACCOUNT_UNREACHABLE ? T("OpenSubtitles'a ulaşılamadı. İnternet bağlantısını kontrol et.") : T("Giriş yapılıyor…");
        item_add(shell, ITEM_SECTION, 0, 0, "OpenSubtitles", NULL);
        item_add(shell, ITEM_TOGGLE, SET_SUBTITLES, ICON_LIST, T("Altyazı Arama"), NULL)->on = options->opensubtitles == ADDON_ON;
        item_add(shell, ITEM_ACTION, SET_SUBTITLES_USER, ICON_KEYBOARD, T("Kullanıcı Adı"), options->subtitle_user[0] ? options->subtitle_user : T("Girilmedi"));
        item_add(shell, ITEM_ACTION, SET_SUBTITLES_PASSWORD, ICON_LOCK, T("Parola"), options->subtitle_password[0] ? "••••••••" : T("Girilmedi"));
        item_add(shell, ITEM_NOTE, 0, 0, status, NULL);
        item_add(shell, ITEM_ACTION, SET_SUBTITLES_REMOVE, ICON_RESTART, T("Eklentiyi Kaldır"), NULL);
        item_add(shell, ITEM_NOTE, 0, 0, OPENSUBTITLES_NOTICE, NULL);
    }
    if (options->tmdb != ADDON_REMOVED && options->opensubtitles != ADDON_REMOVED) return;
    item_add(shell, ITEM_SECTION, 0, 0, T("Eklenebilir"), NULL);
    if (options->tmdb == ADDON_REMOVED) {
        item_add(shell, ITEM_ACTION, SET_TMDB_ADD, ICON_FILM, "TMDB", T("Ekle"));
        item_add(shell, ITEM_NOTE, 0, 0, T("Film ve dizilerin afişleri, özetleri, puanları ve bölüm adları."), NULL);
    }
    if (options->opensubtitles == ADDON_REMOVED) {
        item_add(shell, ITEM_ACTION, SET_SUBTITLES_ADD, ICON_LIST, "OpenSubtitles", T("Ekle"));
        item_add(shell, ITEM_NOTE, 0, 0, T("Film ve diziler için internetten altyazı."), NULL);
    }
}

static void addon_activate(Shell *shell, int id) {
    Options *options = &shell->options;
    Dialog *dialog;
    switch (id) {
        case SET_TMDB: addon_set(shell, id, options->tmdb == ADDON_ON ? ADDON_OFF : ADDON_ON); break;
        case SET_SUBTITLES: addon_set(shell, id, options->opensubtitles == ADDON_ON ? ADDON_OFF : ADDON_ON); break;
        case SET_TMDB_ADD: addon_set(shell, SET_TMDB, ADDON_ON); break;
        case SET_SUBTITLES_ADD: addon_set(shell, SET_SUBTITLES, ADDON_ON); break;
        case SET_TMDB_REMOVE:
            dialog_confirm(shell, id, T("TMDB eklentisi kaldırılsın mı?"), T("Anahtarın bu cihazdan silinir. Eklentiyi sonra yeniden ekleyebilirsin."), T("Eklentiyi Kaldır"));
            break;
        case SET_SUBTITLES_REMOVE:
            dialog_confirm(shell, id, T("OpenSubtitles eklentisi kaldırılsın mı?"), T("Hesap bilgilerin silinir. İndirilen altyazılar kalır."), T("Eklentiyi Kaldır"));
            break;
        case SET_TMDB_KEY:
            dialog = dialog_open(shell, DIALOG_KEYBOARD, id, T("TMDB API Anahtarı"), T("themoviedb.org hesabı, Ayarlar, API bölümündeki 32 karakterlik anahtar"));
            dialog->limit = TMDB_KEY - 1;
            break;
        case SET_SUBTITLES_USER:
            dialog = dialog_open(shell, DIALOG_KEYBOARD, id, T("Kullanıcı Adı"), T("OpenSubtitles.com hesabın"));
            snprintf(dialog->input, sizeof(dialog->input), "%s", options->subtitle_user);
            dialog->limit = (int)sizeof(options->subtitle_user) - 1;
            break;
        case SET_SUBTITLES_PASSWORD:
            dialog = dialog_open(shell, DIALOG_KEYBOARD, id, T("Parola"), T("OpenSubtitles.com hesabın"));
            dialog->limit = (int)sizeof(options->subtitle_password) - 1;
            dialog->secret = true;
            break;
        default: break;
    }
}

static void addon_typed(Shell *shell, int id, const char *typed) {
    Options *options = &shell->options;
    char value[TMDB_KEY];
    snprintf(value, sizeof(value), "%.399s", typed);
    if (id == SET_TMDB_KEY) {
        if (value[0] && !tmdb_key_valid(value)) {
            Dialog *dialog;
            addon_activate(shell, id);
            dialog = &shell->dialog;
            snprintf(dialog->input, sizeof(dialog->input), "%s", value);
            snprintf(dialog->text, sizeof(dialog->text), "%s", T("Anahtar 32 harf ve rakamdan oluşur. Yazdığını kontrol et."));
            return;
        }
        strcpy(options->tmdb_key, value);
        if (!settings_save_text("tmdb_key", value)) notice(shell, T("Ayar kaydedilemedi."));
    } else if (id == SET_SUBTITLES_USER) {
        snprintf(options->subtitle_user, sizeof(options->subtitle_user), "%.63s", value);
        if (!settings_save_text("opensubtitles_user", options->subtitle_user)) notice(shell, T("Ayar kaydedilemedi."));
    } else {
        snprintf(options->subtitle_password, sizeof(options->subtitle_password), "%.127s", value);
        if (!settings_save_text("opensubtitles_password", options->subtitle_password)) notice(shell, T("Ayar kaydedilemedi."));
    }
    addons_apply(shell);
    if (id == SET_TMDB_KEY && options->tmdb == ADDON_ON && value[0]) addons_check(&shell->addons);
    memset(value, 0, sizeof(value));
}

/* Subtitles */

/* Continue a film that was only paused for the list. */
static void subtitle_release(Shell *shell) {
    if (shell->film.held && shell->player.active && shell->player.paused) player_toggle(&shell->player);
    shell->film.held = false;
}

static void subtitle_wait(Shell *shell, const char *title) {
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_SUBTITLE_WAIT, title, OPENSUBTITLES_NOTICE);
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
    shell->film.asked = addons_ask(&shell->addons, wish, NULL);
}

static void subtitle_offers(Shell *shell, const SubtitleAnswer *answer) {
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_SUBTITLE_PICK, T("Altyazı Seç"), OPENSUBTITLES_NOTICE);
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
static void subtitle_arrived(Shell *shell, const SubtitleAnswer *answer) {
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

/* Take over what the thread has done. Returns true if anything changed. */
static bool addons_sync(Shell *shell) {
    static SubtitleAnswer answer;
    int version = SDL_AtomicGet(&shell->addons.version), state = SDL_AtomicGet(&shell->films.tmdb_state);
    bool changed = version != shell->addons_version || state != shell->tmdb_state;
    if (!changed) return false;
    shell->addons_version = version;
    shell->tmdb_state = state;
    if (shell->page == PAGE_SETTINGS && !shell->setup) settings_build(shell);
    SDL_LockMutex(shell->addons.mutex);
    answer = shell->addons.answer;
    shell->addons.answer.kind = ANSWER_NONE;
    SDL_UnlockMutex(shell->addons.mutex);
    if (answer.kind == ANSWER_NONE || answer.serial != shell->film.asked) return true;
    bool waiting = shell->dialog.kind && shell->dialog.id == SET_SUBTITLE_WAIT;
    /* A finished download is of use even when nobody waited for it. */
    if (!waiting && answer.kind != ANSWER_SAVED) return true;
    shell->film.asked = 0;
    if (waiting) dialog_close(shell);
    if (answer.kind == ANSWER_OFFERS) {
        subtitle_offers(shell, &answer);
        return true;
    }
    subtitle_release(shell);
    switch (answer.kind) {
        case ANSWER_SAVED: subtitle_arrived(shell, &answer); break;
        case ANSWER_NOTHING: notice(shell, T("Bu video için altyazı bulunamadı.")); break;
        case ANSWER_BUSY: notice(shell, T("OpenSubtitles şu anda yoğun. Biraz sonra yeniden dene.")); break;
        case ANSWER_QUOTA:
            notice(shell, shell->options.subtitle_user[0] ? T("Bugünkü indirme hakkın doldu.") : T("Bugünkü hesapsız indirme hakkı doldu. Eklentiler sayfasından giriş yapabilirsin."));
            break;
        case ANSWER_ACCOUNT: notice(shell, T("OpenSubtitles hesabı kabul edilmedi. Eklentiler sayfasından düzelt.")); break;
        case ANSWER_KEY: notice(shell, T("OpenSubtitles bu sürümün bağlantısını kabul etmedi.")); break;
        case ANSWER_UNREACHABLE: notice(shell, T("OpenSubtitles'a ulaşılamadı.")); break;
        default: notice(shell, T("Altyazı indirilemedi.")); break;
    }
    return true;
}

/* Leaving the list or the wait. */
static void subtitle_cancel(Shell *shell) {
    shell->film.asked = 0;
    dialog_close(shell);
    subtitle_release(shell);
}

static void addon_accept(Shell *shell, const Dialog *done) {
    if (done->id == SET_TMDB_REMOVE && done->selected == 1) addon_set(shell, SET_TMDB, ADDON_REMOVED);
    if (done->id == SET_SUBTITLES_REMOVE && done->selected == 1) addon_set(shell, SET_SUBTITLES, ADDON_REMOVED);
    if (done->id == SET_SUBTITLE_WAIT) subtitle_cancel(shell);
    if (done->id == SET_SUBTITLE_PICK && done->selected < shell->film.offer_count) {
        subtitle_wait(shell, T("Altyazı indiriliyor…"));
        shell->film.asked = addons_ask(&shell->addons, &shell->film.wish, &shell->film.offers[done->selected]);
    }
}

#endif
