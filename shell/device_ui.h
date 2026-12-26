#ifndef FOS_DEVICE_UI_H
#define FOS_DEVICE_UI_H

/*
 * The settings that belong to the device: USB drives, the mode and the edges of the TV, and updates.
 */

/* USB drives. fos-usb-media mounts them and reads a request to release one. */

static const char *usb_state_directory(void) {
    const char *path = getenv("FOS_USB_STATE");
    return path && *path ? path : "/run/fos/usb";
}

/* The name that the owner gave to the drive. */
static void usb_title(const char *name, char *title, size_t size) {
    char path[PATH_MAX];
    title[0] = '\0';
    if (!strchr(name, '/') && snprintf(path, sizeof(path), "%s/labels/%s", usb_state_directory(), name) < (int)sizeof(path)) {
        FILE *file = fopen(path, "r");
        if (file && !fgets(title, (int)size, file)) title[0] = '\0';
        if (file) fclose(file);
        title[strcspn(title, "\r\n")] = '\0';
        for (char *at = title; *at; ++at) if ((unsigned char)*at < 32) *at = ' ';
        for (size_t end = strlen(title); end && title[end - 1] == ' ';) title[--end] = '\0';
    }
    if (!title[0]) snprintf(title, size, "%s", T("USB Bellek"));
}

static int usb_read(UsbDrive *drives, int limit) {
    char root[PATH_MAX], line[1024], device[256], mount[512];
    const char *mounts = getenv("FOS_MOUNTS");
    library_root(root, sizeof(root));
    size_t length = strlen(root);
    int count = 0;
    FILE *file = fopen(mounts && *mounts ? mounts : "/proc/mounts", "r");
    while (file && count < limit && fgets(line, sizeof(line), file)) {
        if (sscanf(line, "%255s %511s", device, mount) != 2 || strncmp(mount, root, length) != 0 || strncmp(mount + length, "/USB/", 5) != 0) continue;
        snprintf(drives[count].name, sizeof(drives[count].name), "%.31s", mount + length + 5);
        usb_title(drives[count].name, drives[count].title, sizeof(drives[count].title));
        ++count;
    }
    if (file) fclose(file);
    return count;
}

static const UsbDrive *usb_find(const UsbDrive *drives, int count, const char *name) {
    for (int i = 0; i < count; ++i) if (strcmp(drives[i].name, name) == 0) return &drives[i];
    return NULL;
}

/* Whether the file that plays is on this drive. */
static bool usb_plays(const Shell *shell, const char *name) {
    char start[PATH_MAX + 64], root[PATH_MAX];
    library_root(root, sizeof(root));
    snprintf(start, sizeof(start), "%s/USB/%s/", root, name);
    return shell->player.active && !shell->tv.playing && strncmp(shell->playing_path, start, strlen(start)) == 0;
}

static bool usb_eject(Shell *shell, const char *name) {
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/eject/%s", usb_state_directory(), name) >= (int)sizeof(path)) return false;
    int file = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    if (file < 0) return false;
    close(file);
    snprintf(shell->usb_leaving, sizeof(shell->usb_leaving), "%s", name);
    shell->usb_leaving_since = SDL_GetTicks64();
    return true;
}

/* Tell the viewer about drives that come and go. */
static bool usb_sync(Shell *shell) {
    static UsbDrive now[USB_LIMIT];
    char message[160];
    Uint64 time = SDL_GetTicks64();
    if (time - shell->usb_looked < 1000 && shell->usb_known) return false;
    shell->usb_looked = time;
    bool late = shell->usb_leaving[0] && time - shell->usb_leaving_since > 12000;
    if (late) {
        shell->usb_leaving[0] = '\0';
        notice(shell, T("USB bellek çıkarılamadı."));
    }
    unsigned long generation = library_counter(library_media_generation());
    if (shell->usb_known && generation == shell->usb_generation) return late;
    int count = usb_read(now, USB_LIMIT);
    for (int i = 0; shell->usb_known && i < shell->usb_count; ++i) {
        const UsbDrive *old = &shell->usb[i];
        if (usb_find(now, count, old->name)) continue;
        bool asked = strcmp(old->name, shell->usb_leaving) == 0;
        if (usb_plays(shell, old->name)) playback_stop(shell);
        snprintf(message, sizeof(message), asked ? T("%s artık çıkarılabilir.") : T("%s çıkarıldı."), old->title);
        notice(shell, message);
        if (asked) shell->usb_leaving[0] = '\0';
    }
    for (int i = 0; shell->usb_known && i < count; ++i) {
        if (usb_find(shell->usb, shell->usb_count, now[i].name)) continue;
        snprintf(message, sizeof(message), T("%s takıldı."), now[i].title);
        notice(shell, message);
    }
    memcpy(shell->usb, now, sizeof(shell->usb));
    shell->usb_count = count;
    shell->usb_generation = generation;
    shell->usb_known = true;
    return true;
}

