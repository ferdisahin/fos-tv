#ifndef FOS_PHOTO_UI_H
#define FOS_PHOTO_UI_H

/*
 * The photos: albums, the photos of one, a page with a single photo that can also go on by itself, and the
 * screen saver that shows them. Included by main.c.
 */

#define PHOTO_TOP 288
#define ALBUM_COLUMNS 4
#define ALBUM_W 280
#define ALBUM_H 187
#define ALBUM_STEP 296
#define PHOTO_COLUMNS 5
#define PHOTO_TILE_W 224
#define PHOTO_TILE_H 149
#define PHOTO_STEP 236
#define PHOTO_FADE_MS 900
#define PHOTO_SHOW_MS 7000
#define PHOTO_SAVER_MS 14000

static void photo_scope(PhotoUi *photo) {
    const Gallery *data = photo->data;
    photo->first = photo->count = 0;
    if (!data) return;
    if (photo->inside && photo->album >= 0) {
        photo->first = data->albums[photo->album].first;
        photo->count = data->albums[photo->album].count;
    } else photo->count = data->count;
}

/* The last part of the folder. The top one has the name of the page. */
static void album_name(const Album *album, char *name, size_t size) {
    int from = album->folder;
    while (from > 0 && album->path[from - 1] != '/') --from;
    char root[PATH_MAX], part[256];
    library_root(root, sizeof(root));
    snprintf(part, sizeof(part), "%.*s", album->folder - from, album->path + from);
    if ((size_t)album->folder <= strlen(root)) snprintf(name, size, "%s", T("Diğer Fotoğraflar"));
    else if (from >= 5 && strncmp(album->path + from - 5, "/USB/", 5) == 0) usb_title(part, name, size);
    else snprintf(name, size, "%s", part);
}

/* Pictures of the size of the screen. Only a few stay in memory. */

static void photo_drop(PhotoPicture *picture) {
    if (picture->texture) SDL_DestroyTexture(picture->texture);
    if (picture->soft) SDL_DestroyTexture(picture->soft);
    memset(picture, 0, sizeof(*picture));
}

static void photo_free(PhotoUi *photo) {
    for (int i = 0; i < PHOTO_PICTURES; ++i) photo_drop(&photo->pictures[i]);
}

static PhotoPicture *photo_find(PhotoUi *photo, int index) {
    if (!photo->data || index < 0 || index >= photo->data->count) return NULL;
    uint64_t key = photo->data->photos[index].key;
    for (int i = 0; i < PHOTO_PICTURES; ++i) if (photo->pictures[i].used && photo->pictures[i].key == key) return &photo->pictures[i];
    return NULL;
}

/* Ask for a picture unless it is there. The ones on the screen are never given up for it. */
static PhotoPicture *photo_ask(Shell *shell, int index) {
    PhotoUi *photo = &shell->photo;
    Uint64 now = SDL_GetTicks64();
    if (!photo->data || index < 0 || index >= photo->data->count) return NULL;
    PhotoPicture *found = photo_find(photo, index), *shown[2] = {photo_find(photo, photo->at), photo_find(photo, photo->old)};
    if (!found) {
        for (int i = 0; i < PHOTO_PICTURES; ++i) {
            PhotoPicture *item = &photo->pictures[i];
            if (item != shown[0] && item != shown[1] && (!found || item->used < found->used)) found = item;
        }
        photo_drop(found);
        found->key = photo->data->photos[index].key;
    }
    if (!found->done && (!found->asked || now - found->asked > 25000)) {
        found->asked = now;
        films_picture(&shell->films, found->key, PICTURE_PHOTO, photo->data->photos[index].path);
    }
    found->used = ++photo->order;
    return found;
}

