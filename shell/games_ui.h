#ifndef FOS_GAMES_UI_H
#define FOS_GAMES_UI_H

/*
 * The game center, made like the first page of a game console: the chosen game fills the screen with its last picture,
 * above it is a rail of games, below its name and one large button. Behind that is a library of all games. The game
 * itself runs in an app, see app_screen.h. Leaving a game keeps it exactly as it is. Included by main.c.
 */

#define GAME_COLUMNS 6
#define GAME_TILE 172
#define GAME_SMALL 122
#define GAME_GAP 16
#define GAME_RAIL 12 /* Games on the first page. The others are in the library. */
#define GAME_STEP_X 199
#define GAME_STEP_Y 244
#define GAME_TOP 186
#define GAME_TAP_MS 140
#define GAME_SHOT_W 320
#define GAME_SHOT_H 240

/* A computer whose games are played here, see far_ui.h. */
static void far_start(Shell *shell);
static void far_stop(Shell *shell);
static void far_close(Shell *shell);
static void far_open(Shell *shell, const char *key);
static int far_paired(const FarUi *far, int index);
static bool far_live(const Shell *shell);
static int far_remote_button(SDL_Keycode key);
static bool far_page_key(Shell *shell, SDL_Keycode key);
static bool far_game_key(Shell *shell, SDL_Keycode key);
static bool far_tick(Shell *shell);
static void draw_far_page(Shell *shell);
static void draw_far_game(Shell *shell);
static void draw_far_words(Shell *shell, const FarHost *host, float x, float shown);

/* What is saved for a game. Each profile has its own. */
static bool game_place(const GamesUi *games, const char *key, const char *kind, char *path, size_t size) {
    char data[PATH_MAX - 80];
    return app_id_valid(games->app) && app_data(games->app, data, sizeof(data)) && snprintf(path, size, "%s/saves/p%d-%s.%s", data, settings_profile, key, kind) < (int)size;
}

/* The last picture. The app writes it in one fixed form, so there is nothing to interpret. */
static SDL_Surface *game_shot_read(int file) {
    struct stat status;
    const size_t size = GAME_SHOT_W * GAME_SHOT_H * 4;
    SDL_Surface *surface = file >= 0 && fstat(file, &status) == 0 && S_ISREG(status.st_mode) && (size_t)status.st_size == size ?
                           SDL_CreateRGBSurfaceWithFormat(0, GAME_SHOT_W, GAME_SHOT_H, 32, SDL_PIXELFORMAT_RGB888) : NULL;
    if (surface && pread(file, surface->pixels, size, 0) != (ssize_t)size) {
        SDL_FreeSurface(surface);
        surface = NULL;
    }
    if (file >= 0) close(file);
    return surface;
}

static void game_shot_free(GameShot *shot) {
    if (shot->wide) SDL_DestroyTexture(shot->wide);
    if (shot->tile) SDL_DestroyTexture(shot->tile);
    memset(shot, 0, sizeof(*shot));
}

/* A whole box in a square: beside it is what is left of its colours. */
static SDL_Surface *game_box_square(SDL_Surface *box, SDL_Surface *blur) {
    const int size = 344;
    SDL_Surface *square = SDL_CreateRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!square) return NULL;
    double shape = (double)box->w / box->h;
    /* Nearly square ones may lose a little at the edges. */
    if (shape > 0.95 && shape < 1.05) {
        int side = SDL_min(box->w, box->h);
        SDL_SoftStretchLinear(box, &(SDL_Rect){(box->w - side) / 2, (box->h - side) / 2, side, side}, square, NULL);
        return square;
    }
    SDL_SoftStretchLinear(blur, NULL, square, NULL);
    int width = shape < 1 ? (int)(size * shape) : size, height = shape < 1 ? size : (int)(size / shape);
    SDL_Rect place = {(size - width) / 2, (size - height) / 2, width, height};
    SDL_SoftStretchLinear(box, NULL, square, &place);
    return square;
}

/* The box in a few large spots, a little darker. Stretched, they are a soft light. */
static SDL_Surface *game_box_blur(const SDL_Surface *box) {
    enum { WIDE = 8, HIGH = 6 };
    SDL_Surface *blur = SDL_CreateRGBSurfaceWithFormat(0, WIDE, HIGH, 32, SDL_PIXELFORMAT_ARGB8888);
    for (int y = 0; blur && y < HIGH; ++y)
        for (int x = 0; x < WIDE; ++x) {
            unsigned long sum[3] = {0}, count = 0;
            for (int py = y * box->h / HIGH; py < (y + 1) * box->h / HIGH; py += 2)
                for (int px = x * box->w / WIDE; px < (x + 1) * box->w / WIDE; px += 2, ++count) {
                    Uint32 color = ((const Uint32 *)((const Uint8 *)box->pixels + py * box->pitch))[px];
                    for (int c = 0; c < 3; ++c) sum[c] += color >> (8 * c) & 255;
                }
            Uint32 color = 0xff000000;
            for (int c = 0; c < 3 && count; ++c) color |= (Uint32)(sum[c] * 7 / count / 10) << (8 * c);
            ((Uint32 *)((Uint8 *)blur->pixels + y * blur->pitch))[x] = color;
        }
    return blur;
}

/* The pictures with this name, or a place for them that is empty. */
static GameShot *game_shot_place(GamesUi *games, const char *key) {
    GameShot *shot = &games->shots[0];
    for (int i = 0; i < GAME_SHOTS; ++i) {
        if (strcmp(games->shots[i].key, key) == 0) {
            games->shots[i].used = ++games->shot_order;
            return &games->shots[i];
        }
        if (games->shots[i].used < shot->used) shot = &games->shots[i];
    }
    game_shot_free(shot);
    SDL_strlcpy(shot->key, key, sizeof(shot->key));
    shot->used = ++games->shot_order;
    return shot;
}

/*
 * The tile is the box, or else the last picture. The background is the last picture of the viewer, or else a scene
 * of the game, or else the colours of its box.
 */
