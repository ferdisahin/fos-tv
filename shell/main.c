#include <SDL.h>
#include <SDL_ttf.h>
#include <SDL_syswm.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <stdio.h>
#include <string.h>
#include <time.h>
#define FOS_VERSION "0.7-dev"

#include "system.h"
#include "library.h"
#include "player.h"
#include "remote_client.h"
#include "cec_input.h"
#include "art.h"
#include "catalog.h"
#include "wifi.h"
#include "bluetooth.h"
#include "live.h"

#define UI_WIDTH 1280
#define UI_HEIGHT 720
#define TEXT_CACHE_SIZE 160
#define FILE_ROWS 7
#define SETTINGS_COUNT 8
#define ITEM_LIMIT 96
#define DIALOG_OPTIONS 16
#define ROW_LIMIT 24
#define SIDE_X 372
#define SIDE_W 852
#define TV_ROWS 8
#define TV_LOGOS 48
#define TV_FAVORITES 500
#define FOS_EXIT_POWEROFF 70
#define FOS_EXIT_REBOOT 71

typedef enum { FONT_HERO, FONT_TITLE, FONT_CLOCK, FONT_HEAD, FONT_BODY, FONT_SMALL, FONT_COUNT } FontRole;
typedef enum { PAGE_HOME, PAGE_FILMS, PAGE_MUSIC, PAGE_TV, PAGE_FILES, PAGE_SETTINGS, PAGE_COUNT } Page;
typedef enum {
    ROW_NAV, ROW_HERO, ROW_APPS, ROW_CONTINUE, ROW_RECENT, ROW_GRID, ROW_EMPTY, ROW_LIST, ROW_SETTINGS, ROW_TV
} RowKind;

typedef struct {
    RowKind kind;
    int count;
    int y;
    int height;
    int first;
} Row;

typedef struct {
    CatalogItem item;
    SDL_Surface *picture;
    SDL_Texture *cards[2];
} Film;

typedef struct {
    SDL_Texture *texture;
    int font;
    int limit;
    SDL_Color color;
    char value[256];
    float width;
    float height;
    Uint64 used;
} TextSprite;

typedef enum { ITEM_SECTION, ITEM_NOTE, ITEM_INFO, ITEM_ACTION, ITEM_TOGGLE, ITEM_SLIDER } ItemKind;

typedef struct {
    ItemKind kind;
    int id;
    int index;
    Icon icon;
    char title[160];
    char value[160];
    uint64_t key;
    int level; /* A bar from 0 to 100, or -1. */
    bool on;
    bool locked;
    int y;
    int height;
} Item;

typedef enum { DIALOG_NONE, DIALOG_LIST, DIALOG_KEYBOARD } DialogKind;

typedef struct {
    DialogKind kind;
    int id;
    char title[128];
    char text[160];
    bool large;
    /* List */
    char options[DIALOG_OPTIONS][100];
    char values[DIALOG_OPTIONS][24];
    int count;
    int selected;
    int scroll;
    int active;
    /* Keyboard */
    char input[512];
    int minimum;
    int limit;
    bool secret;
    bool reveal;
    int layer;
    int row;
    int column;
    /* Subject */
    WifiNetwork network;
    BluetoothDevice device;
    int number;
    uint64_t subject;
} Dialog;

typedef struct {
    int wifi;
    int bluetooth;
    int saver;
    int backdrop;
    int clock12;
    int resume;
    int zone;
    char name[48];
    char speaker[24];
} Options;

typedef struct {
    uint64_t key;
    SDL_Surface *surface;
    SDL_Texture *texture;
    Uint64 used;
    bool bright;
} LogoSlot;

typedef struct {
    LiveList *list;
    Guide *guide;
    int version;
    bool loading;
    /* Browsing */
    int section;
    int section_scroll;
    Spring section_y;
    bool side; /* The channels have the focus, not the sections. */
    int *shown;
    int shown_count;
    int selected;
    int scroll;
    char search[72];
    uint64_t favorites[TV_FAVORITES];
    int favorite_count;
    LogoSlot logos[TV_LOGOS];
    Uint64 logo_order;
    /* Watching */
    bool playing;
    int channel;
    bool started;
    bool steady; /* The stream has shown a picture or played sound. */
    bool details;
    bool bar;
    char message[128];
    int attempts;
    int number;
    Uint64 number_until;
    Uint64 zap_at;
    Uint64 retry_at;
    Uint64 changed_at;
    Uint64 playing_since;
    int frames;
    double position;
} LiveUi;

typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    RemoteDisplay remote;
    CecInput cec;
    TTF_Font *fonts[FONT_COUNT];
    TTF_Font *fallbacks[FONT_COUNT];
    SDL_RendererInfo info;
    TextSprite cache[TEXT_CACHE_SIZE];
    Uint64 cache_order;
    Art art;
    SystemInfo system;
    Uint64 last_system_check;
    Uint64 last_library_check;
    Uint64 volume_changed_at;
    Library library;

    Catalog catalog;
    int catalog_version;
    bool catalog_ready;
    Film films[CATALOG_LIMIT];
    int film_count;
    int sorted[CATALOG_LIMIT];
    int continued[CATALOG_LIMIT];
    int continue_count;
    ResumeList resume;

    Player player;
    Uint64 player_controls_until;
    uint64_t playing_key;
    double resume_at;
    Uint64 resume_saved_at;

    int page;
    Row rows[ROW_LIMIT];
    int row_count;
    int row;
    int columns[ROW_LIMIT];
    int old_row;
    int old_column;
    Uint64 focus_changed;
    Uint64 page_changed;
    Uint64 last_step;
    float focus_ease;
    float page_ease;
    Spring nav_x;
    Spring nav_w;
    Spring scroll;
    Spring dim;
    Spring list_y;
    Spring continue_x;
    Spring recent_x;

    PerformancePreference preference;
    int volume;
    bool muted;
    bool volume_dirty;
    Options options;
    int settings_tab;
    Item items[ITEM_LIMIT];
    int item_count;
    int item;
    bool item_focus;
    Spring item_scroll;
    Dialog dialog;
    char notice[160];
    Uint64 notice_until;
    Uint64 last_input;
    bool saver;
    Uint64 sleep_at;
    bool sleep_warned;
    Wifi wifi;
    WifiView wifi_view;
    int wifi_version;
    Uint64 wifi_since;
    Bluetooth bluetooth;
    BluetoothView bluetooth_view;
    int bluetooth_version;
    Uint64 bluetooth_since;
    char pairing[24];
    Live live;
    LiveUi tv;
    int power_request;
    int slow_frames;
    bool running;
    bool lite;
    bool hardware_lite;
    bool adaptive_lite;
    bool animating;
    bool self_test;
    Uint64 slow_at;
    double last_frame_ms;
} Shell;