/* A tiny copy, which looks out of focus when it fills the screen behind a tall photo. */
static SDL_Texture *photo_soft(Shell *shell, const SDL_Surface *surface) {
    enum { W = 32, H = 18 };
    static float light[2][H][W][3];
    memset(light, 0, sizeof(light));
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            int x0 = x * surface->w / W, x1 = SDL_max((x + 1) * surface->w / W, x0 + 1), y0 = y * surface->h / H, y1 = SDL_max((y + 1) * surface->h / H, y0 + 1), count = 0;
            for (int sy = y0; sy < y1 && sy < surface->h; sy += 3)
                for (int sx = x0; sx < x1 && sx < surface->w; sx += 3, ++count) {
                    Uint32 pixel = ((const Uint32 *)((const Uint8 *)surface->pixels + sy * surface->pitch))[sx];
                    for (int c = 0; c < 3; ++c) light[0][y][x][c] += (float)(pixel >> (16 - 8 * c) & 255);
                }
            for (int c = 0; count && c < 3; ++c) light[0][y][x][c] /= (float)count;
        }
    for (int pass = 0; pass < 4; ++pass)
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                for (int c = 0; c < 3; ++c) {
                    int a = pass & 1 ? y : x, end = pass & 1 ? H - 1 : W - 1;
                    float sum = 0;
                    for (int step = -2; step <= 2; ++step) {
                        int at = SDL_clamp(a + step, 0, end);
                        sum += pass & 1 ? light[1][at][x][c] : light[0][y][at][c];
                    }
                    light[~pass & 1][y][x][c] = sum / 5;
                }
    SDL_Surface *small = SDL_CreateRGBSurfaceWithFormat(0, W, H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!small) return NULL;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            ((Uint32 *)((Uint8 *)small->pixels + y * small->pitch))[x] = 0xff000000u | (Uint32)light[0][y][x][0] << 16 | (Uint32)light[0][y][x][1] << 8 | (Uint32)light[0][y][x][2];
    SDL_Texture *texture = SDL_CreateTextureFromSurface(shell->renderer, small);
    SDL_FreeSurface(small);
    if (texture) SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    return texture;
}