static const GameShot *game_shot(Shell *shell, const Game *game) {
    GamesUi *games = &shell->games;
    char path[PATH_MAX], root[PATH_MAX - 80];
    GameShot *shot = game_shot_place(games, game->key);
    if (shot->ready) return shot;
    shot->ready = true;
    const int flags = O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK;
    SDL_Surface *surface = game_shot_read(game_place(games, game->key, "shot", path, sizeof(path)) ? open(path, flags) : -1);
    /* The games of the app come with a picture. */
    if (!surface && !game->path && apps_root(root, sizeof(root)) && snprintf(path, sizeof(path), "%s/%s/%s.shot", root, games->app, game->key) < (int)sizeof(path))
        surface = game_shot_read(open(path, flags));
    SDL_Surface *box = game->path ? cover_load(&games->covers, game->key, COVER_BOX) : NULL;
    SDL_Surface *blur = box ? game_box_blur(box) : NULL, *square = blur ? game_box_square(box, blur) : NULL;
    SDL_Surface *scene = !surface && game->path ? cover_load(&games->covers, game->key, COVER_SCENE) : NULL;
    SDL_Surface *wide = surface ? surface : scene ? scene : blur, *tile = square ? square : surface ? surface : scene;
    shot->played = surface != NULL;
    shot->boxed = box != NULL;
    shot->scene = scene != NULL;
    shot->soft = wide && wide == blur;
    if (wide) shot->wide = SDL_CreateTextureFromSurface(shell->renderer, wide);
    if (shot->wide) SDL_SetTextureScaleMode(shot->wide, SDL_ScaleModeLinear);
    if (tile) shot->tile = art_picture(&shell->art, tile, GAME_TILE, GAME_TILE, 20, false);
    if (shot->tile) SDL_SetTextureScaleMode(shot->tile, SDL_ScaleModeLinear);
    SDL_FreeSurface(surface);
    SDL_FreeSurface(scene);
    SDL_FreeSurface(box);
    SDL_FreeSurface(blur);
    SDL_FreeSurface(square);
    return shot;
}

static void game_shots_free(GamesUi *games) {
    for (int i = 0; i < GAME_SHOTS; ++i) game_shot_free(&games->shots[i]);
    if (games->ramp_down) SDL_DestroyTexture(games->ramp_down);
    if (games->ramp_side) SDL_DestroyTexture(games->ramp_side);
    games->ramp_down = games->ramp_side = NULL;
}

/* What was played last, and for how many seconds in all. */
static void games_recent_read(GamesUi *games) {
    char path[PATH_MAX];
    games->recent_count = 0;
    char *data = settings_place("games_recent", path, sizeof(path), false) ? live_read(path, 8 << 10, NULL) : NULL, *rest = data;
    for (char *line; games->recent_count < GAMES_RECENT && rest && (line = strsep(&rest, "\n"));) {
        char *key = strsep(&line, "\t");
        if (!key[0] || strlen(key) >= sizeof(games->recent[0].key)) continue;
        strcpy(games->recent[games->recent_count].key, key);
        games->recent[games->recent_count++].seconds = line ? SDL_max(atol(line), 0) : 0;
    }
    free(data);
}

static int games_recent_find(const GamesUi *games, const char *key) {
    for (int i = 0; i < games->recent_count; ++i) if (strcmp(games->recent[i].key, key) == 0) return i;
    return -1;
}

static void games_recent_add(Shell *shell, const char *key, long seconds) {
    GamesUi *games = &shell->games;
    char path[PATH_MAX], data[GAMES_RECENT * 56 + 1] = "";
    int at = games_recent_find(games, key);
    if (at >= 0) seconds += games->recent[at].seconds;
    else if (games->recent_count < GAMES_RECENT) at = games->recent_count++;
    else at = GAMES_RECENT - 1;
    memmove(games->recent + 1, games->recent, (size_t)at * sizeof(games->recent[0]));
    SDL_strlcpy(games->recent[0].key, key, sizeof(games->recent[0].key));
    games->recent[0].seconds = SDL_min(seconds, 99999999);
    size_t used = 0;
    for (int i = 0; i < games->recent_count; ++i) used += (size_t)snprintf(data + used, sizeof(data) - used, "%s\t%ld\n", games->recent[i].key, games->recent[i].seconds);
    if (!shell->self_test && settings_place("games_recent", path, sizeof(path), true)) live_write(path, data, used);
}

/* The first page: some games, then the computers, the library when there are more games, and how to add some. */
static int games_rail(const GamesUi *games) {
    return SDL_min(games->order_count, GAME_RAIL);
}

static int games_tiles(const GamesUi *games) {
    return games_rail(games) + far_paired(&games->far, -1) + (games->list.count > 2) + !profile_child + 2;
}

/* What the tiles after the games are for. */
enum { GAME_EXTRA_LIBRARY, GAME_EXTRA_FAR, GAME_EXTRA_ADD, GAME_EXTRA_COVERS };

static int games_extra(const GamesUi *games, int index) {
    int extra = index - games_tiles(games) + 4;
    return profile_child && extra == GAME_EXTRA_FAR ? GAME_EXTRA_LIBRARY : extra;
}

/* The computer of a tile. */
static const FarHost *games_host(const GamesUi *games, int index) {
    int at = index - games_rail(games) < 0 ? -1 : far_paired(&games->far, index - games_rail(games));
    return at < 0 ? NULL : &games->far.hosts[at];
}

static const Game *games_tile(const GamesUi *games, int index) {
    return index >= 0 && index < games_rail(games) ? &games->list.games[games->order[index]] : NULL;
}

/* Looks up the games again, or stops with that. */
static void games_covers(Shell *shell) {
    GamesUi *games = &shell->games;
    char root[PATH_MAX - 80], path[PATH_MAX];
    covers_stop(&games->covers);
    games->covers_version = 0;
    if (shell->options.covers && !shell->self_test && apps_root(root, sizeof(root)) && snprintf(path, sizeof(path), "%s/%s/covers.txt", root, games->app) < (int)sizeof(path))
        covers_start(&games->covers, path, &games->list);
    for (int i = 0; i < GAME_SHOTS; ++i) game_shot_free(&games->shots[i]);
}

/* Forgets the tiles that have a new picture now. */
static bool games_covers_came(GamesUi *games) {
    GameCovers *covers = &games->covers;
    if (!covers->thread) return false;
    SDL_LockMutex(covers->mutex);
    bool came = covers->version != games->covers_version;
    games->covers_version = covers->version;
    for (int i = 0; came && i < GAME_SHOTS; ++i) {
        GameShot *shot = &games->shots[i];
        if (!shot->key[0]) continue;
        for (int k = 0; k < covers->count; ++k)
            if (strcmp(covers->covers[k].key, shot->key) == 0) {
                const int *state = covers->covers[k].state;
                if ((state[COVER_BOX] == COVER_READY && !shot->boxed) || (state[COVER_SCENE] == COVER_READY && !shot->played && !shot->scene) || state[COVER_BOX] == COVER_KNOWN || (state[COVER_SCENE] == COVER_KNOWN && !shot->played)) game_shot_free(shot);
                break;
            }
    }
    SDL_UnlockMutex(covers->mutex);
    return came;
}

/* What the page says about the chosen game. Read once, and not for every picture. */
static void games_look(Shell *shell) {
    GamesUi *games = &shell->games;
    const Game *game = games->library ? NULL : games_tile(games, games->at);
    char path[PATH_MAX];
    struct stat status;
    games->kept = false;
    games->played = 0;
    if (!game) return;
    games->kept = game_place(games, game->key, "auto", path, sizeof(path)) && lstat(path, &status) == 0 && S_ISREG(status.st_mode) && status.st_size > 0;
    if (games->kept) games->played = status.st_mtime;
}

