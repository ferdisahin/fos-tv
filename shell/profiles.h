#ifndef FOS_PROFILES_H
#define FOS_PROFILES_H

/*
 * The people who watch. Each has an own history, favourites and order of tiles, see settings_place() in
 * system.h. The first profile keeps the files from before there were others, so an older version still
 * finds them. A child only gets the films, channels and pages that were allowed, already while the lists
 * are made, so that no page has to think of it. The PIN keeps children out, not somebody with a keyboard
 * on the system itself. Included by main.c before the Shell type.
 */

#ifdef FOS_HAVE_GSTREAMER
#include <nettle/pbkdf2.h>
#endif

#define PROFILE_LIMIT 6
#define PROFILE_NAME 48
#define PIN_LENGTH 4
#define PIN_TRIES 5
#define PIN_WAIT_MS 60000
#define PIN_RESCUE "fos-pin-reset.txt"

typedef struct {
    int id; /* Also the name of its folder. 0 for the first. */
    bool child;
    char name[PROFILE_NAME];
} Profile;

typedef struct {
    Profile list[PROFILE_LIMIT];
    int count;
} ProfileList;

/* The profile that is watching belongs to a child. */
static bool profile_child;

static int profile_at(const ProfileList *all, int id) {
    for (int i = 0; i < all->count; ++i) if (all->list[i].id == id) return i;
    return -1;
}

static bool profile_file(char *path, size_t size, const char *name) {
    char directory[PATH_MAX - 64];
    return settings_directory(directory, sizeof(directory), true) && snprintf(path, size, "%s/%s", directory, name) < (int)size;
}

/* Lines of number, kind and name. The first profile is always there, and never a child. */
static void profiles_load(ProfileList *all) {
    char path[PATH_MAX];
    memset(all, 0, sizeof(*all));
    all->count = 1;
    char *data = profile_file(path, sizeof(path), "profile_list") ? live_read(path, 64 << 10, NULL) : NULL, *rest = data;
    for (char *line; rest && (line = strsep(&rest, "\n"));) {
        char *number = strsep(&line, "\t"), *kind = line ? strsep(&line, "\t") : NULL, *end;
        long id = strtol(number, &end, 10);
        if (!kind || !line || end == number || *end || id < 0 || id >= PROFILE_LIMIT) continue;
        if (id && (profile_at(all, (int)id) >= 0 || !line[0])) continue;
        Profile *profile = id ? &all->list[all->count++] : &all->list[0];
        profile->id = (int)id;
        profile->child = id && *kind == '1';
        SDL_utf8strlcpy(profile->name, line, sizeof(profile->name));
    }
    free(data);
}

static bool profiles_save(const ProfileList *all) {
    char path[PATH_MAX], text[PROFILE_LIMIT * (PROFILE_NAME + 16)];
    int used = 0;
    for (int i = 0; i < all->count; ++i) used += snprintf(text + used, sizeof(text) - (size_t)used, "%d\t%d\t%s\n", all->list[i].id, all->list[i].child, all->list[i].name);
    return profile_file(path, sizeof(path), "profile_list") && live_write(path, text, (size_t)used);
}

/* Delete what a profile has stored. The first one has no folder of its own. */
static void profile_erase(int id) {
    char name[32], path[PATH_MAX], child[PATH_MAX + 300];
    struct dirent *entry;
    snprintf(name, sizeof(name), "profiles/%d", id);
    if (id <= 0 || !profile_file(path, sizeof(path), name)) return;
    DIR *directory = opendir(path);
    while (directory && (entry = readdir(directory)))
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0 && snprintf(child, sizeof(child), "%s/%s", path, entry->d_name) < (int)sizeof(child)) unlink(child);
    if (directory) closedir(directory);
    rmdir(path);
}

/* A new profile gets the first free number. Returns its place, or -1. */
static int profile_add(ProfileList *all, const char *name, bool child) {
    int id = 1;
    if (all->count == PROFILE_LIMIT) return -1;
    while (profile_at(all, id) >= 0) ++id;
    Profile *profile = &all->list[all->count];
    *profile = (Profile){.id = id, .child = child};
    SDL_utf8strlcpy(profile->name, name, sizeof(profile->name));
    ++all->count;
    profile_erase(id); /* Nothing of somebody before. */
    if (profiles_save(all)) return all->count - 1;
    --all->count;
    return -1;
}

static bool profile_remove(ProfileList *all, int at) {
    ProfileList before = *all;
    if (at <= 0 || at >= all->count) return false;
    memmove(&all->list[at], &all->list[at + 1], sizeof(all->list[0]) * (size_t)(all->count - at - 1));
    --all->count;
    if (!profiles_save(all)) {
        *all = before;
        return false;
    }
    profile_erase(before.list[at].id);
    return true;
}