/* A large picture is ready. Its surface is given up here. */
static void photo_arrived(Shell *shell, const PictureResult *result) {
    PhotoUi *photo = &shell->photo;
    for (int i = 0; i < PHOTO_PICTURES; ++i) {
        PhotoPicture *picture = &photo->pictures[i];
        if (!picture->used || picture->key != result->key || picture->done) continue;
        picture->done = true;
        if (!result->surface) continue;
        SDL_SetSurfaceBlendMode(result->surface, SDL_BLENDMODE_NONE);
        picture->texture = SDL_CreateTextureFromSurface(shell->renderer, result->surface);
        if (!picture->texture) continue;
        SDL_SetTextureBlendMode(picture->texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(picture->texture, SDL_ScaleModeLinear);
        picture->width = result->surface->w;
        picture->height = result->surface->h;
        if (picture->width * 5 < picture->height * 7) picture->soft = photo_soft(shell, result->surface);
    }
    SDL_FreeSurface(result->surface);
}

/* What comes after a photo. The screen saver goes anywhere, a show through its album. */
static int photo_after(PhotoUi *photo, int index, int step) {
    if (!photo->data || !photo->data->count) return -1;
    if (photo->saving) {
        static Uint32 seed;
        if (!seed) seed = (Uint32)time(NULL) | 1;
        seed = seed * 1664525u + 1013904223u;
        int next = (int)((seed >> 4) % (Uint32)photo->data->count);
        return next == index ? (next + 1) % photo->data->count : next;
    }
    if (!photo->count) return -1;
    return photo->first + ((index - photo->first + step) % photo->count + photo->count) % photo->count;
}

static void photo_want(Shell *shell, int index, int step) {
    PhotoUi *photo = &shell->photo;
    photo->wanted = index;
    photo->step = step;
    photo->wanted_at = SDL_GetTicks64();
    photo_ask(shell, index);
}

/* Moves by itself: a show or the screen saver, where the device is quick enough. */
static bool photo_moving(const Shell *shell) {
    const PhotoUi *photo = &shell->photo;
    return !shell->lite && photo->at >= 0 && (photo->saving || (photo->open && photo->playing));
}

static bool photo_fading(const Shell *shell) {
    const PhotoUi *photo = &shell->photo;
    return !shell->lite && (photo->saving || photo->open) && photo->at >= 0 && SDL_GetTicks64() - photo->changed < PHOTO_FADE_MS;
}

static void photo_saver_end(Shell *shell);

/* Follow the pictures and the time. Returns true when the screen should be drawn again. */
static bool photo_tick(Shell *shell) {
    PhotoUi *photo = &shell->photo;
    Uint64 now = SDL_GetTicks64();
    if (photo->saving && !shell->saver) photo_saver_end(shell); /* Something else than a key has ended it. */
    if (!photo->open && !photo->saving) return false;
    if (photo->saving && shell->remote.enabled && now - shell->remote.viewer_at > REMOTE_VIEWER_MS) return false; /* Nobody sees it. */
    if (shell->saver != photo->saving) return false;
    bool changed = false;
    if (photo->wanted >= 0) {
        PhotoPicture *picture = photo_ask(shell, photo->wanted);
        if (picture && picture->done) {
            if (picture->texture || (photo->open && !photo->playing && !photo->saving)) {
                photo->failures = 0;
                photo->old = photo->at;
                photo->old_changed = photo->changed;
                photo->at = photo->wanted;
                photo->changed = now;
                photo->wanted = -1;
                ++photo->turn;
                photo->next = photo_after(photo, photo->at, photo->step);
                if (photo->next != photo->at) photo_ask(shell, photo->next);
            } else if (++photo->failures > 12) photo->wanted = -1, photo->playing = false; /* They all fail. */
            else photo_want(shell, photo_after(photo, photo->wanted, photo->step), photo->step);
            changed = true;
        } else if (now - photo->wanted_at > 600 && !photo->slow) changed = photo->slow = true;
    } else {
        photo->slow = false;
        if ((photo->saving || photo->playing) && now - photo->changed >= (photo->saving ? PHOTO_SAVER_MS : PHOTO_SHOW_MS) && photo->next >= 0 && photo->next != photo->at)
            photo_want(shell, photo->next, 1);
    }
    if (photo->label_until && now >= photo->label_until) {
        photo->label_until = 0;
        changed = true;
    }
    if (photo_fading(shell) || (photo_moving(shell) && now - photo->drawn_at >= 33)) changed = true;
    if (changed) photo->drawn_at = now;
    return changed;
}

/* How long the main loop may wait. */
static int photo_pace(const Shell *shell, int step) {
    const PhotoUi *photo = &shell->photo;
    if (!photo->open && !photo->saving) return step;
    int pace = photo_fading(shell) ? 14 : photo_moving(shell) ? 30 : 100;
    return SDL_min(step, pace);
}

static void photo_label(PhotoUi *photo) {
    photo->label_until = SDL_GetTicks64() + 3500;
}

static void photo_open(Shell *shell, int index, bool playing) {
    PhotoUi *photo = &shell->photo;
    if (!photo->data || index < 0 || index >= photo->data->count) return;
    photo->open = true;
    photo->playing = playing;
    photo->at = photo->old = photo->next = -1;
    photo->failures = 0;
    photo->slow = false;
    if (!playing) photo_label(photo);
    photo_want(shell, index, 1);
}

/* Back to the album, on the photo that was last on the screen. */
static void photo_close(Shell *shell) {
    PhotoUi *photo = &shell->photo;
    if (!photo->open) return;
    int at = photo->at >= 0 ? photo->at : photo->wanted;
    photo->open = photo->playing = false;
    photo->at = photo->old = photo->wanted = -1;
    photo_free(photo);
    if (shell->page != PAGE_PHOTOS || !photo->inside || at < photo->first) return;
    layout(shell);
    int row = 2 + (at - photo->first) / PHOTO_COLUMNS;
    if (row >= shell->row_count) return;
    shell->row = row;
    shell->columns[row] = SDL_min((at - photo->first) % PHOTO_COLUMNS, shell->rows[row].count - 1);
    shell->old_row = -1;
    shell->scroll = (Spring){scroll_target(shell), 0};
    motion_start(shell);
}

static bool photo_key(Shell *shell, SDL_Keycode key) {
    PhotoUi *photo = &shell->photo;
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) photo_close(shell);
    else if (key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_AUDIONEXT || key == SDLK_AUDIOPREV) {
        int step = key == SDLK_LEFT || key == SDLK_AUDIOPREV ? -1 : 1, from = photo->wanted >= 0 ? photo->wanted : photo->at, next = photo_after(photo, from, step);
        if (next < 0 || next == from) return false;
        photo_label(photo);
        photo_want(shell, next, step);
    } else if (is_enter(key) || key == SDLK_AUDIOPLAY || key == SDLK_PAUSE) {
        photo->playing = !photo->playing;
        photo->next = photo_after(photo, photo->at, 1);
        photo->step = 1;
        photo->changed = SDL_min(photo->changed, SDL_GetTicks64() - PHOTO_FADE_MS);
        if (photo->playing) photo->label_until = 0;
        else photo_label(photo);
    } else if (key == SDLK_UP || key == SDLK_DOWN) {
        if (photo->label_until) photo->label_until = 0;
        else photo_label(photo);
    } else return false;
    return true;
}