#include "ui.h"

static void apply_profile(Shell *shell) {
    bool pressure = (shell->system.memory_total_mb > 0 && shell->system.memory_available_mb < 180) ||
                    (shell->system.temperature_c >= 80.0);
    shell->lite = shell->preference == PERFORMANCE_LITE ||
        (shell->preference == PERFORMANCE_AUTO && (shell->hardware_lite || shell->adaptive_lite || pressure));
}

/* Films of the current catalogue that have a saved position, latest first. */
static void refresh_continued(Shell *shell) {
    shell->continue_count = 0;
    if (!shell->options.resume) {
        layout(shell);
        return;
    }
    for (int i = 0; i < shell->resume.count; ++i)
        for (int j = 0; j < shell->film_count; ++j)
            if (shell->films[j].item.key == shell->resume.points[i].key) shell->continued[shell->continue_count++] = j;
    layout(shell);
}

static const Shell *sorting;
static int film_compare(const void *left, const void *right) {
    return strcasecmp(sorting->films[*(const int *)left].item.title, sorting->films[*(const int *)right].item.title);
}

/* Take over new results from the catalogue thread. Returns true if anything changed. */
static bool catalog_sync(Shell *shell) {
    int version = SDL_AtomicGet(&shell->catalog.version);
    if (version == shell->catalog_version) return false;
    static Film next[CATALOG_LIMIT];
    memset(next, 0, sizeof(next));
    SDL_LockMutex(shell->catalog.mutex);
    int count = shell->catalog.count;
    for (int i = 0; i < count; ++i) {
        next[i].item = shell->catalog.items[i];
        for (int j = 0; j < shell->film_count; ++j) {
            Film *old = &shell->films[j];
            if (old->item.key != next[i].item.key) continue;
            next[i].picture = old->picture;
            memcpy(next[i].cards, old->cards, sizeof(old->cards));
            old->picture = NULL;
            memset(old->cards, 0, sizeof(old->cards));
            break;
        }
        if (!next[i].picture && shell->catalog.pictures[i]) {
            next[i].picture = shell->catalog.pictures[i];
            shell->catalog.pictures[i] = NULL;
        }
    }
    shell->catalog_ready = shell->catalog.ready;
    SDL_UnlockMutex(shell->catalog.mutex);
    for (int j = 0; j < shell->film_count; ++j) {
        SDL_FreeSurface(shell->films[j].picture);
        for (int c = 0; c < 2; ++c)
            if (shell->films[j].cards[c]) SDL_DestroyTexture(shell->films[j].cards[c]);
    }
    memcpy(shell->films, next, sizeof(next));
    shell->film_count = count;
    shell->catalog_version = version;
    for (int i = 0; i < count; ++i) shell->sorted[i] = i;
    sorting = shell;
    qsort(shell->sorted, (size_t)count, sizeof(int), film_compare);
    refresh_continued(shell);
    return true;
}

static void motion_start(Shell *shell) {
    if (shell->preference == PERFORMANCE_AUTO && shell->adaptive_lite && SDL_GetTicks64() - shell->slow_at >= 30000) {
        shell->adaptive_lite = false;
        shell->slow_frames = 0;
        system_read(&shell->system);
        apply_profile(shell);
    }
    shell->animating = !shell->lite && !shell->self_test;
    shell->last_step = SDL_GetTicks64() - 16;
}

static void focus_move(Shell *shell, int row, int column) {
    if (row < 0 || row >= shell->row_count) return;
    shell->old_row = shell->row;
    shell->old_column = shell->columns[shell->row];
    shell->row = row;
    shell->columns[row] = column < 0 ? 0 : column >= shell->rows[row].count ? shell->rows[row].count - 1 : column;
    shell->focus_changed = SDL_GetTicks64();
    motion_start(shell);
}

static void settings_tab_open(Shell *shell, int tab);

static void page_open(Shell *shell, int page, int row) {
    bool changed = page != shell->page;
    shell->page = page;
    memset(shell->columns, 0, sizeof(shell->columns));
    shell->columns[0] = page;
    if (changed) shell->page_changed = SDL_GetTicks64();
    if (is_library_page(page)) library_open(&shell->library, page == PAGE_MUSIC ? LIBRARY_AUDIO : LIBRARY_ALL);
    if (page == PAGE_SETTINGS) settings_tab_open(shell, shell->settings_tab);
    layout(shell);
    shell->old_row = shell->row == 0 && row == 0 ? 0 : -1;
    shell->old_column = -1;
    shell->row = row < shell->row_count ? row : shell->row_count - 1;
    shell->focus_changed = SDL_GetTicks64();
    if (changed) {
        shell->scroll = shell->continue_x = shell->recent_x = (Spring){0, 0};
        shell->list_y = (Spring){list_target(shell), 0};
    }
    motion_start(shell);
}

static bool is_enter(SDL_Keycode key) {
    return key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE;
}

#include "settings.h"

static bool playback_silent(Shell *shell);
static void playback_stop(Shell *shell);
static int direct_video_fd(Shell *shell);
static int drm_connector_id(void);

#include "live_ui.h"

static void draw(Shell *shell, const char *snapshot) {
    Uint64 begin = SDL_GetPerformanceCounter();
    SDL_Renderer *renderer = shell->renderer;
    if (shell->page == PAGE_SETTINGS && !shell->player.active) settings_build(shell);
    motion_step(shell, !shell->animating || shell->lite || shell->self_test);
    if (shell->saver) draw_saver(shell);
    else if (shell->player.active) draw_player(shell);
    else draw_page(shell);
    if (!shell->saver) {
        if (shell->dialog.kind) draw_dialog(shell);
        draw_notice(shell);
    }

    if (snapshot) {
        SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, UI_WIDTH, UI_HEIGHT, 32, SDL_PIXELFORMAT_ARGB8888);
        if (surface) {
            if (SDL_RenderReadPixels(renderer, NULL, surface->format->format, surface->pixels, surface->pitch) == 0)
                SDL_SaveBMP(surface, snapshot);
            SDL_FreeSurface(surface);
        }
    }
    SDL_RenderPresent(renderer);
    remote_publish(&shell->remote);
    shell->last_frame_ms = (double)(SDL_GetPerformanceCounter() - begin) * 1000.0 / SDL_GetPerformanceFrequency();
    if (shell->animating && !shell->player.active && shell->preference == PERFORMANCE_AUTO) {
        if (shell->last_frame_ms > 30.0) ++shell->slow_frames;
        else shell->slow_frames = 0;
        if (shell->slow_frames >= 4) {
            shell->adaptive_lite = true;
            shell->slow_at = SDL_GetTicks64();
            apply_profile(shell);
            draw(shell, NULL);
        }
    }
}

