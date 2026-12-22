#include <SDL.h>
#include <SDL_ttf.h>
#include <SDL_syswm.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "system.h"
#include "library.h"
#include "player.h"
#include "remote_client.h"
#include "cec_input.h"

#define UI_WIDTH 1280
#define UI_HEIGHT 720
#define TEXT_CACHE_SIZE 72
#define FILE_ROWS 5
#define SETTINGS_COUNT 5
#define FOS_EXIT_POWEROFF 70
#define FOS_EXIT_REBOOT 71
#define CARD_X(index) (56 + 237 * (index))

typedef struct {
    SDL_Texture *texture;
    TTF_Font *font;
    SDL_Color color;
    char value[256];
    int width;
    int height;
    Uint64 used;
} TextSprite;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *condition;
    SDL_Thread *thread;
    SDL_atomic_t failed;
    PerformancePreference pending;
    bool dirty;
    bool stopping;
} SettingsWriter;

static int settings_writer_thread(void *context) {
    SettingsWriter *writer = context;
    SDL_LockMutex(writer->mutex);
    for (;;) {
        while (!writer->dirty && !writer->stopping) SDL_CondWait(writer->condition, writer->mutex);
        if (!writer->dirty && writer->stopping) break;
        PerformancePreference value = writer->pending;
        writer->dirty = false;
        SDL_UnlockMutex(writer->mutex);
        SDL_AtomicSet(&writer->failed, !settings_save(value));
        SDL_LockMutex(writer->mutex);
    }
    SDL_UnlockMutex(writer->mutex);
    return 0;
}

static void queue_settings(SettingsWriter *writer, PerformancePreference value) {
    if (!writer->thread) {
        writer->mutex = SDL_CreateMutex();
        writer->condition = SDL_CreateCond();
        if (writer->mutex && writer->condition)
            writer->thread = SDL_CreateThread(settings_writer_thread, "fos-settings", writer);
        if (!writer->thread) {
            if (writer->mutex) SDL_DestroyMutex(writer->mutex);
            if (writer->condition) SDL_DestroyCond(writer->condition);
            writer->mutex = NULL;
            writer->condition = NULL;
            SDL_AtomicSet(&writer->failed, 1);
            return;
        }
    }
    SDL_LockMutex(writer->mutex);
    writer->pending = value;
    writer->dirty = true;
    SDL_CondSignal(writer->condition);
    SDL_UnlockMutex(writer->mutex);
}

static void stop_settings_writer(SettingsWriter *writer) {
    if (!writer->thread) return;
    SDL_LockMutex(writer->mutex);
    writer->stopping = true;
    SDL_CondSignal(writer->condition);
    SDL_UnlockMutex(writer->mutex);
    SDL_WaitThread(writer->thread, NULL);
    SDL_DestroyCond(writer->condition);
    SDL_DestroyMutex(writer->mutex);
}

typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    RemoteDisplay remote;
    CecInput cec;
    TTF_Font *display_font;
    TTF_Font *body_font;
    TTF_Font *small_font;
    SDL_RendererInfo info;
    TextSprite cache[TEXT_CACHE_SIZE];
    Uint64 cache_order;
    SystemInfo system;
    SettingsWriter writer;
    Uint64 last_system_check;
    Uint64 last_library_check;
    Uint64 volume_changed_at;
    Library library;
    Player player;
    Uint64 player_controls_until;
    PerformancePreference preference;
    int selected;
    int volume;
    bool muted;
    bool volume_dirty;
    int settings_tab;
    int power_selection;
    int power_request;
    bool power_confirm;
    bool power_confirm_yes;
    int slow_frames;
    bool opened;
    bool running;
    bool lite;
    bool hardware_lite;
    bool adaptive_lite;
    bool animating;
    bool self_test;
    float focus_x;
    float focus_start;
    Uint64 animation_start;
    Uint64 slow_at;
    double last_frame_ms;
} Shell;

typedef struct {
    const char *name;
    SDL_Color color;
} App;

static const App apps[] = {
    {"Medya", {93, 146, 235, 255}},
    {"Canlı TV", {223, 104, 101, 255}},
    {"Müzik", {177, 142, 233, 255}},
    {"Dosyalar", {87, 184, 162, 255}},
    {"Ayarlar", {163, 177, 195, 255}},
};
#define APP_COUNT ((int)(sizeof(apps) / sizeof(apps[0])))

static const char *preferences[] = {"Otomatik", "Hafif", "Standart"};
static const char *settings_tabs[] = {"Performans", "Sistem", "Ağ ve depolama", "Görüntü", "Güç"};
static const SDL_Color background = {10, 17, 28, 255};
static const SDL_Color white = {242, 245, 249, 255};
static const SDL_Color muted = {147, 163, 181, 255};
static const SDL_Color card = {22, 35, 51, 255};
static const SDL_Color highlight = {91, 150, 243, 255};
static const SDL_Color panel = {16, 26, 40, 255};

static void fill(SDL_Renderer *renderer, int x, int y, int w, int h, SDL_Color color) {
    SDL_Rect area = {x, y, w, h};
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &area);
}