/* Screen saver */

static void photo_saver_start(Shell *shell) {
    PhotoUi *photo = &shell->photo;
    if (profile_child && !kids_place(shell, &(Tile){.page = PAGE_PHOTOS})) return;
    if (shell->options.saver_look != SAVER_PHOTOS || !photo->data || !photo->data->count || shell->player.active) return;
    photo->kept = photo->open ? photo->wanted >= 0 ? photo->wanted : photo->at : -1;
    photo->saving = true;
    photo->at = photo->old = photo->next = -1;
    photo->failures = 0;
    photo_want(shell, photo_after(photo, -1, 1), 1);
}

static void photo_saver_end(Shell *shell) {
    PhotoUi *photo = &shell->photo;
    if (!photo->saving) return;
    photo->saving = false;
    photo->at = photo->old = photo->wanted = -1;
    photo_free(photo);
    if (photo->open) photo_open(shell, SDL_max(photo->kept, 0), photo->playing);
}

/* Pages */

static void photos_layout(Shell *shell) {
    PhotoUi *photo = &shell->photo;
    photo_scope(photo);
    if (!photo->count) {
        add_row(shell, ROW_NO_PHOTOS, 1, 234, 120, 0);
        return;
    }
    add_row(shell, ROW_PHOTO_SHOW, 1, 212, 44, 0);
    int columns = photo->inside ? PHOTO_COLUMNS : ALBUM_COLUMNS, count = photo->inside ? photo->count : photo->data->album_count + 1, y = PHOTO_TOP;
    for (int first = 0; first < count; first += columns) {
        add_row(shell, photo->inside ? ROW_PHOTOS : ROW_ALBUMS, SDL_min(count - first, columns), y, photo->inside ? PHOTO_TILE_H : ALBUM_H + 50, first);
        y += photo->inside ? PHOTO_TILE_H + 12 : ALBUM_H + 70;
    }
}

static void album_open(Shell *shell, int album) {
    PhotoUi *photo = &shell->photo;
    photo->inside = true;
    photo->album = album;
    page_open(shell, PAGE_PHOTOS, 1);
    shell->scroll = (Spring){0, 0};
    shell->page_changed = SDL_GetTicks64();
    motion_start(shell);
}

static bool photos_back(Shell *shell) {
    PhotoUi *photo = &shell->photo;
    if (!photo->inside) return false;
    int album = photo->album + 1, row = 2 + album / ALBUM_COLUMNS;
    photo->inside = false;
    page_open(shell, PAGE_PHOTOS, 1);
    shell->page_changed = SDL_GetTicks64();
    if (row < shell->row_count) {
        shell->row = row;
        shell->columns[row] = SDL_min(album % ALBUM_COLUMNS, shell->rows[row].count - 1);
    }
    shell->scroll = (Spring){scroll_target(shell), 0};
    motion_start(shell);
    return true;
}

static bool photos_enter(Shell *shell) {
    PhotoUi *photo = &shell->photo;
    const Row *row = &shell->rows[shell->row];
    int index = row->first + shell->columns[shell->row];
    if (row->kind == ROW_PHOTO_SHOW) photo_open(shell, photo->first, true);
    else if (row->kind == ROW_ALBUMS) album_open(shell, index - 1);
    else if (row->kind == ROW_PHOTOS) photo_open(shell, photo->first + index, false);
    else return false;
    return true;
}

/* Show a photo that was chosen in the files. */
static bool photo_open_path(Shell *shell, const char *path) {
    PhotoUi *photo = &shell->photo;
    const Gallery *data = photo->data;
    for (int a = 0; data && a < data->album_count; ++a) {
        const Album *album = &data->albums[a];
        if (album->folder != photo_folder(path) || strncmp(album->path, path, (size_t)album->folder) != 0) continue;
        for (int i = album->first; i < album->first + album->count; ++i) {
            if (strcmp(data->photos[i].path, path) != 0) continue;
            photo->inside = true;
            photo->album = a;
            photo_scope(photo);
            photo_open(shell, i, false);
            return true;
        }
    }
    return false;
}