static bool profiles_children(const ProfileList *all) {
    for (int i = 0; i < all->count; ++i) if (all->list[i].child) return true;
    return false;
}

/* The PIN */

static void pin_digest(const char *pin, const char *salt, char digest[65]) {
    unsigned char raw[32] = {0};
#ifdef FOS_HAVE_GSTREAMER
    pbkdf2_hmac_sha256(strlen(pin), (const uint8_t *)pin, 20000, strlen(salt), (const uint8_t *)salt, sizeof(raw), raw);
#else
    char both[96];
    snprintf(both, sizeof(both), "%s%s", salt, pin);
    uint64_t key = catalog_key(both, 0);
    memcpy(raw, &key, sizeof(key));
#endif
    for (int i = 0; i < 32; ++i) snprintf(digest + i * 2, 3, "%02x", raw[i]);
}

static bool pin_known(void) {
    char stored[128];
    return settings_text("profile_pin", stored, sizeof(stored)) && strlen(stored) == 97 && stored[32] == ':';
}

static bool pin_save(const char *pin) {
    unsigned char raw[16];
    char stored[128];
    if (getrandom(raw, sizeof(raw), 0) != (ssize_t)sizeof(raw)) return false;
    for (int i = 0; i < 16; ++i) snprintf(stored + i * 2, 3, "%02x", raw[i]);
    pin_digest(pin, stored, stored + 33);
    stored[32] = ':';
    return settings_save_text("profile_pin", stored);
}

static bool pin_matches(const char *pin) {
    char stored[128], digest[65];
    if (!pin_known() || !settings_text("profile_pin", stored, sizeof(stored))) return false;
    stored[32] = '\0';
    pin_digest(pin, stored, digest);
    return strcmp(digest, stored + 33) == 0;
}

/* Somebody forgot it: an empty file on a USB drive takes it away. */
static bool pin_rescue(void) {
    char root[PATH_MAX - 300], drives[PATH_MAX], path[PATH_MAX];
    struct dirent *entry;
    bool found = false;
    library_root(root, sizeof(root));
    snprintf(drives, sizeof(drives), "%s/USB", root);
    DIR *directory = opendir(drives);
    while (directory && !found && (entry = readdir(directory)))
        found = entry->d_name[0] != '.' && snprintf(path, sizeof(path), "%s/%s/" PIN_RESCUE, drives, entry->d_name) < (int)sizeof(path) && access(path, F_OK) == 0;
    if (directory) closedir(directory);
    return found && profile_file(path, sizeof(path), "profile_pin") && unlink(path) == 0;
}

/* What children may see */

/* The same archive with only the works in the list. The words still belong to the full one. */
static Archive *archive_allowed(const Archive *full, const WatchedList *keys) {
    Archive *part = calloc(1, sizeof(*part));
    if (!part) return NULL;
    part->files = calloc((size_t)full->file_count + 1, sizeof(*part->files));
    part->works = calloc((size_t)full->work_count + 1, sizeof(*part->works));
    if (!part->files || !part->works) {
        archive_free(part);
        return NULL;
    }
    for (int i = 0; i < full->work_count; ++i) {
        const Work *from = &full->works[i];
        if (!watched_find(keys, from->key)) continue;
        Work *work = &part->works[part->work_count];
        *work = *from;
        work->first = part->file_count;
        for (int j = 0; j < from->count; ++j) {
            ArchiveFile *file = &part->files[part->file_count++];
            *file = full->files[from->first + j];
            file->work = part->work_count;
        }
        ++part->work_count;
    }
    return part;
}

/* Names with commas between them, such as the pages that are allowed. */
static bool names_have(const char *names, const char *name) {
    size_t length = strlen(name);
    for (const char *at = names; *at;) {
        size_t size = strcspn(at, ",");
        if (size == length && strncmp(at, name, length) == 0) return true;
        at += size + (at[size] == ',');
    }
    return false;
}

static void names_turn(char *names, size_t size, const char *name) {
    char next[1200] = "";
    bool had = names_have(names, name);
    size_t used = 0;
    for (const char *at = names; *at;) {
        size_t width = strcspn(at, ",");
        if (width && !(width == strlen(name) && strncmp(at, name, width) == 0) && used + width + 2 < sizeof(next))
            used += (size_t)snprintf(next + used, sizeof(next) - used, "%s%.*s", used ? "," : "", (int)width, at);
        at += width + (at[width] == ',');
    }
    if (!had) snprintf(next + used, sizeof(next) - used, "%s%s", used ? "," : "", name);
    SDL_strlcpy(names, next, size);
}

#endif