static int direct_video_fd(Shell *shell) {
#if defined(SDL_VIDEO_DRIVER_KMSDRM)
    const char *enabled = getenv("FOS_KMS_VIDEO");
    if (enabled && strcmp(enabled, "1") == 0 && shell->window) {
        SDL_SysWMinfo info;
        SDL_VERSION(&info.version);
        if (SDL_GetWindowWMInfo(shell->window, &info) && info.subsystem == SDL_SYSWM_KMSDRM)
            return info.info.kmsdrm.drm_fd;
    }
#else
    (void)shell;
#endif
    return -1;
}

static int drm_connector_id(void) {
    const char *value = getenv("FOS_DRM_CONNECTOR_ID");
    if (!value) return -1;
    char *end = NULL;
    long id = strtol(value, &end, 10);
    return end && *end == '\0' && id > 0 && id <= INT_MAX ? (int)id : -1;
}

/* Save where the viewer is, then refresh the continue row. */
static void note_position(Shell *shell) {
    Player *player = &shell->player;
    if (shell->self_test || !shell->playing_key || player->failed || shell->resume_at > 0) return;
    double position = player->finished ? player->duration : player->position;
    if (player->duration > 0 && resume_note(&shell->resume, shell->playing_key, position, player->duration))
        resume_save(&shell->resume);
    shell->resume_saved_at = SDL_GetTicks64();
}

static void playback_stop(Shell *shell) {
    note_position(shell);
    tv_leave(shell);
    player_stop(&shell->player);
    shell->playing_key = 0;
    shell->resume_at = 0;
    SDL_AtomicSet(&shell->catalog.paused, 0);
    refresh_continued(shell);
    motion_start(shell);
}

/* Choose the audio output. Returns true if there is none. */
static bool playback_silent(Shell *shell) {
    const char *virtual_display = SDL_getenv("FOS_FORCE_SOFTWARE");
    const BluetoothDevice *speaker = active_speaker(shell);
    if (speaker) {
        snprintf(player_audio_device, sizeof(player_audio_device), "fos_bluetooth:DEV=%s", speaker->address);
        return false;
    }
    player_audio_device[0] = '\0';
    return shell->remote.enabled || (virtual_display && strcmp(virtual_display, "1") == 0);
}

static void playback_start(Shell *shell, const char *path, const char *title, bool video, uint64_t key) {
    bool silent = playback_silent(shell);
    SDL_AtomicSet(&shell->catalog.paused, 1);
    shell->player.active = true;
    snprintf(shell->player.title, sizeof(shell->player.title), "%.255s", title);
    shell->player_controls_until = SDL_GetTicks64() + 4000;
    draw(shell, NULL);
    int width = UI_WIDTH, height = UI_HEIGHT;
    SDL_GetRendererOutputSize(shell->renderer, &width, &height);
    player_start(&shell->player, path, title, silent, width, height, video ? direct_video_fd(shell) : -1, drm_connector_id());
    player_set_volume(&shell->player, shell->volume, shell->muted);
    const ResumePoint *point = video && shell->options.resume ? resume_find(&shell->resume, key) : NULL;
    shell->playing_key = video ? key : 0;
    shell->resume_at = point ? point->position : 0;
    shell->resume_saved_at = SDL_GetTicks64();
}

/* Jump to the saved position as soon as the stream can seek, and save progress now and then. */
static void playback_tick(Shell *shell) {
    Player *player = &shell->player;
    if (player->failed || !shell->playing_key) return;
    if (shell->resume_at > 0 && player->frames > 0 && player->duration > 0) {
        double offset = shell->resume_at - player->position;
        if (offset > 1 && shell->resume_at < player->duration * 0.95) player_seek(player, (int)offset);
        shell->resume_at = 0;
    }
    if (SDL_GetTicks64() - shell->resume_saved_at >= 30000) note_position(shell);
}

static bool play_film(Shell *shell, int index) {
    if (index < 0 || index >= shell->film_count) return false;
    CatalogItem item = shell->films[index].item;
    playback_start(shell, item.path, item.title, true, item.key);
    return true;
}

static bool activate(Shell *shell) {
    const Row *row = &shell->rows[shell->row];
    int column = shell->columns[shell->row];
    switch (row->kind) {
        case ROW_NAV:
            if (shell->row_count > 1) focus_move(shell, 1, shell->columns[1]);
            return true;
        case ROW_HERO:
            if (shell->film_count && column == 0) return play_film(shell, featured_film(shell));
            page_open(shell, shell->film_count ? PAGE_FILMS : column == 0 ? PAGE_FILES : PAGE_SETTINGS, 1);
            return true;
        case ROW_APPS:
            shell->settings_tab = shortcuts[column].settings_tab;
            page_open(shell, shortcuts[column].page, 1);
            return true;
        case ROW_CONTINUE: return play_film(shell, shell->continued[column]);
        case ROW_RECENT: return play_film(shell, column);
        case ROW_GRID: return play_film(shell, shell->sorted[row->first + column]);
        case ROW_EMPTY:
            page_open(shell, PAGE_FILES, 1);
            return true;
        default: return false;
    }
}

static bool handle_library(Shell *shell, SDL_Keycode key) {
    Library *library = &shell->library;
    if (key == SDLK_UP || key == SDLK_DOWN) {
        if (key == SDLK_UP && (library->detail || library->selected == 0)) {
            focus_move(shell, 0, shell->page);
            return true;
        }
        if (library->detail) return false;
        int scroll = library->scroll;
        library_move(library, key == SDLK_UP ? -1 : 1, FILE_ROWS);
        shell->old_row = shell->row;
        /* When the list itself scrolls the marker stays in place. */
        if (scroll != library->scroll) shell->list_y = (Spring){list_target(shell), 0};
        motion_start(shell);
        return true;
    }
    if (key == SDLK_LEFT) return library_back(library);
    if (!is_enter(key) || !library->count) return false;
    LibraryEntry *item = &library->entries[library->selected];
    bool video = library_matches(item->name, LIBRARY_VIDEO), audio = library_matches(item->name, LIBRARY_AUDIO);
    if (!shell->self_test && !library->detail && !item->directory && (video || audio)) {
        char path[PATH_MAX], title[256];
        if (snprintf(path, sizeof(path), "%s/%s", library->path, item->name) >= (int)sizeof(path)) return false;
        catalog_title(title, sizeof(title), item->name);
        playback_start(shell, path, title, video, catalog_key(path, item->size));
        return true;
    }
    if (!library_select(library)) return false;
    shell->list_y = (Spring){list_target(shell), 0};
    return true;
}