static void games_glide(Shell *shell, int to) {
    GamesUi *games = &shell->games;
    if (to == games->at) return;
    games->before = games->at;
    games->at = to;
    games->button = 0;
    games->changed = SDL_GetTicks64();
    games_look(shell);
    shell->animating = !shell->lite && !shell->self_test;
}

static const Game *games_focus(const GamesUi *games) {
    int index = (games->row - 1) * GAME_COLUMNS + games->column;
    if (!games->library) return games_tile(games, games->at);
    return games->row > 0 && index < games->shown_count ? &games->list.games[games->shown[index]] : NULL;
}

static void games_scroll(GamesUi *games) {
    int line = SDL_max(games->row - 1, 0);
    if (line < games->scroll) games->scroll = line;
    if (line > games->scroll + 1) games->scroll = line - 1;
}

/* Which systems there are, and the games of the chosen one. The last ones come first. */
static void games_collect(GamesUi *games, const char *focus) {
    int system = games->filter < games->filter_count ? games->filters[games->filter] : -1;
    bool there[GAME_SYSTEMS] = {false};
    for (int i = 0; i < games->list.count; ++i) there[games->list.games[i].system] = true;
    games->filter_count = 0;
    games->filters[games->filter_count++] = -1;
    games->filter = 0;
    for (int i = 0; i < GAME_SYSTEMS; ++i) if (there[i]) {
        if (i == system) games->filter = games->filter_count;
        games->filters[games->filter_count++] = i;
    }
    system = games->filters[games->filter];
    free(games->shown);
    free(games->order);
    games->shown = calloc((size_t)games->list.count + 1, sizeof(int));
    games->order = calloc((size_t)games->list.count + 1, sizeof(int));
    games->shown_count = games->order_count = 0;
    if (!games->shown || !games->order) return;
    for (int r = 0; r < games->recent_count; ++r)
        for (int i = 0; i < games->list.count; ++i) if (strcmp(games->list.games[i].key, games->recent[r].key) == 0) games->order[games->order_count++] = i;
    /* Games of the viewer come before those of the app. */
    for (int own = 0; own < 2; ++own)
        for (int i = 0; i < games->list.count; ++i)
            if ((games->list.games[i].system == GAME_OWN) == (own == 1) && games_recent_find(games, games->list.games[i].key) < 0) games->order[games->order_count++] = i;
    for (int i = 0; i < games->list.count; ++i) if (system < 0 || system == games->list.games[i].system) games->shown[games->shown_count++] = i;
    int at = 0;
    for (int i = 0; focus && i < games->shown_count; ++i) if (strcmp(games->list.games[games->shown[i]].key, focus) == 0) at = i;
    if (games->library && games->row > 0) {
        games->row = 1 + at / GAME_COLUMNS;
        games->column = at % GAME_COLUMNS;
    }
    if (games->library && !games->shown_count) games->row = games->column = 0;
    games_scroll(games);
    games->at = SDL_min(games->at, games_tiles(games) - 1);
    for (int i = 0; focus && i < games_rail(games); ++i) if (strcmp(games->list.games[games->order[i]].key, focus) == 0) games->at = games->before = i;
}

static void games_open(Shell *shell, const char *app) {
    GamesUi *games = &shell->games;
    listen_stop(shell);
    games_close(shell);
    memset(games, 0, sizeof(*games));
    games->screen.file = games->screen.frame = games->far.screen.file = games->far.screen.frame = -1;
    SDL_strlcpy(games->app, app, sizeof(games->app));
    games->open = true;
    games->pads_version = -1;
    games->row = 1;
    games_recent_read(games);
    games_own(&games->list);
    games_collect(games, NULL);
    games_look(shell);
    games->opened = SDL_GetTicks64();
    shell->animating = !shell->lite && !shell->self_test;
    games_scan_start(&games->scan);
    far_start(shell);
}

/* A running game goes back to the list, and stays as it is for the next time. */
static void game_stop(Shell *shell) {
    GamesUi *games = &shell->games;
    if (!games->running) return;
    Uint64 asked = SDL_GetTicks64();
    if (games->screen.child > 0) {
        screen_do(&games->screen, "end", NULL);
        /* It writes what it keeps to the card. The packets must not pile up meanwhile. */
        static char text[SCREEN_TEXT];
        bool gone = false;
        while (!gone && SDL_GetTicks64() - asked < 4000) {
            gone = waitpid(games->screen.child, NULL, WNOHANG) != 0;
            for (ScreenNews news = SCREEN_WORD; !gone && news != SCREEN_NOTHING && news != SCREEN_ENDED;) news = screen_next(&games->screen, text, sizeof(text));
            if (!gone) SDL_Delay(5);
        }
        if (gone) games->screen.child = 0;
        fprintf(stderr, "FOS_GAME_CLOSED pictures=%ld kept_ms=%llu %s\n", games->screen.frames, (unsigned long long)(SDL_GetTicks64() - asked), gone ? "ok" : "killed");
    }
    screen_stop(&games->screen);
    games->running = games->paused = false;
    SDL_AtomicSet(&shell->controllers.playing, 0);
    char key[32];
    SDL_strlcpy(key, games->list.games[games->game].key, sizeof(key));
    for (int i = 0; i < GAME_SHOTS; ++i) if (strcmp(games->shots[i].key, key) == 0) game_shot_free(&games->shots[i]);
    if (!games->library) games->row = 1;
    games->button = 0;
    games_recent_add(shell, key, (long)((asked - games->started_at) / 1000));
    games_collect(games, key);
    games_look(shell);
    games->opened = SDL_GetTicks64();
    shell->animating = !shell->lite && !shell->self_test;
    if (shell->dialog.kind && shell->dialog.id == SET_GAME_MENU) dialog_close(shell);
    shell->last_input = SDL_GetTicks64();
    far_start(shell);
}

static void games_close(Shell *shell) {
    GamesUi *games = &shell->games;
    if (!games->open) return;
    game_stop(shell);
    far_close(shell);
    if (shell->dialog.kind && (shell->dialog.id == SET_GAME_MENU || shell->dialog.id == SET_GAME_START)) dialog_close(shell);
    games_scan_stop(&games->scan);
    games_free(&games->list);
    covers_stop(&games->covers);
    game_shots_free(games);
    free(games->shown);
    free(games->order);
    games->shown = games->order = NULL;
    games->shown_count = games->order_count = 0;
    games->open = false;
}

