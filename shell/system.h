#ifndef FOS_SYSTEM_H
#define FOS_SYSTEM_H

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>

typedef enum {
    PERFORMANCE_AUTO,
    PERFORMANCE_LITE,
    PERFORMANCE_STANDARD,
    PERFORMANCE_COUNT
} PerformancePreference;

typedef struct {
    char model[128];
    char kernel[128];
    char address[INET_ADDRSTRLEN];
    char interface_name[32];
    long memory_total_mb;
    long memory_available_mb;
    double temperature_c;
    double uptime_s;
    double storage_total_gb;
    double storage_available_gb;
} SystemInfo;

static void system_read(SystemInfo *info) {
    memset(info, 0, sizeof(*info));
    snprintf(info->model, sizeof(info->model), T("Linux cihazı"));
    snprintf(info->kernel, sizeof(info->kernel), "Linux");
    snprintf(info->address, sizeof(info->address), T("Bağlı değil"));
    info->temperature_c = -1;
    info->uptime_s = -1;
    info->storage_available_gb = -1;

    FILE *file = fopen("/proc/device-tree/model", "rb");
    if (file) {
        size_t length = fread(info->model, 1, sizeof(info->model) - 1, file);
        info->model[length] = '\0';
        fclose(file);
    }
    struct utsname uts;
    if (uname(&uts) == 0) snprintf(info->kernel, sizeof(info->kernel), "%.100s", uts.release);

    file = fopen("/proc/meminfo", "r");
    if (file) {
        char line[160];
        long free_kb = 0, available_kb = -1, total_kb = 0;
        while (fgets(line, sizeof(line), file)) {
            long value;
            if (sscanf(line, "MemTotal: %ld kB", &value) == 1) total_kb = value;
            else if (sscanf(line, "MemAvailable: %ld kB", &value) == 1) available_kb = value;
            else if (sscanf(line, "MemFree: %ld kB", &value) == 1) free_kb = value;
        }
        info->memory_total_mb = total_kb / 1024;
        info->memory_available_mb = (available_kb >= 0 ? available_kb : free_kb) / 1024;
        fclose(file);
    }

    file = fopen("/sys/class/thermal/thermal_zone0/temp", "r");
    if (file) {
        long milli_c;
        if (fscanf(file, "%ld", &milli_c) == 1) info->temperature_c = milli_c / 1000.0;
        fclose(file);
    }
    file = fopen("/proc/uptime", "r");
    if (file) {
        if (fscanf(file, "%lf", &info->uptime_s) != 1) info->uptime_s = -1;
        fclose(file);
    }

    struct statvfs storage;
    const char *media = getenv("FOS_MEDIA_DIR");
    if (statvfs(media && *media ? media : "/", &storage) == 0) {
        info->storage_total_gb = (double)storage.f_blocks * storage.f_frsize / 1e9;
        info->storage_available_gb = (double)storage.f_bavail * storage.f_frsize / 1e9;
    }

    struct ifaddrs *interfaces;
    if (getifaddrs(&interfaces) == 0) {
        for (struct ifaddrs *entry = interfaces; entry; entry = entry->ifa_next) {
            if (!entry->ifa_addr || entry->ifa_addr->sa_family != AF_INET || strcmp(entry->ifa_name, "lo") == 0 ||
                strncmp(entry->ifa_name, "p2p-", 4) == 0) /* A single device that shows its screen, see direct.h. */
                continue;
            struct sockaddr_in *ipv4 = (struct sockaddr_in *)entry->ifa_addr;
            if (inet_ntop(AF_INET, &ipv4->sin_addr, info->address, sizeof(info->address))) {
                snprintf(info->interface_name, sizeof(info->interface_name), "%.31s", entry->ifa_name);
                break;
            }
        }
        freeifaddrs(interfaces);
    }
}

static bool settings_directory(char *path, size_t length, bool create) {
    const char *override = getenv("FOS_SETTINGS_DIR");
    const char *config = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char parent[PATH_MAX];

    if (override && *override) {
        if (snprintf(path, length, "%s", override) >= (int)length) return false;
    } else {
        if (config && *config) {
            if (snprintf(parent, sizeof(parent), "%s", config) >= (int)sizeof(parent)) return false;
        } else {
            if (!home || !*home) home = "/root";
            if (snprintf(parent, sizeof(parent), "%s/.config", home) >= (int)sizeof(parent)) return false;
        }
        if (create) mkdir(parent, 0700);
        if (snprintf(path, length, "%s/fos-tv", parent) >= (int)length) return false;
    }
    if (create) mkdir(path, 0700);
    return true;
}

/* Whose settings are used. The files of the first profile lie beside the others, those of the rest in profiles/<number>. */
static int settings_profile;

