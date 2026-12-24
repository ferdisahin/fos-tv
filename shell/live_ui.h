#ifndef FOS_LIVE_UI_H
#define FOS_LIVE_UI_H

/*
 * The live TV page and live playback. A list of sections on the left chooses which
 * channels are shown on the right. Included by main.c after settings.h.
 */

#define TV_SIDE_W 276
#define TV_SECTION_SEARCH 0
#define TV_SECTION_FAVORITES 1
#define TV_SECTION_ALL 2
#define TV_SECTION_RECORDINGS 3
#define TV_SECTION_LISTS 4
#define TV_SECTION_GROUPS 5
#define TV_ZAP_MS 350

static void tv_recordings_load(Shell *shell);
static void tv_record_news(Shell *shell);

/* The groups of the world list are countries. */
static const char *tv_group(const char *group) {
    const char *name = country_name(group);
    return name ? name : group;
}

static int tv_section_count(const Shell *shell) {
    if (profile_child) return TV_SECTION_LISTS; /* Neither the lists nor the names of all groups. */
    return TV_SECTION_GROUPS + (shell->tv.list ? shell->tv.list->group_count : 0);
}

/* Favourites */

static bool tv_favorite(const Shell *shell, uint64_t key) {
    for (int i = 0; i < shell->tv.favorite_count; ++i) if (shell->tv.favorites[i] == key) return true;
    return false;
}

/* The first profile keeps them beside the lists. */
static bool tv_favorites_path(char *path, size_t size) {
    return settings_profile ? settings_place("favorites", path, size, true) : live_path(path, size, "favorites");
}

static void tv_favorites_load(Shell *shell) {
    char path[PATH_MAX];
    unsigned long long key;
    FILE *file = tv_favorites_path(path, sizeof(path)) ? fopen(path, "r") : NULL;
    shell->tv.favorite_count = 0;
    while (file && shell->tv.favorite_count < TV_FAVORITES && fscanf(file, "%llx", &key) == 1)
        shell->tv.favorites[shell->tv.favorite_count++] = key;
    if (file) fclose(file);
}

static void tv_favorite_toggle(Shell *shell, uint64_t key) {
    LiveUi *tv = &shell->tv;
    int found = -1;
    for (int i = 0; i < tv->favorite_count; ++i) if (tv->favorites[i] == key) found = i;
    if (found >= 0) memmove(tv->favorites + found, tv->favorites + found + 1, (size_t)(--tv->favorite_count - found) * sizeof(key));
    else if (tv->favorite_count < TV_FAVORITES) tv->favorites[tv->favorite_count++] = key;
    static char text[TV_FAVORITES * 17 + 1];
    int length = 0;
    for (int i = 0; i < tv->favorite_count; ++i)
        length += snprintf(text + length, sizeof(text) - (size_t)length, "%016llx\n", (unsigned long long)tv->favorites[i]);
    char path[PATH_MAX];
    if (!tv_favorites_path(path, sizeof(path)) || !live_write(path, text, (size_t)length)) notice(shell, T("Favoriler kaydedilemedi."));
    else notice(shell, found >= 0 ? T("Favorilerden çıkarıldı.") : T("Favorilere eklendi."));
}

/* Channels of the chosen section */

static void tv_select(Shell *shell, int selected) {
    LiveUi *tv = &shell->tv;
    tv->selected = selected >= tv->shown_count ? tv->shown_count - 1 : selected;
    if (tv->selected < 0) tv->selected = 0;
    int limit = tv->shown_count - TV_ROWS;
    if (tv->selected < tv->scroll) tv->scroll = tv->selected;
    if (tv->selected >= tv->scroll + TV_ROWS) tv->scroll = tv->selected - TV_ROWS + 1;
    if (tv->scroll > limit) tv->scroll = limit;
    if (tv->scroll < 0) tv->scroll = 0;
}

/* The key of the chosen channel, or 0. */
static uint64_t tv_chosen(const LiveUi *tv) {
    return tv->shown_count && tv->section != TV_SECTION_RECORDINGS ? tv->list->channels[tv->shown[tv->selected]].key : 0;
}

static void tv_filter(Shell *shell, uint64_t keep) {
    LiveUi *tv = &shell->tv;
    const LiveList *list = tv->list;
    char wanted[128], name[256];
    tv->shown_count = 0;
    text_fold(tv->search, wanted, sizeof(wanted));
    int selected = 0;
    if (tv->section == TV_SECTION_RECORDINGS) {
        if (!tv->shown) tv->shown = malloc(RECORDINGS * sizeof(*tv->shown));
        for (int i = 0; tv->shown && i < tv->recording_count; ++i)
            if (!profile_child || kids_channel(shell, tv->recordings[i].key)) tv->shown[tv->shown_count++] = i;
        list = NULL;
    }
    for (int i = 0; list && tv->shown && i < list->count; ++i) {
        const Channel *channel = &list->channels[i];
        bool match = tv->section == TV_SECTION_ALL;
        if (tv->section == TV_SECTION_FAVORITES) match = tv_favorite(shell, channel->key);
        else if (tv->section == TV_SECTION_SEARCH) {
            if (wanted[0]) text_fold(channel->name, name, sizeof(name));
            match = wanted[0] && strstr(name, wanted);
        } else if (tv->section >= TV_SECTION_GROUPS) match = channel->group_index == tv->section - TV_SECTION_GROUPS;
        if (!match || (profile_child && !kids_channel(shell, channel->key))) continue;
        if (channel->key == keep) selected = tv->shown_count;
        tv->shown[tv->shown_count++] = i;
    }
    tv->scroll = 0;
    tv_select(shell, selected);
    shell->list_y = (Spring){list_target(shell), 0};
}

static void tv_section(Shell *shell, int section) {
    LiveUi *tv = &shell->tv;
    int count = tv_section_count(shell);
    tv->section = section < 0 ? 0 : section >= count ? count - 1 : section;
    int scroll = tv->section_scroll;
    if (tv->section < tv->section_scroll) tv->section_scroll = tv->section;
    if (tv->section >= tv->section_scroll + TV_ROWS) tv->section_scroll = tv->section - TV_ROWS + 1;
    if (scroll != tv->section_scroll) tv->section_y = (Spring){tv_section_target(shell), 0};
    if (tv->section == TV_SECTION_RECORDINGS) tv_recordings_load(shell);
    tv_filter(shell, 0);
}