static void line(SDL_Renderer *renderer, int x1, int y1, int x2, int y2, SDL_Color color) {
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    bool mostly_horizontal = abs(x2 - x1) >= abs(y2 - y1);
    for (int offset = -1; offset <= 1; ++offset) {
        int dx = mostly_horizontal ? 0 : offset;
        int dy = mostly_horizontal ? offset : 0;
        SDL_RenderDrawLine(renderer, x1 + dx, y1 + dy, x2 + dx, y2 + dy);
    }
}

static void outline(SDL_Renderer *renderer, int x, int y, int w, int h, SDL_Color color) {
    fill(renderer, x, y, w, 3, color);
    fill(renderer, x, y + h - 3, w, 3, color);
    fill(renderer, x, y + 3, 3, h - 6, color);
    fill(renderer, x + w - 3, y + 3, 3, h - 6, color);
}

static void label(Shell *shell, TTF_Font *font, const char *value,
                  int x, int y, SDL_Color color) {
    TextSprite *sprite = NULL, *oldest = &shell->cache[0];
    for (int i = 0; i < TEXT_CACHE_SIZE; ++i) {
        TextSprite *item = &shell->cache[i];
        if (item->texture && item->font == font && memcmp(&item->color, &color, sizeof(color)) == 0 &&
            strcmp(item->value, value) == 0) {
            sprite = item;
            break;
        }
        if (item->used < oldest->used) oldest = item;
    }
    if (!sprite) {
        SDL_Surface *surface = TTF_RenderUTF8_Blended(font, value, color);
        if (!surface) return;
        SDL_Texture *texture = SDL_CreateTextureFromSurface(shell->renderer, surface);
        if (!texture) {
            SDL_FreeSurface(surface);
            return;
        }
        sprite = oldest;
        if (sprite->texture) SDL_DestroyTexture(sprite->texture);
        sprite->texture = texture;
        sprite->font = font;
        sprite->color = color;
        sprite->width = surface->w;
        sprite->height = surface->h;
        snprintf(sprite->value, sizeof(sprite->value), "%.255s", value);
        SDL_FreeSurface(surface);
    }
    sprite->used = ++shell->cache_order;
    SDL_Rect target = {x, y, sprite->width, sprite->height};
    SDL_RenderCopy(shell->renderer, sprite->texture, NULL, &target);
}

static void clipped_label(Shell *shell, TTF_Font *font, const char *value,
                          int x, int y, int max_width, SDL_Color color) {
    SDL_Rect clip = {x, y, max_width, 70};
    SDL_RenderSetClipRect(shell->renderer, &clip);
    label(shell, font, value, x, y, color);
    SDL_RenderSetClipRect(shell->renderer, NULL);
}

static TTF_Font *open_font(const char *name, int size) {
    const char *directories[] = {"/usr/share/fonts/truetype/dejavu", "/usr/share/fonts/dejavu"};
    char path[256];
    for (size_t i = 0; i < sizeof(directories) / sizeof(directories[0]); ++i) {
        snprintf(path, sizeof(path), "%s/%s", directories[i], name);
        TTF_Font *font = TTF_OpenFont(path, size);
        if (font) return font;
    }
    return NULL;
}

static void icon(SDL_Renderer *renderer, int index, int x, int y, SDL_Color color) {
    if (index == 0) {
        line(renderer, x + 2, y + 2, x + 2, y + 49, color);
        line(renderer, x + 2, y + 2, x + 45, y + 25, color);
        line(renderer, x + 2, y + 49, x + 45, y + 25, color);
    } else if (index == 1) {
        line(renderer, x, y + 9, x + 49, y + 9, color);
        line(renderer, x, y + 9, x, y + 42, color);
        line(renderer, x + 49, y + 9, x + 49, y + 42, color);
        line(renderer, x, y + 42, x + 49, y + 42, color);
        line(renderer, x + 15, y + 50, x + 34, y + 50, color);
    } else if (index == 2) {
        line(renderer, x + 16, y + 2, x + 16, y + 41, color);
        line(renderer, x + 16, y + 2, x + 48, y + 2, color);
        line(renderer, x + 48, y + 2, x + 48, y + 33, color);
        fill(renderer, x + 2, y + 38, 15, 10, color);
        fill(renderer, x + 34, y + 30, 15, 10, color);
    } else if (index == 3) {
        line(renderer, x, y + 7, x + 19, y + 7, color);
        line(renderer, x + 19, y + 7, x + 26, y + 15, color);
        line(renderer, x + 26, y + 15, x + 50, y + 15, color);
        line(renderer, x + 50, y + 15, x + 50, y + 47, color);
        line(renderer, x + 50, y + 47, x, y + 47, color);
        line(renderer, x, y + 47, x, y + 7, color);
    } else {
        for (int i = 0; i < 3; ++i) {
            int offset = i * 18;
            line(renderer, x, y + offset + 7, x + 49, y + offset + 7, color);
            fill(renderer, x + (i == 1 ? 32 : 11), y + offset + 2, 8, 12, color);
        }
    }
}