static void build_usb(Shell *shell) {
    char root[PATH_MAX], path[PATH_MAX + 64];
    library_root(root, sizeof(root));
    item_add(shell, ITEM_SECTION, 0, 0, T("USB Bellekler"), NULL);
    for (int i = 0; i < shell->usb_count; ++i) {
        const UsbDrive *drive = &shell->usb[i];
        snprintf(path, sizeof(path), "%s/USB/%s", root, drive->name);
        int before = shell->item_count;
        storage_item(shell, ICON_DISK, drive->title, path);
        if (shell->item_count == before) item_add(shell, ITEM_INFO, 0, ICON_DISK, drive->title, NULL);
        Item *item = &shell->items[shell->item_count - 1];
        item->kind = ITEM_ACTION;
        item->id = SET_USB;
        item->index = i;
        item->key = live_hash(drive->name);
        if (strcmp(drive->name, shell->usb_leaving) == 0) snprintf(item->value, sizeof(item->value), "%s", T("Çıkarılıyor…"));
    }
    item_add(shell, ITEM_NOTE, 0, 0, shell->usb_count ? T("Çıkarmak istediğin belleği seç. Yalnızca disk kopyalarken yazılır.") : T("Takılı USB bellek yok."), NULL);
}

/* The mode of the TV */

static const char *display_modes[] = {"1080p60", "1080p50", "720p60", "720p50"};

/* A mode as "1080p60" or "720p50", and "" for the automatic choice. */
static bool display_parse(const char *value, int *height, int *rate) {
    int end = 0;
    return sscanf(value, "%dp%d%n", height, rate, &end) == 2 && !value[end] && (*height == 1080 || *height == 720) && (*rate == 60 || *rate == 50);
}

static bool display_find(const char *value, SDL_DisplayMode *best) {
    SDL_DisplayMode mode;
    int height, rate;
    best->refresh_rate = 0;
    if (!display_parse(value, &height, &rate)) return false;
    for (int i = 0; i < SDL_GetNumDisplayModes(0); ++i)
        if (SDL_GetDisplayMode(0, i, &mode) == 0 && mode.h == height && mode.w == height * 16 / 9 && mode.refresh_rate <= rate &&
            mode.refresh_rate >= rate - 1 && mode.refresh_rate > best->refresh_rate) *best = mode;
    return best->refresh_rate > 0;
}

static void display_label(const char *value, char *label, size_t size) {
    int height, rate;
    if (display_parse(value, &height, &rate)) snprintf(label, size, "%d × %d  ·  %d Hz", height * 16 / 9, height, rate);
    else snprintf(label, size, "%s", T("Otomatik"));
}

/* The mode to start with. A mode that was just chosen counts once, until the viewer confirms that it can be seen. */
static bool display_wanted(Shell *shell, SDL_DisplayMode *mode) {
    char value[16];
    if (settings_text("display_try", value, sizeof(value))) {
        update_forget("display_try");
        bool automatic = strcmp(value, "auto") == 0;
        if (automatic || display_find(value, mode)) {
            snprintf(shell->display_trial, sizeof(shell->display_trial), "%s", value);
            return !automatic;
        }
    }
    return settings_text("display_mode", value, sizeof(value)) && display_find(value, mode);
}

static void display_restart(Shell *shell) {
    shell->power_request = FOS_EXIT_DISPLAY;
    shell->running = false;
}

static void display_trial_text(Shell *shell) {
    Uint64 now = SDL_GetTicks64();
    int left = shell->display_until > now ? (int)((shell->display_until - now + 999) / 1000) : 0;
    snprintf(shell->dialog.text, sizeof(shell->dialog.text), T("Seçmezsen %d saniye sonra önceki görüntüye dönülür."), left);
}

static void display_trial_open(Shell *shell) {
    if (!shell->display_trial[0]) return;
    page_open(shell, PAGE_SETTINGS, 1);
    settings_tab_open(shell, 3);
    shell->display_until = SDL_GetTicks64() + 20000;
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_DISPLAY_KEEP, T("Bu görüntü kalsın mı?"), "");
    dialog_option(dialog, T("Kalsın"));
    dialog_option(dialog, T("Geri Al"));
    display_trial_text(shell);
}