/* Take over news from the live TV threads. Returns true if anything changed. */
static bool tv_sync(Shell *shell) {
    LiveUi *tv = &shell->tv;
    int version = SDL_AtomicGet(&shell->live.version);
    if (version == tv->version || !shell->live.mutex) return false;
    tv->version = version;
    tv_record_news(shell);
    LiveList *list = NULL;
    Guide *guide = NULL;
    SDL_LockMutex(shell->live.mutex);
    /* The channel being watched belongs to the current list, so a new one has to wait. */
    if (shell->live.list && !tv->playing) {
        list = shell->live.list;
        shell->live.list = NULL;
    }
    if (shell->live.guide && !shell->live.list) {
        guide = shell->live.guide;
        shell->live.guide = NULL;
    }
    tv->loading = shell->live.loading;
    for (int i = 0; i < shell->live.logo_count; ++i) {
        LogoSlot *slot = NULL;
        for (int j = 0; j < TV_LOGOS; ++j) if (tv->logos[j].key == shell->live.logos[i].key) slot = &tv->logos[j];
        if (slot && !slot->surface) slot->surface = shell->live.logos[i].surface;
        else SDL_FreeSurface(shell->live.logos[i].surface);
    }
    shell->live.logo_count = 0;
    SDL_CondBroadcast(shell->live.condition);
    SDL_UnlockMutex(shell->live.mutex);
    if (list) {
        uint64_t keep = tv_chosen(tv);
        char group[256] = "";
        if (tv->list && tv->section >= TV_SECTION_GROUPS)
            snprintf(group, sizeof(group), "%.255s", tv->list->groups[tv->section - TV_SECTION_GROUPS]);
        int *shown = realloc(tv->shown, ((size_t)list->count + 1 + RECORDINGS) * sizeof(*shown));
        if (!shown) {
            live_list_free(list);
            live_guide_free(guide);
            return false;
        }
        tv->shown = shown;
        live_list_free(tv->list);
        live_guide_free(tv->guide);
        tv->guide = NULL;
        tv->list = list;
        if (tv->section >= TV_SECTION_GROUPS) {
            tv->section = TV_SECTION_ALL;
            for (int i = 0; i < list->group_count; ++i) if (strcmp(list->groups[i], group) == 0) tv->section = TV_SECTION_GROUPS + i;
        }
        int section = tv->section;
        tv_section(shell, section);
        tv_filter(shell, keep);
        if (!tv->shown_count) tv->side = false;
        shell->find.stale = true;
        if (list->failed) notice(shell, T("Bir kanal listesi alınamadı. Son kayıtlı hâli kullanılıyor."));
    }
    if (guide) {
        live_guide_free(tv->guide);
        tv->guide = guide;
        shell->find.stale = true;
    }
    return true;
}

static void tv_free(Shell *shell) {
    LiveUi *tv = &shell->tv;
    record_end(&tv->shift);
    if (tv->shift.folder[0]) record_remove(tv->shift.folder);
    record_end(&tv->record);
    if (tv->shift.mutex) SDL_DestroyMutex(tv->shift.mutex);
    if (tv->record.mutex) SDL_DestroyMutex(tv->record.mutex);
    free(tv->recordings);
    for (int i = 0; i < TV_LOGOS; ++i) {
        SDL_FreeSurface(tv->logos[i].surface);
        if (tv->logos[i].texture) SDL_DestroyTexture(tv->logos[i].texture);
    }
    live_list_free(tv->list);
    live_guide_free(tv->guide);
    free(tv->shown);
    memset(tv, 0, sizeof(*tv));
}

/* Drawing */

static void time_text(const Shell *shell, time_t moment, char *value, size_t size) {
    struct tm *local = localtime(&moment);
    if (!local) snprintf(value, size, "--:--");
    else if (shell->options.clock12)
        snprintf(value, size, "%s %d:%02d", local->tm_hour < 12 ? T("ÖÖ") : T("ÖS"), local->tm_hour % 12 ? local->tm_hour % 12 : 12, local->tm_min);
    else snprintf(value, size, "%02d:%02d", local->tm_hour, local->tm_min);
}

/* A channel logo, or a coloured plate with initials. */
static void tv_logo(Shell *shell, const Channel *channel, float x, float y, int w, int h, float grow) {
    LiveUi *tv = &shell->tv;
    const int radius = h > 160 ? 24 : h > 80 ? 16 : 8;
    const float edge = h > 80 ? h * 0.22f : 8;
    if (channel->logo[0] && live_web(channel->logo)) {
        uint64_t key = catalog_key(channel->logo, 0);
        LogoSlot *slot = NULL, *oldest = &tv->logos[0];
        for (int i = 0; i < TV_LOGOS && !slot; ++i) {
            if (tv->logos[i].key == key) slot = &tv->logos[i];
            else if (tv->logos[i].used < oldest->used) oldest = &tv->logos[i];
        }
        if (!slot) {
            slot = oldest;
            SDL_FreeSurface(slot->surface);
            if (slot->texture) SDL_DestroyTexture(slot->texture);
            *slot = (LogoSlot){.key = key};
            logo_request(&shell->live, key, channel->logo);
        }
        slot->used = ++tv->logo_order;
        if (slot->surface && !slot->texture) {
            /* Choose a plate that the logo stands out from. */
            unsigned long light = 0, weight = 0;
            for (int row = 0; row < LOGO_H; ++row) {
                const Uint8 *p = (const Uint8 *)slot->surface->pixels + row * slot->surface->pitch;
                for (int column = 0; column < LOGO_W; ++column, p += 4) {
                    light += (unsigned long)(p[0] + p[1] * 2 + p[2]) / 4 * p[3];
                    weight += p[3];
                }
            }
            slot->bright = weight && light / weight > 120;
            slot->texture = SDL_CreateTextureFromSurface(shell->renderer, slot->surface);
            if (slot->texture) SDL_SetTextureScaleMode(slot->texture, SDL_ScaleModeLinear);
        }
        if (slot->texture) {
            static const SDL_Color dark = {26, 26, 32, 255}, light = {232, 232, 236, 255};
            SDL_Color plate = slot->bright ? dark : light;
            art_shape(&shell->art, SPRITE_PANEL, x, y, w, h, radius, plate, plate, grow, 1);
            float inner = (h - edge) / LOGO_H * (1 + grow);
            if (LOGO_W * inner > (w - edge) * (1 + grow)) inner = (w - edge) * (1 + grow) / LOGO_W;
            SDL_FRect target = {x + (w - LOGO_W * inner) / 2, y + (h - LOGO_H * inner) / 2, LOGO_W * inner, LOGO_H * inner};
            SDL_RenderCopyF(shell->renderer, slot->texture, NULL, &target);
            return;
        }
    }
    static const SDL_Color shades[][2] = {
        {{170, 58, 58, 255}, {110, 30, 38, 255}}, {{54, 98, 168, 255}, {30, 58, 110, 255}},
        {{44, 130, 118, 255}, {24, 78, 76, 255}}, {{118, 72, 172, 255}, {70, 42, 112, 255}},
        {{176, 104, 44, 255}, {112, 62, 26, 255}}, {{70, 78, 98, 255}, {42, 48, 62, 255}},
    };
    const SDL_Color *shade = shades[live_hash(channel->group) % 6];
    art_shape(&shell->art, SPRITE_PANEL, x, y, w, h, radius, shade[0], shade[1], grow, 1);
    /* The first letter of up to three words, with numbers kept whole. */
    char label[16] = "";
    size_t used = 0;
    bool start = true;
    for (const char *c = channel->name; *c && used + 5 < sizeof(label) && used < 5; ++c) {
        bool letter = (*c & 0x80) || isalnum((unsigned char)*c);
        if (letter && (start || isdigit((unsigned char)*c))) {
            label[used++] = *c;
            while ((c[1] & 0xc0) == 0x80 && used + 1 < sizeof(label)) label[used++] = *++c;
        }
        start = !letter;
    }
    label[used] = '\0';
    text(shell, h > 160 ? FONT_HERO : h > 80 ? FONT_TITLE : FONT_SMALL, label, x + w / 2.0f, y + h / 2.0f, 0.5f, w - 8, white, 1);
}