static void status_bar(Shell *shell) {
    char clock[16] = "--:--";
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    if (local) strftime(clock, sizeof(clock), "%H:%M", local);
    label(shell, shell->display_font, "fos.", 56, 30, white);
    label(shell, shell->small_font, "TV", 184, 57, muted);
    char sound[32];
    if (shell->muted) snprintf(sound, sizeof(sound), "Sessiz");
    else snprintf(sound, sizeof(sound), "Ses %%%d", shell->volume);
    label(shell, shell->small_font, sound, 960, 54, muted);
    label(shell, shell->body_font, clock, 1120, 48, white);
}

static void setting_value(Shell *shell, const char *title, const char *value, int x, int y, int width) {
    label(shell, shell->small_font, title, x, y, muted);
    clipped_label(shell, shell->body_font, value, x, y + 27, width, white);
}

static void apply_profile(Shell *shell) {
    bool pressure = (shell->system.memory_total_mb > 0 && shell->system.memory_available_mb < 180) ||
                    (shell->system.temperature_c >= 80.0);
    shell->lite = shell->preference == PERFORMANCE_LITE ||
        (shell->preference == PERFORMANCE_AUTO && (shell->hardware_lite || shell->adaptive_lite || pressure));
    if (shell->lite) {
        shell->animating = false;
        shell->focus_x = (float)CARD_X(shell->selected);
    }
}

static void focus_move(Shell *shell, int next) {
    float old = shell->focus_x;
    shell->selected = next;
    if (shell->preference == PERFORMANCE_AUTO && shell->adaptive_lite &&
        SDL_GetTicks64() - shell->slow_at >= 30000) {
        shell->adaptive_lite = false;
        shell->slow_frames = 0;
        system_read(&shell->system);
        apply_profile(shell);
    }
    if (shell->lite || shell->self_test || abs((int)old - CARD_X(next)) > 300) {
        shell->focus_x = (float)CARD_X(next);
        shell->animating = false;
        return;
    }
    shell->focus_start = old;
    shell->animation_start = SDL_GetTicks64();
    shell->animating = true;
}

static void focus_update(Shell *shell) {
    if (!shell->animating) return;
    float t = (float)(SDL_GetTicks64() - shell->animation_start) / 120.0f;
    if (t >= 1.0f) {
        shell->focus_x = (float)CARD_X(shell->selected);
        shell->animating = false;
    } else {
        float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
        shell->focus_x = shell->focus_start + ((float)CARD_X(shell->selected) - shell->focus_start) * ease;
    }
}

static void draw_performance(Shell *shell) {
    SDL_Renderer *renderer = shell->renderer;
    label(shell, shell->body_font, "Performans modu", 404, 259, white);
    const int chip_x = 404, chip_y = 308, chip_width = 242;
    for (int i = 0; i < PERFORMANCE_COUNT; ++i) {
        int x = chip_x + (chip_width + 12) * i;
        bool active = i == (int)shell->preference;
        fill(renderer, x, chip_y, chip_width, 68, active ? card : background);
        if (active) outline(renderer, x, chip_y, chip_width, 68, highlight);
        label(shell, shell->body_font, preferences[i], x + 25, chip_y + 19, active ? white : muted);
    }
    setting_value(shell, "Etkin profil", shell->lite ? "Hafif" : "Standart", 404, 421, 280);
    setting_value(shell, "Animasyonlar", shell->lite ? "Kapalı" : "120 ms", 798, 421, 300);
    label(shell, shell->small_font, SDL_AtomicGet(&shell->writer.failed) ? "Ayar kaydedilemedi." :
          "Otomatik mod donanım ve çizim süresine göre kendini ayarlar.", 404, 537, muted);
}

static void draw_system(Shell *shell) {
    char text[128];
    setting_value(shell, "Cihaz", shell->system.model, 404, 258, 770);
    snprintf(text, sizeof(text), "%ld / %ld MB kullanımda",
             shell->system.memory_total_mb - shell->system.memory_available_mb, shell->system.memory_total_mb);
    setting_value(shell, "Bellek", text, 404, 351, 370);
    if (shell->system.temperature_c >= 0) snprintf(text, sizeof(text), "%.1f °C", shell->system.temperature_c);
    else snprintf(text, sizeof(text), "Bilinmiyor");
    setting_value(shell, "İşlemci sıcaklığı", text, 798, 351, 340);
    long uptime = shell->system.uptime_s >= 0 ? (long)shell->system.uptime_s : 0;
    snprintf(text, sizeof(text), "%ld sa %ld dk", uptime / 3600, uptime / 60 % 60);
    setting_value(shell, "Çalışma süresi", text, 404, 444, 370);
    snprintf(text, sizeof(text), "%.100s", shell->system.kernel);
    setting_value(shell, "Linux çekirdeği", text, 798, 444, 370);
}

static void draw_network(Shell *shell) {
    SDL_Renderer *renderer = shell->renderer;
    char text[128];
    setting_value(shell, "IP Adresi", shell->system.address, 404, 258, 350);
    setting_value(shell, "Ağ arayüzü",
                  shell->system.interface_name[0] ? shell->system.interface_name : "Bağlı değil", 798, 258, 350);
    if (shell->system.storage_available_gb < 0) {
        setting_value(shell, "Depolama", "Bilinmiyor", 404, 370, 750);
        return;
    }
    snprintf(text, sizeof(text), "%.1f GB boş / %.1f GB", shell->system.storage_available_gb, shell->system.storage_total_gb);
    setting_value(shell, "Veri depolaması", text, 404, 370, 750);
    double ratio = shell->system.storage_total_gb > 0 ?
        (shell->system.storage_total_gb - shell->system.storage_available_gb) / shell->system.storage_total_gb : 0;
    if (ratio < 0) ratio = 0;
    if (ratio > 1) ratio = 1;
    fill(renderer, 404, 450, 704, 12, card);
    fill(renderer, 404, 450, (int)(704 * ratio), 12, highlight);
}

