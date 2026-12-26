#ifndef FOS_QUICK_H
#define FOS_QUICK_H

/*
 * The panel of the power key: turn off, the settings that are needed most, and who is watching.
 * It lies over whatever is on the screen, also over a film, which goes on. Included by main.c after profile_ui.h.
 */

#define QUICK_W 400
#define QUICK_X (PAGE_RIGHT - QUICK_W)
#define QUICK_TOP 84
#define QUICK_GAP 12
#define QUICK_HALF ((QUICK_W - QUICK_GAP) / 2)
#define QUICK_PILL 76
#define QUICK_ROUND 64
#define QUICK_FACE 52
#define QUICK_WHO_H 126
#define QUICK_LIMIT (10 + PROFILE_LIMIT)

typedef enum { QUICK_POWER, QUICK_NETWORK, QUICK_SLEEP, QUICK_BLUETOOTH, QUICK_THEME, QUICK_RESTART, QUICK_SAVER, QUICK_SEARCH, QUICK_SETTINGS, QUICK_PROFILE, QUICK_ADD } QuickKind;

typedef struct {
    QuickKind kind;
    int profile;
    SDL_Rect box;
} QuickItem;

/* A child gets no settings, and none of the ways into them. */
static int quick_items(const Shell *shell, QuickItem *items, int *who_y) {
    static const QuickKind adult[] = {QUICK_NETWORK, QUICK_SLEEP, QUICK_BLUETOOTH, QUICK_THEME}, child[] = {QUICK_SLEEP, QUICK_SAVER};
    static const QuickKind rounds[] = {QUICK_RESTART, QUICK_SAVER, QUICK_SEARCH, QUICK_SETTINGS};
    const QuickKind *pills = profile_child ? child : adult;
    const int right = QUICK_X + QUICK_HALF + QUICK_GAP, line = QUICK_PILL + QUICK_GAP;
    int count = 0, y = QUICK_TOP;
    items[count++] = (QuickItem){QUICK_POWER, 0, {QUICK_X, y, QUICK_HALF, QUICK_PILL + line}};
    for (int i = 0; i < 2; ++i) items[count++] = (QuickItem){pills[i], 0, {right, y + line * i, QUICK_HALF, QUICK_PILL}};
    y += line * 2;
    if (!profile_child) {
        for (int i = 0; i < 2; ++i) items[count++] = (QuickItem){pills[2 + i], 0, {i ? right : QUICK_X, y, QUICK_HALF, QUICK_PILL}};
        y += line;
        const int width = (QUICK_W - 3 * QUICK_GAP) / 4;
        for (int i = 0; i < 4; ++i) items[count++] = (QuickItem){rounds[i], 0, {QUICK_X + (width + QUICK_GAP) * i, y, width, QUICK_ROUND}};
        y += QUICK_ROUND + 34; /* With room for the name of the one that has the focus. */
    }
    *who_y = y;
    const ProfileList *all = &shell->who.all;
    int faces = all->count + (!profile_child && all->count < PROFILE_LIMIT);
    for (int i = 0; i < faces; ++i)
        items[count++] = (QuickItem){i < all->count ? QUICK_PROFILE : QUICK_ADD, i, {QUICK_X + 19 + 62 * i, y + 54, QUICK_FACE, QUICK_FACE}};
    return count;
}

static void quick_open(Shell *shell) {
    QuickUi *quick = &shell->quick;
    quick->open = true;
    quick->at = quick->old = 0;
    quick->opened = quick->changed = SDL_GetTicks64();
    quick->closed = 0;
    motion_start(shell);
}

static void quick_close(Shell *shell) {
    if (!shell->quick.open) return;
    shell->quick.open = false;
    shell->quick.closed = SDL_GetTicks64();
    motion_start(shell);
}

/* To a page, out of everything that covers it. */
static void quick_leave(Shell *shell) {
    quick_close(shell);
    handle_key(shell, SDLK_HOME);
}

static void quick_settings(Shell *shell, int tab) {
    quick_leave(shell);
    shell->settings_tab = tab;
    page_open(shell, PAGE_SETTINGS, 1);
}

static void quick_ask(Shell *shell, int id) {
    item_activate(shell, &(Item){.id = id});
}