/* What every profile has for itself. All else belongs to the device. */
static bool settings_personal(const char *name) {
    static const char *const names[] = {"resume", "watched", "favorites", "searches", "music_recent", "music_lists", "games_recent", "home_order", "sound_language", "subtitle_language", "subtitle_size"};
    static const char *const kinds[] = {"favorites", "account", "queue"}; /* Of an app. */
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) if (strcmp(names[i], name) == 0) return true;
    const char *kind = strncmp(name, "app.", 4) == 0 ? strrchr(name + 4, '.') : NULL;
    for (size_t i = 0; kind && i < sizeof(kinds) / sizeof(kinds[0]); ++i) if (strcmp(kinds[i], kind + 1) == 0) return true;
    return false;
}

/* The file of one setting. */
static bool settings_place_of(int profile, const char *name, char *path, size_t size, bool create) {
    char directory[PATH_MAX - 64], own[PATH_MAX];
    if (!settings_directory(directory, sizeof(directory), create)) return false;
    if (!profile || !settings_personal(name)) return snprintf(path, size, "%s/%s", directory, name) < (int)size;
    if (create) {
        snprintf(own, sizeof(own), "%s/profiles", directory);
        mkdir(own, 0700);
        snprintf(own, sizeof(own), "%s/profiles/%d", directory, profile);
        mkdir(own, 0700);
    }
    return snprintf(path, size, "%s/profiles/%d/%s", directory, profile, name) < (int)size;
}

static bool settings_place(const char *name, char *path, size_t size, bool create) {
    return settings_place_of(settings_profile, name, path, size, create);
}

static PerformancePreference settings_load(void) {
    char directory[PATH_MAX], path[PATH_MAX];
    if (!settings_directory(directory, sizeof(directory), false) ||
        snprintf(path, sizeof(path), "%s/performance", directory) >= (int)sizeof(path)) return PERFORMANCE_AUTO;

    FILE *file = fopen(path, "r");
    if (!file) return PERFORMANCE_AUTO;
    int value;
    bool valid = fscanf(file, "%d", &value) == 1 && value >= 0 && value < PERFORMANCE_COUNT;
    fclose(file);
    return valid ? (PerformancePreference)value : PERFORMANCE_AUTO;
}

/* One line, only for the system to read, and safe from a loss of power. */
static bool settings_write(const char *path, const char *value) {
    char directory[PATH_MAX], temporary[PATH_MAX];
    snprintf(directory, sizeof(directory), "%.*s", (int)(strrchr(path, '/') - path), path);
    if (snprintf(temporary, sizeof(temporary), "%s/.setting-XXXXXX", directory) >= (int)sizeof(temporary))
        return false;

    int fd = mkstemp(temporary);
    if (fd < 0) return false;
    FILE *file = fdopen(fd, "w");
    if (!file) {
        close(fd);
        unlink(temporary);
        return false;
    }
    bool ok = fprintf(file, "%s\n", value) >= 0;
    if (fflush(file) != 0 || fsync(fd) != 0) ok = false;
    if (fclose(file) != 0) ok = false;
    if (ok) ok = rename(temporary, path) == 0;
    if (!ok) {
        unlink(temporary);
        return false;
    }
    int directory_fd = open(directory, O_RDONLY | O_DIRECTORY);
    if (directory_fd < 0) return false;
    ok = fsync(directory_fd) == 0;
    close(directory_fd);
    return ok;
}

static bool settings_save_text(const char *name, const char *value) {
    char path[PATH_MAX];
    return settings_place(name, path, sizeof(path), true) && settings_write(path, value);
}

static bool settings_save_number(const char *name, int value) {
    char text[16];
    snprintf(text, sizeof(text), "%d", value);
    return settings_save_text(name, text);
}

/* Read one line. Returns false, with an empty value, when the setting is missing. */
static bool settings_text(const char *name, char *value, size_t size) {
    char path[PATH_MAX];
    value[0] = '\0';
    if (!settings_place(name, path, sizeof(path), false)) return false;
    FILE *file = fopen(path, "r");
    if (!file) return false;
    if (!fgets(value, (int)size, file)) value[0] = '\0';
    fclose(file);
    value[strcspn(value, "\r\n")] = '\0';
    return value[0] != '\0';
}

static int settings_number(const char *name, int fallback, int low, int high) {
    char text[16], *end = NULL;
    if (!settings_text(name, text, sizeof(text))) return fallback;
    long value = strtol(text, &end, 10);
    return end != text && *end == '\0' && value >= low && value <= high ? (int)value : fallback;
}

static bool settings_save(PerformancePreference preference) {
    return settings_save_number("performance", (int)preference);
}

static int settings_volume(void) {
    return settings_number("volume", 100, 0, 100);
}

#endif