/* Counts down while the question is open. */
static bool display_tick(Shell *shell) {
    if (!shell->display_until || !shell->running) return false;
    char before[sizeof(shell->dialog.text)];
    if (shell->dialog.id != SET_DISPLAY_KEEP || SDL_GetTicks64() >= shell->display_until) {
        shell->display_until = 0;
        display_restart(shell);
        return false;
    }
    strcpy(before, shell->dialog.text);
    display_trial_text(shell);
    return strcmp(before, shell->dialog.text) != 0;
}

static bool margin_available(void) {
#ifdef FOS_HAVE_GSTREAMER
    return screen_video.ready && screen_video.margins;
#else
    return false;
#endif
}

static void margin_apply(const Shell *shell) {
#ifdef FOS_HAVE_GSTREAMER
    screen_margin(shell->options.margin);
#else
    (void)shell;
#endif
}

/* Lines at the very edge, while the edge is being set. */
static void draw_edges(Shell *shell) {
    if (shell->page != PAGE_SETTINGS || !shell->item_focus || shell->row < 1 || shell->item >= shell->item_count || shell->items[shell->item].id != SET_MARGIN) return;
    fill(shell->renderer, 0, 0, UI_WIDTH, 3, theme.amber);
    fill(shell->renderer, 0, UI_HEIGHT - 3, UI_WIDTH, 3, theme.amber);
    fill(shell->renderer, 0, 0, 3, UI_HEIGHT, theme.amber);
    fill(shell->renderer, UI_WIDTH - 3, 0, 3, UI_HEIGHT, theme.amber);
}

static void build_screen(Shell *shell) {
    char value[64];
    const char *driver = SDL_GetCurrentVideoDriver();
    if (!shell->remote.enabled && driver && strcmp(driver, "KMSDRM") == 0) {
        settings_text("display_mode", value, sizeof(value));
        char label[64];
        display_label(value, label, sizeof(label));
        item_add(shell, ITEM_ACTION, SET_DISPLAY, ICON_TV, T("Görüntü Modu"), label);
    }
    if (!margin_available() && !shell->self_test) return;
    snprintf(value, sizeof(value), "%%%d", shell->options.margin);
    item_add(shell, ITEM_SLIDER, SET_MARGIN, ICON_DISPLAY, T("Kenar Payı"), value)->level = shell->options.margin * 100 / MARGIN_LIMIT;
    item_add(shell, ITEM_NOTE, 0, 0, T("Sarı çizginin dört kenarı da görünene kadar sağ oka bas. Hepsi görünüyorsa gerek yok."), NULL);
}

/* Updates */

