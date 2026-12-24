#ifndef FOS_MUSIC_LISTS_H
#define FOS_MUSIC_LISTS_H

/*
 * The songs that a viewer likes and the lists they made. Every profile has its own, in one file: a line "+ID<tab>NAME"
 * for each list, and below it the paths of its songs. What lies on a drive that is not plugged in stays in the file.
 */

#define MUSIC_LISTS 36
#define MUSIC_LIST_ROOM 2000

typedef struct {
    int id;          /* 0 for the songs that are liked, which always come first. */
    char name[128];
    char **paths;
    int count, room;
    int *tracks;     /* Those that are here, in the same order. */
    int shown;
    double seconds;
} MusicList;

typedef struct {
    MusicList list[MUSIC_LISTS];
    int count;
    bool loaded, locked; /* A file that could not be read is not written over. */
    bool *liked;         /* For each track. */
} MusicLists;

/* A drive may get another name the next time, so that is left out. */
static const char *music_list_place(const char *path) {
    const char *drive = strstr(path, "/USB/"), *rest = drive ? strchr(drive + 5, '/') : NULL;
    return rest ? rest : path;
}

static bool music_list_same(const char *left, const char *right) {
    return strcmp(music_list_place(left), music_list_place(right)) == 0;
}

static void music_list_clear(MusicList *list) {
    for (int i = 0; i < list->count; ++i) free(list->paths[i]);
    free(list->paths);
    free(list->tracks);
    memset(list, 0, sizeof(*list));
}

static void music_lists_clear(MusicLists *lists) {
    for (int i = 0; i < lists->count; ++i) music_list_clear(&lists->list[i]);
    free(lists->liked);
    memset(lists, 0, sizeof(*lists));
}

static MusicList *music_list_find(MusicLists *lists, int id) {
    for (int i = 0; i < lists->count; ++i) if (lists->list[i].id == id) return &lists->list[i];
    return NULL;
}

static int music_list_at(const MusicList *list, const char *path) {
    for (int i = 0; i < list->count; ++i) if (music_list_same(list->paths[i], path)) return i;
    return -1;
}

static bool music_list_insert(MusicList *list, const char *path, int at) {
    if (list->count >= MUSIC_LIST_ROOM) return false;
    if (list->count == list->room) {
        int room = list->room ? list->room * 2 : 32;
        char **grown = realloc(list->paths, sizeof(*grown) * (size_t)room);
        if (!grown) return false;
        list->paths = grown;
        list->room = room;
    }
    char *copy = strdup(path);
    if (!copy) return false;
    memmove(list->paths + at + 1, list->paths + at, sizeof(*list->paths) * (size_t)(list->count - at));
    list->paths[at] = copy;
    ++list->count;
    return true;
}

static void music_list_take_out(MusicList *list, int at) {
    free(list->paths[at]);
    memmove(list->paths + at, list->paths + at + 1, sizeof(*list->paths) * (size_t)(--list->count - at));
}

/* A new list. Returns NULL when there is no room. */
static MusicList *music_list_new(MusicLists *lists, const char *name) {
    if (lists->count >= MUSIC_LISTS) return NULL;
    int id = 0;
    for (int i = 0; i < lists->count; ++i) id = SDL_max(id, lists->list[i].id + 1);
    MusicList *list = &lists->list[lists->count++];
    *list = (MusicList){.id = id};
    SDL_utf8strlcpy(list->name, name, sizeof(list->name));
    return list;
}

static void music_list_remove(MusicLists *lists, int id) {
    MusicList *list = music_list_find(lists, id);
    if (!list || !id) return;
    music_list_clear(list);
    int at = (int)(list - lists->list);
    memmove(list, list + 1, sizeof(*list) * (size_t)(--lists->count - at));
    memset(&lists->list[lists->count], 0, sizeof(*list));
}

static void music_lists_parse(MusicLists *lists, char *text) {
    MusicList *list = NULL;
    char *next = text;
    if (!lists->count) music_list_new(lists, "");
    for (char *line; (line = strsep(&next, "\n"));) {
        if (line[0] == '+') {
            char *name = NULL;
            long id = strtol(line + 1, &name, 10);
            list = NULL;
            if (*name != '\t' || id < 0 || id > INT_MAX / 2) continue;
            list = music_list_find(lists, (int)id);
            if (!list && (list = music_list_new(lists, name + 1))) list->id = (int)id;
        } else if (line[0] == '/' && list) music_list_insert(list, line, list->count);
    }
}

static char *music_lists_text(const MusicLists *lists) {
    size_t size = 1, used = 0;
    for (int i = 0; i < lists->count; ++i) {
        size += strlen(lists->list[i].name) + 16;
        for (int j = 0; j < lists->list[i].count; ++j) size += strlen(lists->list[i].paths[j]) + 1;
    }
    char *text = malloc(size);
    if (!text) return NULL;
    text[0] = '\0';
    for (int i = 0; i < lists->count; ++i) {
        const MusicList *list = &lists->list[i];
        used += (size_t)snprintf(text + used, size - used, "+%d\t%s\n", list->id, list->name);
        for (int j = 0; j < list->count; ++j) used += (size_t)snprintf(text + used, size - used, "%s\n", list->paths[j]);
    }
    return text;
}

static const MusicData *music_list_data; /* Only for the interface, the thread sorts at the same time. */

static int music_list_compare(const void *left, const void *right) {
    return strcmp(music_list_place(music_list_data->tracks[*(const int *)left].path), music_list_place(music_list_data->tracks[*(const int *)right].path));
}

/* Find the songs of the lists among the music that is here. */
static void music_lists_match(MusicLists *lists, const MusicData *data) {
    int count = data ? data->track_count : 0, *order = malloc(sizeof(int) * (size_t)(count + 1));
    free(lists->liked);
    lists->liked = calloc((size_t)count + 1, sizeof(bool));
    for (int i = 0; order && i < count; ++i) order[i] = i;
    music_list_data = data;
    if (order && count) qsort(order, (size_t)count, sizeof(int), music_list_compare);
    for (int i = 0; i < lists->count; ++i) {
        MusicList *list = &lists->list[i];
        free(list->tracks);
        list->tracks = malloc(sizeof(int) * (size_t)(list->count + 1));
        list->shown = 0;
        list->seconds = 0;
        for (int j = 0; order && list->tracks && j < list->count; ++j) {
            const char *wanted = music_list_place(list->paths[j]);
            int low = 0, high = count;
            while (low < high) {
                int middle = (low + high) / 2;
                if (strcmp(music_list_place(data->tracks[order[middle]].path), wanted) < 0) low = middle + 1;
                else high = middle;
            }
            if (low == count || strcmp(music_list_place(data->tracks[order[low]].path), wanted) != 0) continue;
            /* Two drives can hold the same file. */
            int found = order[low];
            for (int k = low; k < count && strcmp(music_list_place(data->tracks[order[k]].path), wanted) == 0; ++k)
                if (strcmp(data->tracks[order[k]].path, list->paths[j]) == 0) found = order[k];
            list->tracks[list->shown++] = found;
            list->seconds += data->tracks[found].seconds;
        }
    }
    for (int i = 0; lists->liked && lists->count && i < lists->list[0].shown; ++i) lists->liked[lists->list[0].tracks[i]] = true;
    free(order);
}

#endif