static void quick_enter(Shell *shell, const QuickItem *item) {
    switch (item->kind) {
        case QUICK_POWER:
            /* Two keys turn the device off, unless that would break something. */
            if (shell->tv.record.thread || disc_busy(&shell->disc) || shell->updates.state == UPDATE_INSTALLING) {
                quick_ask(shell, SET_POWEROFF);
                break;
            }
            shell->power_request = FOS_EXIT_POWEROFF;
            shell->running = false;
            break;
        case QUICK_NETWORK: quick_settings(shell, 0); break;
        case QUICK_BLUETOOTH: quick_settings(shell, 1); break;
        case QUICK_SETTINGS: quick_settings(shell, 0); break;
        case QUICK_SLEEP: quick_ask(shell, SET_SLEEP); break;
        case QUICK_RESTART: quick_ask(shell, SET_RESTART); break;
        case QUICK_THEME:
            shell->options.theme = (shell->options.theme + 1) % THEME_COUNT;
            option_save(shell, "theme", shell->options.theme);
            theme_update(shell);
            break;
        case QUICK_SAVER:
            /* What plays would keep the screen awake. */
            if (shell->player.active || shell->web.open || shell->games.open || shell->cast.open || shell->photo.open) quick_leave(shell);
            shell->quick.open = false;
            shell->saver = true;
            photo_saver_start(shell);
            break;
        case QUICK_SEARCH:
            quick_leave(shell);
            find_open(shell);
            break;
        case QUICK_PROFILE:
            if (shell->who.all.list[item->profile].id == settings_profile) quick_close(shell);
            else who_choose(shell, item->profile);
            break;
        case QUICK_ADD: profile_activate(shell, &(Item){.id = SET_PROFILE_ADD}); break;
    }
}

/* The nearest item in a direction. One that lies straight ahead comes before all others. */
static int quick_next(const QuickItem *items, int count, int at, int dx, int dy) {
    const SDL_Rect *from = &items[at].box;
    int best = at, least = INT_MAX;
    for (int i = 0; i < count; ++i) {
        const SDL_Rect *to = &items[i].box;
        int ahead = dx > 0 ? to->x - from->x - from->w : dx < 0 ? from->x - to->x - to->w : dy > 0 ? to->y - from->y - from->h : from->y - to->y - to->h;
        if (i == at || ahead < 0) continue;
        int start = dx ? SDL_max(from->y, to->y) : SDL_max(from->x, to->x);
        int end = dx ? SDL_min(from->y + from->h, to->y + to->h) : SDL_min(from->x + from->w, to->x + to->w);
        int aside = dx ? abs(2 * (from->y - to->y) + from->h - to->h) : abs(2 * (from->x - to->x) + from->w - to->w);
        if (dx && end <= start) continue; /* Left and right stay in the line. */
        int far = ahead * 16 + aside + (end <= start ? 2000 : 0);
        if (far < least) least = far, best = i;
    }
    return best;
}

static bool quick_key(Shell *shell, SDL_Keycode key) {
    QuickUi *quick = &shell->quick;
    QuickItem items[QUICK_LIMIT];
    int who_y, count = quick_items(shell, items, &who_y);
    if (quick->at >= count) quick->at = count - 1;
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        quick_close(shell);
        return true;
    }
    if (is_enter(key)) {
        quick_enter(shell, &items[quick->at]);
        return true;
    }
    int next = key == SDLK_LEFT ? quick_next(items, count, quick->at, -1, 0) : key == SDLK_RIGHT ? quick_next(items, count, quick->at, 1, 0) :
               key == SDLK_UP ? quick_next(items, count, quick->at, 0, -1) : key == SDLK_DOWN ? quick_next(items, count, quick->at, 0, 1) : quick->at;
    if (next == quick->at) return false;
    quick->old = quick->at;
    quick->at = next;
    quick->changed = SDL_GetTicks64();
    motion_start(shell);
    return true;
}

/* The power key. The first setup and the question who is watching keep the plain question. */
static void quick_power(Shell *shell) {
    if (shell->dialog.kind) dialog_key(shell, SDLK_ESCAPE);
    if (shell->dialog.kind) dialog_close(shell);
    if (shell->setup || shell->who.open) quick_ask(shell, SET_POWEROFF);
    else if (shell->quick.open) quick_close(shell);
    else quick_open(shell);
}

/* Drawing */

static void quick_plate(Shell *shell, const SDL_Rect *box, float y, int radius, float focus, float alpha) {
    const float grow = 0.035f * focus, x = (float)box->x;
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, box->w, box->h, radius, theme.glow, theme.glow, grow, focus * alpha);
    if (focus < 0.99f) {
        art_shape(&shell->art, SPRITE_PANEL, x, y, box->w, box->h, radius, theme.sheet_top, theme.sheet_bottom, grow, 0.94f * alpha);
        art_shape(&shell->art, SPRITE_RING, x, y, box->w, box->h, radius, theme.chip, theme.chip, grow, alpha);
    }
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_PANEL, x, y, box->w, box->h, radius, bright_top, bright_bottom, grow, focus * alpha);
}

