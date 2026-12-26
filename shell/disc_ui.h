#ifndef FOS_DISC_UI_H
#define FOS_DISC_UI_H

/*
 * The pages of discs: what to do with a disc, its titles, and the copy with its progress. Included by main.c.
 * The work itself is in disc.h.
 */

#define DISC_ROWS 7
#define DISC_ROW_H 60

enum { DISC_DO_PLAY, DISC_DO_COPY, DISC_DO_CLOSE, DISC_DO_LIST, DISC_DO_EJECT, DISC_DO_FILES, DISC_DO_JOB, DISC_DO_CANCEL };
enum { DISC_AS_FILM, DISC_AS_SERIES, DISC_AS_IMAGE, DISC_AS_MUSIC };
enum { DISC_ROW_KIND, DISC_ROW_NAME, DISC_ROW_SEASON, DISC_ROW_EPISODE, DISC_ROW_TITLES, DISC_ROW_PLACE, DISC_ROW_START };

/* The app that reads discs, or NULL. */
static const AppFacts *disc_app(const Shell *shell) {
    for (int i = 0; i < shell->store.installed.count; ++i) {
        const AppFacts *app = &shell->store.installed.items[i];
        if (app->abilities & APP_DISC && app_enabled(app->id)) return app;
    }
    return NULL;
}

static bool disc_ready(const DiscUi *disc) {
    return disc->image ? !disc->waiting : disc->state == DRIVE_READY;
}

static bool disc_usable(const DiscUi *disc) {
    const DiscFacts *facts = &disc->facts;
    return disc_ready(disc) && !facts->protection[0] && facts->count > 0 && (facts->kind == DISC_DVD || facts->kind == DISC_BLURAY || facts->kind == DISC_MUSIC);
}

static void disc_name(const DiscUi *disc, char *name, size_t size) {
    int season;
    if (disc->facts.kind == DISC_MUSIC) SDL_utf8strlcpy(name, disc->facts.label, size);
    else disc_label_name(disc->facts.label, name, size, &season);
    if (name[0]) return;
    const char *file = disc->image ? strrchr(disc->source, '/') : NULL;
    if (file) catalog_title(name, size, file + 1);
    else SDL_utf8strlcpy(name, disc->facts.kind == DISC_MUSIC ? T("Ses CD'si") : disc->facts.kind == DISC_BLURAY ? "Blu-ray" : disc->facts.kind == DISC_DVD ? "DVD" : T("Disk"), size);
}

static void disc_title_name(const DiscUi *disc, int index, char *name, size_t size) {
    const DiscTitle *title = &disc->facts.titles[index];
    if (title->name[0]) SDL_utf8strlcpy(name, title->name, size);
    else snprintf(name, size, disc->facts.kind == DISC_MUSIC ? T("Parça %d") : T("Başlık %d"), title->number);
}

static void disc_size(long megabytes, char *value, size_t size) {
    if (megabytes >= 1000) snprintf(value, size, "%.1f GB", (double)megabytes / 1024);
    else snprintf(value, size, "%ld MB", megabytes);
}

static bool disc_busy(const DiscUi *disc) {
    return disc->job.child > 0;
}

/* Whether the copy that runs reads what is shown. */
static bool disc_in_use(const DiscUi *disc) {
    return disc_busy(disc) && strcmp(disc->order.source, disc->source) == 0;
}