/* The files of a game: itself, and for a disc all its tracks. */
static bool game_hand_over(AppScreen *screen, const Game *game) {
    const char *name = strrchr(game->path, '/') + 1;
    int file = open(game->path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    bool ok = file >= 0 && screen_file(screen, name, file);
    if (file >= 0) close(file);
    if (!ok || strcasecmp(strrchr(name, '.'), ".cue") != 0) return ok;
    char *list = live_read(game->path, 64 << 10, NULL), track[256], path[PATH_MAX];
    const char *at = list;
    for (int parts = 0; ok && at && parts < GAME_PARTS && game_cue_next(&at, track, sizeof(track)); ++parts) {
        ok = snprintf(path, sizeof(path), "%.*s%s", (int)(name - game->path), game->path, track) < (int)sizeof(path);
        file = ok ? open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW) : -1;
        struct stat status;
        ok = file >= 0 && fstat(file, &status) == 0 && S_ISREG(status.st_mode) && screen_file(screen, track, file);
        if (file >= 0) close(file);
    }
    free(list);
    return ok;
}

static void game_start(Shell *shell, int index, bool resume) {
    GamesUi *games = &shell->games;
    const Game *game = &games->list.games[index];
    char order[420];
    game_stop(shell);
    listen_stop(shell);
    far_stop(shell); /* The game has the device for itself. */
    const char *device = shell->remote.enabled ? "" : player_audio_device[0] ? player_audio_device : getenv("FOS_ALSA_DEVICE");
    games->game = index;
    games->aspect = 4.0 / 3;
    games->keys = 0;
    memset(games->key_until, 0, sizeof(games->key_until));
    memset(games->sent, 0xff, sizeof(games->sent)); /* Everything is new to the game. */
    games->started_at = SDL_GetTicks64();
    if (!screen_start(&games->screen, games->app, UI_WIDTH, UI_HEIGHT, 100, true, device, &shell->sounds, shell->muted ? 0 : shell->volume)) {
        notice(shell, T("Oyun başlatılamadı."));
        far_start(shell);
        return;
    }
    games->running = true;
    games->paused = false;
    if (game->path && !game_hand_over(&games->screen, game)) {
        game_stop(shell);
        notice(shell, T("Oyunun dosyaları okunamadı."));
        return;
    }
    snprintf(order, sizeof(order), "%s p%d-%s %d %s", game->engine, settings_profile, game->key, resume, game->path ? strrchr(game->path, '/') + 1 : "");
    screen_do(&games->screen, "play", order);
    fprintf(stderr, "FOS_GAME %s\n", game->engine);
}

static void game_play(Shell *shell, const Game *game) {
    if (game) game_start(shell, (int)(game - shell->games.list.games), true);
}

/* From the beginning. What was kept is lost with that, so ask. */
static void game_afresh(Shell *shell, const Game *game) {
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_GAME_START, T("Baştan başlansın mı?"), T("Kaldığın yer silinir. Oyunun kendi kayıtları durur."));
    SDL_strlcpy(dialog->values[0], game->key, sizeof(dialog->values[0]));
    dialog_option(dialog, T("Vazgeç"));
    dialog_option(dialog, T("Baştan Başla"));
}

enum { GAME_MENU_ON, GAME_MENU_SAVE, GAME_MENU_LOAD, GAME_MENU_RESET, GAME_MENU_LEAVE };

static void game_menu(Shell *shell) {
    GamesUi *games = &shell->games;
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_GAME_MENU, games->list.games[games->game].title, T("Oyun bekliyor"));
    dialog_option(dialog, T("Oyuna Dön"));
    dialog_option(dialog, T("Bu Anı Kaydet"));
    dialog_option(dialog, T("Kaydedilen Ana Dön"));
    dialog_option(dialog, T("Oyunu Yeniden Başlat"));
    dialog_option(dialog, T("Oyundan Çık"));
}

static void games_accept(Shell *shell, const Dialog *done) {
    GamesUi *games = &shell->games;
    if (!games->open) return;
    if (done->id == SET_GAME_START) {
        for (int i = 0; i < games->list.count && done->selected == 1; ++i) if (strcmp(games->list.games[i].key, done->values[0]) == 0) {
            game_start(shell, i, false);
            return;
        }
        return;
    }
    if (!games->running) return;
    switch (done->selected) {
        case GAME_MENU_SAVE: screen_do(&games->screen, "save", NULL); break;
        case GAME_MENU_LOAD: screen_do(&games->screen, "load", NULL); break;
        case GAME_MENU_RESET: screen_do(&games->screen, "reset", NULL); break;
        case GAME_MENU_LEAVE: game_stop(shell); break;
        default: break;
    }
}

/* The game gets the buttons and the time. */
static bool game_live(const Shell *shell) {
    return shell->games.running && !shell->dialog.kind && !shell->saver && !shell->who.open && !shell->quick.open && !shell->player.active;
}

static int game_remote_button(SDL_Keycode key) {
    return key == SDLK_UP ? PAD_UP : key == SDLK_DOWN ? PAD_DOWN : key == SDLK_LEFT ? PAD_LEFT : key == SDLK_RIGHT ? PAD_RIGHT :
           is_enter(key) ? PAD_RIGHT_BUTTON : key == SDLK_AUDIOPLAY || key == SDLK_PAUSE ? PAD_START : key == SDLK_PAGEUP ? PAD_DOWN_BUTTON : -1;
}

/* The remote control is a controller as well. True when the event is used up. */
static bool games_event(Shell *shell, SDL_Event *event) {
    GamesUi *games = &shell->games;
    int button = game_live(shell) ? game_remote_button(event->key.keysym.sym) : far_live(shell) ? far_remote_button(event->key.keysym.sym) : -1;
    if (button < 0) return false;
    if (event->type == SDL_KEYUP) {
        /* A short press still lasts for some pictures. */
        if (games->key_until[button] == UINT64_MAX) games->key_until[button] = SDL_GetTicks64() + 40;
    } else games->key_until[button] = event->key.state == SDL_PRESSED ? UINT64_MAX : SDL_GetTicks64() + GAME_TAP_MS;
    return true;
}

static bool games_home_key(Shell *shell, SDL_Keycode key) {
    GamesUi *games = &shell->games;
    const Game *game = games_tile(games, games->at);
    int tiles = games_tiles(games), last = games->button ? 1 : 0;
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        if (games->row != 2) games_close(shell);
        else games->row = 1;
        return true;
    }
    if (is_enter(key)) {
        if (game && games->row == 2 && last) game_afresh(shell, game);
        else if (game) game_play(shell, game);
        else if (games_host(games, games->at)) far_open(shell, games_host(games, games->at)->key);
        else if (games_extra(games, games->at) == GAME_EXTRA_FAR) far_open(shell, NULL);
        else if (games_extra(games, games->at) == GAME_EXTRA_LIBRARY) {
            games->library = true;
            games->row = 1;
            games->column = games->scroll = 0;
        } else if (games_extra(games, games->at) == GAME_EXTRA_COVERS) {
            shell->options.covers = !shell->options.covers;
            option_save(shell, "game_covers", shell->options.covers);
            games_covers(shell);
        } else return false;
        return true;
    }
    if (key == SDLK_DOWN && games->row != 2 && game) games->row = 2;
    else if (key == SDLK_UP && games->row == 2) games->row = 1;
    else if (games->row == 2) {
        if (key == SDLK_RIGHT && !games->button && games->kept) games->button = 1;
        else if (key == SDLK_LEFT && games->button) games->button = 0;
        else return false;
    } else {
        int to = key == SDLK_LEFT ? games->at - 1 : key == SDLK_RIGHT ? games->at + 1 : key == SDLK_PAGEUP ? SDL_max(games->at - 4, 0) : key == SDLK_PAGEDOWN ? SDL_min(games->at + 4, tiles - 1) : -1;
        if (to < 0 || to >= tiles || to == games->at) return false;
        games_glide(shell, to);
    }
    return true;
}