/* What a pill says, and whether its sign is lit. */
static bool quick_state(Shell *shell, QuickKind kind, Icon *icon, const char **name, char *value, size_t size) {
    value[0] = '\0';
    if (kind == QUICK_NETWORK) {
        bool wifi = shell->wifi_view.current[0], online = shell->system.interface_name[0], cable = online && strncmp(shell->system.interface_name, "wl", 2) != 0;
        *icon = cable ? ICON_GLOBE : ICON_WIFI;
        *name = cable ? "Ethernet" : T("Wi-Fi");
        snprintf(value, size, "%s", cable ? T("Bağlı") : wifi ? shell->wifi_view.current : online ? T("Bağlı") : shell->options.wifi ? T("Bağlı değil") : T("Kapalı"));
        return online;
    }
    if (kind == QUICK_BLUETOOTH) {
        const BluetoothDevice *device = NULL;
        for (int i = 0; i < shell->bluetooth_view.count && !device; ++i) if (shell->bluetooth_view.devices[i].connected) device = &shell->bluetooth_view.devices[i];
        *icon = ICON_BLUETOOTH;
        *name = T("Bluetooth");
        snprintf(value, size, "%s", !shell->options.bluetooth ? T("Kapalı") : device ? device->name : T("Bağlı değil"));
        return shell->options.bluetooth;
    }
    if (kind == QUICK_SLEEP) {
        *icon = ICON_CLOCK;
        *name = T("Uyku");
        if (!shell->sleep_at) minutes_label(0, value, size);
        else snprintf(value, size, T("%ld dakika kaldı"), shell->sleep_at > SDL_GetTicks64() ? (long)((shell->sleep_at - SDL_GetTicks64()) / 60000) + 1 : 0L);
        return shell->sleep_at != 0;
    }
    if (kind == QUICK_THEME) {
        *icon = shell->light ? ICON_SUN : ICON_MOON;
        *name = T("Tema");
        snprintf(value, size, "%s", T(themes[shell->options.theme]));
        return shell->light;
    }
    *icon = kind == QUICK_RESTART ? ICON_RESTART : kind == QUICK_SAVER ? ICON_PHOTO : kind == QUICK_SEARCH ? ICON_SEARCH : ICON_GEAR;
    *name = kind == QUICK_RESTART ? T("Yeniden Başlat") : kind == QUICK_SAVER ? T("Ekran Koruyucu") : kind == QUICK_SEARCH ? T("Ara") : T("Ayarlar");
    return false;
}

static void draw_quick_face(Shell *shell, const QuickItem *item, float y, float focus, float alpha) {
    const float x = (float)item->box.x, grow = 0.1f * focus;
    const int size = QUICK_FACE;
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, size, size, size / 2, theme.glow, theme.glow, grow, focus * alpha);
    if (item->kind == QUICK_ADD) {
        art_shape(&shell->art, SPRITE_PANEL, x, y, size, size, size / 2, theme.chip, theme.chip, grow, alpha);
        if (focus > 0.01f) art_shape(&shell->art, SPRITE_PANEL, x, y, size, size, size / 2, bright_top, bright_bottom, grow, focus * alpha);
        art_icon(&shell->art, ICON_PLUS, x + 15, y + 15, 22, focus > 0.5f ? ink : theme.strong, alpha);
        return;
    }
    const Profile *profile = &shell->who.all.list[item->profile];
    draw_avatar(shell, profile, x, y, size, grow, alpha);
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, size, size, size / 2, theme.strong, theme.strong, grow, focus * alpha);
    if (profile->id != settings_profile) return;
    art_shape(&shell->art, SPRITE_PANEL, x + 35, y + 35, 20, 20, 10, bright_top, bright_bottom, 0, alpha);
    art_icon(&shell->art, ICON_CHECK, x + 38, y + 38, 14, ink, alpha);
}