static void disc_show(Shell *shell, DiscPage page) {
    DiscUi *disc = &shell->disc;
    disc->page = page;
    disc->button = disc->row = disc->scroll = 0;
    if (page == DISC_PAGE_LIST) disc->row = disc->facts.main;
    if (disc->row >= DISC_ROWS) disc->scroll = disc->row - DISC_ROWS + 1;
    shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

static void disc_open_page(Shell *shell) {
    listen_leave(shell);
    shell->disc.open = true;
    disc_show(shell, disc_busy(&shell->disc) || shell->disc.over ? DISC_PAGE_JOB : DISC_PAGE_ASK);
}

/* What the thread knows about the drive. */
static void disc_take(DiscUi *disc) {
    DiscWatch *watch = &disc->watch;
    if (!watch->thread) return;
    SDL_LockMutex(watch->mutex);
    disc->state = watch->state;
    disc->discs = watch->discs;
    SDL_strlcpy(disc->drive, watch->source, sizeof(disc->drive));
    if (!disc->image) {
        disc->facts = watch->facts;
        SDL_strlcpy(disc->source, watch->source, sizeof(disc->source));
    } else if (disc->waiting && watch->answered == disc->image_number) {
        disc->facts = watch->image;
        disc->waiting = false;
    }
    SDL_UnlockMutex(watch->mutex);
}

/* From the tile of the app. */
static void disc_open_app(Shell *shell) {
    shell->disc.image = shell->disc.waiting = false;
    disc_take(&shell->disc);
    disc_open_page(shell);
}

/* An image of a disc from the files. */
static bool disc_open_image(Shell *shell, const char *path) {
    DiscUi *disc = &shell->disc;
    if (!disc_app(shell)) {
        notice(shell, T("ISO dosyaları için mağazadan Player uygulamasını yükle."));
        return true;
    }
    if (!disc->watch.thread) return false;
    disc->image = disc->waiting = true;
    SDL_strlcpy(disc->source, path, sizeof(disc->source));
    memset(&disc->facts, 0, sizeof(disc->facts));
    disc->image_number = disc_watch_image(&disc->watch, path);
    disc_open_page(shell);
    disc->page = DISC_PAGE_ASK;
    return true;
}

static void disc_close(Shell *shell) {
    DiscUi *disc = &shell->disc;
    if (!disc->open) return;
    disc->open = false;
    if (!disc_busy(disc)) disc->over = false;
    shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

/* Playing */

static bool disc_heard(const Shell *shell, const char *source) {
    const ListenUi *listen = &shell->listen;
    if (!listening(shell) || !listen->list.count) return false;
    const char *url = listen->list.entries[listen->at].url;
    size_t length = strlen(url), tail = strlen(source);
    return tail && strncmp(url, PLAYER_DISC, sizeof(PLAYER_DISC) - 1) == 0 && length > tail && strcmp(url + length - tail, source) == 0;
}

static bool disc_seen(const Shell *shell, const char *source) {
    size_t length = strlen(shell->playing_path), tail = strlen(source);
    return tail && shell->player.active && shell->player.fed && length > tail && strcmp(shell->playing_path + length - tail, source) == 0;
}

static void disc_music(Shell *shell, int index) {
    DiscUi *disc = &shell->disc;
    static char names[DISC_TITLES][112], paths[DISC_TITLES][PATH_MAX];
    static AppEntry entries[DISC_TITLES];
    static char album[120];
    disc_name(disc, album, sizeof(album));
    for (int i = 0; i < disc->facts.count; ++i) {
        disc_title_name(disc, i, names[i], sizeof(names[i]));
        snprintf(paths[i], sizeof(paths[i]), PLAYER_DISC "sound:%d:%lld:%.4000s", disc->facts.titles[i].number, (long long)disc->facts.titles[i].seconds * 1000, disc->source);
        entries[i] = (AppEntry){.title = names[i], .detail = album, .picture = "", .path = "", .url = paths[i]};
    }
    listen_start(shell, "", entries, disc->facts.count, index);
}

static void disc_play(Shell *shell, int index) {
    DiscUi *disc = &shell->disc;
    char path[PATH_MAX], title[256], name[120], own[112], mark[48];
    if (disc_in_use(disc)) {
        notice(shell, T("Disk kopyalanırken oynatılamaz."));
        return;
    }
    if (index < 0 || index >= disc->facts.count) return;
    if (disc->facts.kind == DISC_MUSIC) {
        disc_music(shell, index);
        return;
    }
    const DiscTitle *item = &disc->facts.titles[index];
    if (snprintf(path, sizeof(path), PLAYER_DISC "film:%d:%lld:%s", item->number, (long long)item->seconds * 1000, disc->source) >= (int)sizeof(path)) return;
    disc_name(disc, name, sizeof(name));
    disc_title_name(disc, index, own, sizeof(own));
    if (index == disc->facts.main && !disc->facts.series) snprintf(title, sizeof(title), "%s", name);
    else snprintf(title, sizeof(title), "%s  ·  %s", name, own);
    snprintf(mark, sizeof(mark), PLAYER_DISC "%s:%d", disc->facts.mark, item->number);
    playback_start(shell, path, title, true, catalog_key(mark, 0));
}

static void disc_eject(Shell *shell) {
    DiscUi *disc = &shell->disc;
    if (disc_busy(disc) && strcmp(disc->order.source, disc->drive) == 0) {
        notice(shell, T("Disk kopyalanırken çıkarılamaz."));
        return;
    }
    if (disc_heard(shell, disc->drive)) listen_stop(shell);
    char *source = strdup(disc->drive);
    SDL_Thread *thread = source ? SDL_CreateThread(disc_eject_run, "fos-eject", source) : NULL;
    if (thread) SDL_DetachThread(thread);
    else free(source);
    disc_close(shell);
}

/* Copying */

static void disc_places(Shell *shell) {
    DiscUi *disc = &shell->disc;
    char root[PATH_MAX], path[PATH_MAX + 80];
    library_root(root, sizeof(root));
    disc->place_count = 0;
    DiscTarget *target = &disc->places[disc->place_count++];
    *target = (DiscTarget){.place = PLACE_HERE, .free = disc_free(root)};
    snprintf(target->title, sizeof(target->title), "%s", T("Bu Cihaz"));
    for (int i = 0; i < shell->usb_count && disc->place_count < COUNT_OF(disc->places); ++i) {
        if (strncmp(shell->usb[i].name, "sr", 2) == 0) continue; /* The files of a disc. */
        snprintf(path, sizeof(path), "%s/USB/%s", root, shell->usb[i].name);
        target = &disc->places[disc->place_count++];
        *target = (DiscTarget){.place = PLACE_USB, .free = disc_free(path)};
        SDL_strlcpy(target->name, shell->usb[i].name, sizeof(target->name));
        SDL_utf8strlcpy(target->title, shell->usb[i].title, sizeof(target->title));
    }
    for (int i = 0; i < shell->shares.count && disc->place_count < COUNT_OF(disc->places); ++i) {
        if (shell->shares.states[i] != SHARE_READY || !share_target(path, sizeof(path), shell->shares.list[i].name)) continue;
        target = &disc->places[disc->place_count++];
        *target = (DiscTarget){.place = PLACE_SHARE, .free = disc_free(path)};
        SDL_strlcpy(target->name, shell->shares.list[i].name, sizeof(target->name));
        SDL_utf8strlcpy(target->title, shell->shares.list[i].name, sizeof(target->title));
    }
    if (disc->place >= disc->place_count) disc->place = 0;
}

/* A film is its main title, a series all of its episodes. */
static void disc_pick(DiscUi *disc) {
    for (int i = 0; i < disc->facts.count; ++i)
        disc->picked[i] = disc->as == DISC_AS_MUSIC || (disc->as == DISC_AS_SERIES ? disc->facts.titles[i].chosen : i == disc->facts.main);
}

static int disc_picked(const DiscUi *disc) {
    int count = 0;
    for (int i = 0; i < disc->facts.count; ++i) count += disc->picked[i];
    return count;
}

static long disc_picked_size(const DiscUi *disc) {
    if (disc->as == DISC_AS_IMAGE) return disc->facts.megabytes;
    long size = 0;
    for (int i = 0; i < disc->facts.count; ++i) if (disc->picked[i]) size += disc->facts.titles[i].megabytes;
    return size;
}

static void disc_copy_open(Shell *shell) {
    DiscUi *disc = &shell->disc;
    if (disc_busy(disc)) {
        notice(shell, T("Önce süren kopyalama bitmeli."));
        return;
    }
    char name[96];
    int season = 0;
    disc_label_name(disc->facts.label, name, sizeof(name), &season);
    disc_name(disc, disc->name, sizeof(disc->name));
    disc_name_clean(disc->name);
    disc->as = disc->facts.kind == DISC_MUSIC ? DISC_AS_MUSIC : disc->facts.series ? DISC_AS_SERIES : DISC_AS_FILM;
    disc->season = season ? season : 1;
    disc->episode = 1;
    disc->place = 0;
    disc_places(shell);
    disc_pick(disc);
    disc_show(shell, DISC_PAGE_COPY);
}

static int disc_copy_rows(const DiscUi *disc, int rows[7]) {
    int count = 0;
    if (disc->as != DISC_AS_MUSIC) rows[count++] = DISC_ROW_KIND;
    rows[count++] = DISC_ROW_NAME;
    if (disc->as == DISC_AS_SERIES) {
        rows[count++] = DISC_ROW_SEASON;
        rows[count++] = DISC_ROW_EPISODE;
    }
    if (disc->as != DISC_AS_IMAGE) rows[count++] = DISC_ROW_TITLES;
    rows[count++] = DISC_ROW_PLACE;
    rows[count++] = DISC_ROW_START;
    return count;
}

/* Write down what is to be copied. The folders have the names that the library looks for. */
static bool disc_order_make(const DiscUi *disc, const char *app, DiscOrder *order) {
    const DiscTarget *target = &disc->places[disc->place];
    char own[112];
    int done = 0;
    memset(order, 0, sizeof(*order));
    SDL_strlcpy(order->app, app, sizeof(order->app));
    if (strchr(disc->source, '\n') || SDL_strlcpy(order->source, disc->source, sizeof(order->source)) >= sizeof(order->source) || !disc->name[0]) return false;
    order->place = target->place;
    SDL_strlcpy(order->name, target->name, sizeof(order->name));
    if (disc->as == DISC_AS_IMAGE) {
        order->count = 1;
        order->items[0].megabytes = disc->facts.megabytes;
        snprintf(order->items[0].folder, sizeof(order->items[0].folder), "ISO");
        SDL_strlcpy(order->items[0].file, disc->name, sizeof(order->items[0].file));
        strcpy(order->items[0].ending, ".iso");
        return true;
    }
    for (int i = 0; i < disc->facts.count; ++i) {
        if (!disc->picked[i]) continue;
        int at = order->count++;
        order->items[at].number = disc->facts.titles[i].number;
        order->items[at].megabytes = disc->facts.titles[i].megabytes;
        const char *folder = disc->as == DISC_AS_MUSIC ? "M\303\274zik" : disc->as == DISC_AS_SERIES ? "Diziler" : "Filmler";
        snprintf(order->items[at].folder, sizeof(order->items[at].folder), "%s/%.180s", folder, disc->name);
        strcpy(order->items[at].ending, disc->as == DISC_AS_MUSIC ? ".flac" : ".mkv");
        if (disc->as == DISC_AS_MUSIC) {
            disc_title_name(disc, i, own, sizeof(own));
            SDL_strlcpy(order->items[at].title, own, sizeof(order->items[at].title));
            disc_name_clean(own);
            snprintf(order->items[at].file, sizeof(order->items[at].file), "%02d %s", disc->facts.titles[i].number, own);
        } else if (disc->as == DISC_AS_SERIES) {
            snprintf(order->items[at].file, sizeof(order->items[at].file), "%.180s S%02dE%02d", disc->name, disc->season, disc->episode + done);
            SDL_strlcpy(order->items[at].title, order->items[at].file, sizeof(order->items[at].title));
        } else {
            /* More than one title of a film: the first has its name. */
            if (done) snprintf(order->items[at].file, sizeof(order->items[at].file), "%.180s - %d", disc->name, done + 1);
            else SDL_strlcpy(order->items[at].file, disc->name, sizeof(order->items[at].file));
            SDL_strlcpy(order->items[at].title, order->items[at].file, sizeof(order->items[at].title));
        }
        ++done;
    }
    return order->count > 0;
}

static void disc_watch_busy(DiscWatch *watch, bool busy) {
    if (!watch->thread) return;
    SDL_LockMutex(watch->mutex);
    watch->busy = busy;
    SDL_UnlockMutex(watch->mutex);
}

static void disc_copy_start(Shell *shell) {
    DiscUi *disc = &shell->disc;
    const AppFacts *app = disc_app(shell);
    const DiscTarget *target = &disc->places[disc->place];
    if (!app || disc_busy(disc)) return;
    if (disc->as != DISC_AS_IMAGE && !disc_picked(disc)) {
        notice(shell, T("Kopyalanacak en az bir başlık seç."));
        return;
    }
    if (target->free >= 0 && disc_picked_size(disc) + 64 > target->free) {
        notice(shell, T("Hedefte yeterli boş yer yok."));
        return;
    }
    if (disc_heard(shell, disc->source)) listen_stop(shell);
    if (!disc_order_make(disc, app->id, &disc->order) || !disc_job_start(&disc->job, &disc->order)) {
        notice(shell, T("Kopyalama başlatılamadı."));
        return;
    }
    disc_watch_busy(&disc->watch, !disc->image);
    disc->over = false;
    disc_show(shell, DISC_PAGE_JOB);
}

static const char *disc_problem(const char *error) {
    static const struct { const char *name, *text; } problems[] = {
        {"damaged", "Diskin bir bölümü okunamadı. Disk çizik veya kirli olabilir."}, {"protected", "Bu disk kopyalamaya karşı korumalı."},
        {"full", "Hedefte yeterli boş yer yok."}, {"large", "Bu bellek FAT32 biçiminde ve 4 GB'tan büyük dosya alamıyor. exFAT bir bellek kullan."},
        {"readonly", "Hedefe yazılamıyor. Yazma iznini kontrol et."}, {"place", "Hedefe ulaşılamıyor."}, {"ended", "Kopyalama iptal edildi."},
    };
    for (int i = 0; i < COUNT_OF(problems); ++i) if (strcmp(problems[i].name, error) == 0) return T(problems[i].text);
    return T("Kopyalama tamamlanamadı.");
}

static void disc_job_over(Shell *shell) {
    DiscUi *disc = &shell->disc;
    char path[PATH_MAX];
    disc_watch_busy(&disc->watch, false);
    /* The process does this itself, unless it was ended by force. */
    if (disc->order.place == PLACE_USB && usb_write_path(path, sizeof(path), disc->order.name)) unlink(path);
    disc->over = disc->open && disc->page == DISC_PAGE_JOB;
    disc->button = 0;
    if (!disc->over) notice(shell, disc->job.error[0] ? disc_problem(disc->job.error) : T("Kopyalama bitti."));
    fprintf(stderr, "FOS_DISC_COPY %s files=%d\n", disc->job.error[0] ? disc->job.error : "done", disc->job.done);
}

/* When the app is removed, and at the end. */
static void disc_end(Shell *shell) {
    DiscUi *disc = &shell->disc;
    if (disc->job.child > 0) {
        disc_job_stop(&disc->job);
        disc_watch_busy(&disc->watch, false);
    }
    disc->over = false;
    if (shell->player.active && shell->player.fed) playback_stop(shell);
    if (listening(shell) && shell->listen.player.fed) listen_stop(shell);
    disc->open = false;
}

/* Follow the drive and the copy. Returns true when the screen has to be drawn again. */
static bool disc_tick(Shell *shell) {
    DiscUi *disc = &shell->disc;
    Uint64 now = SDL_GetTicks64();
    bool redraw = false;
    if (now - disc->looked_at >= 1000 || !disc->looked_at) {
        const AppFacts *app = disc_app(shell);
        disc->looked_at = now;
        SDL_strlcpy(disc_feed_app, app ? app->id : "", sizeof(disc_feed_app));
        disc_watch_use(&disc->watch, disc_feed_app);
        if (!app && disc->open) disc_close(shell), redraw = true;
    }
    int followed = disc_job_follow(&disc->job, &disc->order);
    if (followed == 2) disc_job_over(shell);
    if (followed == 2 || (followed && disc->open && disc->page == DISC_PAGE_JOB)) redraw = true;
    int version = SDL_AtomicGet(&disc->watch.version);
    if (version == disc->version) return redraw;
    disc->version = version;
    int before = disc->discs;
    DriveState was = disc->state;
    disc_take(disc);
    bool gone = was == DRIVE_READY && (disc->state != DRIVE_READY || disc->discs != before);
    if (gone && disc_seen(shell, disc->drive)) {
        playback_stop(shell);
        notice(shell, T("Disk çıkarıldı."));
    }
    if (gone && disc_heard(shell, disc->drive)) listen_stop(shell);
    if (disc->open && !disc->image && disc->page != DISC_PAGE_JOB && (gone || disc->discs != before)) disc_show(shell, DISC_PAGE_ASK);
    if (disc->discs == before || profile_child) return redraw || disc->open;
    /* A disc was put in. */
    bool busy = shell->player.active || shell->setup || shell->web.open || shell->games.open || shell->cast.open || shell->who.open || shell->quick.open || shell->dialog.kind || shell->photo.open || disc_busy(disc);
    if (disc->open) return true;
    if (busy || now < DISC_SETTLED) {
        if (disc->state == DRIVE_READY && !shell->setup) notice(shell, T("Disk hazır. Seçenekler Player uygulamasında."));
        return true;
    }
    shell->saver = false;
    shell->last_input = now;
    disc->image = disc->waiting = false;
    disc_take(disc);
    disc_open_page(shell);
    return true;
}

/* Keys */

static int disc_buttons(const DiscUi *disc, int buttons[6], int *first) {
    int count = 0;
    if (disc->page == DISC_PAGE_JOB) {
        if (disc_busy(disc)) {
            buttons[count++] = DISC_DO_CLOSE;
            buttons[count++] = DISC_DO_CANCEL;
        } else {
            buttons[count++] = DISC_DO_CLOSE;
            if (disc->state == DRIVE_READY && strcmp(disc->order.source, disc->drive) == 0) buttons[count++] = DISC_DO_EJECT;
        }
        return *first = count;
    }
    if (disc_usable(disc)) {
        buttons[count++] = DISC_DO_PLAY;
        buttons[count++] = DISC_DO_COPY;
        buttons[count++] = DISC_DO_CLOSE;
        *first = count;
        if (disc->facts.count > 1) buttons[count++] = DISC_DO_LIST;
        if (!disc->image) buttons[count++] = DISC_DO_EJECT;
    } else {
        if (!disc->image && disc->state == DRIVE_READY && disc->facts.kind == DISC_FILES) buttons[count++] = DISC_DO_FILES;
        if (!disc->image && (disc->state == DRIVE_READY || disc->state == DRIVE_FAILED)) buttons[count++] = DISC_DO_EJECT;
        buttons[count++] = DISC_DO_CLOSE;
        *first = count;
    }
    if (disc_busy(disc)) buttons[count++] = DISC_DO_JOB;
    return count;
}

static void disc_do(Shell *shell, int what) {
    DiscUi *disc = &shell->disc;
    switch (what) {
        case DISC_DO_PLAY:
            if (disc->facts.series) disc_show(shell, DISC_PAGE_LIST); /* Which episode? */
            else disc_play(shell, disc->facts.kind == DISC_MUSIC ? 0 : disc->facts.main);
            break;
        case DISC_DO_COPY: disc_copy_open(shell); break;
        case DISC_DO_LIST: disc_show(shell, DISC_PAGE_LIST); break;
        case DISC_DO_JOB: disc_show(shell, DISC_PAGE_JOB); break;
        case DISC_DO_EJECT: disc_eject(shell); break;
        case DISC_DO_FILES:
            disc_close(shell);
            page_open(shell, PAGE_FILES, 1);
            break;
        case DISC_DO_CANCEL: dialog_confirm(shell, SET_DISC_CANCEL, T("Kopyalama iptal edilsin mi?"), T("Yarım kalan dosya silinir."), T("İptal Et")); break;
        default: disc_close(shell); break;
    }
}

static void disc_accept(Shell *shell, const Dialog *done) {
    DiscUi *disc = &shell->disc;
    if (done->id == SET_DISC_CANCEL) {
        if (done->selected == 1) disc_job_cancel(&disc->job);
    } else if (done->id == SET_DISC_KIND) {
        disc->as = done->selected;
        disc_pick(disc);
    } else if (done->id == SET_DISC_PLACE && done->selected < disc->place_count) disc->place = done->selected;
}

static void disc_typed(Shell *shell, const char *name) {
    char clean[sizeof(shell->disc.name)];
    SDL_utf8strlcpy(clean, name, sizeof(clean));
    disc_name_clean(clean);
    if (clean[0]) SDL_strlcpy(shell->disc.name, clean, sizeof(shell->disc.name));
}

static void disc_scroll(DiscUi *disc) {
    if (disc->row < disc->scroll) disc->scroll = disc->row;
    if (disc->row >= disc->scroll + DISC_ROWS) disc->scroll = disc->row - DISC_ROWS + 1;
}

static bool disc_copy_key(Shell *shell, SDL_Keycode key) {
    DiscUi *disc = &shell->disc;
    int rows[7], count = disc_copy_rows(disc, rows), row = rows[SDL_min(disc->row, count - 1)];
    if (key == SDLK_UP && disc->row > 0) --disc->row;
    else if (key == SDLK_DOWN && disc->row + 1 < count) ++disc->row;
    else if (key == SDLK_LEFT || key == SDLK_RIGHT) {
        int *value = row == DISC_ROW_SEASON ? &disc->season : row == DISC_ROW_EPISODE ? &disc->episode : NULL;
        int next = value ? *value + (key == SDLK_LEFT ? -1 : 1) : 0;
        if (!value || next < 1 || next > 99) return false;
        *value = next;
    } else if (is_enter(key)) {
        Dialog *dialog;
        if (row == DISC_ROW_KIND) {
            dialog = dialog_open(shell, DIALOG_LIST, SET_DISC_KIND, T("Nasıl Kopyalansın?"), T("Görüntü ve ses hiçbir seçenekte yeniden sıkıştırılmaz"));
            dialog_option(dialog, T("Film (MKV)"));
            dialog_option(dialog, T("Dizi (MKV)"));
            dialog_option(dialog, T("Tüm disk (ISO)"));
            dialog_select(dialog, dialog->active = disc->as);
        } else if (row == DISC_ROW_NAME) {
            dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_DISC_NAME, T("Ad"), T("Filmin adını ve varsa yılını yaz, örneğin: Sintel (2010)"));
            SDL_strlcpy(dialog->input, disc->name, sizeof(dialog->input));
            dialog->minimum = 1;
            dialog->limit = (int)sizeof(disc->name) - 1;
        } else if (row == DISC_ROW_TITLES) {
            disc_show(shell, DISC_PAGE_PICK);
        } else if (row == DISC_ROW_PLACE) {
            char value[24], line[120];
            disc_places(shell);
            dialog = dialog_open(shell, DIALOG_LIST, SET_DISC_PLACE, T("Nereye?"), T("USB bellekler ve ağ klasörleri bağlıyken burada görünür"));
            for (int i = 0; i < disc->place_count; ++i) {
                disc_size(disc->places[i].free, value, sizeof(value));
                snprintf(line, sizeof(line), T("%.50s  ·  %s boş"), disc->places[i].title, value);
                dialog_option(dialog, line);
            }
            dialog_select(dialog, dialog->active = disc->place);
        } else if (row == DISC_ROW_START) disc_copy_start(shell);
        else return false;
    } else return false;
    return true;
}

static bool disc_key(Shell *shell, SDL_Keycode key) {
    DiscUi *disc = &shell->disc;
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        if (disc->page == DISC_PAGE_PICK) {
            int rows[7], count = disc_copy_rows(disc, rows);
            disc_show(shell, DISC_PAGE_COPY);
            for (int i = 0; i < count; ++i) if (rows[i] == DISC_ROW_TITLES) disc->row = i;
        } else if (disc->page == DISC_PAGE_LIST || disc->page == DISC_PAGE_COPY) disc_show(shell, DISC_PAGE_ASK);
        else disc_close(shell);
        return true;
    }
    if (disc->page == DISC_PAGE_COPY) return disc_copy_key(shell, key);
    if (disc->page == DISC_PAGE_LIST || disc->page == DISC_PAGE_PICK) {
        int next = disc->row + (key == SDLK_UP ? -1 : key == SDLK_DOWN ? 1 : key == SDLK_PAGEUP ? -DISC_ROWS : key == SDLK_PAGEDOWN ? DISC_ROWS : 0);
        next = SDL_clamp(next, 0, SDL_max(disc->facts.count - 1, 0));
        if (next != disc->row) {
            disc->row = next;
            disc_scroll(disc);
            return true;
        }
        if (!is_enter(key) || disc->row >= disc->facts.count) return false;
        if (disc->page == DISC_PAGE_PICK) disc->picked[disc->row] = !disc->picked[disc->row];
        else disc_play(shell, disc->row);
        return true;
    }
    int buttons[6], first, count = disc_buttons(disc, buttons, &first);
    if (disc->button >= count) disc->button = 0;
    bool above = disc->button < first;
    if (key == SDLK_LEFT && disc->button > (above ? 0 : first)) --disc->button;
    else if (key == SDLK_RIGHT && disc->button + 1 < (above ? first : count)) ++disc->button;
    else if (key == SDLK_DOWN && above && count > first) disc->button = first;
    else if (key == SDLK_UP && !above) disc->button = 0;
    else if (is_enter(key)) disc_do(shell, buttons[disc->button]);
    else return false;
    return true;
}