static bool games_key(Shell *shell, SDL_Keycode key) {
    GamesUi *games = &shell->games;
    bool back = key == SDLK_ESCAPE || key == SDLK_BACKSPACE;
    if (games->running) {
        if (!back && key != SDLK_MENU && key != SDLK_AUDIOSTOP) return false;
        game_menu(shell);
        return true;
    }
    if (games->far.state != FAR_IDLE) return far_game_key(shell, key);
    if (games->far.open) return far_page_key(shell, key);
    if (!games->library) return games_home_key(shell, key);
    if (back) {
        games->library = false;
        games_look(shell);
        games->opened = SDL_GetTicks64();
        shell->animating = !shell->lite && !shell->self_test;
        return true;
    }
    if (is_enter(key)) {
        if (!games->row) return false;
        game_play(shell, games_focus(games));
        return true;
    }
    if (!games->row) {
        int next = games->filter + (key == SDLK_RIGHT) - (key == SDLK_LEFT);
        if (key == SDLK_DOWN && games->shown_count) {
            games->row = 1;
            games->column = 0;
        } else if (next != games->filter && next >= 0 && next < games->filter_count) {
            games->filter = next;
            games->scroll = 0;
            games_collect(games, NULL);
        } else return false;
        return true;
    }
    int index = (games->row - 1) * GAME_COLUMNS + games->column, lines = (games->shown_count + GAME_COLUMNS - 1) / GAME_COLUMNS;
    if (key == SDLK_LEFT && games->column) --games->column;
    else if (key == SDLK_RIGHT && games->column + 1 < GAME_COLUMNS && index + 1 < games->shown_count) ++games->column;
    else if (key == SDLK_UP || key == SDLK_PAGEUP) --games->row;
    else if ((key == SDLK_DOWN || key == SDLK_PAGEDOWN) && games->row < lines) {
        ++games->row;
        games->column = SDL_min(games->column, games->shown_count - 1 - (games->row - 1) * GAME_COLUMNS);
    } else return false;
    games_scroll(games);
    return true;
}

static void game_word(Shell *shell, char *text) {
    GamesUi *games = &shell->games;
    int width, height, aspect;
    if (sscanf(text, "running %d %d %d", &width, &height, &aspect) == 3) games->aspect = SDL_clamp(aspect / 1000.0, 0.5, 2.4);
    else if (strncmp(text, "failed", 6) == 0) {
        fprintf(stderr, "FOS_GAME_FAILED %.60s\n", text);
        game_stop(shell);
        notice(shell, T("Bu oyun açılamadı. Dosya bozuk olabilir ya da desteklenmiyor."));
    } else if (strncmp(text, "saved ", 6) == 0) notice(shell, text[6] == '1' ? T("Bu an kaydedildi.") : T("Kaydedilemedi."));
    else if (strncmp(text, "loaded ", 7) == 0 && text[7] != '1') notice(shell, T("Bu oyunda kaydedilmiş bir an yok."));
}

/* Send what changed on the controllers. */
static void game_pads(Shell *shell, bool live) {
    GamesUi *games = &shell->games;
    Uint64 now = SDL_GetTicks64();
    uint32_t remote = 0;
    for (int button = 0; button <= PAD_HOME; ++button) {
        if (!live) games->key_until[button] = 0;
        if (games->key_until[button] > now) remote |= PAD_BIT(button);
    }
    for (int i = 0; i < PADS_PLAYERS; ++i) {
        uint32_t buttons = 0;
        int stick[4] = {0};
        if (live && shell->controllers.mutex) {
            SDL_LockMutex(shell->controllers.mutex);
            buttons = shell->controllers.players[i].buttons;
            memcpy(stick, shell->controllers.players[i].stick, sizeof(stick));
            SDL_UnlockMutex(shell->controllers.mutex);
        }
        if (!i) buttons |= remote;
        buttons &= 0xffff;
        if (buttons == games->sent[i] && memcmp(stick, games->stick[i], sizeof(stick)) == 0) continue;
        char text[80];
        snprintf(text, sizeof(text), "%d %x %d %d %d %d", i, buttons, stick[0], stick[1], stick[2], stick[3]);
        screen_do(&games->screen, "pad", text);
        games->sent[i] = buttons;
        memcpy(games->stick[i], stick, sizeof(stick));
        shell->last_input = now;
    }
}

/* Returns true when the screen has to be drawn again. */
static bool games_tick(Shell *shell) {
    GamesUi *games = &shell->games;
    static char text[SCREEN_TEXT];
    bool changed = false;
    if (!games->open) return false;
    SDL_AtomicSet(&games->covers.paused, games->running || games->far.state != FAR_IDLE); /* The game has the device for itself. */
    if (!games->running) {
        int version = shell->controllers.mutex ? SDL_AtomicGet(&shell->controllers.version) : 0;
        if (version != games->pads_version) {
            games->pads_version = version;
            games->pads = pads_count(&shell->controllers, games->pad, sizeof(games->pad));
            text_plain(games->pad);
            changed = true;
        }
        if (games->scan.thread && SDL_AtomicGet(&games->scan.done)) {
            const Game *game = games_focus(games);
            char focus[32] = "";
            if (game && (games->library ? games->row > 1 || games->column : games->at || games->row == 2)) SDL_strlcpy(focus, game->key, sizeof(focus));
            games_free(&games->list);
            games->list = games->scan.found;
            memset(&games->scan.found, 0, sizeof(games->scan.found));
            fprintf(stderr, "FOS_GAMES_FOUND %d of %d files\n", games->list.count, games->list.visited);
            games_scan_stop(&games->scan);
            games->searched = true;
            games_collect(games, focus);
            games_look(shell);
            games_covers(shell);
            changed = true;
        }
        changed = games_covers_came(games) || changed;
        return far_tick(shell) || changed;
    }
    bool live = game_live(shell);
    SDL_AtomicSet(&shell->controllers.playing, live);
    if (games->paused == live) {
        games->paused = !live;
        screen_do(&games->screen, "pause", live ? "0" : "1");
    }
    game_pads(shell, live);
    for (int i = 0; i < 40 && games->running; ++i) {
        ScreenNews news = screen_next(&games->screen, text, sizeof(text));
        if (news == SCREEN_NOTHING) break;
        changed = true;
        if (news == SCREEN_WORD) game_word(shell, text);
        if (news == SCREEN_ENDED) {
            fprintf(stderr, "FOS_GAME_ENDED after_ms=%llu\n", (unsigned long long)(SDL_GetTicks64() - games->started_at));
            game_stop(shell);
            notice(shell, T("Oyun beklenmedik şekilde kapandı."));
        }
    }
    SDL_AtomicSet(&games->screen.sound.volume, shell->muted ? 0 : shell->volume);
    if (getenv("FOS_TEST_SCREEN") && games->running) {
        static Uint64 at;
        static long before;
        Uint64 now = SDL_GetTicks64();
        if (now - at >= 3000) {
            if (games->screen.frames > before) fprintf(stderr, "FOS_GAME_RATE %.2f draw_ms=%.1f\n", (double)(games->screen.frames - before) * 1000 / (double)(now - at), shell->last_frame_ms);
            at = now;
            before = games->screen.frames;
        }
    }
    return changed;
}