static void tv_channel_row(Shell *shell, int channel, float y, bool covered) {
    LiveUi *tv = &shell->tv;
    const Channel *item = &tv->list->channels[channel];
    SDL_Color color = covered ? ink : theme.strong, quiet = covered ? quiet_ink : theme.soft;
    char value[64], from[24];
    snprintf(value, sizeof(value), "%d", channel + 1);
    text(shell, FONT_SMALL, value, SIDE_X + 46, y + 26, 1, 0, covered ? quiet_ink : theme.muted, 1);
    tv_logo(shell, item, SIDE_X + 58, y + 7, 64, 38, 0);
    int64_t now = (int64_t)time(NULL);
    const Programme *next, *programme = live_programme(tv->guide, channel, now, &next);
    float right = SIDE_X + SIDE_W - 20;
    if (tv_favorite(shell, item->key)) {
        art_icon(&shell->art, ICON_STAR, right - 18, y + 17, 18, covered ? ink : theme.amber, 1);
        right -= 32;
    }
    if (record_active(&tv->record) && tv->record.channel == item->key) {
        static const SDL_Color red = {214, 52, 52, 255};
        art_shape(&shell->art, SPRITE_PANEL, right - 16, y + 19, 14, 14, 7, red, red, 0, 1);
        right -= 32;
    }
    if (kids_known(shell) && kids_channel(shell, item->key)) {
        art_icon(&shell->art, ICON_KIDS, right - 19, y + 16, 20, covered ? ink : theme.amber, 1);
        right -= 32;
    }
    if (programme) {
        fill(shell->renderer, (int)right - 110, (int)y + 25, 110, 3, covered ? (SDL_Color){190, 190, 198, 255} : theme.track);
        fill(shell->renderer, (int)right - 110, (int)y + 25,
             (int)(110 * (now - programme->start) / (programme->stop - programme->start)), 3, covered ? ink : theme.amber);
        time_text(shell, (time_t)programme->start, from, sizeof(from));
        right -= 124;
        right -= text(shell, FONT_SMALL, from, right, y + 26, 1, 0, quiet, 1) + 14;
    }
    int room = (int)(right - SIDE_X - 138);
    text(shell, FONT_BODY, item->name, SIDE_X + 138, y + (programme ? 17 : 26), 0, room, color, 1);
    if (programme) text(shell, FONT_SMALL, tv->guide->text + programme->title, SIDE_X + 138, y + 38, 0, room, quiet, 1);
}

static void tv_switch(Shell *shell, int position, int delay);
#include "record_ui.h"

static void draw_tv(Shell *shell) {
    LiveUi *tv = &shell->tv;
    bool focused = shell->row > 0;
    int count = tv_section_count(shell), channels = tv->list ? tv->list->count : 0;
    if (profile_child) for (int i = channels - 1; i >= 0; --i) channels -= !kids_channel(shell, tv->list->channels[i].key);
    text(shell, FONT_HERO, T("Canlı TV"), PAGE_X - 2, 132, 0, 0, theme.strong, 1);
    char value[160];
    snprintf(value, sizeof(value), tv->loading ? T("%d kanal · güncelleniyor…") : T("%d kanal"), channels);
    text(shell, FONT_BODY, value, PAGE_X + 3, 180, 0, 0, theme.soft, 1);

    for (int i = 0; i < TV_ROWS && tv->section_scroll + i < count; ++i)
        panel(shell, PAGE_X, FILE_TOP + (float)FILE_STEP * i, TV_SIDE_W, 52, 14, 0, 0, 0.40f);
    float marker = tv->section_y.value;
    bool left = focused && !tv->side;
    if (left) panel(shell, PAGE_X, marker, TV_SIDE_W, 52, 14, 1, 0, 1);
    else art_shape(&shell->art, SPRITE_PANEL, PAGE_X, marker, TV_SIDE_W, 52, 14, theme.chosen, theme.chosen, 0, 1);
    for (int i = 0; i < TV_ROWS && tv->section_scroll + i < count; ++i) {
        int section = tv->section_scroll + i;
        float y = FILE_TOP + (float)FILE_STEP * i;
        SDL_Color color = left && fabsf(marker - y) < 26 ? ink : theme.strong;
        bool lists = section == TV_SECTION_LISTS;
        Icon icon = section == TV_SECTION_SEARCH ? ICON_SEARCH : section == TV_SECTION_FAVORITES ? ICON_STAR :
                    section == TV_SECTION_ALL ? ICON_TV : section == TV_SECTION_RECORDINGS ? ICON_DISK : lists ? ICON_GEAR : ICON_LIST;
        const char *name = section == TV_SECTION_SEARCH ? T("Ara") : section == TV_SECTION_FAVORITES ? T("Favoriler") :
                           section == TV_SECTION_ALL ? T("Tüm Kanallar") : section == TV_SECTION_RECORDINGS ? T("Kayıtlar") : lists ? T("Kanal Listeleri") : tv_group(tv->list->groups[section - TV_SECTION_GROUPS]);
        art_icon(&shell->art, icon, PAGE_X + 20, y + 14, 24, color, 1);
        text(shell, FONT_BODY, name, PAGE_X + 62, y + 26, 0, TV_SIDE_W - 80, color, 1);
    }

    if (tv->section == TV_SECTION_SEARCH && tv->search[0]) snprintf(value, sizeof(value), T("“%.60s” için %d sonuç"), tv->search, tv->shown_count);
    else if (tv->shown_count) snprintf(value, sizeof(value), "%d / %d", tv->selected + 1, tv->shown_count);
    else value[0] = '\0';
    text(shell, FONT_BODY, value, PAGE_RIGHT, 180, 1, 0, theme.muted, 1);

    if (!tv->shown_count) {
        const char *title = T("Kanal yok"), *detail = profile_child ? T("Bir yetişkin kendi profilinden izin verince burada görünür.") : T("Kanal eklemek için Kanal Listeleri bölümünü aç.");
        if (tv->section == TV_SECTION_LISTS) {
            title = T("Kanal listelerini yönet");
            detail = T("Adresle veya USB bellekten liste ekle, listeleri yenile. Açmak için Enter'a bas.");
        } else if (tv->section == TV_SECTION_SEARCH) {
            title = tv->search[0] ? T("Sonuç bulunamadı") : T("Kanal ara");
            detail = T("Aramak için Enter'a bas.");
        } else if (tv->section == TV_SECTION_RECORDINGS) {
            title = T("Henüz kayıt yok");
            detail = profile_child ? "" : T("Bir kanalı izlerken Enter'a basıp Kaydet'i seç.");
        } else if (tv->section == TV_SECTION_FAVORITES && channels) {
            title = T("Henüz favori kanalın yok");
            detail = T("Bir kanalın üstündeyken sağ tuşa basıp favorilere ekleyebilirsin.");
        } else if (tv->loading) {
            title = T("Kanallar yükleniyor…");
            detail = T("Bu işlem listenin büyüklüğüne göre biraz sürebilir.");
        }
        panel(shell, SIDE_X, FILE_TOP, SIDE_W, 120, 18, 0, 0, 0.92f);
        art_icon(&shell->art, ICON_TV, SIDE_X + 32, FILE_TOP + 40, 40, theme.soft, 1);
        text(shell, FONT_HEAD, title, SIDE_X + 100, FILE_TOP + 47, 0, 720, theme.strong, 1);
        text(shell, FONT_SMALL, detail, SIDE_X + 100, FILE_TOP + 75, 0, 730, theme.muted, 1);
        return;
    }
    for (int i = 0; i < TV_ROWS && tv->scroll + i < tv->shown_count; ++i)
        panel(shell, SIDE_X, FILE_TOP + (float)FILE_STEP * i, SIDE_W, 52, 14, 0, 0, 0.40f);
    bool right = focused && tv->side;
    if (right) panel(shell, SIDE_X, shell->list_y.value, SIDE_W, 52, 14, 1, 0, 1);
    for (int i = 0; i < TV_ROWS && tv->scroll + i < tv->shown_count; ++i) {
        float y = FILE_TOP + (float)FILE_STEP * i;
        bool covered = right && fabsf(shell->list_y.value - y) < 26;
        if (tv->section == TV_SECTION_RECORDINGS) tv_recording_row(shell, &tv->recordings[tv->shown[tv->scroll + i]], y, covered);
        else tv_channel_row(shell, tv->shown[tv->scroll + i], y, covered);
    }
}