static const char *display_driver(const Shell *shell) {
    if (shell->remote.enabled) return "FOS native";
    const char *driver = SDL_GetCurrentVideoDriver();
    return driver ? driver : "unknown";
}

static void draw_display(Shell *shell) {
    char text[128];
    int width = 0, height = 0;
    SDL_GetRendererOutputSize(shell->renderer, &width, &height);
    snprintf(text, sizeof(text), "%d × %d", width, height);
    setting_value(shell, "Ekran çözünürlüğü", text, 404, 258, 370);
    setting_value(shell, "Görüntü sürücüsü", display_driver(shell), 798, 258, 370);
    setting_value(shell, "Grafik motoru", shell->info.name ? shell->info.name : "Bilinmiyor", 404, 354, 370);
    snprintf(text, sizeof(text), "%.1f ms", shell->last_frame_ms);
    setting_value(shell, "Son kare çizimi", text, 798, 354, 370);
    setting_value(shell, "FOS sürümü", "0.4-dev", 404, 450, 370);
    snprintf(text, sizeof(text), "%d", SDL_GetCPUCount());
    setting_value(shell, "İşlemci çekirdeği", text, 798, 450, 370);
}

static void draw_power(Shell *shell) {
    SDL_Renderer *renderer = shell->renderer;
    const char *actions[] = {"Kapat", "Yeniden Başlat"};
    if (shell->power_confirm) {
        label(shell, shell->body_font, actions[shell->power_selection], 404, 260, white);
        label(shell, shell->small_font, "İşlemi onaylıyor musunuz?", 404, 318, muted);
        fill(renderer, 404, 390, 330, 78, shell->power_confirm_yes ? card : highlight);
        fill(renderer, 770, 390, 330, 78, shell->power_confirm_yes ? highlight : card);
        label(shell, shell->body_font, "Vazgeç", 428, 414, white);
        label(shell, shell->body_font, "Onayla", 794, 414, white);
        return;
    }
    label(shell, shell->body_font, "Güç seçenekleri", 404, 260, white);
    for (int index = 0; index < 2; ++index) {
        int x = 404 + index * 366;
        fill(renderer, x, 350, 330, 78, shell->power_selection == index ? highlight : card);
        label(shell, shell->body_font, actions[index], x + 24, 374, white);
    }
}

static void draw_settings(Shell *shell) {
    SDL_Renderer *renderer = shell->renderer;
    for (int i = 0; i < SETTINGS_COUNT; ++i) {
        int y = 232 + 77 * i;
        bool active = i == shell->settings_tab;
        fill(renderer, 56, y, 300, 70, active ? card : panel);
        if (active) fill(renderer, 56, y, 4, 70, highlight);
        label(shell, shell->body_font, settings_tabs[i], 79, y + 19, active ? white : muted);
    }
    fill(renderer, 376, 232, 848, 366, panel);
    switch (shell->settings_tab) {
        case 0: draw_performance(shell); break;
        case 1: draw_system(shell); break;
        case 2: draw_network(shell); break;
        case 3: draw_display(shell); break;
        case 4: draw_power(shell); break;
    }
    label(shell, shell->small_font, shell->settings_tab == 0 ?
          "↑ ↓  Bölüm        ← →  Mod değiştir        Esc  Geri" :
          shell->settings_tab == 4 ? "← →  Seç        Enter  Onayla        Esc  Geri" :
          "↑ ↓  Bölüm        Esc  Geri", 56, 634, muted);
}

static void draw_library(Shell *shell) {
    Library *library = &shell->library;
    SDL_Renderer *renderer = shell->renderer;
    clipped_label(shell, shell->small_font, library->path, 58, 218, 1120, muted);
    if (library->failed) {
        label(shell, shell->body_font, "Klasör okunamadı.", 58, 290, white);
    } else if (library->detail && library->count) {
        LibraryEntry *item = &library->entries[library->selected];
        char size[128];
        snprintf(size, sizeof(size), "%.2f MB", item->size / 1e6);
        fill(renderer, 56, 267, 1168, 295, panel);
        clipped_label(shell, shell->body_font, item->name, 82, 296, 1070, white);
        setting_value(shell, "Boyut", size, 82, 364, 500);
        label(shell, shell->small_font, "Yerel dosya bilgisi", 82, 485, muted);
    } else if (!library->count) {
        fill(renderer, 56, 267, 1168, 295, panel);
        icon(renderer, 3, 88, 305, highlight);
        label(shell, shell->body_font, "Bu klasör boş", 164, 303, white);
        label(shell, shell->small_font, "Dosya eklediğinde burada görünecek.", 164, 341, muted);
    } else {
        for (int i = 0; i < FILE_ROWS && library->scroll + i < library->count; ++i) {
            int index = library->scroll + i;
            int y = 265 + 62 * i;
            LibraryEntry *item = &library->entries[index];
            bool active = index == library->selected;
            fill(renderer, 56, y, 1168, 55, active ? card : panel);
            if (active) fill(renderer, 56, y, 4, 55, highlight);
            if (item->directory) {
                fill(renderer, 80, y + 20, 22, 17, highlight);
                fill(renderer, 80, y + 16, 12, 5, highlight);
            } else {
                outline(renderer, 82, y + 15, 20, 26, muted);
            }
            clipped_label(shell, shell->body_font, item->name, 124, y + 13, 880, active ? white : muted);
            char meta[48];
            if (item->directory) snprintf(meta, sizeof(meta), "Klasör");
            else snprintf(meta, sizeof(meta), "%.1f MB", item->size / 1e6);
            label(shell, shell->small_font, meta, 1040, y + 17, muted);
        }
        char count[64];
        snprintf(count, sizeof(count), "%d / %d%s", library->selected + 1, library->count, library->truncated ? "+" : "");
        label(shell, shell->small_font, count, 1100, 595, muted);
    }
    label(shell, shell->small_font, "↑ ↓  Gezin        Enter  Aç        Esc  Geri", 56, 634, muted);
}