/* Drawing */

/* A white picture that becomes solid towards one side. Tinted, it makes all the soft shades of this page. */
static SDL_Texture *games_ramp(Shell *shell, SDL_Texture **ramp, bool side) {
    if (*ramp) return *ramp;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, side ? 128 : 2, side ? 2 : 128, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return NULL;
    for (int i = 0; i < 256; ++i) {
        int along = i / 2, across = i % 2, x = side ? along : across, y = side ? across : along;
        float t = (float)along / 127, solid = t * t * (3 - 2 * t);
        ((Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch))[x] = (Uint32)(solid * 255) << 24 | 0xffffff;
    }
    *ramp = SDL_CreateTextureFromSurface(shell->renderer, surface);
    SDL_FreeSurface(surface);
    if (*ramp) {
        SDL_SetTextureBlendMode(*ramp, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(*ramp, SDL_ScaleModeLinear);
    }
    return *ramp;
}

static void games_shade(Shell *shell, bool side, bool turned, SDL_FRect area, SDL_Color color, float alpha) {
    SDL_Texture *ramp = games_ramp(shell, side ? &shell->games.ramp_side : &shell->games.ramp_down, side);
    if (!ramp) return;
    SDL_SetTextureColorMod(ramp, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(ramp, (Uint8)(SDL_clamp(alpha, 0, 1) * 255));
    SDL_RenderCopyExF(shell->renderer, ramp, NULL, &area, 0, NULL, !turned ? SDL_FLIP_NONE : side ? SDL_FLIP_HORIZONTAL : SDL_FLIP_VERTICAL);
}

/* The whole screen in the picture or in the colours of one tile. */
static void draw_games_back(Shell *shell, int index, float alpha) {
    static const SDL_Color night[2] = {{44, 52, 104, 255}, {12, 14, 34, 255}};
    const Game *game = games_tile(&shell->games, index);
    const GameShot *shot = game ? game_shot(shell, game) : NULL;
    const SDL_FRect all = {0, 0, UI_WIDTH, UI_HEIGHT};
    if (alpha <= 0) return;
    if (shot && shot->wide) {
        int width = 0, height = 0;
        SDL_QueryTexture(shot->wide, NULL, NULL, &width, &height);
        /* All these screens had the shape 4:3, whatever their number of pixels. */
        const SDL_Rect middle = shot->soft ? (SDL_Rect){0, 0, width, height} : (SDL_Rect){0, height / 8, width, height * 3 / 4};
        SDL_SetTextureBlendMode(shot->wide, SDL_BLENDMODE_BLEND);
        SDL_SetTextureAlphaMod(shot->wide, (Uint8)(alpha * 255));
        SDL_RenderCopyF(shell->renderer, shot->wide, &middle, &all);
        return;
    }
    SDL_Color top = game ? game_systems[game->system].top : night[0], bottom = game ? game_systems[game->system].bottom : night[1];
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, (SDL_Color){top.r, top.g, top.b, (Uint8)(alpha * 255)});
    games_shade(shell, false, false, all, bottom, alpha);
    art_glyph_icon(&shell->art, ICON_GAMEPAD, 950, 400, 420, 0, white, 0.16f * alpha);
}

static void draw_games_ground(Shell *shell, float ease) {
    GamesUi *games = &shell->games;
    static const SDL_Color dark = {6, 7, 12, 255};
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, dark);
    if (ease < 1) draw_games_back(shell, games->before, 1);
    draw_games_back(shell, games->at, ease);
    /* Dark where there are words, and clear where the picture is. */
    games_shade(shell, false, true, (SDL_FRect){0, 0, UI_WIDTH, 380}, dark, 0.86f);
    games_shade(shell, false, false, (SDL_FRect){0, 250, UI_WIDTH, UI_HEIGHT - 250}, dark, 0.94f);
    games_shade(shell, true, true, (SDL_FRect){0, 0, 900, UI_HEIGHT}, dark, 0.7f);
}

static void draw_games_tile(Shell *shell, int index, float x, float y, float size, float focus) {
    static const SDL_Color plates[2] = {{74, 80, 108, 255}, {38, 42, 62, 255}};
    const GamesUi *games = &shell->games;
    const Game *game = games_tile(games, index);
    const GameShot *shot = game ? game_shot(shell, game) : NULL;
    float grow = size / GAME_TILE - 1, bx = x + (size - GAME_TILE) / 2, by = y + (size - GAME_TILE) / 2;
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_GLOW, bx, by, GAME_TILE, GAME_TILE, 20, theme.glow, theme.glow, grow, focus);
    if (shot && shot->tile) SDL_RenderCopyF(shell->renderer, shot->tile, NULL, &(SDL_FRect){x, y, size, size});
    else {
        SDL_Color top = game ? game_systems[game->system].top : plates[0], bottom = game ? game_systems[game->system].bottom : plates[1];
        art_shape(&shell->art, SPRITE_PANEL, bx, by, GAME_TILE, GAME_TILE, 20, top, bottom, grow, 1);
        art_glyph_icon(&shell->art, game ? ICON_GAMEPAD : games_host(games, index) || games_extra(games, index) == GAME_EXTRA_FAR ? ICON_DISPLAY : games_extra(games, index) == GAME_EXTRA_LIBRARY ? ICON_FOLDER : games_extra(games, index) == GAME_EXTRA_ADD ? ICON_DOWNLOAD : ICON_PHOTO, x + size / 2, y + size / 2, 84, grow, white, 0.95f);
    }
    if (focus > 0.01f) art_shape(&shell->art, SPRITE_RING, bx - 5, by - 5, GAME_TILE + 10, GAME_TILE + 10, 25, white, white, grow, focus);
}