/* Text over several lines. Returns the height that was used. */
/* Where the next line of a text ends that is no wider than this. */
static const char *line_end(Shell *shell, int font, const char *value, int width) {
    char line[256];
    int extent = 0, count = 0;
    snprintf(line, sizeof(line), "%.255s", value);
    TTF_MeasureUTF8(font_for(shell, font, value), line, (int)(width * shell->art.scale), &extent, &count);
    const char *end = value, *space = NULL;
    while (*end && count-- > 0) {
        if (*end == ' ') space = end;
        bool wide = (unsigned char)*end >= 0xe3 && (unsigned char)*end < 0xf0;
        ++end;
        while ((*end & 0xc0) == 0x80) ++end;
        if (wide && strncmp(end, "，", 3) && strncmp(end, "。", 3) && strncmp(end, "、", 3)) space = end; /* Chinese has no spaces. */
    }
    return *end && *end != ' ' && space ? space : end;
}

static float paragraph(Shell *shell, int font, const char *value, float x, float y, int width, int lines, SDL_Color color, float alpha) {
    float step = font_sizes[font] * 1.4f, top = y;
    while (*value && lines-- > 0) {
        char line[256];
        const char *end = line_end(shell, font, value, width);
        /* The last line keeps the rest and is shortened with an ellipsis. */
        if (*end && !lines) snprintf(line, sizeof(line), "%.255s", value);
        else snprintf(line, sizeof(line), "%.*s", (int)(end - value), value);
        if (alpha > 0) text(shell, font, line, x, y, 0, width, color, alpha);
        value = end;
        while (*value == ' ') ++value;
        y += step;
    }
    return y - top;
}