static void draw_quick(Shell *shell) {
    static const SDL_Color lit_top = {74, 156, 255, 255}, lit_bottom = {28, 104, 240, 255}, shut_top = {255, 112, 92, 255}, shut_bottom = {226, 52, 48, 255};
    QuickUi *quick = &shell->quick;
    QuickItem items[QUICK_LIMIT];
    int who_y, count = quick_items(shell, items, &who_y);
    /* A film below does not leave time for motion. */
    bool still = shell->lite || shell->self_test || shell->player.active;
    float ease = still ? 1 : art_ease(quick->changed, 170.0f), shown = still ? 1 : art_ease(quick->opened, 240.0f);
    if (!quick->open) {
        shown = still ? 0 : 1 - art_ease(quick->closed, 150.0f);
        if (shown <= 0) {
            quick->closed = 0;
            return;
        }
    }
    if (ease < 1 || shown < 1) shell->animating = true;
    if (quick->at >= count) quick->at = count - 1;
    theme_use(page_light(shell));
    SDL_Color veil = theme.veil;
    veil.a = (Uint8)((float)veil.a * 0.66f * shown);
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, veil);
    const float rise = -14 * (1 - shown);
    const SDL_Rect sheet = {QUICK_X, who_y, QUICK_W, QUICK_WHO_H};
    quick_plate(shell, &sheet, (float)who_y + rise, 30, 0, shown);
    text(shell, FONT_HEAD, T("Kim izliyor?"), QUICK_X + 22, (float)who_y + 28 + rise, 0, 190, theme.strong, shown);
    const QuickItem *current = &items[quick->at];
    const char *watcher = current->kind == QUICK_ADD ? T("Profil Ekle") : profile_name(current->kind == QUICK_PROFILE ? &shell->who.all.list[current->profile] : profile_now(shell));
    text(shell, FONT_SMALL, watcher, PAGE_RIGHT - 22, (float)who_y + 28 + rise, 1, 180, theme.soft, shown);
    for (int i = 0; i < count; ++i) {
        const QuickItem *item = &items[i];
        const SDL_Rect *box = &item->box;
        float focus = i == quick->at ? quick->old == i ? 1 : ease : i == quick->old ? 1 - ease : 0;
        float x = (float)box->x, y = (float)box->y + rise, middle = x + (float)box->w / 2;
        bool covered = focus > 0.5f;
        SDL_Color strong = covered ? ink : theme.strong, soft = covered ? quiet_ink : theme.soft;
        if (item->kind == QUICK_PROFILE || item->kind == QUICK_ADD) {
            draw_quick_face(shell, item, y, focus, shown);
            continue;
        }
        bool pill = box->h == QUICK_PILL;
        quick_plate(shell, box, y, item->kind == QUICK_POWER ? 40 : pill ? 30 : QUICK_ROUND / 2, focus, shown);
        if (item->kind == QUICK_POWER) {
            art_shape(&shell->art, SPRITE_PANEL, middle - 40, y + 22, 80, 80, 40, shut_top, shut_bottom, 0, shown);
            art_icon(&shell->art, ICON_POWER, middle - 22, y + 40, 44, white, shown);
            text(shell, FONT_HEAD, T("Kapat"), middle, y + 131, 0.5f, box->w - 20, strong, shown);
            continue;
        }
        Icon icon;
        const char *name;
        char value[120];
        bool lit = quick_state(shell, item->kind, &icon, &name, value, sizeof(value));
        if (!pill) {
            art_icon(&shell->art, icon, middle - 13, y + 19, 26, strong, shown);
            if (i == quick->at) {
                /* On a plate of its own, because anything can lie below. */
                int width = (int)text_width(shell, FONT_SMALL, name) + 24;
                float left = SDL_clamp(middle - (float)width / 2, (float)QUICK_X, (float)(PAGE_RIGHT - width));
                art_shape(&shell->art, SPRITE_PANEL, left, y + QUICK_ROUND + 5, width, 24, 12, theme.sheet_top, theme.sheet_top, 0, shown * ease);
                text(shell, FONT_SMALL, name, left + (float)width / 2, y + QUICK_ROUND + 17, 0.5f, 0, theme.strong, shown * ease);
            }
            continue;
        }
        SDL_Color plate = covered ? (SDL_Color){18, 18, 22, 26} : theme.chip;
        art_shape(&shell->art, SPRITE_PANEL, x + 14, y + 18, 40, 40, 20, lit ? lit_top : plate, lit ? lit_bottom : plate, 0, shown);
        art_icon(&shell->art, icon, x + 24, y + 28, 20, lit ? white : strong, shown);
        text(shell, value[0] ? FONT_HEAD : FONT_SMALL, name, x + 64, y + (value[0] ? 27.0f : 38.0f), 0, box->w - 70, strong, shown);
        text(shell, FONT_SMALL, value, x + 64, y + 51, 0, box->w - 70, soft, shown);
    }
}

#endif