/* Name of the page, the controllers and the time. */
static void draw_games_bar(Shell *shell, const char *name) {
    const GamesUi *games = &shell->games;
    char value[32];
    art_icon(&shell->art, ICON_GAMEPAD, PAGE_X, 28, 28, white, 1);
    text(shell, FONT_HEAD, name, PAGE_X + 42, 42, 0, 0, white, 1);
    clock_text(shell, value, sizeof(value));
    float x = PAGE_RIGHT - text(shell, FONT_CLOCK, value, PAGE_RIGHT, 42, 1, 0, white, 1) - 30;
    for (int i = games->pads; i > 0; --i) {
        snprintf(value, sizeof(value), "%d", i);
        x -= text(shell, FONT_SMALL, value, x, 43, 1, 0, theme.amber, 1) + 30;
        art_icon(&shell->art, ICON_GAMEPAD, x, 31, 24, theme.amber, 1);
        x -= 16;
    }
}

static float draw_games_button(Shell *shell, Icon icon, const char *name, float x, float y, bool focused, bool main) {
    static const SDL_Color glass = {255, 255, 255, 46};
    int width = (int)text_width(shell, FONT_HEAD, name) + (main ? 116 : 92);
    if (focused) art_shape(&shell->art, SPRITE_GLOW, x, y, width, 60, 30, theme.glow, theme.glow, 0.04f, 1);
    art_shape(&shell->art, SPRITE_PANEL, x, y, width, 60, 30, main || focused ? bright_top : glass, main || focused ? bright_bottom : glass, focused ? 0.04f : 0, main && !focused ? 0.86f : 1);
    art_icon(&shell->art, icon, x + 28, y + 18, 24, main || focused ? ink : white, 1);
    text(shell, FONT_HEAD, name, x + 64, y + 30, 0, 0, main || focused ? ink : white, 1);
    return (float)width;
}

/* "Oynadığın süre: 2 sa 10 dk · Dün oynadın" */
static void games_story(const GamesUi *games, const Game *game, char *line, size_t size) {
    char span[40];
    int at = games_recent_find(games, game->key);
    line[0] = '\0';
    if (at < 0) {
        SDL_strlcpy(line, game->path ? T("Henüz oynamadın. İlk macera seni bekliyor.") : T("FOS TV ile gelir, hemen oynayabilirsin."), size);
        return;
    }
    struct tm now, then;
    time_t today = time(NULL);
    localtime_r(&today, &now);
    localtime_r(&games->played, &then);
    now.tm_hour = then.tm_hour = 12;
    now.tm_min = now.tm_sec = then.tm_min = then.tm_sec = 0;
    now.tm_isdst = then.tm_isdst = -1;
    int days = games->played ? (int)lround(difftime(mktime(&now), mktime(&then)) / 86400) : -1;
    format_span((double)games->recent[at].seconds, span, sizeof(span));
    size_t used = (size_t)snprintf(line, size, T("Oynadığın süre: %s"), span);
    if (days < 0 || used + 8 >= size) return;
    used += (size_t)snprintf(line + used, size - used, "  ·  ");
    if (days < 2) SDL_strlcpy(line + used, days ? T("Dün oynadın") : T("Bugün oynadın"), size - used);
    else snprintf(line + used, size - used, T("%d gün önce oynadın"), days);
}

static void draw_games_words(Shell *shell, float shown) {
    GamesUi *games = &shell->games;
    const Game *game = games_tile(games, games->at);
    const float x = PAGE_X + 24 * (1 - shown);
    char line[200];
    if (games_host(games, games->at)) {
        draw_far_words(shell, games_host(games, games->at), x, shown);
        return;
    }
    if (!game) {
        bool library = games_extra(games, games->at) == GAME_EXTRA_LIBRARY;
        if (games_extra(games, games->at) == GAME_EXTRA_COVERS) {
            text(shell, FONT_HERO, T("Oyun Kapakları"), x, 470, 0, 0, white, shown);
            text(shell, FONT_BODY, T("Oyunların kutu resimleri libretro-thumbnails arşivinden gelir. Yalnızca bulunan resim istenir."), x, 526, 0, PAGE_W, theme.summary, shown);
            draw_games_button(shell, ICON_PHOTO, shell->options.covers ? T("Açık") : T("Kapalı"), x, 566, true, true);
            return;
        }
        if (games_extra(games, games->at) == GAME_EXTRA_FAR) {
            text(shell, FONT_HERO, T("Cihazlarım"), x, 470, 0, 0, white, shown);
            text(shell, FONT_BODY, T("Bilgisayarındaki oyunları televizyonda oyna. Oyun bilgisayarda çalışır, görüntüsü buraya gelir."), x, 526, 0, PAGE_W, theme.summary, shown);
            draw_games_button(shell, ICON_DISPLAY, T("Aç"), x, 566, true, true);
            return;
        }
        text(shell, FONT_HERO, library ? T("Kitaplık") : T("Oyun Ekle"), x, 470, 0, 0, white, shown);
        if (library) snprintf(line, sizeof(line), T("%d oyunun hepsi burada."), games->list.count);
        else SDL_strlcpy(line, games->searched ? T("Oyun dosyalarını USB belleğe ya da ağ klasörüne koy, burada kendiliğinden görünürler.") : T("Oyunların aranıyor…"), sizeof(line));
        text(shell, FONT_BODY, line, x, 526, 0, PAGE_W, theme.summary, shown);
        if (!library) {
            text(shell, FONT_SMALL, "NES  ·  SNES  ·  Game Boy  ·  Game Boy Color  ·  Game Boy Advance  ·  Master System  ·  Game Gear  ·  Mega Drive  ·  PlayStation", x, 566, 0, PAGE_W, theme.soft, shown);
            text(shell, FONT_SMALL, T("Oyun kolunu USB ile tak ya da Ayarlar › Bluetooth bölümünden eşleştir. Kumandayla da oynanır."), x, 602, 0, PAGE_W, theme.soft, shown);
        } else draw_games_button(shell, ICON_FOLDER, T("Aç"), x, 566, games->row != 2, true);
        return;
    }
    static const SDL_Color chip = {255, 255, 255, 50};
    const char *system = game->system ? game_systems[game->system].name : T("Hazır Oyun");
    int width = (int)text_width(shell, FONT_SMALL, system) + 28;
    art_shape(&shell->art, SPRITE_PANEL, x, 398, width, 30, 15, chip, chip, 0, shown);
    text(shell, FONT_SMALL, system, x + 14, 413, 0, 0, white, shown);
    text(shell, FONT_HERO, game->title, x - 2, 470, 0, 1000, white, shown);
    games_story(games, game, line, sizeof(line));
    text(shell, FONT_BODY, line, x, 526, 0, 1000, theme.summary, shown);
    float next = PAGE_X + draw_games_button(shell, ICON_PLAY, games->kept ? T("Devam Et") : T("Oyna"), PAGE_X, 566, games->row == 2 && !games->button, true) + 18;
    if (games->kept) draw_games_button(shell, ICON_RESTART, T("Baştan Başla"), next, 566, games->row == 2 && games->button, false);
}