static void format_time(double seconds, char *output, size_t size) {
    int total = seconds > 0 ? (int)seconds : 0;
    snprintf(output, size, "%02d:%02d", total / 60, total % 60);
}

static void draw_player(Shell *shell) {
    Player *player = &shell->player;
    SDL_Renderer *renderer = shell->renderer;
    SDL_Color black = {0, 0, 0, 255};
    fill(renderer, 0, 0, UI_WIDTH, UI_HEIGHT, black);
    if (player->texture && player->width > 0 && player->height > 0) {
        double ratio = player->aspect > 0 ? player->aspect : (double)player->width / player->height;
        int width = UI_WIDTH, height = (int)(width / ratio);
        if (height > UI_HEIGHT) {
            height = UI_HEIGHT;
            width = (int)(height * ratio);
        }
        SDL_Rect destination = {(UI_WIDTH - width) / 2, (UI_HEIGHT - height) / 2, width, height};
        SDL_RenderCopy(renderer, player->texture, NULL, &destination);
    }
    bool controls = player->direct || player->failed || player->paused || player->finished || !player->texture ||
                    SDL_GetTicks64() < shell->player_controls_until;
    if (!controls) return;
    fill(renderer, 0, 0, UI_WIDTH, 94, background);
    clipped_label(shell, shell->body_font, player->title, 56, 31, 1120, white);
    if (player->failed) {
        label(shell, shell->body_font, "Oynatma başlatılamadı", 56, 275, white);
        clipped_label(shell, shell->small_font, player->error, 56, 326, 1120, muted);
    } else if (!player->texture && !player->direct) {
        const char *status = player->position > 0 ? "Ses oynatılıyor" : "Medya açılıyor...";
        if (player->paused) status = "Duraklatıldı";
        label(shell, shell->display_font, status, 56, 282, white);
    }
    fill(renderer, 0, 588, UI_WIDTH, 132, background);
    fill(renderer, 56, 608, 1168, 5, card);
    if (player->duration > 0) {
        double ratio = player->position / player->duration;
        if (ratio < 0) ratio = 0;
        if (ratio > 1) ratio = 1;
        fill(renderer, 56, 608, (int)(1168 * ratio), 5, highlight);
    }
    char position[32], duration[32], times[70];
    format_time(player->position, position, sizeof(position));
    format_time(player->duration, duration, sizeof(duration));
    snprintf(times, sizeof(times), "%s / %s", position, duration);
    label(shell, shell->small_font, times, 56, 629, white);
    char sound[48];
    if (shell->muted) snprintf(sound, sizeof(sound), "Sessiz");
    else snprintf(sound, sizeof(sound), "Ses %%%d", shell->volume);
    label(shell, shell->small_font, sound, 550, 629, muted);
    const char *state = player->failed ? "Hata" : player->finished ? "Tamamlandı" : player->paused ? "Duraklatıldı" : "Oynatılıyor";
    label(shell, shell->small_font, state, 1070, 629, muted);
    label(shell, shell->small_font, "Enter  Oynat/Duraklat    ← →  10 sn    ↑ ↓  Ses    Esc  Geri", 56, 665, muted);
    if (player->silent) label(shell, shell->small_font, "Sanal ekran · Ses kapalı", 964, 665, muted);
}

static void draw_home(Shell *shell) {
    SDL_Renderer *renderer = shell->renderer;
    label(shell, shell->display_font, "Ana ekran", 56, 154, white);
    label(shell, shell->body_font, "Uygulamalar", 58, 264, muted);
    for (int i = 0; i < APP_COUNT; ++i) {
        int x = CARD_X(i);
        SDL_Color accent = apps[i].color;
        fill(renderer, x, 330, 216, 194, card);
        fill(renderer, x, 330, 216, 5, accent);
        icon(renderer, i, x + 22, 361, accent);
        label(shell, shell->body_font, apps[i].name, x + 20, 456, white);
    }
    outline(renderer, (int)shell->focus_x - 4, 326, 224, 202, white);
    label(shell, shell->small_font, "← →  Gezin        Enter  Seç", 56, 631, muted);
    label(shell, shell->small_font, shell->lite ? "Hafif profil" : "Standart profil", 1060, 631, muted);
}