static bool handle_key(Shell *shell, SDL_Keycode key) {
    if (key == SDLK_AC_BACK) key = SDLK_ESCAPE;
    if (shell->dialog.kind && !shell->player.active) {
        bool typing = shell->dialog.kind == DIALOG_KEYBOARD;
        if (typing || (key != SDLK_HOME && key != SDLK_AC_HOME)) return dialog_key(shell, key);
        dialog_key(shell, SDLK_ESCAPE);
    }
    if (key == SDLK_VOLUMEUP || key == SDLK_VOLUMEDOWN || key == SDLK_AUDIOMUTE ||
        key == SDLK_PLUS || key == SDLK_EQUALS || key == SDLK_MINUS || key == SDLK_m ||
        (shell->player.active && !shell->tv.playing && (key == SDLK_UP || key == SDLK_DOWN)) ||
        (shell->tv.playing && (key == SDLK_LEFT || key == SDLK_RIGHT))) {
        if (key == SDLK_AUDIOMUTE || key == SDLK_m) shell->muted = !shell->muted;
        else {
            int change = key == SDLK_VOLUMEDOWN || key == SDLK_MINUS || key == SDLK_DOWN || key == SDLK_LEFT ? -5 : 5;
            shell->volume += change;
            if (shell->volume < 0) shell->volume = 0;
            if (shell->volume > 100) shell->volume = 100;
            shell->muted = false;
            shell->volume_dirty = true;
            shell->volume_changed_at = SDL_GetTicks64();
        }
        if (shell->player.active) {
            player_set_volume(&shell->player, shell->volume, shell->muted);
            shell->player_controls_until = SDL_GetTicks64() + 4000;
        }
        return true;
    }
    if (key == SDLK_HOME || key == SDLK_AC_HOME) {
        if (shell->player.active) playback_stop(shell);
        page_open(shell, PAGE_HOME, 1);
        return true;
    }

    if (key >= SDLK_KP_1 && key <= SDLK_KP_0) key = key == SDLK_KP_0 ? SDLK_0 : SDLK_1 + (key - SDLK_KP_1);
    if (shell->tv.playing) return tv_playing_key(shell, key);
    if (shell->player.active) {
        shell->player_controls_until = SDL_GetTicks64() + 4000;
        if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE || key == SDLK_AUDIOSTOP) playback_stop(shell);
        else if (key == SDLK_AUDIOPLAY) {
            if (shell->player.paused || shell->player.finished) player_toggle(&shell->player);
        } else if (key == SDLK_PAUSE) {
            if (!shell->player.paused) player_toggle(&shell->player);
        } else if (is_enter(key)) player_toggle(&shell->player);
        else if (key == SDLK_LEFT) player_seek(&shell->player, -10);
        else if (key == SDLK_RIGHT) player_seek(&shell->player, 10);
        else return false;
        return true;
    }

    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        if (shell->page == PAGE_SETTINGS && shell->row > 0 && settings_leave_items(shell)) return true;
        if (shell->page == PAGE_TV && shell->row > 0 && shell->tv.side) return handle_tv(shell, SDLK_ESCAPE);
        if (shell->row > 0 && is_library_page(shell->page) && library_back(&shell->library)) {
            shell->list_y = (Spring){list_target(shell), 0};
            return true;
        }
        if (shell->page != PAGE_HOME) page_open(shell, PAGE_HOME, 1);
        else if (shell->row != 1) focus_move(shell, 1, 0);
        else return false;
        return true;
    }

    RowKind kind = shell->rows[shell->row].kind;
    if (kind == ROW_NAV && (key == SDLK_LEFT || key == SDLK_RIGHT)) {
        int next = shell->page + (key == SDLK_LEFT ? -1 : 1);
        if (next < 0 || next >= PAGE_COUNT) return false;
        shell->settings_tab = 0;
        page_open(shell, next, 0);
        return true;
    }
    if (kind == ROW_SETTINGS) return handle_settings(shell, key);
    if (kind == ROW_LIST) return handle_library(shell, key);
    if (kind == ROW_TV) return handle_tv(shell, key);
    if (is_enter(key)) return activate(shell);
    int column = shell->columns[shell->row];
    if (key == SDLK_LEFT && column > 0) focus_move(shell, shell->row, column - 1);
    else if (key == SDLK_RIGHT && column + 1 < shell->rows[shell->row].count) focus_move(shell, shell->row, column + 1);
    else if (key == SDLK_UP && shell->row > 0) {
        int up = shell->row - 1;
        bool grid = kind == ROW_GRID && shell->rows[up].kind == ROW_GRID;
        focus_move(shell, up, up == 0 ? shell->page : grid ? column : shell->columns[up]);
    } else if (key == SDLK_DOWN && shell->row + 1 < shell->row_count) {
        int down = shell->row + 1;
        bool grid = kind == ROW_GRID && shell->rows[down].kind == ROW_GRID;
        focus_move(shell, down, grid ? column : shell->columns[down]);
    } else return false;
    return true;
}