/* Drawing */

static void disc_languages_line(char list[][4], int count, char *line, size_t size) {
    size_t used = 0;
    line[0] = '\0';
    for (int i = 0; i < count && used < size; ++i) {
        bool again = false;
        for (int j = 0; j < i; ++j) again = again || strcmp(list[i], list[j]) == 0;
        const char *name = T(language_name(language_code(list[i])));
        if (again || !name[0]) continue;
        used += (size_t)snprintf(line + used, size - used, "%s%s", used ? ", " : "", name);
    }
}

static void draw_disc_buttons(Shell *shell, float y) {
    DiscUi *disc = &shell->disc;
    int buttons[6], first, count = disc_buttons(disc, buttons, &first);
    if (disc->button >= count) disc->button = 0;
    for (int line = 0; line < 2; ++line) {
        int from = line ? first : 0, to = line ? count : first;
        const char *names[6];
        Icon icons[6];
        float width = -14;
        for (int i = from; i < to; ++i) {
            switch (buttons[i]) {
                case DISC_DO_PLAY: names[i] = disc->facts.kind == DISC_MUSIC ? T("Çal") : T("Oynat"); icons[i] = ICON_PLAY; break;
                case DISC_DO_COPY: names[i] = T("Kopyala"); icons[i] = ICON_DOWNLOAD; break;
                case DISC_DO_LIST: names[i] = disc->facts.kind == DISC_MUSIC ? T("Parçalar") : T("Tüm Başlıklar"); icons[i] = ICON_LIST; break;
                case DISC_DO_EJECT: names[i] = T("Diski Çıkar"); icons[i] = ICON_DISC; break;
                case DISC_DO_FILES: names[i] = T("Dosyaları Aç"); icons[i] = ICON_FOLDER; break;
                case DISC_DO_JOB: names[i] = T("Süren Kopyalama"); icons[i] = ICON_CLOCK; break;
                case DISC_DO_CANCEL: names[i] = T("Kopyalamayı İptal Et"); icons[i] = ICON_TRASH; break;
                default:
                    names[i] = disc->page == DISC_PAGE_JOB ? disc_busy(disc) ? T("Arka Planda Sürsün") : T("Tamam") : disc_usable(disc) ? T("İptal") : T("Kapat");
                    icons[i] = disc->page == DISC_PAGE_JOB && !disc_busy(disc) ? ICON_CHECK : ICON_BACK;
            }
            width += text_width(shell, FONT_HEAD, names[i]) + 76 + 14;
        }
        float x = (UI_WIDTH - width) / 2;
        for (int i = from; i < to; ++i) x += button(shell, icons[i], names[i], x, y + 62.0f * (float)line, i == disc->button ? 1 : 0, 1) + 14;
    }
}