static void draw_live(Shell *shell) {
    LiveUi *tv = &shell->tv;
    Player *player = &shell->player;
    SDL_Renderer *renderer = shell->renderer;
    const Channel *channel = &tv->list->channels[tv->channel];
    Uint64 ticks = SDL_GetTicks64();
    bool running = tv->started && tv->steady && !player->failed && !player->finished && !tv->zap_at && !tv->retry_at;
    if (tv->seek_to >= 0) fill(renderer, 0, 0, UI_WIDTH, UI_HEIGHT, (SDL_Color){0, 0, 0, 255});
    if (!running || player->buffering) {
        const char *status = tv->message[0] ? tv->message : player->buffering ? T("Yayın bekleniyor…") : T("Yayın açılıyor…");
        static const SDL_Color dark = {18, 18, 23, 235};
        art_shape(&shell->art, SPRITE_PANEL, 340, 306, 600, 84, 20, dark, dark, 0, 1);
        text(shell, FONT_CLOCK, status, UI_WIDTH / 2.0f, tv->attempts ? 336 : 348, 0.5f, 560, theme.strong, 1);
        if (tv->attempts) {
            char value[64];
            snprintf(value, sizeof(value), T("Yeniden deneniyor (%d)"), tv->attempts);
            text(shell, FONT_SMALL, value, UI_WIDTH / 2.0f, 364, 0.5f, 0, theme.soft, 1);
        }
    } else if (!player->texture && !player->direct) {
        art_icon(&shell->art, ICON_NOTE, UI_WIDTH / 2.0f - 40, 240, 80, theme.soft, 1);
        text(shell, FONT_TITLE, channel->name, UI_WIDTH / 2.0f, 370, 0.5f, 1000, theme.strong, 1);
    }
    if (tv->number) {
        char value[16];
        static const SDL_Color dark = {18, 18, 23, 235};
        snprintf(value, sizeof(value), "%d", tv->number);
        art_shape(&shell->art, SPRITE_PANEL, PAGE_RIGHT - 160, 40, 160, 72, 18, dark, dark, 0, 1);
        text(shell, FONT_TITLE, value, PAGE_RIGHT - 80, 76, 0.5f, 150, theme.strong, 1);
    }
    if (running && !tv->details && !tv->held && !player->direct && ticks >= shell->player_controls_until) return;

    static const SDL_Color top = {24, 24, 30, 244}, bottom = {16, 16, 20, 250};
    int64_t now = (int64_t)time(NULL);
    const Programme *next, *programme = live_programme(tv->guide, tv->channel, now, &next);
    char value[128], from[24], to[24];
    if (tv->details && !player->direct) {
        const Programme *shown = programme ? programme : next;
        art_shape(&shell->art, SPRITE_PANEL, PAGE_X, 336, PAGE_W, 206, 22, top, bottom, 0, 1);
        text(shell, FONT_HEAD, shown ? tv->guide->text + shown->title : T("Bu kanalın yayın akışı bilgisi yok"), PAGE_X + 32, 370, 0, 640, theme.strong, 1);
        const char *detail = shown && shown->detail ? tv->guide->text + shown->detail : shown ? T("Bu program için açıklama verilmemiş.") :
                             T("Kanal listesi bir yayın akışı adresi içeriyorsa programlar burada görünür.");
        paragraph(shell, FONT_SMALL, detail, PAGE_X + 32, 404, 640, 5, theme.soft, 1);
        text(shell, FONT_SMALL, T("SIRADAKİLER"), PAGE_X + 730, 370, 0, 0, theme.muted, 1);
        const Programme *item = next, *end = tv->guide ? tv->guide->items + tv->guide->count : NULL;
        for (int i = 0; i < 5 && item && item < end && item->channel == next->channel; ++i, ++item) {
            time_text(shell, (time_t)item->start, from, sizeof(from));
            text(shell, FONT_SMALL, from, PAGE_X + 730, 402 + 26.0f * i, 0, 0, theme.amber, 1);
            text(shell, FONT_SMALL, tv->guide->text + item->title, PAGE_X + 806, 402 + 26.0f * i, 0, 330, theme.strong, 1);
        }
        if (!next) text(shell, FONT_SMALL, T("Bilgi yok"), PAGE_X + 730, 402, 0, 0, theme.soft, 1);
    }
    art_shape(&shell->art, SPRITE_PANEL, PAGE_X, 558, PAGE_W, 134, 22, top, bottom, 0, 1);
    tv_logo(shell, channel, PAGE_X + 28, 584, 104, 62, 0);
    snprintf(value, sizeof(value), "%d", tv->channel + 1);
    float x = PAGE_X + 156;
    x += text(shell, FONT_CLOCK, value, x, 596, 0, 0, theme.amber, 1) + 14;
    x += text(shell, FONT_CLOCK, channel->name, x, 596, 0, 520, theme.strong, 1) + 16;
    if (tv_favorite(shell, channel->key)) art_icon(&shell->art, ICON_STAR, x, 586, 20, theme.amber, 1);
    if (programme) {
        time_text(shell, (time_t)programme->start, from, sizeof(from));
        time_text(shell, (time_t)programme->stop, to, sizeof(to));
        text(shell, FONT_BODY, tv->guide->text + programme->title, PAGE_X + 156, 628, 0, 560, theme.strong, 1);
        fill(renderer, PAGE_X + 734, 627, 280, 4, (SDL_Color){70, 70, 80, 255});
        fill(renderer, PAGE_X + 734, 627, (int)(280 * (now - programme->start) / (programme->stop - programme->start)), 4, theme.amber);
        text(shell, FONT_SMALL, from, PAGE_X + 722, 629, 1, 0, theme.soft, 1);
        text(shell, FONT_SMALL, to, PAGE_X + 1026, 629, 0, 0, theme.soft, 1);
    } else text(shell, FONT_BODY, tv_group(channel->group), PAGE_X + 156, 628, 0, 560, theme.soft, 1);
    if (shell->muted) snprintf(value, sizeof(value), T("Sessiz"));
    else snprintf(value, sizeof(value), T("Ses %%%d"), shell->volume);
    clock_text(shell, from, sizeof(from));
    x = PAGE_RIGHT - 28 - text(shell, FONT_CLOCK, from, PAGE_RIGHT - 28, 596, 1, 0, theme.strong, 1) - 18;
    x -= text(shell, FONT_SMALL, value, x, 597, 1, 0, theme.soft, 1) + 18;
    if (running) {
        bool late = tv_late(shell);
        SDL_Color plate = late ? (SDL_Color){78, 78, 90, 255} : (SDL_Color){196, 48, 48, 255};
        if (late) {
            format_time(tv_behind(shell), from, sizeof(from));
            snprintf(value, sizeof(value), "%s  -%s", tv->held ? T("DURDURULDU") : T("GERİDEN"), from);
        } else snprintf(value, sizeof(value), "%s", T("CANLI"));
        int width = (int)text_width(shell, FONT_SMALL, value) + 24;
        art_shape(&shell->art, SPRITE_PANEL, x - width, 584, width, 26, 8, plate, plate, 0, 1);
        text(shell, FONT_SMALL, value, x - width / 2.0f, 597, 0.5f, 0, white, 1);
        if (tv_recording(shell, channel->key)) art_shape(&shell->art, SPRITE_PANEL, x - width - 26, 590, 14, 14, 7, record_red, record_red, 0, 1);
    }
    if (next) {
        time_text(shell, (time_t)next->start, from, sizeof(from));
        snprintf(value, sizeof(value), T("Sonra  %s  %.90s"), from, tv->guide->text + next->title);
        text(shell, FONT_SMALL, value, PAGE_X + 156, 664, 0, 440, theme.muted, 1);
    }
    if (tv->details && !player->direct) draw_tv_buttons(shell);
    else text(shell, FONT_SMALL, T("Enter  Durdur, Kaydet     ← →  Geri ve İleri     ↑ ↓  Kanal"), PAGE_RIGHT - 28, 664, 1, 0, theme.muted, 1);
}

/* Playback */

static void tv_begin(Shell *shell) {
    LiveUi *tv = &shell->tv;
    int width = UI_WIDTH, height = UI_HEIGHT;
    SDL_GetRendererOutputSize(shell->renderer, &width, &height);
    tv->zap_at = tv->retry_at = 0;
    tv->started = false;
    tv->changed_at = SDL_GetTicks64();
    /* After a stream stopped, ask for a smaller picture in case the connection is slow. */
    static const int heights[] = {1080, 720, 480, 360};
    int limit = heights[tv->attempts < 3 ? tv->attempts : 3];
    live_tune(&shell->live, &tv->list->channels[tv->channel], height > limit ? limit : height);
}

/* Drop the current stream but stay in the player. */
static void tv_clear(Shell *shell) {
    LiveUi *tv = &shell->tv;
    live_tune(&shell->live, NULL, 0);
    player_stop(&shell->player);
    tv_shift_end(shell);
    shell->player.active = true;
    tv->started = false;
    tv->message[0] = '\0';
}

static void tv_switch(Shell *shell, int position, int delay) {
    LiveUi *tv = &shell->tv;
    tv_clear(shell);
    tv_select(shell, position);
    tv->channel = tv->shown[tv->selected];
    tv->attempts = 0;
    tv->number = 0;
    tv->retry_at = 0;
    /* Wait a moment, so that holding the key does not open every channel on the way. */
    tv->zap_at = SDL_GetTicks64() + (Uint64)delay;
    shell->player_controls_until = SDL_GetTicks64() + 5000;
}

static void tv_play(Shell *shell, int position) {
    listen_stop(shell);
    shell->tv.playing = true;
    shell->tv.details = false;
    shell->playing_key = 0;
    shell->resume_at = 0;
    SDL_AtomicSet(&shell->live.playing, 1);
    SDL_AtomicSet(&shell->films.paused, 1);
    tv_switch(shell, position, 0);
}

static void tv_leave(Shell *shell) {
    LiveUi *tv = &shell->tv;
    if (!tv->playing) return;
    live_tune(&shell->live, NULL, 0);
    player_stop(&shell->player);
    tv_shift_end(shell);
#ifdef __GLIBC__
    malloc_trim(0);
#endif
    tv->playing = false;
    tv->number = 0;
    SDL_AtomicSet(&shell->live.playing, 0);
    SDL_AtomicAdd(&shell->live.version, 1); /* A list may have been waiting. */
    shell->list_y = (Spring){list_target(shell), 0};
}

/* Go to all channels. Returns the place of one of them there, or -1 when a child may not see it. */
static int tv_find(Shell *shell, int channel) {
    LiveUi *tv = &shell->tv;
    int section = tv->section, place = -1;
    uint64_t keep = tv_chosen(tv);
    tv_section(shell, TV_SECTION_ALL);
    for (int i = 0; i < tv->shown_count; ++i) if (tv->shown[i] == channel) place = i;
    if (place < 0) {
        tv_section(shell, section);
        tv_filter(shell, keep);
    }
    return place;
}