static int init(Shell *shell, bool self_test, bool remote_mode) {
    shell->remote.frame_fd = shell->remote.input_fd = shell->remote.lock_fd = -1;
    shell->cec.fd = -1;
    shell->old_row = -1;
    shell->row = 1;
    shell->self_test = self_test;
    shell->preference = self_test ? PERFORMANCE_AUTO : settings_load();
    shell->volume = self_test ? 100 : settings_volume();
    shell->options.resume = 1;
    if (!self_test) options_load(shell);
    if (self_test) SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    Uint32 subsystems = SDL_INIT_EVENTS | SDL_INIT_TIMER;
    if (!remote_mode) subsystems |= SDL_INIT_VIDEO;
    if (SDL_Init(subsystems) != 0) {
        fprintf(stderr, "SDL initialization: %s\n", SDL_GetError());
        return 1;
    }
    if (TTF_Init() != 0) {
        fprintf(stderr, "Font initialization: %s\n", TTF_GetError());
        return 1;
    }
    if (remote_mode) {
        if (!remote_open(&shell->remote)) {
            fprintf(stderr, "Native remote framebuffer initialization failed: %s\n", strerror(errno));
            return 1;
        }
        shell->renderer = SDL_CreateSoftwareRenderer(shell->remote.surface);
    } else {
        Uint32 flags = self_test ? SDL_WINDOW_HIDDEN : SDL_WINDOW_FULLSCREEN_DESKTOP;
        shell->window = SDL_CreateWindow("FOS TV", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, UI_WIDTH, UI_HEIGHT, flags);
        if (!shell->window) return 1;
        const char *force_software = SDL_getenv("FOS_FORCE_SOFTWARE");
        if (self_test || (force_software && strcmp(force_software, "1") == 0)) {
            shell->renderer = SDL_CreateRenderer(shell->window, -1, SDL_RENDERER_SOFTWARE);
        } else {
            shell->renderer = SDL_CreateRenderer(shell->window, -1, SDL_RENDERER_ACCELERATED);
            if (!shell->renderer) shell->renderer = SDL_CreateRenderer(shell->window, -1, SDL_RENDERER_SOFTWARE);
        }
    }
    if (!shell->renderer) return 1;
    /* Rasterise text and cards at the real output size, up to 1440 lines. */
    int output_width = UI_WIDTH, output_height = UI_HEIGHT;
    SDL_GetRendererOutputSize(shell->renderer, &output_width, &output_height);
    float scale = fminf((float)output_width / UI_WIDTH, (float)output_height / UI_HEIGHT);
    scale = scale < 1.0f ? 1.0f : scale > 2.0f ? 2.0f : scale;
    if (!art_open(&shell->art, shell->renderer, shell->remote.surface, scale) || !open_fonts(shell)) return 1;
    layout(shell);
    SDL_GetRendererInfo(shell->renderer, &shell->info);
    shell->hardware_lite = SDL_GetSystemRAM() <= 1536 || SDL_GetCPUCount() <= 2 ||
        (!remote_mode && (shell->info.flags & SDL_RENDERER_SOFTWARE));
    apply_profile(shell);
    SDL_RenderSetLogicalSize(shell->renderer, UI_WIDTH, UI_HEIGHT);
    if (!shell->remote.enabled) SDL_ShowCursor(SDL_DISABLE);
    if (!self_test && !remote_mode) {
        const char *cec_device = getenv("FOS_CEC_DEVICE");
        if (cec_device && *cec_device && !cec_start(&shell->cec, cec_device))
            fprintf(stderr, "FOS_CEC_UNAVAILABLE device=%s\n", cec_device);
    }
    return 0;
}

static void cleanup(Shell *shell) {
    cec_stop(&shell->cec);
    live_stop(&shell->live);
    tv_free(shell);
    wifi_stop(&shell->wifi);
    bluetooth_stop(&shell->bluetooth);
    player_stop(&shell->player);
    catalog_stop(&shell->catalog);
    for (int i = 0; i < TEXT_CACHE_SIZE; ++i)
        if (shell->cache[i].texture) SDL_DestroyTexture(shell->cache[i].texture);
    for (int i = 0; i < FONT_COUNT; ++i) {
        if (shell->fonts[i]) TTF_CloseFont(shell->fonts[i]);
        if (shell->fallbacks[i]) TTF_CloseFont(shell->fallbacks[i]);
    }
    for (int i = 0; i < shell->film_count; ++i) {
        SDL_FreeSurface(shell->films[i].picture);
        for (int c = 0; c < 2; ++c)
            if (shell->films[i].cards[c]) SDL_DestroyTexture(shell->films[i].cards[c]);
    }
    art_close(&shell->art);
    if (shell->renderer) SDL_DestroyRenderer(shell->renderer);
    if (shell->window) SDL_DestroyWindow(shell->window);
    remote_close(&shell->remote);
    TTF_Quit();
    SDL_Quit();
}

static int test_failed(int line) {
    fprintf(stderr, "FOS_CORE_TEST check failed at main.c:%d\n", line);
    return 2;
}

#include "live_test.h"