static void draw_disc_plate(Shell *shell, float y) {
    const float middle = UI_WIDTH / 2.0f;
    art_shape(&shell->art, SPRITE_PANEL, middle - 66, y, 132, 132, 32, (SDL_Color){255, 164, 72, 255}, (SDL_Color){240, 104, 40, 255}, 0, 1);
    art_glyph_icon(&shell->art, ICON_DISC, middle, y + 66, 84, 0, white, 1);
}

static void draw_disc_ask(Shell *shell) {
    DiscUi *disc = &shell->disc;
    const DiscFacts *facts = &disc->facts;
    const float middle = UI_WIDTH / 2.0f;
    char title[128], line[240] = "", more[240] = "", value[32], span[48];
    const char *second = "";
    draw_disc_plate(shell, 84);
    if (disc->image ? disc->waiting : disc->state == DRIVE_READING) {
        snprintf(title, sizeof(title), "%s", T("Disk okunuyor…"));
        second = T("Bu, büyük disklerde bir dakikayı bulabilir.");
    } else if (!disc->image && disc->state == DRIVE_MISSING) {
        snprintf(title, sizeof(title), "%s", T("Disk Sürücüsü Bağlı Değil"));
        second = T("USB DVD veya Blu-ray sürücünü cihaza bağla.");
    } else if (!disc->image && disc->state == DRIVE_EMPTY) {
        snprintf(title, sizeof(title), "%s", T("Bir Disk Tak"));
        second = T("DVD, Blu-ray veya ses CD'si takınca seçenekler burada görünür.");
    } else if ((!disc->image && disc->state == DRIVE_FAILED) || facts->kind == DISC_NOTHING) {
        snprintf(title, sizeof(title), "%s", disc->image ? T("Bu Dosya Okunamadı") : T("Disk Okunamadı"));
        second = disc->image ? T("Dosya bozuk olabilir veya bir DVD ya da Blu-ray görüntüsü değil.") : T("Disk boş, çizik veya kirli olabilir. Silip yeniden tak.");
    } else if (facts->protection[0]) {
        snprintf(title, sizeof(title), "%s", T("Bu Disk Korumalı"));
        for (char *c = strcpy(value, facts->protection); *c; ++c) *c = (char)toupper((unsigned char)*c);
        snprintf(line, sizeof(line), T("Diskte %s kopya koruması var. FOS TV korumayı kaldırmaz."), value);
        second = T("Bu yüzden disk burada oynatılamaz ve kopyalanamaz.");
    } else if (facts->kind == DISC_FILES) {
        snprintf(title, sizeof(title), "%s", facts->label[0] ? facts->label : T("Dosya Diski"));
        second = disc->image ? T("Bu görüntüde DVD veya Blu-ray filmi yok.") : T("Bu diskte dosyalar var. Dosyalar sayfasından açabilirsin.");
    } else if (!facts->count) {
        disc_name(disc, title, sizeof(title));
        second = facts->damaged ? T("Disk hasarlı, içindekiler okunamadı.") : T("Bu diskte oynatılacak bir şey bulunamadı.");
    } else {
        const DiscTitle *main = &facts->titles[facts->main];
        disc_name(disc, title, sizeof(title));
        disc_size(facts->megabytes, value, sizeof(value));
        if (facts->kind == DISC_MUSIC) {
            int seconds = 0;
            for (int i = 0; i < facts->count; ++i) seconds += facts->titles[i].seconds;
            format_span(seconds, span, sizeof(span));
            snprintf(line, sizeof(line), T("%s  ·  %d parça  ·  %s"), T("Ses CD'si"), facts->count, span);
        } else {
            const char *kind = facts->kind == DISC_BLURAY ? "Blu-ray" : "DVD";
            int episodes = 0;
            for (int i = 0; i < facts->count; ++i) episodes += facts->titles[i].chosen;
            format_span(main->seconds, span, sizeof(span));
            if (facts->series) snprintf(line, sizeof(line), T("%s  ·  %d bölüm  ·  %s"), kind, episodes, value);
            else snprintf(line, sizeof(line), "%s  ·  %s  ·  %s", kind, span, value);
            char sounds[90], subtitles[90];
            disc_languages_line((char(*)[4])main->sounds, main->sound_count, sounds, sizeof(sounds));
            disc_languages_line((char(*)[4])main->subtitles, main->subtitle_count, subtitles, sizeof(subtitles));
            if (sounds[0] && subtitles[0]) snprintf(more, sizeof(more), T("Ses: %s  ·  Altyazı: %s"), sounds, subtitles);
            else if (sounds[0]) snprintf(more, sizeof(more), T("Ses: %s"), sounds);
            second = facts->damaged ? T("Diskin bazı bölümleri okunamıyor.") : more;
        }
    }
    text(shell, text_width(shell, FONT_HERO, title) > 1000 ? FONT_TITLE : FONT_HERO, title, middle, 278, 0.5f, 1100, theme.strong, 1);
    text(shell, FONT_BODY, line[0] ? line : second, middle, 334, 0.5f, 1100, line[0] && !facts->protection[0] ? theme.amber : theme.soft, 1);
    if (line[0]) text(shell, FONT_BODY, second, middle, 372, 0.5f, 1100, theme.soft, 1);
    draw_disc_buttons(shell, 440);
}