static void tv_retry(Shell *shell, const char *message, bool refused) {
    LiveUi *tv = &shell->tv;
    static const int delays[] = {1, 2, 4, 8, 15};
    int delay = refused && tv->attempts ? 30 : delays[tv->attempts < 4 ? tv->attempts : 4];
    tv_clear(shell);
    snprintf(tv->message, sizeof(tv->message), "%s", message);
    ++tv->attempts;
    tv->retry_at = SDL_GetTicks64() + (Uint64)delay * 1000;
}

/* Keep the channel running. Returns true if the picture has to be drawn again. */
static bool tv_tick(Shell *shell) {
    LiveUi *tv = &shell->tv;
    Player *player = &shell->player;
    if (!tv->playing) return false;
    Uint64 now = SDL_GetTicks64();
    if (tv->number && now >= tv->number_until) {
        int number = tv->number;
        tv->number = 0;
        if (number <= tv->list->count) {
            int position = -1;
            for (int i = 0; i < tv->shown_count; ++i) if (tv->shown[i] == number - 1) position = i;
            if (position < 0) {
                /* The number belongs to another section, or to nothing that a child may see. */
                position = tv_find(shell, number - 1);
                if (position < 0) {
                    notice(shell, T("Bu numarada kanal yok."));
                    return true;
                }
            }
            tv_switch(shell, position, 0);
        } else notice(shell, T("Bu numarada kanal yok."));
        return true;
    }
    if (tv->zap_at || tv->retry_at) {
        if (now < (tv->zap_at ? tv->zap_at : tv->retry_at)) return false;
        tv_begin(shell);
        return true;
    }
    if (!tv->started) {
        SDL_LockMutex(shell->live.mutex);
        TuneState state = shell->live.tune_state;
        char message[128];
        snprintf(message, sizeof(message), "%s", shell->live.tune_message);
        if (state == TUNE_READY || state == TUNE_FAILED) shell->live.tune_state = TUNE_IDLE;
        tv->bitrate = shell->live.tune_bitrate;
        SDL_UnlockMutex(shell->live.mutex);
        if (state == TUNE_FAILED) {
            tv_retry(shell, message, true);
            return true;
        }
        if (state != TUNE_READY) return false;
        tv_open(shell);
        return true;
    }
    if (tv_shift_tick(shell)) return true;
    /* The position of a channel jumps ahead at first. Nothing is ahead of the broadcast. */
    if (tv->steady && !tv->held && !tv->shifted && tv_clock() - tv->base < player->position) tv->base = tv_clock() - player->position;
    if (tv->shifted && (player->failed || player->finished)) {
        tv_live(shell);
        notice(shell, T("Bekletilen yayın bitti, canlı yayından devam ediliyor."));
        return true;
    }
    if (tv->held && !player->failed && !player->finished) {
        tv->changed_at = now;
        bool second = now / 1000 != tv->second;
        tv->second = now / 1000;
        return second; /* The time behind the broadcast grows. */
    }
    if (tv->seek_to >= 0) {
        if (now - tv->changed_at > 15000) tv_live(shell);
        return false;
    }
    if (player->failed || player->finished) {
        /* The error text can contain the address with its password, so it is not shown. */
        tv_retry(shell, tv->steady ? T("Yayın koptu, yeniden bağlanılıyor…") : T("Yayın açılamadı."), false);
        return true;
    }
    /* Sound alone is not enough if there should be a picture. The television plane counts no frames. */
    bool picture = player->has_video && !player->direct;
    if (player->frames != tv->frames || (!picture && player->position != tv->position)) {
        bool first = !tv->steady;
        tv->frames = player->frames;
        tv->position = player->position;
        tv->changed_at = now;
        if (player->frames > 0 || (!picture && player->position > 1)) tv->steady = true;
        if (tv->steady && now - tv->playing_since > 10000) tv->attempts = 0;
        if (first && tv->steady) {
            shell->player_controls_until = now + 5000;
            if (!tv->shifted && !tv->past) tv->base = tv_clock() - player->position;
        }
    } else if (now - tv->changed_at > (tv->steady ? 12000 : 25000)) {
        tv_retry(shell, T("Yayın durdu, yeniden bağlanılıyor…"), false);
        return true;
    }
    /* Draw once more when the information bar runs out. */
    bool bar = now < shell->player_controls_until, changed = bar != tv->bar;
    tv->bar = bar;
    return changed;
}

/* Keys and dialogs */

static void tv_lists_dialog(Shell *shell) {
    LiveSource sources[LIVE_SOURCES];
    int count = live_sources_load(sources);
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_LIVE_LISTS, T("Kanal Listeleri"), T("M3U biçimindeki listeler desteklenir"));
    dialog->number = count;
    for (int i = 0; i < count; ++i) dialog_option(dialog, T(sources[i].name));
    dialog_option(dialog, T("+ Adres ile Ekle"));
    dialog_option(dialog, T("+ USB Bellekten Ekle"));
    dialog_option(dialog, T("Yayın Akışı Adresi"));
    dialog_option(dialog, T("Şimdi Yenile"));
    char label[120];
    snprintf(label, sizeof(label), T("Önce Gösterilen Ülke: %s"), shell->live.home[0] ? tv_group(shell->live.home) : "–");
    dialog_option(dialog, label);
    bool world_there = false;
    for (int i = 0; i < count; ++i) world_there = world_there || sources[i].kind == SOURCE_BUILTIN;
    if (!world_there) dialog_option(dialog, T("+ Dünya Kanalları"));
    dialog_option(dialog, T("Pencereyi Kapat"));
}

static char tv_files[DIALOG_OPTIONS][PATH_MAX];

static int tv_find_lists(const char *path, int depth, int count, int *visited) {
    DIR *directory = opendir(path);
    struct dirent *entry;
    while (directory && count < DIALOG_OPTIONS - 1 && ++*visited < 4000 && (entry = readdir(directory))) {
        char child[PATH_MAX];
        struct stat status;
        if (entry->d_name[0] == '.' || snprintf(child, sizeof(child), "%s/%s", path, entry->d_name) >= (int)sizeof(child) ||
            lstat(child, &status) != 0) continue;
        const char *end = strrchr(entry->d_name, '.');
        if (S_ISDIR(status.st_mode) && depth < 4) count = tv_find_lists(child, depth + 1, count, visited);
        else if (S_ISREG(status.st_mode) && end && (strcasecmp(end, ".m3u") == 0 || strcasecmp(end, ".m3u8") == 0))
            strcpy(tv_files[count++], child);
    }
    if (directory) closedir(directory);
    return count;
}