static int core_test(Shell *shell) {
    char directory[] = "/tmp/fos-core-test-XXXXXX";
    if (!mkdtemp(directory)) return 2;
    char settings_path[PATH_MAX], subdirectory[PATH_MAX], media_path[PATH_MAX], text_path[PATH_MAX];
    char generation_path[PATH_MAX], second_media[PATH_MAX], volume_path[PATH_MAX];
    snprintf(settings_path, sizeof(settings_path), "%s/performance", directory);
    snprintf(subdirectory, sizeof(subdirectory), "%s/Movies", directory);
    snprintf(media_path, sizeof(media_path), "%s/Movies/example.mp4", directory);
    snprintf(text_path, sizeof(text_path), "%s/readme.txt", directory);
    snprintf(generation_path, sizeof(generation_path), "%s/.generation", directory);
    snprintf(second_media, sizeof(second_media), "%s/new.mp4", directory);
    snprintf(volume_path, sizeof(volume_path), "%s/volume", directory);
    SDL_setenv("FOS_MEDIA_GENERATION", generation_path, 1);
    SDL_setenv("FOS_SETTINGS_DIR", directory, 1);
    SDL_setenv("FOS_MEDIA_DIR", directory, 1);
    int result = 0;
    handle_key(shell, SDLK_VOLUMEDOWN);
    if (shell->volume != 95) result = test_failed(__LINE__);
    handle_key(shell, SDLK_AUDIOMUTE);
    if (!shell->muted) result = test_failed(__LINE__);
    handle_key(shell, SDLK_VOLUMEUP);
    if (shell->volume != 100 || shell->muted) result = test_failed(__LINE__);
    shell->volume_dirty = false;
    if (cec_key(CEC_OP_UI_CMD_SELECT) != SDLK_RETURN || cec_key(CEC_OP_UI_CMD_BACK) != SDLK_ESCAPE ||
        cec_key(CEC_OP_UI_CMD_UP) != SDLK_UP || cec_key(CEC_OP_UI_CMD_DEVICE_ROOT_MENU) != SDLK_HOME ||
        cec_key(0xff) != SDLK_UNKNOWN) result = test_failed(__LINE__);

    if (!settings_save(PERFORMANCE_LITE) || settings_load() != PERFORMANCE_LITE) result = test_failed(__LINE__);
    char stored[48];
    if (!settings_save_text("device_name", "Salon TV") || !settings_text("device_name", stored, sizeof(stored)) ||
        strcmp(stored, "Salon TV") != 0 || settings_number("device_name", 7, 0, 9) != 7 ||
        settings_text("missing", stored, sizeof(stored))) result = test_failed(__LINE__);
    snprintf(settings_path, sizeof(settings_path), "%s/device_name", directory);
    unlink(settings_path);
    snprintf(settings_path, sizeof(settings_path), "%s/performance", directory);

    /* Network names arrive escaped, and passwords are checked before use. */
    unsigned char ssid[32];
    char name[100], line[] = "a\tb\tc d";
    char *fields[3];
    int length = wifi_decode("Ev\\xc4\\x9f \\\"1\\\\", ssid, sizeof(ssid));
    wifi_name(name, sizeof(name), ssid, length);
    if (length != 8 || strcmp(name, "Evğ \"1\\") != 0) result = test_failed(__LINE__);
    wifi_name(name, sizeof(name), (const unsigned char *)"a\xff\x01", 3);
    if (strcmp(name, "a??") != 0) result = test_failed(__LINE__);
    if (wifi_split(line, fields, 3) != 3 || strcmp(fields[2], "c d") != 0) result = test_failed(__LINE__);
    if (wifi_secret_valid("short") || !wifi_secret_valid("long enough") || wifi_secret_valid("parolağğğ")) result = test_failed(__LINE__);
    if (mkdir(subdirectory, 0700) != 0) result = test_failed(__LINE__);
    FILE *file = fopen(media_path, "w");
    if (file) fclose(file); else result = test_failed(__LINE__);
    file = fopen(text_path, "w");
    if (file) fclose(file); else result = test_failed(__LINE__);
    if (!settings_save_number("volume", 45) || settings_volume() != 45) result = test_failed(__LINE__);
    unlink(volume_path);
    Library hotplug;
    library_open(&hotplug, LIBRARY_VIDEO);
    file = fopen(second_media, "w");
    if (file) fclose(file); else result = test_failed(__LINE__);
    file = fopen(generation_path, "w");
    if (file) { fputs("1\n", file); fclose(file); } else result = test_failed(__LINE__);
    if (!library_refresh(&hotplug, FILE_ROWS) || hotplug.count != 2 ||
        strcmp(hotplug.entries[hotplug.selected].name, "Movies") != 0) result = test_failed(__LINE__);
    unlink(second_media);
    unlink(generation_path);

    /* Page order and focus: up to the bar, across to the settings, down into them. */
    if (shell->page != PAGE_HOME || shell->row != 1) result = test_failed(__LINE__);
    handle_key(shell, SDLK_UP);
    for (int i = 0; i < PAGE_COUNT + 1; ++i) handle_key(shell, SDLK_RIGHT);
    if (shell->page != PAGE_SETTINGS || shell->row != 0) result = test_failed(__LINE__);
    handle_key(shell, SDLK_DOWN);
    if (shell->row != 1) result = test_failed(__LINE__);
    /* Draw every tab, and visit every item in it. */
    for (int tab = 0; tab < SETTINGS_COUNT; ++tab) {
        if (shell->settings_tab != tab) result = test_failed(__LINE__);
        draw(shell, NULL);
        handle_key(shell, SDLK_RIGHT);
        if (!shell->item_focus) result = test_failed(__LINE__);
        for (int i = 0; i < ITEM_LIMIT; ++i) handle_key(shell, SDLK_DOWN);
        draw(shell, NULL);
        handle_key(shell, SDLK_ESCAPE);
        if (shell->item_focus) result = test_failed(__LINE__);
        handle_key(shell, SDLK_DOWN);
    }
    /* The last tab is power. Restarting needs an explicit yes. */
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    if (shell->dialog.id != SET_RESTART) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    if (shell->power_request || shell->dialog.kind) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    if (shell->power_request != FOS_EXIT_REBOOT) result = test_failed(__LINE__);
    shell->power_request = 0;
    /* A choice from a list, and typing on the screen keyboard. */
    settings_tab_open(shell, 3);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    if (shell->preference != PERFORMANCE_LITE || !shell->lite || settings_load() != PERFORMANCE_LITE) result = test_failed(__LINE__);
    Dialog *keyboard = dialog_open(shell, DIALOG_KEYBOARD, SET_NAME, "Test", "");
    keyboard->minimum = 1;
    keyboard->limit = 3;
    handle_key(shell, SDLK_RETURN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    keyboard_type(keyboard, "\x01xyz");
    if (strcmp(keyboard->input, "qax") != 0) result = test_failed(__LINE__);
    handle_key(shell, SDLK_BACKSPACE);
    if (strcmp(keyboard->input, "qa") != 0) result = test_failed(__LINE__);
    draw(shell, NULL);
    handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_LEFT);
    if (keyboard->row != 4 || keyboard->column != 5) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    if (shell->dialog.kind || strcmp(shell->options.name, "qa") != 0) result = test_failed(__LINE__);
    settings_reset(shell);
    if (strcmp(shell->options.name, "FOS TV") != 0 || shell->preference != PERFORMANCE_AUTO) result = test_failed(__LINE__);
    settings_save(PERFORMANCE_AUTO); /* Listed as a file further down. */
    shell->saver = true;
    draw(shell, NULL);
    shell->saver = false;
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    if (shell->page != PAGE_HOME || shell->row != 1) result = test_failed(__LINE__);
    page_open(shell, PAGE_FILES, 1);
    draw(shell, NULL);
    /* The folder, which sorts first, the readme and the saved setting. */
    if (shell->library.count != 3 || !shell->library.entries[0].directory) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    if (shell->library.count != 1 || strcmp(shell->library.entries[0].name, "example.mp4") != 0) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    if (!shell->library.detail) result = test_failed(__LINE__);
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    if (shell->page != PAGE_HOME) result = test_failed(__LINE__);

    /* Viewing positions survive a restart, and the credits clear them. */
    ResumeList saved = {0}, loaded = {0};
    if (resume_note(&saved, 7, 5, 600) || !resume_note(&saved, 7, 120, 600) || !resume_note(&saved, 9, 300, 900) ||
        !resume_save(&saved)) result = test_failed(__LINE__);
    resume_load(&loaded);
    const ResumePoint *point = resume_find(&loaded, 7);
    if (loaded.count != 2 || loaded.points[0].key != 9 || !point || point->position != 120) result = test_failed(__LINE__);
    if (!resume_note(&loaded, 7, 595, 600) || resume_find(&loaded, 7)) result = test_failed(__LINE__);

    /* The worker finds the film, and it can be selected on both pages. */
    char resume_file[PATH_MAX], cache_path[PATH_MAX], pictures_path[PATH_MAX], title[256];
    snprintf(resume_file, sizeof(resume_file), "%s/resume", directory);
    snprintf(cache_path, sizeof(cache_path), "%s/.cache", directory);
    snprintf(pictures_path, sizeof(pictures_path), "%s/.cache/pictures", directory);
    SDL_setenv("FOS_CACHE_DIR", cache_path, 1);
    catalog_title(title, sizeof(title), "Some.Film.2024.mkv");
    if (strcmp(title, "Some Film 2024") != 0) result = test_failed(__LINE__);
    if (!catalog_start(&shell->catalog)) result = test_failed(__LINE__);
    for (int i = 0; i < 300 && !catalog_sync(shell); ++i) SDL_Delay(10);
    if (shell->film_count != 1 || strcmp(shell->films[0].item.title, "example") != 0) result = test_failed(__LINE__);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    if (shell->rows[shell->row].kind != ROW_RECENT) result = test_failed(__LINE__);
    draw(shell, NULL);
    page_open(shell, PAGE_FILMS, 1);
    handle_key(shell, SDLK_DOWN);
    if (shell->rows[shell->row].kind != ROW_GRID) result = test_failed(__LINE__);
    draw(shell, NULL);
    catalog_stop(&shell->catalog);
    memset(&shell->catalog, 0, sizeof(shell->catalog));
    unlink(resume_file);
    rmdir(pictures_path);
    rmdir(cache_path);

    if (live_test(shell)) result = 1;
    unlink(media_path);
    unlink(text_path);
    unlink(settings_path);
    rmdir(subdirectory);
    rmdir(directory);
    return result;
}