static void draw_disc_list(Shell *shell) {
    DiscUi *disc = &shell->disc;
    char title[128], value[160], size[32], length[24];
    bool pick = disc->page == DISC_PAGE_PICK;
    disc_name(disc, title, sizeof(title));
    text(shell, FONT_TITLE, title, 190, 88, 0, 900, theme.strong, 1);
    text(shell, FONT_BODY, pick ? T("Kopyalanacakları OK ile işaretle, sonra Geri tuşuna bas.") : disc->facts.kind == DISC_MUSIC ? T("Çalmak için bir parça seç.") : T("Oynatmak için birini seç."), 190, 132, 0, 900, theme.soft, 1);
    for (int i = 0; i < DISC_ROWS && disc->scroll + i < disc->facts.count; ++i) {
        int index = disc->scroll + i;
        const DiscTitle *item = &disc->facts.titles[index];
        bool current = index == disc->row;
        float y = 172 + (float)(i * DISC_ROW_H);
        panel(shell, 190, y, 900, 52, 14, current ? 1 : 0, 0, 1);
        disc_title_name(disc, index, title, sizeof(title));
        if (pick && disc->picked[index]) art_icon(&shell->art, ICON_CHECK, 210, y + 16, 20, current ? ink : theme.amber, 1);
        float left = text(shell, FONT_BODY, title, pick ? 244 : 216, y + 26, 0, 470, current ? ink : theme.strong, 1);
        if (disc->facts.kind != DISC_MUSIC && !disc->facts.series && index == disc->facts.main && disc->facts.count > 1)
            text(shell, FONT_SMALL, T("Ana film"), (pick ? 244 : 216) + left + 18, y + 27, 0, 200, current ? quiet_ink : theme.amber, 1);
        format_time(item->seconds, length, sizeof(length));
        disc_size(item->megabytes, size, sizeof(size));
        if (item->chapters > 1 && disc->facts.kind != DISC_MUSIC) snprintf(value, sizeof(value), T("%d sahne  ·  %s  ·  %s"), item->chapters, size, length);
        else snprintf(value, sizeof(value), "%s", length);
        text(shell, FONT_SMALL, value, 1066, y + 27, 1, 380, current ? quiet_ink : theme.soft, 1);
    }
    if (disc->facts.count > DISC_ROWS) {
        snprintf(value, sizeof(value), "%d / %d", disc->row + 1, disc->facts.count);
        text(shell, FONT_SMALL, value, 1090, 626, 1, 0, theme.muted, 1);
    }
}

