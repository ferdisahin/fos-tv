#ifndef FOS_LIBRARY_H
#define FOS_LIBRARY_H

#include <dirent.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define LIBRARY_LIMIT 1024
#define LIBRARY_SHARES "Ağ Klasörleri"

typedef enum { LIBRARY_ALL, LIBRARY_VIDEO, LIBRARY_AUDIO } LibraryFilter;

typedef struct {
    char name[256];
    bool directory;
    unsigned long long size;
} LibraryEntry;

typedef struct {
    char root[PATH_MAX];
    char path[PATH_MAX];
    LibraryEntry entries[LIBRARY_LIMIT];
    LibraryFilter filter;
    int count;
    int selected;
    int scroll;
    bool detail;
    bool truncated;
    bool failed;
    unsigned long generation;
} Library;

static bool library_matches(const char *name, LibraryFilter filter) {
    if (filter == LIBRARY_ALL) return true;
    const char *extension = strrchr(name, '.');
    if (!extension) return false;
    const char *videos[] = {".mp4", ".mkv", ".mov", ".avi", ".webm", ".ts", ".m4v"};
    const char *audio[] = {".mp3", ".flac", ".wav", ".m4a", ".ogg", ".aac", ".opus"};
    const char **extensions = filter == LIBRARY_VIDEO ? videos : audio;
    size_t count = filter == LIBRARY_VIDEO ? sizeof(videos) / sizeof(videos[0]) : sizeof(audio) / sizeof(audio[0]);
    for (size_t i = 0; i < count; ++i)
        if (strcasecmp(extensions[i], extension) == 0) return true;
    return false;
}

static int library_compare(const void *left, const void *right) {
    const LibraryEntry *a = left, *b = right;
    if (a->directory != b->directory) return a->directory ? -1 : 1;
    return strcasecmp(a->name, b->name);
}

/* Counters that change with USB drives and with folders on the network. */
static const char *library_media_generation(void) {
    const char *path = getenv("FOS_MEDIA_GENERATION");
    return path && *path ? path : "/run/fos/media-generation";
}

static bool library_share_generation(char *path, size_t size) {
    return snprintf(path, size, "%s.shares", library_media_generation()) < (int)size;
}

static unsigned long library_counter(const char *path) {
    FILE *file = fopen(path, "r");
    unsigned long generation = 0;
    if (file) {
        if (fscanf(file, "%lu", &generation) != 1) generation = 0;
        fclose(file);
    }
    return generation;
}

static unsigned long library_generation(void) {
    char shares[PATH_MAX];
    unsigned long generation = library_counter(library_media_generation());
    if (library_share_generation(shares, sizeof(shares))) generation += library_counter(shares) * 1000003ul;
    return generation;
}

static void library_scan(Library *library) {
    library->generation = library_generation();
    library->count = 0;
    library->selected = 0;
    library->scroll = 0;
    library->detail = false;
    library->truncated = false;
    library->failed = false;

    DIR *directory = opendir(library->path);
    if (!directory) {
        library->failed = true;
        return;
    }
    struct dirent *entry;
    while ((entry = readdir(directory))) {
        if (entry->d_name[0] == '.') continue;
        char path[PATH_MAX];
        if (snprintf(path, sizeof(path), "%s/%s", library->path, entry->d_name) >= (int)sizeof(path)) continue;
        struct stat status;
        if (lstat(path, &status) != 0 || (!S_ISDIR(status.st_mode) && !S_ISREG(status.st_mode))) continue;
        if (!S_ISDIR(status.st_mode) && !library_matches(entry->d_name, library->filter)) continue;
        if (library->count >= LIBRARY_LIMIT) {
            library->truncated = true;
            break;
        }
        LibraryEntry *item = &library->entries[library->count++];
        snprintf(item->name, sizeof(item->name), "%.255s", entry->d_name);
        item->directory = S_ISDIR(status.st_mode);
        item->size = status.st_size >= 0 ? (unsigned long long)status.st_size : 0;
    }
    closedir(directory);
    qsort(library->entries, (size_t)library->count, sizeof(library->entries[0]), library_compare);
}

static bool library_refresh(Library *library, int rows) {
    if (library_generation() == library->generation) return false;
    char selected[256] = "";
    if (library->count > 0)
        snprintf(selected, sizeof(selected), "%s", library->entries[library->selected].name);
    bool detail = library->detail;
    library_scan(library);
    for (int i = 0; i < library->count; ++i) {
        if (strcmp(selected, library->entries[i].name) != 0) continue;
        library->selected = i;
        library->scroll = i >= rows ? i - rows + 1 : 0;
        library->detail = detail;
        break;
    }
    return true;
}

static void library_root(char *path, size_t size) {
    const char *root = getenv("FOS_MEDIA_DIR");
    if (root && *root) {
        snprintf(path, size, "%s", root);
        return;
    }
    const char *home = getenv("HOME");
    if (!home || !*home) home = "/root";
    snprintf(path, size, "%s/fos-media", home);
    mkdir(path, 0755);
}

static void library_open(Library *library, LibraryFilter filter) {
    memset(library, 0, sizeof(*library));
    library_root(library->root, sizeof(library->root));
    char *end = library->root + strlen(library->root);
    while (end > library->root + 1 && end[-1] == '/') *--end = '\0';
    snprintf(library->path, sizeof(library->path), "%s", library->root);
    library->filter = filter;
    library_scan(library);
}

static void library_move(Library *library, int direction, int rows) {
    int next = library->selected + direction;
    if (next < 0 || next >= library->count) return;
    library->selected = next;
    if (next < library->scroll) library->scroll = next;
    if (next >= library->scroll + rows) library->scroll = next - rows + 1;
}

static bool library_select(Library *library) {
    if (!library->count) return false;
    LibraryEntry *item = &library->entries[library->selected];
    if (!item->directory) {
        library->detail = true;
        return true;
    }
    char child[PATH_MAX];
    if (snprintf(child, sizeof(child), "%s/%s", library->path, item->name) >= (int)sizeof(child)) return false;
    snprintf(library->path, sizeof(library->path), "%s", child);
    library_scan(library);
    return true;
}

static bool library_back(Library *library) {
    if (library->detail) {
        library->detail = false;
        return true;
    }
    if (strcmp(library->path, library->root) == 0) return false;
    char *slash = strrchr(library->path, '/');
    if (!slash || slash < library->path + strlen(library->root)) return false;
    *slash = '\0';
    library_scan(library);
    return true;
}

#endif