/* Take over a new list. What is open stays open as long as it is there. */
static void photos_take(Shell *shell, Gallery *fresh) {
    PhotoUi *photo = &shell->photo;
    Gallery *old = photo->data;
    int *places[] = {&photo->at, &photo->old, &photo->wanted, &photo->next, &photo->kept};
    uint64_t keys[COUNT_OF(places)] = {0}, album = photo->inside && photo->album >= 0 && old ? old->albums[photo->album].key : 0;
    for (int i = 0; i < COUNT_OF(places); ++i) if (old && *places[i] >= 0 && *places[i] < old->count) keys[i] = old->photos[*places[i]].key;
    photo->data = fresh;
    photo->ready = true;
    for (int i = 0; i < COUNT_OF(places); ++i) *places[i] = keys[i] ? gallery_find(fresh, keys[i]) : -1;
    if (album) {
        photo->album = -1;
        for (int i = 0; i < fresh->album_count; ++i) if (fresh->albums[i].key == album) photo->album = i;
        if (photo->album < 0) photo->inside = false;
    }
    photo_scope(photo);
    /* The drive was pulled out while its photos were on the screen. */
    if (photo->saving && photo->at < 0 && photo->wanted < 0) {
        photo->saving = false;
        photo_saver_start(shell);
        if (!photo->saving) photo_free(photo);
    } else if (photo->open && !photo->saving && photo->at < 0 && photo->wanted < 0) photo_close(shell);
    if (photo->next < 0 && photo->at >= 0) photo->next = photo_after(photo, photo->at, 1);
    if (old) {
        gallery_free(old);
        free(old);
    }
    shell->find.stale = true;
    if (shell->page == PAGE_PHOTOS) layout(shell);
}

/* Drawing */

static void photo_tile(Shell *shell, const Photo *item, float x, float y, int w, int h, float focus) {
    float grow = 0.045f * focus;
    PictureSlot *slot = film_picture(shell, item->key, PICTURE_THUMB, item->path);
    SDL_Texture *card = film_texture(shell, slot, w, h, 12, false);
    SDL_FRect target = {x - w * grow / 2, y - h * grow / 2, w * (1 + grow), h * (1 + grow)};
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, x, y, w, h, 12, theme.glow, theme.glow, grow, focus);
    if (card) SDL_RenderCopyF(shell->renderer, card, NULL, &target);
    else {
        art_shape(&shell->art, SPRITE_PANEL, x, y, w, h, 12, theme.glass_top, theme.glass_bottom, grow, 1);
        if (slot && slot->done) art_icon(&shell->art, ICON_PHOTO, x + w / 2.0f - 15, y + h / 2.0f - 15, 30, theme.muted, 1); /* It cannot be read. */
    }
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, x, y, w, h, 12, white, white, grow, focus);
}