static void draw_disc_copy(Shell *shell) {
    DiscUi *disc = &shell->disc;
    static const char *kinds[] = {"Film (MKV)", "Dizi (MKV)", "Tüm disk (ISO)"};
    int rows[7], count = disc_copy_rows(disc, rows);
    const DiscTarget *target = &disc->places[disc->place];
    char value[160], size[32], room[32], line[200];
    if (disc->row >= count) disc->row = count - 1;
    text(shell, FONT_TITLE, T("Kopyala"), 240, 84, 0, 800, theme.strong, 1);
    text(shell, FONT_BODY, disc->as == DISC_AS_MUSIC ? T("Parçalar kayıpsız FLAC olarak kaydedilir.") : disc->as == DISC_AS_IMAGE ? T("Diskin birebir kopyası tek dosyada saklanır.") :
        T("Görüntü, ses, altyazı ve sahneler olduğu gibi kalır."), 240, 126, 0, 800, theme.soft, 1);
    for (int i = 0; i < count; ++i) {
        bool current = i == disc->row, turn = rows[i] == DISC_ROW_SEASON || rows[i] == DISC_ROW_EPISODE;
        float y = 164 + (float)(i * DISC_ROW_H);
        const char *name = "";
        value[0] = '\0';
        switch (rows[i]) {
            case DISC_ROW_KIND: name = T("Biçim"); snprintf(value, sizeof(value), "%s", T(kinds[disc->as])); break;
            case DISC_ROW_NAME: name = disc->as == DISC_AS_MUSIC ? T("Albüm") : T("Ad"); snprintf(value, sizeof(value), "%s", disc->name); break;
            case DISC_ROW_SEASON: name = T("Sezon"); snprintf(value, sizeof(value), "%d", disc->season); break;
            case DISC_ROW_EPISODE: name = T("İlk Bölümün Numarası"); snprintf(value, sizeof(value), "%d", disc->episode); break;
            case DISC_ROW_TITLES: name = disc->as == DISC_AS_MUSIC ? T("Parçalar") : T("Başlıklar"); snprintf(value, sizeof(value), T("%d / %d seçili"), disc_picked(disc), disc->facts.count); break;
            case DISC_ROW_PLACE: name = T("Nereye"); snprintf(value, sizeof(value), "%s", target->title); break;
            default: break;
        }
        if (rows[i] == DISC_ROW_START) {
            button(shell, ICON_DOWNLOAD, T("Kopyalamayı Başlat"), 240, y + 14, current ? 1 : 0, 1);
            disc_size(disc_picked_size(disc), size, sizeof(size));
            disc_size(target->free, room, sizeof(room));
            bool small = target->free >= 0 && disc_picked_size(disc) + 64 > target->free;
            snprintf(line, sizeof(line), small ? T("Yaklaşık %s gerekiyor, %s boş. Yer yetmiyor.") : T("Yaklaşık %s  ·  %s boş"), size, room);
            text(shell, FONT_SMALL, line, 1040, y + 36, 1, 480, small ? theme.amber : theme.muted, 1);
            continue;
        }
        panel(shell, 240, y, 800, 52, 14, current ? 1 : 0, 0, 1);
        text(shell, FONT_BODY, name, 264, y + 26, 0, 320, current ? ink : theme.strong, 1);
        if (turn && current) {
            text(shell, FONT_BODY, "‹", 936, y + 25, 0.5f, 0, quiet_ink, 1);
            text(shell, FONT_BODY, "›", 1016, y + 25, 0.5f, 0, quiet_ink, 1);
        } else if (!turn) art_icon(&shell->art, ICON_CHEVRON, 1006, y + 18, 16, current ? quiet_ink : theme.muted, 1);
        text(shell, FONT_BODY, value, turn ? 976 : 992, y + 26, turn ? 0.5f : 1, 400, current ? ink : theme.soft, 1);
    }
}