static int media_test(Shell *shell, const char *path) {
    if (!player_start(&shell->player, path, "FOS medya testi", true, UI_WIDTH, UI_HEIGHT, -1, -1)) {
        fprintf(stderr, "FOS_MEDIA_TEST FAIL: %s\n", shell->player.error);
        return 2;
    }
    Uint64 deadline = SDL_GetTicks64() + 12000;
    while (SDL_GetTicks64() < deadline && shell->player.frames < 30 && !shell->player.failed) {
        if (player_poll(&shell->player, shell->renderer)) draw(shell, NULL);
        SDL_Delay(10);
    }
    bool passed = shell->player.frames >= 30 && shell->player.position > 0 && !shell->player.failed;
    bool controls = passed && player_toggle(&shell->player) && shell->player.paused &&
        player_seek(&shell->player, shell->player.duration > 6.0 ? 3 : -2) && player_toggle(&shell->player) && !shell->player.paused;
    int previous_frames = shell->player.frames;
    deadline = SDL_GetTicks64() + 5000;
    while (controls && SDL_GetTicks64() < deadline && shell->player.frames < previous_frames + 12 && !shell->player.failed) {
        if (player_poll(&shell->player, shell->renderer)) draw(shell, NULL);
        SDL_Delay(10);
    }
    passed = passed && controls && shell->player.frames >= previous_frames + 12 && !shell->player.failed;
    const char *require_hw = getenv("FOS_REQUIRE_HARDWARE");
    if (require_hw && strcmp(require_hw, "1") == 0 && !shell->player.hardware_decoder) passed = false;
    printf("FOS_MEDIA_TEST %s frames=%d video=%dx%d position=%.2f duration=%.2f controls=%s decoder=%s hardware=%s\n",
           passed ? "PASS" : "FAIL", shell->player.frames, shell->player.width,
           shell->player.height, shell->player.position, shell->player.duration, controls ? "ok" : "failed",
           shell->player.decoder[0] ? shell->player.decoder : "unknown", shell->player.hardware_decoder ? "yes" : "no");
    if (!passed && shell->player.error[0]) fprintf(stderr, "%s\n", shell->player.error);
    return passed ? 0 : 2;
}

static int audio_test(Shell *shell, const char *path) {
    if (!player_start(&shell->player, path, "FOS audio test", false, UI_WIDTH, UI_HEIGHT, -1, -1)) {
        fprintf(stderr, "FOS_AUDIO_TEST FAIL: %s\n", shell->player.error);
        return 2;
    }
    Uint64 deadline = SDL_GetTicks64() + 8000;
    while (SDL_GetTicks64() < deadline && shell->player.position < 1.0 && !shell->player.failed) {
        player_poll(&shell->player, shell->renderer);
        SDL_Delay(20);
    }
    bool passed = !shell->player.failed && shell->player.position >= 1.0;
    printf("FOS_AUDIO_TEST %s position=%.2f\n", passed ? "PASS" : "FAIL", shell->player.position);
    if (!passed) fprintf(stderr, "%s\n", shell->player.error);
    return passed ? 0 : 2;
}

static bool saver_due(Shell *shell) {
    const Player *player = &shell->player;
    if (player->active && !player->paused && !player->finished && !player->failed) shell->last_input = SDL_GetTicks64();
    return !shell->saver && shell->options.saver && SDL_GetTicks64() - shell->last_input >= (Uint64)shell->options.saver * 60000;
}