static void draw_photos(Shell *shell) {
    PhotoUi *photo = &shell->photo;
    float top = -shell->scroll.value;
    char title[256], detail[80] = "";
    if (photo->inside && photo->album >= 0) album_name(&photo->data->albums[photo->album], title, sizeof(title));
    else snprintf(title, sizeof(title), "%s", photo->inside ? T("Tüm Fotoğraflar") : T("Fotoğraflar"));
    text(shell, FONT_HERO, title, PAGE_X - 2, 128 + top, 0, 1000, theme.strong, 1);
    if (photo->count) snprintf(detail, sizeof(detail), T("%d fotoğraf"), photo->count);
    text(shell, FONT_BODY, detail, PAGE_X + 3, 176 + top, 0, 900, theme.soft, 1);
    for (int pass = 0; pass < 2; ++pass)
        for (int r = 1; r < shell->row_count; ++r) {
            const Row *row = &shell->rows[r];
            float y = (float)row->y + top;
            if ((r == shell->row) != (pass == 1) || y > UI_HEIGHT + 30 || y + row->height < 0) continue;
            if (row->kind == ROW_PHOTO_SHOW) button(shell, ICON_PLAY, T("Gösteriyi Başlat"), PAGE_X, y, focus_of(shell, r, 0), 1);
            else if (row->kind == ROW_NO_PHOTOS) {
                float focus = focus_of(shell, r, 0);
                SDL_Color color = focus > 0.5f ? ink : theme.strong;
                panel(shell, PAGE_X, y, PAGE_W, 120, 18, focus, 0.008f, 1);
                art_icon(&shell->art, ICON_PHOTO, PAGE_X + 32, y + 40, 40, color, 1);
                text(shell, FONT_HEAD, photo->ready ? T("Henüz fotoğraf yok") : T("Medya taranıyor"), PAGE_X + 100, y + 47, 0, 0, color, 1);
                text(shell, FONT_SMALL, T("USB bellekteki ve ağ klasörlerindeki JPEG, PNG ve HEIC resimler burada albüm olur."), PAGE_X + 100, y + 75, 0, 0, focus > 0.5f ? quiet_ink : theme.muted, 1);
            } else for (int order = 0; order <= row->count; ++order) {
                int i = order < row->count ? order : shell->columns[r];
                if ((order < row->count) == (r == shell->row && i == shell->columns[r])) continue;
                float focus = focus_of(shell, r, i);
                int index = row->first + i;
                if (row->kind == ROW_PHOTOS) {
                    photo_tile(shell, &photo->data->photos[photo->first + index], PAGE_X + (float)PHOTO_STEP * i, y, PHOTO_TILE_W, PHOTO_TILE_H, focus);
                    continue;
                }
                const Album *album = index ? &photo->data->albums[index - 1] : NULL;
                float x = PAGE_X + (float)ALBUM_STEP * i;
                char name[256];
                if (album) album_name(album, name, sizeof(name));
                else snprintf(name, sizeof(name), "%s", T("Tüm Fotoğraflar"));
                snprintf(detail, sizeof(detail), T("%d fotoğraf"), album ? album->count : photo->data->count);
                photo_tile(shell, &photo->data->photos[album ? album->first : 0], x, y, ALBUM_W, ALBUM_H, focus);
                text(shell, FONT_BODY, name, x + 4, y + ALBUM_H + 21 + 5 * focus, 0, ALBUM_W - 8, focus > 0.5f ? theme.strong : theme.soft, 1);
                text(shell, FONT_SMALL, detail, x + 4, y + ALBUM_H + 43 + 5 * focus, 0, ALBUM_W - 8, theme.muted, 1);
            }
        }
}

/* One photo on the whole screen. With `moving` it slowly comes nearer, and fills the screen unless it is tall. */
static void draw_photo(Shell *shell, int index, Uint64 since, bool moving, float alpha) {
    PhotoPicture *picture = photo_find(&shell->photo, index);
    if (!picture || !picture->texture || alpha <= 0.004f) return;
    const PhotoUi *photo = &shell->photo;
    float wide = (float)UI_WIDTH / (float)picture->width, high = (float)UI_HEIGHT / (float)picture->height, scale = fminf(wide, high), x = 0, y = 0;
    Uint8 shown = (Uint8)(255 * alpha);
    if (moving) {
        float age = (float)(SDL_GetTicks64() - since) / (float)((photo->saving ? PHOTO_SAVER_MS : PHOTO_SHOW_MS) + PHOTO_FADE_MS), side = picture->key & 1 ? 1 : -1;
        if (shell->lite) age = 0;
        if (age > 1) age = 1;
        if (picture->soft) {
            SDL_FRect all = {-40, -60, UI_WIDTH + 80, UI_HEIGHT + 120};
            SDL_SetTextureAlphaMod(picture->soft, shown);
            SDL_SetTextureColorMod(picture->soft, 110, 110, 110);
            SDL_RenderCopyF(shell->renderer, picture->soft, NULL, &all);
            scale *= 0.94f + 0.04f * age;
        } else {
            scale = fmaxf(wide, high) * (1.02f + 0.07f * age);
            float room_x = ((float)picture->width * scale - UI_WIDTH) / 2, room_y = ((float)picture->height * scale - UI_HEIGHT) / 2;
            x = side * room_x * 0.8f * (2 * age - 1);
            y = (picture->key & 2 ? 1 : -1) * room_y * 0.6f * (2 * age - 1);
        }
    } else fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, (SDL_Color){0, 0, 0, shown});
    float width = (float)picture->width * scale, height = (float)picture->height * scale;
    SDL_FRect target = {(UI_WIDTH - width) / 2 + x, (UI_HEIGHT - height) / 2 + y, width, height};
    SDL_SetTextureAlphaMod(picture->texture, shown);
    SDL_RenderCopyF(shell->renderer, picture->texture, NULL, &target);
}