static void draw_disc_job(Shell *shell) {
    DiscUi *disc = &shell->disc;
    const DiscJob *job = &disc->job;
    const DiscOrder *order = &disc->order;
    const float middle = UI_WIDTH / 2.0f;
    char line[240], value[160], span[48];
    int at = SDL_clamp(job->file, 0, SDL_max(order->count - 1, 0));
    draw_disc_plate(shell, 84);
    if (!disc_busy(disc)) {
        bool good = !job->error[0];
        text(shell, FONT_HERO, good ? T("Kopyalama Bitti") : strcmp(job->error, "ended") == 0 ? T("İptal Edildi") : T("Kopyalanamadı"), middle, 278, 0.5f, 1100, theme.strong, 1);
        if (good) snprintf(line, sizeof(line), "%s", order->items[0].number ? disc->as == DISC_AS_MUSIC ? T("Albüm artık müziklerinde.") : T("Kütüphanede birazdan görünür.") : T("ISO dosyasını Dosyalar sayfasından açabilirsin."));
        else snprintf(line, sizeof(line), "%s", disc_problem(job->error));
        text(shell, FONT_BODY, line, middle, 334, 0.5f, 1100, good ? theme.amber : theme.soft, 1);
        if (!good && job->done > 0) {
            snprintf(value, sizeof(value), T("Biten %d dosya duruyor."), job->done);
            text(shell, FONT_BODY, value, middle, 372, 0.5f, 1100, theme.soft, 1);
        }
        draw_disc_buttons(shell, 440);
        return;
    }
    double share = SDL_clamp(disc_job_share(job, order), 0, 1);
    snprintf(value, sizeof(value), "%%%d", (int)(share * 100));
    if (strcmp(language_code_now(), "tr") != 0) snprintf(value, sizeof(value), "%d%%", (int)(share * 100));
    text(shell, FONT_HERO, value, middle, 270, 0.5f, 0, theme.strong, 1);
    if (order->count > 1) snprintf(line, sizeof(line), "%s  ·  %d / %d", order->items[at].file, at + 1, order->count);
    else snprintf(line, sizeof(line), "%s", order->items[at].file);
    text(shell, FONT_BODY, line, middle, 322, 0.5f, 900, theme.amber, 1);
    progress(shell, middle - 330, 360, 660, share, theme.strong);
    if (job->ending) snprintf(line, sizeof(line), "%s", T("İptal ediliyor…"));
    else if (job->left >= 0) {
        if (job->left < 60) snprintf(span, sizeof(span), "%s", T("bir dakikadan az"));
        else format_span(job->left, span, sizeof(span));
        snprintf(line, sizeof(line), T("%.1f MB/sn  ·  Kalan süre: %s"), job->speed, span);
    } else snprintf(line, sizeof(line), "%s", share > 0 ? T("Kalan süre hesaplanıyor…") : T("Hazırlanıyor…"));
    text(shell, FONT_BODY, line, middle, 396, 0.5f, 900, theme.soft, 1);
    draw_disc_buttons(shell, 452);
    text(shell, FONT_SMALL, T("Kopyalama sürerken menülerde gezebilir ve başka bir film izleyebilirsin."), middle, 612, 0.5f, 1100, theme.muted, 1);
}

static void draw_disc(Shell *shell) {
    art_quiet(&shell->art, 0, quiet_dim(shell), 1);
    switch (shell->disc.page) {
        case DISC_PAGE_LIST:
        case DISC_PAGE_PICK: draw_disc_list(shell); break;
        case DISC_PAGE_COPY: draw_disc_copy(shell); break;
        case DISC_PAGE_JOB: draw_disc_job(shell); break;
        default: draw_disc_ask(shell); break;
    }
    if (shell->page_ease < 1) art_quiet(&shell->art, 0, quiet_dim(shell), 1 - shell->page_ease);
}

#endif