static bool tv_source_add(Shell *shell, SourceKind kind, const char *location) {
    LiveSource sources[LIVE_SOURCES];
    int count = live_sources_load(sources);
    for (int i = 0; i < count; ++i)
        if (strcmp(sources[i].location, location) == 0) {
            notice(shell, T("Bu liste zaten ekli."));
            return false;
        }
    if (count == LIVE_SOURCES || strlen(location) >= sizeof(sources[0].location) || strpbrk(location, "\t\r\n")) {
        notice(shell, count == LIVE_SOURCES ? T("En fazla 6 liste eklenebilir.") : T("Bu adres kullanılamıyor."));
        return false;
    }
    LiveSource *source = &sources[count++];
    memset(source, 0, sizeof(*source));
    source->kind = kind;
    strcpy(source->location, location);
    if (kind == SOURCE_WEB) {
        /* Show the server only. The rest of the address may hold a password. */
        const char *host = strstr(location, "://") + 3, *user = strpbrk(host, "@/?");
        if (user && *user == '@') host = user + 1;
        snprintf(source->name, sizeof(source->name), "%.*s", (int)strcspn(host, ":/?"), host);
    } else if (kind == SOURCE_FILE) {
        char path[PATH_MAX];
        size_t length = 0;
        const char *slash = strrchr(location, '/');
        char *data = live_read(location, LIVE_LIST_BYTES, &length);
        bool ok = data && live_source_path(path, sizeof(path), source) && live_write(path, data, length);
        free(data);
        if (!ok) {
            notice(shell, T("Liste dosyası okunamadı."));
            return false;
        }
        snprintf(source->name, sizeof(source->name), "%.60s", slash ? slash + 1 : location);
    } else snprintf(source->name, sizeof(source->name), LIVE_WORLD_NAME);
    if (!live_sources_save(sources, count)) {
        notice(shell, T("Liste kaydedilemedi."));
        return false;
    }
    live_reload(&shell->live, false);
    notice(shell, T("Liste eklendi, kanallar yükleniyor…"));
    return true;
}

static void tv_typed(Shell *shell, int id, const char *value) {
    if (id == SET_LIVE_SEARCH) {
        snprintf(shell->tv.search, sizeof(shell->tv.search), "%.60s", value);
        tv_section(shell, TV_SECTION_SEARCH);
        shell->tv.side = shell->tv.shown_count > 0;
    } else if (id == SET_LIVE_ADDRESS || id == SET_LIVE_GUIDE) {
        char address[600];
        snprintf(address, sizeof(address), "%s%s", strstr(value, "://") ? "" : "http://", value);
        if (!live_web(address) || strlen(address) < 12) notice(shell, T("Adres http:// veya https:// ile başlamalı."));
        else if (id == SET_LIVE_ADDRESS) tv_source_add(shell, SOURCE_WEB, address);
        else {
            settings_save_text("live_guide", address);
            live_reload(&shell->live, true);
            notice(shell, T("Yayın akışı indiriliyor…"));
        }
    }
    motion_start(shell);
}

/* The country that was chosen, or the one that fits the time zone or the language. */
static void tv_home(Shell *shell) {
    char code[3];
    if (!settings_text("live_home", code, sizeof(code)) || !country_name(code)) {
        const char *language = language_code_now();
        const char *guess = shell->options.zone >= 0 ? zones[shell->options.zone].country :
                            strcmp(language, "tr") == 0 ? "TR" : strcmp(language, "de") == 0 ? "DE" : strcmp(language, "zh") == 0 ? "CN" : "";
        snprintf(code, sizeof(code), "%s", guess);
    }
    live_home(&shell->live, code);
}

static void tv_accept(Shell *shell, const Dialog *done) {
    if (tv_record_accept(shell, done)) {
        motion_start(shell);
        return;
    }
    LiveSource sources[LIVE_SOURCES];
    int choice = done->selected, count;
    Dialog *dialog;
    switch (done->id) {
        case SET_LIVE_CHANNEL:
            if (choice == 0) {
                tv_favorite_toggle(shell, done->subject);
                if (shell->tv.section == TV_SECTION_FAVORITES) {
                    int selected = shell->tv.selected;
                    tv_filter(shell, 0);
                    tv_select(shell, selected);
                    if (!shell->tv.shown_count) shell->tv.side = false;
                }
            } else if (choice == 1) {
                const Programme *next, *now = live_programme(shell->tv.guide, done->number, (int64_t)time(NULL), &next);
                const Programme *item = now ? now : next, *end = shell->tv.guide ? shell->tv.guide->items + shell->tv.guide->count : NULL;
                dialog = dialog_open(shell, DIALOG_LIST, SET_LIVE_VIEW, done->title, item ? T("Yayın akışı") : T("Bu kanalın yayın akışı bilgisi yok"));
                for (uint64_t channel = item ? item->channel : 0; item && item < end && item->channel == channel && dialog->count < DIALOG_OPTIONS; ++item) {
                    char from[24], line[100];
                    time_text(shell, (time_t)item->start, from, sizeof(from));
                    snprintf(line, sizeof(line), "%s   %.68s", from, shell->tv.guide->text + item->title);
                    dialog_option(dialog, line);
                }
                if (now) dialog->active = 0;
                if (!dialog->count) dialog_option(dialog, T("Pencereyi Kapat"));
            } else if (choice == 2 && done->count == 4) kids_turn(shell, false, done->subject);
            break;
        case SET_LIVE_LISTS:
            count = done->number;
            if (choice < count) {
                dialog = dialog_open(shell, DIALOG_LIST, SET_LIVE_SOURCE, done->options[choice], T("Bu listedeki kanallar kaldırılacak"));
                dialog->number = choice;
                dialog_option(dialog, T("Vazgeç"));
                dialog_option(dialog, T("Listeyi Kaldır"));
            } else if (choice == count) {
                dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_LIVE_ADDRESS, T("Kanal Listesi Adresi"), T("M3U listesinin internet adresini yaz"));
                snprintf(dialog->input, sizeof(dialog->input), "http://");
                dialog->minimum = 10;
                dialog->limit = 500;
            } else if (choice == count + 1) {
                char root[PATH_MAX];
                int visited = 0;
                library_root(root, sizeof(root));
                int files = tv_find_lists(root, 0, 0, &visited);
                if (!files) {
                    notice(shell, T("USB bellekte .m3u veya .m3u8 dosyası bulunamadı."));
                    break;
                }
                dialog = dialog_open(shell, DIALOG_LIST, SET_LIVE_FILE, T("Liste Dosyası Seç"), "");
                dialog->number = files;
                for (int i = 0; i < files; ++i) dialog_option(dialog, strrchr(tv_files[i], '/') + 1);
                dialog_option(dialog, T("Vazgeç"));
            } else if (choice == count + 2) {
                dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_LIVE_GUIDE, T("Yayın Akışı Adresi"), T("XMLTV dosyasının internet adresini yaz"));
                char address[500];
                bool known = settings_text("live_guide", address, sizeof(address));
                snprintf(dialog->input, sizeof(dialog->input), "%s", known ? address : "http://");
                dialog->minimum = 10;
                dialog->limit = 490;
            } else if (choice == count + 3) {
                live_reload(&shell->live, true);
                notice(shell, T("Kanal listeleri yenileniyor…"));
            } else if (choice == count + 4) {
                dialog = dialog_open(shell, DIALOG_LIST, SET_LIVE_HOME, T("Önce Gösterilen Ülke"), T("Bu ülkenin kanalları en üstte durur"));
                char saved[3];
                bool chosen = settings_text("live_home", saved, sizeof(saved));
                dialog_option(dialog, T("Otomatik"));
                dialog->active = chosen ? -1 : 0;
                for (int i = 0; i < COUNT_OF(countries); ++i) {
                    dialog_option(dialog, T(countries[i].name));
                    if (chosen && strcmp(saved, countries[i].code) == 0) dialog->active = i + 1;
                }
                dialog_select(dialog, dialog->active > 0 ? dialog->active : 0);
            } else if (choice == count + 5 && done->count == count + 7) tv_source_add(shell, SOURCE_BUILTIN, "builtin");
            break;
        case SET_LIVE_HOME:
            if (!settings_save_text("live_home", choice ? countries[choice - 1].code : "")) notice(shell, T("Ayar kaydedilemedi."));
            tv_home(shell);
            break;
        case SET_LIVE_SOURCE:
            count = live_sources_load(sources);
            if (choice != 1 || done->number >= count) break;
            if (sources[done->number].kind != SOURCE_BUILTIN) {
                char path[PATH_MAX];
                if (live_source_path(path, sizeof(path), &sources[done->number])) unlink(path);
            }
            memmove(sources + done->number, sources + done->number + 1, (size_t)(--count - done->number) * sizeof(sources[0]));
            if (!live_sources_save(sources, count)) notice(shell, T("Liste kaldırılamadı."));
            else {
                live_reload(&shell->live, false);
                notice(shell, T("Liste kaldırıldı."));
            }
            break;
        case SET_LIVE_FILE:
            if (choice < done->number) tv_source_add(shell, SOURCE_FILE, tv_files[choice]);
            break;
        default: break;
    }
    motion_start(shell);
}