static bool is_library_app(int index) {
    return index == 0 || index == 2 || index == 3;
}

static void draw(Shell *shell, const char *snapshot) {
    Uint64 begin = SDL_GetPerformanceCounter();
    SDL_Renderer *renderer = shell->renderer;
    focus_update(shell);
    if (shell->player.active) {
        draw_player(shell);
    } else {
        fill(renderer, 0, 0, UI_WIDTH, UI_HEIGHT, background);
        status_bar(shell);
        if (shell->opened) {
            label(shell, shell->display_font, apps[shell->selected].name, 56, 128, white);
            if (shell->selected == APP_COUNT - 1) draw_settings(shell);
            else if (is_library_app(shell->selected)) draw_library(shell);
            else {
                label(shell, shell->body_font, "Henüz yayın kaynağı eklenmedi.", 56, 262, muted);
                label(shell, shell->small_font, "Esc  Geri", 56, 634, muted);
            }
        } else {
            draw_home(shell);
        }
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
    if (shell->animating && shell->preference == PERFORMANCE_AUTO) {
        if (shell->last_frame_ms > 25.0) ++shell->slow_frames;
        else shell->slow_frames = 0;
        if (shell->slow_frames >= 3) {
            shell->adaptive_lite = true;
            shell->slow_at = SDL_GetTicks64();
            apply_profile(shell);
            draw(shell, NULL);
        }
    }
}

static bool is_enter(SDL_Keycode key) {
    return key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE;
}

static bool handle_settings(Shell *shell, SDL_Keycode key) {
    if (shell->settings_tab == 4 && shell->power_confirm) {
        if (key == SDLK_LEFT || key == SDLK_RIGHT) {
            shell->power_confirm_yes = key == SDLK_RIGHT;
            return true;
        }
        if (is_enter(key)) {
            if (shell->power_confirm_yes) {
                shell->power_request = shell->power_selection == 0 ? FOS_EXIT_POWEROFF : FOS_EXIT_REBOOT;
                shell->running = false;
            }
            shell->power_confirm = false;
            return true;
        }
        return false;
    }
    if (shell->settings_tab == 4) {
        if (key == SDLK_LEFT || key == SDLK_RIGHT) {
            shell->power_selection = key == SDLK_RIGHT;
            return true;
        }
        if (is_enter(key)) {
            shell->power_confirm = true;
            shell->power_confirm_yes = false;
            return true;
        }
    }
    if (key == SDLK_UP || key == SDLK_DOWN) {
        int direction = key == SDLK_UP ? -1 : 1;
        shell->settings_tab = (shell->settings_tab + SETTINGS_COUNT + direction) % SETTINGS_COUNT;
        system_read(&shell->system);
        apply_profile(shell);
        return true;
    }
    if (shell->settings_tab == 0 && (key == SDLK_LEFT || key == SDLK_RIGHT || is_enter(key))) {
        int direction = key == SDLK_LEFT ? -1 : 1;
        shell->preference = (PerformancePreference)((shell->preference + PERFORMANCE_COUNT + direction) % PERFORMANCE_COUNT);
        shell->adaptive_lite = false;
        shell->slow_frames = 0;
        if (!shell->self_test) queue_settings(&shell->writer, shell->preference);
        apply_profile(shell);
        return true;
    }
    return false;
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

static bool handle_key(Shell *shell, SDL_Keycode key) {
    if (key == SDLK_AC_BACK) key = SDLK_ESCAPE;
    if (key == SDLK_VOLUMEUP || key == SDLK_VOLUMEDOWN || key == SDLK_AUDIOMUTE ||
        key == SDLK_PLUS || key == SDLK_EQUALS || key == SDLK_MINUS || key == SDLK_m ||
        (shell->player.active && (key == SDLK_UP || key == SDLK_DOWN))) {
        if (key == SDLK_AUDIOMUTE || key == SDLK_m) shell->muted = !shell->muted;
        else {
            int change = key == SDLK_VOLUMEDOWN || key == SDLK_MINUS || key == SDLK_DOWN ? -5 : 5;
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
        if (shell->player.active) player_stop(&shell->player);
        shell->opened = false;
        shell->animating = false;
        shell->focus_x = (float)CARD_X(shell->selected);
        return true;
    }

    if (shell->player.active) {
        shell->player_controls_until = SDL_GetTicks64() + 4000;
        if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE || key == SDLK_AUDIOSTOP) player_stop(&shell->player);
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
        if (!shell->opened) return false;
        if (shell->selected == APP_COUNT - 1 && shell->power_confirm) {
            shell->power_confirm = false;
            return true;
        }
        if (is_library_app(shell->selected) && library_back(&shell->library)) return true;
        shell->opened = false;
        return true;
    }
    if (shell->opened) {
        if (shell->selected == APP_COUNT - 1) return handle_settings(shell, key);
        if (!is_library_app(shell->selected)) return false;
        if (key == SDLK_UP || key == SDLK_DOWN) {
            if (shell->library.detail) return false;
            library_move(&shell->library, key == SDLK_UP ? -1 : 1, FILE_ROWS);
            return true;
        }
        if (key == SDLK_LEFT) return library_back(&shell->library);
        if (is_enter(key)) {
            Library *library = &shell->library;
            if (!shell->self_test && !library->detail && library->count &&
                !library->entries[library->selected].directory && shell->selected != 3) {
                char path[PATH_MAX];
                LibraryEntry *item = &library->entries[library->selected];
                if (snprintf(path, sizeof(path), "%s/%s", library->path, item->name) >= (int)sizeof(path)) return false;
                const char *virtual_display = SDL_getenv("FOS_FORCE_SOFTWARE");
                bool silent = shell->remote.enabled || (virtual_display && strcmp(virtual_display, "1") == 0);
                shell->player.active = true;
                snprintf(shell->player.title, sizeof(shell->player.title), "%.255s", item->name);
                shell->player_controls_until = SDL_GetTicks64() + 4000;
                draw(shell, NULL);
                int width = UI_WIDTH, height = UI_HEIGHT;
                SDL_GetRendererOutputSize(shell->renderer, &width, &height);
                int fd = shell->selected == 0 ? direct_video_fd(shell) : -1;
                player_start(&shell->player, path, item->name, silent, width, height, fd, drm_connector_id());
                player_set_volume(&shell->player, shell->volume, shell->muted);
                return true;
            }
            return library_select(library);
        }
        return false;
    }
    if (key == SDLK_LEFT || key == SDLK_UP) focus_move(shell, (shell->selected + APP_COUNT - 1) % APP_COUNT);
    else if (key == SDLK_RIGHT || key == SDLK_DOWN) focus_move(shell, (shell->selected + 1) % APP_COUNT);
    else if (is_enter(key)) {
        shell->opened = true;
        shell->animating = false;
        shell->focus_x = (float)CARD_X(shell->selected);
        if (shell->selected == APP_COUNT - 1) {
            shell->settings_tab = 0;
            shell->power_selection = 0;
            shell->power_confirm = false;
            system_read(&shell->system);
            apply_profile(shell);
        } else if (is_library_app(shell->selected)) {
            LibraryFilter filter = shell->selected == 0 ? LIBRARY_VIDEO : shell->selected == 2 ? LIBRARY_AUDIO : LIBRARY_ALL;
            library_open(&shell->library, filter);
        }
    } else return false;
    return true;
}

static int init(Shell *shell, bool self_test, bool remote_mode) {
    shell->remote.frame_fd = shell->remote.input_fd = shell->remote.lock_fd = -1;
    shell->cec.fd = -1;
    shell->self_test = self_test;
    shell->focus_x = CARD_X(0);
    shell->preference = self_test ? PERFORMANCE_AUTO : settings_load();
    shell->volume = self_test ? 100 : settings_volume();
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
    shell->display_font = open_font("DejaVuSans-Bold.ttf", 58);
    shell->body_font = open_font("DejaVuSans.ttf", 25);
    shell->small_font = open_font("DejaVuSans.ttf", 18);
    if (!shell->display_font || !shell->body_font || !shell->small_font) return 1;
    SDL_GetRendererInfo(shell->renderer, &shell->info);
    shell->hardware_lite = SDL_GetSystemRAM() <= 1536 || SDL_GetCPUCount() <= 2 || (shell->info.flags & SDL_RENDERER_SOFTWARE);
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
    stop_settings_writer(&shell->writer);
    player_stop(&shell->player);
    for (int i = 0; i < TEXT_CACHE_SIZE; ++i)
        if (shell->cache[i].texture) SDL_DestroyTexture(shell->cache[i].texture);
    if (shell->small_font) TTF_CloseFont(shell->small_font);
    if (shell->body_font) TTF_CloseFont(shell->body_font);
    if (shell->display_font) TTF_CloseFont(shell->display_font);
    if (shell->renderer) SDL_DestroyRenderer(shell->renderer);
    if (shell->window) SDL_DestroyWindow(shell->window);
    remote_close(&shell->remote);
    TTF_Quit();
    SDL_Quit();
}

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
    if (shell->volume != 95) result = 2;
    handle_key(shell, SDLK_AUDIOMUTE);
    if (!shell->muted) result = 2;
    handle_key(shell, SDLK_VOLUMEUP);
    if (shell->volume != 100 || shell->muted) result = 2;
    shell->volume_dirty = false;
    if (cec_key(CEC_OP_UI_CMD_SELECT) != SDLK_RETURN || cec_key(CEC_OP_UI_CMD_BACK) != SDLK_ESCAPE ||
        cec_key(CEC_OP_UI_CMD_UP) != SDLK_UP || cec_key(CEC_OP_UI_CMD_DEVICE_ROOT_MENU) != SDLK_HOME ||
        cec_key(0xff) != SDLK_UNKNOWN) result = 2;

    if (!settings_save(PERFORMANCE_LITE) || settings_load() != PERFORMANCE_LITE) result = 2;
    SettingsWriter writer = {0};
    queue_settings(&writer, PERFORMANCE_LITE);
    queue_settings(&writer, PERFORMANCE_STANDARD);
    stop_settings_writer(&writer);
    if (SDL_AtomicGet(&writer.failed) || settings_load() != PERFORMANCE_STANDARD) result = 2;
    if (mkdir(subdirectory, 0700) != 0) result = 2;
    FILE *file = fopen(media_path, "w");
    if (file) fclose(file); else result = 2;
    file = fopen(text_path, "w");
    if (file) fclose(file); else result = 2;
    if (!settings_save_number("volume", 45) || settings_volume() != 45) result = 2;
    unlink(volume_path);
    Library hotplug;
    library_open(&hotplug, LIBRARY_VIDEO);
    file = fopen(second_media, "w");
    if (file) fclose(file); else result = 2;
    file = fopen(generation_path, "w");
    if (file) { fputs("1\n", file); fclose(file); } else result = 2;
    if (!library_refresh(&hotplug, FILE_ROWS) || hotplug.count != 2 ||
        strcmp(hotplug.entries[hotplug.selected].name, "Movies") != 0) result = 2;
    unlink(second_media);
    unlink(generation_path);

    handle_key(shell, SDLK_LEFT);
    handle_key(shell, SDLK_RETURN);
    if (shell->selected != APP_COUNT - 1 || !shell->opened) result = 2;
    draw(shell, NULL);
    handle_key(shell, SDLK_RIGHT);
    if (shell->preference != PERFORMANCE_LITE || !shell->lite) result = 2;
    handle_key(shell, SDLK_UP);
    if (shell->settings_tab != 4) result = 2;
    handle_key(shell, SDLK_RETURN);
    if (!shell->power_confirm || shell->power_confirm_yes) result = 2;
    handle_key(shell, SDLK_ESCAPE);
    if (shell->power_confirm || !shell->opened) result = 2;
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    if (shell->power_request != FOS_EXIT_REBOOT) result = 2;
    shell->power_request = 0;
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    if (shell->library.count != 1 || !shell->library.entries[0].directory) result = 2;
    handle_key(shell, SDLK_RETURN);
    if (shell->library.count != 1 || strcmp(shell->library.entries[0].name, "example.mp4") != 0) result = 2;
    handle_key(shell, SDLK_RETURN);
    if (!shell->library.detail) result = 2;
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    if (shell->opened) result = 2;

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

int main(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "--cec-probe") == 0) return cec_probe();

    bool self_test = argc > 1 && strcmp(argv[1], "--self-test") == 0;
    bool test_media = argc > 2 && strcmp(argv[1], "--media-test") == 0;
    bool test_audio = argc > 2 && strcmp(argv[1], "--audio-test") == 0;
    bool remote_mode = argc > 1 && strcmp(argv[1], "--remote") == 0;
    const char *snapshot = self_test && argc > 2 ? argv[2] : NULL;
    Shell shell = {0};
    if (init(&shell, self_test || test_media || test_audio, remote_mode) != 0) {
        fprintf(stderr, "Display initialization failed: %s\n", SDL_GetError());
        cleanup(&shell);
        return 1;
    }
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

    shell.running = true;
    while (shell.running) {
        SDL_Event event;
        bool browsing = shell.opened && is_library_app(shell.selected) && !shell.player.active;
        int timeout = shell.animating ? 16 : browsing ? 1000 : shell.opened && shell.selected == APP_COUNT - 1 ? 5000 : 30000;
        if (shell.volume_dirty && timeout > 1000) timeout = 1000;
        if (shell.player.active && !shell.player.failed) timeout = shell.player.paused ? 250 : 12;
        bool redraw = false;
        bool received;
        if (shell.remote.enabled) {
            received = SDL_PollEvent(&event) != 0;
            if (!received) received = remote_wait(&shell.remote, &event, timeout);
            if (!received) received = SDL_PollEvent(&event) != 0;
        } else {
            received = SDL_WaitEventTimeout(&event, timeout);
        }
        if (received) {
            if (event.type == SDL_QUIT) shell.running = false;
            else if (event.type == SDL_KEYDOWN) redraw = handle_key(&shell, event.key.keysym.sym);
            else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_EXPOSED) redraw = true;
        } else {
            if (shell.opened && shell.selected == APP_COUNT - 1) {
                system_read(&shell.system);
                apply_profile(&shell);
            }
            redraw = !shell.player.active && !browsing;
        }
        if (shell.player.active) redraw = player_poll(&shell.player, shell.renderer) || redraw;
        Uint64 now = SDL_GetTicks64();
        if (browsing && now - shell.last_library_check >= 1000) {
            shell.last_library_check = now;
            redraw = library_refresh(&shell.library, FILE_ROWS) || redraw;
        }
        if (shell.volume_dirty && now - shell.volume_changed_at >= 1000) {
            settings_save_number("volume", shell.volume);
            shell.volume_dirty = false;
        }
        if (SDL_GetTicks64() - shell.last_system_check >= 5000) {
            bool previous = shell.lite;
            system_read(&shell.system);
            shell.last_system_check = SDL_GetTicks64();
            apply_profile(&shell);
            if (previous != shell.lite) redraw = true;
        }
        if (shell.running && (redraw || shell.animating)) draw(&shell, NULL);
    }
    int result = shell.power_request;
    if (shell.volume_dirty) settings_save_number("volume", shell.volume);
    cleanup(&shell);
    return result;
}