static void build_updates(Shell *shell) {
    static const char *const notes[] = {
        [UPDATE_IDLE] = "Yeni sürüm yalnızca sen istediğinde aranır.", [UPDATE_CHECKING] = "", [UPDATE_CURRENT] = "Bu en yeni sürüm.",
        [UPDATE_FOUND] = "Kurulum sırasında ekran birkaç saniye kararır. Ayarların ve dosyaların kalır.",
        [UPDATE_IMAGE_ONLY] = "Bu sürüm buradan kurulamıyor. GitHub sayfasındaki imajı SD karta yazman gerekir.",
        [UPDATE_FETCHING] = "Güncelleme indiriliyor…", [UPDATE_INSTALLING] = "Kuruluyor. Cihazı kapatma, ekran birazdan yenilenir.",
        [UPDATE_UNREACHABLE] = "Güncelleme sunucusuna ulaşılamadı. İnternet bağlantısını kontrol et.",
        [UPDATE_DAMAGED] = "İndirilen dosya bozuk çıktı, kurulmadı. Yeniden dene.",
        [UPDATE_UNSIGNED] = "Bu paketin FOS TV imzası doğrulanamadı, kurulmadı. Bu sürüm çalışmaya devam ediyor.",
        [UPDATE_FAILED] = "Güncelleme kurulamadı. Bu sürüm çalışmaya devam ediyor.",
    };
    char title[80], value[64] = "", before[24];
    SDL_LockMutex(shell->updates.mutex);
    UpdateState state = shell->updates.state;
    UpdateOffer offer = shell->updates.offer;
    SDL_UnlockMutex(shell->updates.mutex);
    bool busy = state == UPDATE_CHECKING || state == UPDATE_FETCHING || state == UPDATE_INSTALLING;
    item_add(shell, ITEM_SECTION, 0, 0, T("Güncelleme"), NULL);
    if (state == UPDATE_FOUND || state == UPDATE_FETCHING || state == UPDATE_DAMAGED || state == UPDATE_INSTALLING) {
        snprintf(title, sizeof(title), T("FOS TV %s Sürümünü Kur"), offer.version[0] ? offer.version : "");
        long received = SDL_AtomicGet(&shell->updates.received);
        int percent = offer.size > 0 ? (int)SDL_clamp(received * 100 / offer.size, 0, 100) : 0;
        if (state == UPDATE_FETCHING) snprintf(value, sizeof(value), "%%%d", percent);
        else if (state != UPDATE_INSTALLING) snprintf(value, sizeof(value), "%.1f MB", offer.size / 1e6);
        Item *item = item_add(shell, ITEM_ACTION, SET_UPDATE, ICON_BOLT, state == UPDATE_INSTALLING ? T("Kuruluyor…") : title, value);
        item->on = true;
        if (state == UPDATE_FETCHING) item->level = percent;
    } else {
        if (state == UPDATE_IMAGE_ONLY) snprintf(value, sizeof(value), T("%s çıktı"), offer.version);
        item_add(shell, ITEM_ACTION, SET_UPDATE, ICON_RESTART, T("Güncellemeleri Denetle"), state == UPDATE_CHECKING ? T("Denetleniyor…") : value);
    }
    if (notes[state][0] && (state != UPDATE_IDLE || !shell->options.news)) item_add(shell, ITEM_NOTE, 0, 0, T(notes[state]), NULL);
    item_add(shell, ITEM_TOGGLE, SET_NEWS, ICON_CLOCK, T("Yeni Sürümü Haber Ver"), NULL)->on = shell->options.news;
    if (shell->options.news) item_add(shell, ITEM_NOTE, 0, 0, T("Günde bir kez bakılır. Kurulum yalnızca sen onaylayınca başlar."), NULL);
    if (!busy && settings_text("update_previous", before, sizeof(before)) && strcmp(before, FOS_VERSION) != 0)
        item_add(shell, ITEM_ACTION, SET_UPDATE_BACK, ICON_RESTART, T("Önceki Sürüme Dön"), before);
}

/* After an update, say how it went. */
static void update_report(Shell *shell) {
    char before[24], message[160];
    if (!settings_text("update_from", before, sizeof(before))) return;
    update_forget("update_from");
    if (strcmp(before, FOS_VERSION) == 0) {
        update_forget("update_previous");
        notice(shell, T("Yeni sürüm çalışmadı, önceki sürüme dönüldü."));
        return;
    }
    settings_save_text("update_previous", before);
    snprintf(message, sizeof(message), T("FOS TV %s kuruldu."), FOS_VERSION);
    notice(shell, message);
}

/* Say once that there is a new version, when nobody is busy with something else. */
static bool update_tell(Shell *shell) {
    char told[24], message[160];
    if (!shell->updates_new[0] || !shell->options.news || strcmp(shell->updates_new, shell->updates_told) == 0) return false;
    if (shell->player.active || shell->dialog.kind || shell->setup || shell->saver || shell->who.open || shell->quick.open || profile_child || shell->web.open || shell->games.open || shell->cast.open ||
        shell->photo.open || shell->notice[0]) return false;
    snprintf(shell->updates_told, sizeof(shell->updates_told), "%s", shell->updates_new);
    if ((settings_text("update_told", told, sizeof(told)) && strcmp(told, shell->updates_new) == 0) ||
        (shell->page == PAGE_SETTINGS && shell->settings_tab == SETTINGS_TAB_SYSTEM)) return false;
    settings_save_text("update_told", shell->updates_new);
    snprintf(message, sizeof(message), T("FOS TV %s çıktı. Ayarlar > Sistem bölümünden kurabilirsin."), shell->updates_new);
    notice(shell, message);
    shell->notice_until += 4000;
    return true;
}