static bool tv_playing_key(Shell *shell, SDL_Keycode key) {
    LiveUi *tv = &shell->tv;
    if (key == SDLK_AUDIONEXT) key = SDLK_PAGEUP;
    if (key == SDLK_AUDIOPREV) key = SDLK_PAGEDOWN;
    shell->player_controls_until = SDL_GetTicks64() + 5000;
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE || key == SDLK_AUDIOSTOP) {
        if (tv->details && key != SDLK_AUDIOSTOP) tv->details = false;
        else playback_stop(shell);
    } else if (key == SDLK_UP || key == SDLK_DOWN || key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
        int step = key == SDLK_UP || key == SDLK_PAGEUP ? 1 : -1;
        if (tv->shown_count > 1) tv_switch(shell, (tv->selected + step + tv->shown_count) % tv->shown_count, TV_ZAP_MS);
    } else if (tv->details && (key == SDLK_LEFT || key == SDLK_RIGHT)) {
        int next = tv->button + (key == SDLK_LEFT ? -1 : 1);
        if (next == TV_BUTTON_RECORD && !tv_button_shown(shell, next)) next += key == SDLK_LEFT ? -1 : 1;
        if (next >= 0 && tv_button_shown(shell, next)) tv->button = next;
    } else if (tv->details && is_enter(key)) {
        if (tv->button == TV_BUTTON_LIVE && tv_button_shown(shell, TV_BUTTON_LIVE)) {
            tv_live(shell);
            tv->details = false;
        }
        else if (tv->button == TV_BUTTON_RECORD) {
            if (tv->steady || tv_recording(shell, tv->list->channels[tv->channel].key)) tv_record_ask(shell);
        } else {
            bool on = !tv->held;
            tv_hold(shell, on);
            if (!on) tv->details = false;
        }
    } else if (is_enter(key) && tv->held) tv_hold(shell, false);
    else if (is_enter(key) || key == SDLK_MENU) {
        tv->details = !tv->details;
        tv->button = TV_BUTTON_HOLD;
    } else if (key == SDLK_AUDIOPLAY || key == SDLK_SPACE) tv_hold(shell, !tv->held);
    else if (key == SDLK_PAUSE) tv_hold(shell, true);
    else if (key == SDLK_LEFT) tv_skip(shell, -10);
    else if (key == SDLK_RIGHT) tv_skip(shell, 10);
    else if (key == SDLK_AUDIOREWIND) tv_skip(shell, -60);
    else if (key == SDLK_AUDIOFASTFORWARD) tv_skip(shell, 60);
    else if (key >= SDLK_0 && key <= SDLK_9) {
        if (tv->number < 10000) tv->number = tv->number * 10 + (int)(key - SDLK_0);
        tv->number_until = SDL_GetTicks64() + 1600;
    } else return false;
    return true;
}

static bool handle_tv(Shell *shell, SDL_Keycode key) {
    LiveUi *tv = &shell->tv;
    int step = key == SDLK_UP || key == SDLK_PAGEUP ? -1 : 1;
    bool page = key == SDLK_PAGEUP || key == SDLK_PAGEDOWN, vertical = page || key == SDLK_UP || key == SDLK_DOWN;
    if (!tv->side) {
        if (vertical) {
            int next = tv->section + step;
            if (next < 0) {
                focus_move(shell, 0, tab_of(shell->page));
                return true;
            }
            if (next >= tv_section_count(shell)) return false;
            tv_section(shell, next);
        } else if (key == SDLK_RIGHT || is_enter(key)) {
            if (tv->section == TV_SECTION_LISTS) {
                tv_lists_dialog(shell);
            } else if (tv->section == TV_SECTION_SEARCH && (is_enter(key) || !tv->shown_count)) {
                Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_LIVE_SEARCH, T("Kanal Ara"), T("Kanal adının bir bölümünü yaz"));
                dialog->minimum = 1;
                dialog->limit = 40;
            } else if (tv->shown_count) tv->side = true;
            else return false;
        } else return false;
    } else {
        if (vertical) {
            int next = tv->selected + step * (page ? TV_ROWS : 1), scroll = tv->scroll;
            if (!page && (next < 0 || next >= tv->shown_count)) return false;
            tv_select(shell, next);
            if (scroll != tv->scroll) shell->list_y = (Spring){list_target(shell), 0};
        } else if (key == SDLK_LEFT || key == SDLK_ESCAPE) tv->side = false;
        else if (tv->section == TV_SECTION_RECORDINGS) {
            if (is_enter(key)) tv_recording_play(shell, &tv->recordings[tv->shown[tv->selected]]);
            else if (key == SDLK_RIGHT || key == SDLK_MENU) tv_recording_menu(shell, &tv->recordings[tv->shown[tv->selected]]);
            else return false;
        } else if (is_enter(key)) tv_play(shell, tv->selected);
        else if (key == SDLK_RIGHT) {
            int index = tv->shown[tv->selected];
            const Channel *channel = &tv->list->channels[index];
            Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_LIVE_CHANNEL, channel->name, tv_group(channel->group));
            dialog->number = index;
            dialog->subject = channel->key;
            dialog_option(dialog, tv_favorite(shell, channel->key) ? T("Favorilerden Çıkar") : T("Favorilere Ekle"));
            dialog_option(dialog, T("Yayın Akışı"));
            if (kids_known(shell)) dialog_option(dialog, kids_channel(shell, channel->key) ? T("Çocuğa Kapat") : T("Çocuğa Aç"));
            dialog_option(dialog, T("Vazgeç"));
        } else return false;
    }
    shell->old_row = shell->row;
    motion_start(shell);
    return true;
}

#endif