int main(int argc, char **argv) {
#ifdef __GLIBC__
    /* Streams start many short-lived threads. Few heaps keep their memory reusable. */
    mallopt(M_ARENA_MAX, 2);
#endif
    if (argc > 1 && strcmp(argv[1], "--cec-probe") == 0) return cec_probe();
    if (argc == 4 && strcmp(argv[1], "--picture") == 0) return picture_main(argv[2], argv[3]);
    if (argc == 4 && strcmp(argv[1], "--logo") == 0) return logo_main(argv[2], argv[3]);

    bool self_test = argc > 1 && strcmp(argv[1], "--self-test") == 0;
    bool test_media = argc > 2 && strcmp(argv[1], "--media-test") == 0;
    bool test_audio = argc > 2 && strcmp(argv[1], "--audio-test") == 0;
    bool remote_mode = argc > 1 && strcmp(argv[1], "--remote") == 0;
    const char *snapshot = self_test && argc > 2 ? argv[2] : NULL;
    static Shell shell; /* Too large for the stack. */
    if (init(&shell, self_test || test_media || test_audio, remote_mode) != 0) {
        fprintf(stderr, "Display initialization failed: %s\n", SDL_GetError());
        cleanup(&shell);
        return 1;
    }
    if (!shell.self_test) resume_load(&shell.resume);
    draw(&shell, snapshot);
    Uint64 ready_ticks = SDL_GetTicks64();
    system_read(&shell.system);
    shell.last_system_check = SDL_GetTicks64();
    bool previous_lite = shell.lite;
    apply_profile(&shell);
    if (previous_lite != shell.lite) draw(&shell, NULL);
    printf("FOS_READY driver=%s renderer=%s profile=%s shell_ms=%llu boot_s=%.2f\n",
           display_driver(&shell), shell.info.name ? shell.info.name : "unknown",
           shell.lite ? "lite" : "standard", (unsigned long long)ready_ticks, shell.system.uptime_s);
    fflush(stdout);

    if (test_media || test_audio) {
        int result = test_audio ? audio_test(&shell, argv[2]) : media_test(&shell, argv[2]);
        cleanup(&shell);
        return result;
    }
    if (self_test) {
        int result = core_test(&shell);
        printf("FOS_CORE_TEST %s\n", result ? "FAIL" : "PASS");
        cleanup(&shell);
        return result;
    }

    if (!catalog_start(&shell.catalog)) fprintf(stderr, "FOS_CATALOG_UNAVAILABLE\n");
    tv_favorites_load(&shell);
    shell.tv.section = shell.tv.favorite_count ? TV_SECTION_FAVORITES : TV_SECTION_ALL;
    shell.tv.loading = true;
    if (!live_start(&shell.live)) fprintf(stderr, "FOS_LIVE_UNAVAILABLE\n");
    if (!wifi_start(&shell.wifi)) fprintf(stderr, "FOS_WIFI_UNAVAILABLE\n");
    if (!bluetooth_start(&shell.bluetooth, shell.options.speaker)) fprintf(stderr, "FOS_BLUETOOTH_UNAVAILABLE\n");
    shell.last_input = SDL_GetTicks64();
    shell.running = true;
    while (shell.running) {
        SDL_Event event;
        bool playing = shell.player.active;
        bool browsing = is_library_page(shell.page) && !playing;
        int timeout = shell.page == PAGE_SETTINGS ? 5000 : 30000;
        /* Wake on the minute so the clock is never late. */
        int minute = (int)(60 - time(NULL) % 60) * 1000;
        if (timeout > minute) timeout = minute;
        Uint64 clock_at = SDL_GetTicks64() + (Uint64)timeout;
        bool redraw = false, received = false;
        services_show(&shell);
        while (!received) {
            Uint64 now = SDL_GetTicks64();
            int wait = now < clock_at ? (int)(clock_at - now) : 0;
            /* The catalogue thread reports through a counter, which costs nothing to check. */
            int step = SDL_AtomicGet(&shell.catalog.working) ? 100 : 1000;
            if (shell.animating) step = shell.last_frame_ms < 15.0 ? 16 - (int)shell.last_frame_ms : 1;
            if (step > 100 && shell.page == PAGE_TV) step = 100;
            if (step > 150 && (shell.page == PAGE_SETTINGS || shell.notice[0])) step = 150;
            if (playing) step = shell.player.failed ? 1000 : shell.player.paused ? 250 : shell.tv.playing && !shell.tv.steady ? 40 :
                                      shell.last_frame_ms < 11.0 ? 12 - (int)shell.last_frame_ms : 1;
            if (wait > step) wait = step;
            if (shell.remote.enabled) {
                received = SDL_PollEvent(&event) != 0;
                if (!received) received = remote_wait(&shell.remote, &event, wait);
                if (!received) received = SDL_PollEvent(&event) != 0;
            } else {
                received = SDL_WaitEventTimeout(&event, wait);
            }
            if (tv_sync(&shell) && shell.page == PAGE_TV) redraw = true;
            if (services_sync(&shell)) redraw = shell.page == PAGE_SETTINGS || shell.notice[0] || shell.dialog.kind;
            if (shell.notice[0] && SDL_GetTicks64() >= shell.notice_until) {
                shell.notice[0] = '\0';
                redraw = true;
            }
            if (received || playing || shell.animating || redraw) break;
            if (catalog_sync(&shell)) {
                redraw = true;
                break;
            }
            if (saver_due(&shell) || shell.sleep_at) break;
            if (browsing || shell.volume_dirty) break;
            if (SDL_GetTicks64() >= clock_at) {
                if (shell.page == PAGE_SETTINGS) {
                    system_read(&shell.system);
                    apply_profile(&shell);
                }
                redraw = true;
                break;
            }
        }
        if (received) {
            if (event.type == SDL_QUIT) shell.running = false;
            else if (event.type == SDL_KEYDOWN || event.type == SDL_TEXTINPUT) {
                shell.last_input = SDL_GetTicks64();
                if (shell.saver) {
                    /* The key that wakes the screen does nothing else. */
                    shell.saver = false;
                    redraw = true;
                } else if (event.type == SDL_KEYDOWN) {
                    redraw = handle_key(&shell, event.key.keysym.sym) || redraw;
                } else if (shell.dialog.kind == DIALOG_KEYBOARD) {
                    keyboard_type(&shell.dialog, event.text.text);
                    redraw = true;
                }
            }
            else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_EXPOSED) redraw = true;
        }
        if (shell.player.active) {
            redraw = player_poll(&shell.player, shell.renderer) || redraw;
            playback_tick(&shell);
            redraw = tv_tick(&shell) || redraw;
        }
        Uint64 now = SDL_GetTicks64();
        if (saver_due(&shell)) {
            shell.saver = true;
            redraw = true;
        }
        if (shell.sleep_at && now >= shell.sleep_at) {
            shell.power_request = FOS_EXIT_POWEROFF;
            shell.running = false;
        } else if (shell.sleep_at && !shell.sleep_warned && shell.sleep_at - now <= 60000) {
            shell.sleep_warned = true;
            shell.saver = false;
            shell.last_input = now;
            notice(&shell, "Uyku zamanlayıcısı: cihaz 1 dakika sonra kapanacak.");
            redraw = true;
        }
        if (browsing && now - shell.last_library_check >= 1000) {
            shell.last_library_check = now;
            redraw = library_refresh(&shell.library, FILE_ROWS) || redraw;
            /* This loop returns every second while browsing, so keep the clock current here. */
            static time_t shown;
            time_t current = time(NULL) / 60;
            redraw = redraw || current != shown;
            shown = current;
        }
        if (shell.volume_dirty && now - shell.volume_changed_at >= 1000) {
            settings_save_number("volume", shell.volume);
            shell.volume_dirty = false;
        }
        if (now - shell.last_system_check >= 5000) {
            bool previous = shell.lite, online = shell.system.interface_name[0] != '\0';
            system_read(&shell.system);
            shell.last_system_check = now;
            apply_profile(&shell);
            if (previous != shell.lite || online != (shell.system.interface_name[0] != '\0')) redraw = true;
        }
        if (shell.running && (redraw || (shell.animating && !shell.player.active))) draw(&shell, NULL);
    }
    if (shell.player.active) note_position(&shell);
    int result = shell.power_request;
    if (shell.volume_dirty) settings_save_number("volume", shell.volume);
    cleanup(&shell);
    return result;
}