static bool device_sync(Shell *shell) {
    bool changed = usb_sync(shell);
    changed = display_tick(shell) || changed;
    int version = SDL_AtomicGet(&shell->updates.version), received = SDL_AtomicGet(&shell->updates.received) >> 18;
    if (version != shell->updates_version || received != shell->updates_received) changed = true;
    shell->updates_version = version;
    shell->updates_received = received;
    if (changed) {
        SDL_LockMutex(shell->updates.mutex);
        UpdateState state = shell->updates.state;
        snprintf(shell->updates_new, sizeof(shell->updates_new), "%s", state == UPDATE_CURRENT || state == UPDATE_IDLE ? "" : shell->updates.offer.version);
        SDL_UnlockMutex(shell->updates.mutex);
    }
    return update_tell(shell) || changed;
}

static void device_activate(Shell *shell, const Item *item) {
    Dialog *dialog;
    char label[64], current[16];
    SDL_DisplayMode mode;
    switch (item->id) {
        case SET_USB:
            if (item->index >= shell->usb_count || shell->usb_leaving[0]) break;
            dialog = dialog_open(shell, DIALOG_LIST, SET_USB, shell->usb[item->index].title, T("Çıkarınca içindeki filmler listeden kalkar"));
            snprintf(dialog->values[0], sizeof(dialog->values[0]), "%.23s", shell->usb[item->index].name);
            dialog_option(dialog, T("Güvenle Çıkar"));
            dialog_option(dialog, T("Vazgeç"));
            break;
        case SET_DISPLAY:
            settings_text("display_mode", current, sizeof(current));
            dialog = dialog_open(shell, DIALOG_LIST, SET_DISPLAY, T("Görüntü Modu"), T("Otomatik çoğu televizyonda en iyisidir"));
            dialog->active = 0;
            strcpy(dialog->values[0], "auto");
            dialog_option(dialog, T("Otomatik"));
            for (int i = 0; i < COUNT_OF(display_modes); ++i) {
                if (!display_find(display_modes[i], &mode)) continue;
                if (strcmp(display_modes[i], current) == 0) dialog->active = dialog->count;
                strcpy(dialog->values[dialog->count], display_modes[i]);
                display_label(display_modes[i], label, sizeof(label));
                dialog_option(dialog, label);
            }
            dialog_select(dialog, dialog->active);
            break;
        case SET_UPDATE: {
            SDL_LockMutex(shell->updates.mutex);
            UpdateState state = shell->updates.state;
            UpdateOffer offer = shell->updates.offer;
            SDL_UnlockMutex(shell->updates.mutex);
            if (state == UPDATE_CHECKING || state == UPDATE_FETCHING || state == UPDATE_INSTALLING) break;
            if (state != UPDATE_FOUND && state != UPDATE_DAMAGED) {
                updates_ask(&shell->updates, 1);
                break;
            }
            char title[96];
            snprintf(title, sizeof(title), T("FOS TV %s kurulsun mu?"), offer.version);
            dialog_confirm(shell, SET_UPDATE, title, T("Birkaç dakika sürebilir. Bu sırada cihazı kapatma."), T("İndir ve Kur"));
            break;
        }
        case SET_UPDATE_BACK:
            dialog_confirm(shell, SET_UPDATE_BACK, T("Önceki sürüme dönülsün mü?"), T("Ayarların ve dosyaların kalır."), T("Geri Dön"));
            break;
        default: break;
    }
}

static void device_accept(Shell *shell, const Dialog *done) {
    const char *value = done->values[done->selected];
    char current[16];
    switch (done->id) {
        case SET_USB:
            if (done->selected == 0 && shell->disc.job.child > 0 && shell->disc.order.place == PLACE_USB && strcmp(shell->disc.order.name, done->values[0]) == 0)
                notice(shell, T("Bu belleğe kopyalama sürüyor."));
            else if (done->selected == 0 && !usb_eject(shell, done->values[0])) notice(shell, T("USB bellek çıkarılamadı."));
            break;
        case SET_DISPLAY:
            if (!settings_text("display_mode", current, sizeof(current))) strcpy(current, "auto");
            if (strcmp(value, current) == 0) break;
            if (settings_save_text("display_try", value)) display_restart(shell);
            else notice(shell, T("Ayar kaydedilemedi."));
            break;
        case SET_DISPLAY_KEEP:
            shell->display_until = 0;
            if (done->selected != 0) display_restart(shell);
            else if (!settings_save_text("display_mode", shell->display_trial)) notice(shell, T("Ayar kaydedilemedi."));
            break;
        case SET_UPDATE: if (done->selected == 1) updates_ask(&shell->updates, 2); break;
        case SET_UPDATE_BACK: if (done->selected == 1) updates_ask(&shell->updates, 3); break;
        default: break;
    }
}

#endif