static void draw_games_home(Shell *shell) {
    GamesUi *games = &shell->games;
    bool still = shell->lite || shell->self_test;
    float ease = still ? 1 : art_ease(games->changed, 420), rail = still ? 1 : art_ease(games->changed, 240), shown = still ? 1 : art_ease(games->opened, 420);
    if (ease < 1 || shown < 1) shell->animating = true;
    draw_games_ground(shell, ease);
    draw_games_bar(shell, T("Oyun Merkezi"));
    /* The chosen tile is large and stays in its place, the rail moves below it. */
    float at = (float)games->before + (float)(games->at - games->before) * rail;
    int tiles = games_tiles(games);
    float first = SDL_max(at - 1, 0); /* One of those before stays in sight. */
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < tiles; ++i) {
            if ((i == games->at) != (pass == 1)) continue;
            float near = SDL_max(1 - fabsf((float)i - at), 0), size = GAME_SMALL + (GAME_TILE - GAME_SMALL) * near;
            float x = PAGE_X + ((float)i - first) * (GAME_SMALL + GAME_GAP) + (GAME_TILE - GAME_SMALL) * SDL_clamp((float)i - at, 0, 1) + 60 * (1 - shown);
            if (x > UI_WIDTH + 40 || x + size < -40) continue;
            draw_games_tile(shell, i, x, 96, size, games->row == 2 ? 0 : near);
        }
    draw_games_words(shell, SDL_min(ease, shown));
}

static void draw_games_library(Shell *shell) {
    GamesUi *games = &shell->games;
    static const SDL_Color ground[2] = {{30, 34, 62, 255}, {8, 9, 16, 255}};
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, ground[0]);
    games_shade(shell, false, false, (SDL_FRect){0, 0, UI_WIDTH, UI_HEIGHT}, ground[1], 1);
    draw_games_bar(shell, T("Kitaplık"));
    float x = PAGE_X;
    for (int i = 0; i < games->filter_count; ++i) {
        const char *name = games->filters[i] < 0 ? T("Tüm Oyunlar") : games->filters[i] == GAME_OWN ? T("Hazır Oyunlar") : game_systems[games->filters[i]].name;
        int width = (int)text_width(shell, FONT_BODY, name) + 34;
        bool chosen = i == games->filter, focused = chosen && !games->row;
        if (chosen) panel(shell, x, 96, width, 42, 21, focused ? 1 : 0, 0.03f, 1);
        text(shell, FONT_BODY, name, x + (float)width / 2, 117, 0.5f, 0, focused ? ink : chosen ? white : theme.soft, 1);
        x += (float)width + 4;
    }
    for (int pass = 0; pass < 2; ++pass)
        for (int i = games->scroll * GAME_COLUMNS; i < SDL_min(games->shown_count, (games->scroll + 3) * GAME_COLUMNS); ++i) {
            const Game *game = &games->list.games[games->shown[i]];
            bool current = games->row - 1 == i / GAME_COLUMNS && games->column == i % GAME_COLUMNS;
            if (current != (pass == 1)) continue;
            float tx = PAGE_X + (float)(i % GAME_COLUMNS * GAME_STEP_X), ty = GAME_TOP - 20 + (float)((i / GAME_COLUMNS - games->scroll) * GAME_STEP_Y);
            const GameShot *shot = game_shot(shell, game);
            float grow = current ? 0.06f : 0;
            if (current) art_shape(&shell->art, SPRITE_GLOW, tx, ty, GAME_TILE, GAME_TILE, 20, theme.glow, theme.glow, grow, 1);
            if (shot->tile) SDL_RenderCopyF(shell->renderer, shot->tile, NULL, &(SDL_FRect){tx - GAME_TILE * grow / 2, ty - GAME_TILE * grow / 2, GAME_TILE * (1 + grow), GAME_TILE * (1 + grow)});
            else {
                art_shape(&shell->art, SPRITE_PANEL, tx, ty, GAME_TILE, GAME_TILE, 20, game_systems[game->system].top, game_systems[game->system].bottom, grow, 1);
                art_glyph_icon(&shell->art, ICON_GAMEPAD, tx + GAME_TILE / 2.0f, ty + GAME_TILE / 2.0f, 84, grow, white, 0.95f);
            }
            if (current) art_shape(&shell->art, SPRITE_RING, tx - 5, ty - 5, GAME_TILE + 10, GAME_TILE + 10, 25, white, white, grow, 1);
            text(shell, FONT_BODY, game->title, tx + 2, ty + GAME_TILE + 26, 0, GAME_TILE, current ? white : theme.soft, 1);
            text(shell, FONT_SMALL, game->system ? game_systems[game->system].name : T("Hazır Oyun"), tx + 2, ty + GAME_TILE + 48, 0, GAME_TILE, theme.muted, 1);
        }
}

static void draw_games(Shell *shell) {
    GamesUi *games = &shell->games;
    if (games->far.state != FAR_IDLE) {
        draw_far_game(shell);
        return;
    }
    if (!games->running) {
        if (games->far.open) draw_far_page(shell);
        else if (games->library) draw_games_library(shell);
        else draw_games_home(shell);
        return;
    }
    screen_update(&games->screen, shell->renderer);
    if (!games->screen.texture) {
        draw_games_ground(shell, 1);
        text(shell, FONT_HERO, games->list.games[games->game].title, PAGE_X - 2, 470, 0, 1000, white, 1);
        text(shell, FONT_BODY, T("Açılıyor…"), PAGE_X, 526, 0, 0, theme.summary, 1);
        return;
    }
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, (SDL_Color){0, 0, 0, 255});
    double width = UI_HEIGHT * games->aspect, height = UI_HEIGHT;
    if (width > UI_WIDTH) {
        height = UI_WIDTH / games->aspect;
        width = UI_WIDTH;
    }
    SDL_RenderCopyF(shell->renderer, games->screen.texture, NULL, &(SDL_FRect){(float)(UI_WIDTH - width) / 2, (float)(UI_HEIGHT - height) / 2, (float)width, (float)height});
    /* How to get out, while it begins. */
    if (SDL_GetTicks64() - games->started_at < 6000) {
        static const SDL_Color glass = {20, 20, 26, 225};
        const char *hint = games->pads ? T("Menü için Select + Start ya da ortadaki tuş") : T("Menü için Geri tuşuna bas");
        int wide = (int)text_width(shell, FONT_SMALL, hint) + 48;
        art_shape(&shell->art, SPRITE_PANEL, (float)(UI_WIDTH - wide) / 2, 660, wide, 40, 20, glass, glass, 0, 1);
        text(shell, FONT_SMALL, hint, UI_WIDTH / 2.0f, 680, 0.5f, 0, white, 1);
    }
}

#endif