/* The photo on the screen and the one before it while they change. */
static void draw_photo_stage(Shell *shell, bool moving) {
    PhotoUi *photo = &shell->photo;
    float shown = shell->lite ? 1 : fminf(1, (float)(SDL_GetTicks64() - photo->changed) / PHOTO_FADE_MS);
    shown = shown * shown * (3 - 2 * shown);
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, (SDL_Color){0, 0, 0, 255});
    if (shown < 1) draw_photo(shell, photo->old, photo->old_changed, moving, 1);
    draw_photo(shell, photo->at, photo->changed, moving, shown);
}

static void draw_photo_page(Shell *shell) {
    PhotoUi *photo = &shell->photo;
    draw_photo_stage(shell, photo->playing);
    const PhotoPicture *picture = photo_find(photo, photo->at);
    if (picture && picture->done && !picture->texture) {
        art_icon(&shell->art, ICON_PHOTO, UI_WIDTH / 2.0f - 28, 300, 56, theme.muted, 1);
        text(shell, FONT_HEAD, T("Bu resim açılamadı"), UI_WIDTH / 2.0f, 392, 0.5f, 0, theme.soft, 1);
    }
    if (photo->wanted >= 0 && photo->slow && photo->at < 0) text(shell, FONT_HEAD, T("Yükleniyor…"), UI_WIDTH / 2.0f, UI_HEIGHT / 2.0f, 0.5f, 0, theme.soft, 1);
    int at = photo->wanted >= 0 ? photo->wanted : photo->at;
    if (!photo->label_until || at < 0 || !photo->data || at >= photo->data->count) return;
    char name[256], place[48];
    catalog_title(name, sizeof(name), strrchr(photo->data->photos[at].path, '/') + 1);
    snprintf(place, sizeof(place), "%d / %d", at - photo->first + 1, photo->count);
    art_shape(&shell->art, SPRITE_PANEL, PAGE_X, 626, PAGE_W, 60, 30, (SDL_Color){22, 22, 27, 225}, (SDL_Color){22, 22, 27, 225}, 0, 1);
    text(shell, FONT_BODY, name, PAGE_X + 28, 656, 0, 560, theme.strong, 1);
    text(shell, FONT_BODY, place, UI_WIDTH / 2.0f + 90, 656, 0.5f, 0, theme.soft, 1);
    float x = PAGE_RIGHT - 28 - text(shell, FONT_BODY, T("Gösteriyi Başlat"), PAGE_RIGHT - 28, 656, 1, 300, theme.soft, 1);
    art_icon(&shell->art, ICON_PLAY, x - 32, 645, 22, theme.soft, 1);
}

/* The clock lies over the photos, in another corner for each, so that nothing burns into the panel. */
static bool draw_photo_saver(Shell *shell) {
    PhotoUi *photo = &shell->photo;
    const PhotoPicture *picture = photo_find(photo, photo->at);
    if (!photo->saving || !picture || !picture->texture) return false;
    draw_photo_stage(shell, true);
    char clock[32];
    clock_text(shell, clock, sizeof(clock));
    bool right = photo->turn & 1;
    float x = right ? UI_WIDTH - 64 : 64, anchor = right ? 1 : 0, alpha = shell->lite ? 1 : fminf(1, (float)(SDL_GetTicks64() - photo->changed) / PHOTO_FADE_MS);
    static const SDL_Color shadow = {0, 0, 0, 255};
    for (int i = 0; i < 4; ++i) text(shell, FONT_HERO, clock, x + (i & 1 ? 2 : -1), 652 + (i & 2 ? 3 : 0), anchor, 0, shadow, 0.28f * alpha);
    text(shell, FONT_HERO, clock, x, 652, anchor, 0, white, 0.95f * alpha);
    draw_weather_line(shell, x, 598, anchor, white, true, 0.95f * alpha);
    return true;
}

#endif
