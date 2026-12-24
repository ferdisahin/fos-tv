#ifndef FOS_DISC_H
#define FOS_DISC_H

/*
 * Discs: finding out what lies in a drive, playing it, and copying it. An app with the ability "disc" reads the disc.
 * It runs without rights and only gets the opened disc and the opened file to write. This part looks at the drives,
 * starts the app, and gives it the files. A copy is made by a process of its own, so it goes on whatever the
 * interface does, and it can be ended at any moment without leaving anything behind.
 *
 * Nothing here or in the app removes a protection. A protected disc is named as such and left alone.
 */

#include <linux/cdrom.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include "app_run.h"
#include "apps.h"
#include "shares.h"

#define DISC_TITLES 100
#define DISC_LANGUAGES 12
#define DISC_ANSWER (512 << 10)
#define DISC_FAT 0x4d44
#define DISC_FAT_LIMIT 4095 /* Megabytes in one file on FAT32. */

typedef enum { DISC_NOTHING, DISC_DVD, DISC_BLURAY, DISC_MUSIC, DISC_FILES } DiscKind;

typedef struct {
    int number;
    char name[96];
    int seconds, megabytes, chapters, width, height;
    char sounds[DISC_LANGUAGES][4], subtitles[DISC_LANGUAGES][4];
    int sound_count, subtitle_count;
    bool chosen;
} DiscTitle;

typedef struct {
    DiscKind kind;
    char label[96];
    char protection[16]; /* Empty when the disc is free. */
    char mark[20];       /* The same for the same disc. */
    bool damaged, series;
    int main, megabytes, count;
    DiscTitle titles[DISC_TITLES];
} DiscFacts;

typedef enum { DRIVE_MISSING, DRIVE_EMPTY, DRIVE_READING, DRIVE_READY, DRIVE_FAILED } DriveState;

/* The thread that looks at the drives. */
typedef struct {
    SDL_mutex *mutex;
    SDL_cond *condition;
    SDL_Thread *thread;
    SDL_atomic_t stopping, version;
    char app[APP_ID];        /* Empty without the app. */
    DriveState state;
    char source[PATH_MAX];   /* The drive. */
    DiscFacts facts;
    int discs;               /* Counts the discs that were put in. */
    bool busy;               /* A copy reads the disc. */
    /* An image that the viewer has chosen */
    char wanted[PATH_MAX];
    int asked, answered;
    DiscFacts image;
} DiscWatch;

/* Running the app */

/* The child process: like app_main, but it keeps the disc (3) and the file (4), and it may work for hours. */
static int disc_main(int count, char **arguments) {
    char root[PATH_MAX - 64], data[PATH_MAX], program[PATH_MAX], home[PATH_MAX + 8], library[PATH_MAX];
    const char *id = arguments[0];
    if (count > 8 || !app_id_valid(id) || !apps_root(root, sizeof(root)) || !app_data(id, data, sizeof(data)) ||
        snprintf(program, sizeof(program), "%s/%s/app", root, id) >= (int)sizeof(program) || chdir(data) != 0) return 3;
    for (int fd = 5; fd < 1024; ++fd) close(fd);
    setrlimit(RLIMIT_CORE, &(struct rlimit){0, 0});
    setrlimit(RLIMIT_NOFILE, &(struct rlimit){64, 64});
    setrlimit(RLIMIT_DATA, &(struct rlimit){512 << 20, 512 << 20});
    if (geteuid() == 0) {
        uid_t user = app_user(id);
        if (setgroups(0, NULL) != 0 || setresgid(user, user, user) != 0 || setresuid(user, user, user) != 0) return 3;
    }
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return 3;
    umask(077);
    snprintf(home, sizeof(home), "HOME=%s", data);
    const char *value = getenv("LD_LIBRARY_PATH");
    snprintf(library, sizeof(library), "LD_LIBRARY_PATH=%.4000s", value ? value : "");
    char *environment[16] = {home, "PATH=/bin:/usr/bin", "LANG=C.UTF-8", library}, *list[10] = {"app"};
    int used = 4;
    for (char **entry = environ; *entry && used < 15; ++entry) if (strncmp(*entry, "FOS_TEST_", 9) == 0) environment[used++] = *entry;
    for (int i = 1; i < count; ++i) list[i] = arguments[i];
    execve(program, list, environment);
    return 4;
}

/* Start the app with the disc and a file. `output` gets what it prints. */
static bool disc_spawn(const char *app, const char *const *order, int source, int target, int output, pid_t *child) {
    char *arguments[12] = {"fos-shell", "--disc", (char *)app};
    int count = 3, high[3] = {fcntl(source, F_DUPFD_CLOEXEC, 20), fcntl(target, F_DUPFD_CLOEXEC, 20), fcntl(output, F_DUPFD_CLOEXEC, 20)};
    for (int i = 0; order[i] && count < 11; ++i) arguments[count++] = (char *)order[i];
    posix_spawn_file_actions_t files;
    bool ok = high[0] >= 0 && high[1] >= 0 && high[2] >= 0 && posix_spawn_file_actions_init(&files) == 0;
    if (ok) {
        posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
        posix_spawn_file_actions_adddup2(&files, high[2], STDOUT_FILENO);
        if (!getenv("FOS_APP_DEBUG")) posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_adddup2(&files, high[0], 3);
        posix_spawn_file_actions_adddup2(&files, high[1], 4);
        /* The signals of this process are not those of the app. */
        posix_spawnattr_t how;
        sigset_t none;
        sigemptyset(&none);
        posix_spawnattr_init(&how);
        posix_spawnattr_setsigmask(&how, &none);
        posix_spawnattr_setflags(&how, POSIX_SPAWN_SETSIGMASK);
        ok = posix_spawn(child, "/proc/self/exe", &files, &how, arguments, environ) == 0;
        posix_spawnattr_destroy(&how);
        posix_spawn_file_actions_destroy(&files);
    }
    for (int i = 0; i < 3; ++i) if (high[i] >= 0) close(high[i]);
    return ok;
}

static int disc_open(const char *source) {
    return open(source, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
}

/* What is on a disc */

static int disc_languages(const char *list, char languages[][4]) {
    int count = 0;
    for (const char *entry = json_first(list); entry && count < DISC_LANGUAGES; entry = json_next(entry)) {
        char value[16] = "";
        json_text(entry, value, sizeof(value));
        SDL_strlcpy(languages[count++], value, 4);
    }
    return count;
}

static bool disc_read(const char *data, DiscFacts *facts) {
    static const char *const kinds[] = {"none", "dvd", "bluray", "audio", "data"};
    char value[128];
    memset(facts, 0, sizeof(*facts));
    if (!data || !json_skip(data) || !json_text(json_member(data, "kind"), value, sizeof(value))) return false;
    for (int i = 0; i < 5; ++i) if (strcmp(value, kinds[i]) == 0) facts->kind = (DiscKind)i;
    json_text(json_member(data, "label"), facts->label, sizeof(facts->label));
    json_text(json_member(data, "protected"), facts->protection, sizeof(facts->protection));
    json_text(json_member(data, "mark"), facts->mark, sizeof(facts->mark));
    text_plain(facts->label);
    text_trim(facts->label);
    facts->damaged = json_true(json_member(data, "damaged"));
    facts->series = json_true(json_member(data, "series"));
    facts->megabytes = json_number(json_member(data, "megabytes"));
    facts->main = json_number(json_member(data, "main"));
    for (const char *entry = json_first(json_member(data, "titles")); entry && facts->count < DISC_TITLES; entry = json_next(entry)) {
        DiscTitle *title = &facts->titles[facts->count++];
        title->number = json_number(json_member(entry, "number"));
        json_text(json_member(entry, "name"), title->name, sizeof(title->name));
        text_plain(title->name);
        text_trim(title->name);
        title->seconds = json_number(json_member(entry, "seconds"));
        title->megabytes = json_number(json_member(entry, "megabytes"));
        title->chapters = json_number(json_member(entry, "chapters"));
        title->width = json_number(json_member(entry, "width"));
        title->height = json_number(json_member(entry, "height"));
        title->chosen = json_true(json_member(entry, "chosen"));
        title->sound_count = disc_languages(json_member(entry, "sounds"), title->sounds);
        title->subtitle_count = disc_languages(json_member(entry, "subtitles"), title->subtitles);
    }
    if (facts->main < 0 || facts->main >= facts->count) facts->main = 0;
    return true;
}

/* Ask the app about a disc. Slow discs take a while, so it may be ended from outside. */
static bool disc_probe(DiscWatch *watch, const char *app, const char *source, DiscFacts *facts) {
    const char *order[] = {"probe", source, NULL};
    int disc = disc_open(source), none = open("/dev/null", O_RDWR | O_CLOEXEC), out[2] = {-1, -1};
    pid_t child = 0;
    char *data = malloc(DISC_ANSWER + 1);
    size_t used = 0;
    bool started = disc >= 0 && none >= 0 && data && pipe2(out, O_CLOEXEC) == 0 && disc_spawn(app, order, disc, none, out[1], &child), whole = false;
    if (out[1] >= 0) close(out[1]);
    Uint64 deadline = SDL_GetTicks64() + 180000;
    while (started && used < DISC_ANSWER && SDL_GetTicks64() < deadline && !SDL_AtomicGet(&watch->stopping)) {
        struct pollfd wait = {.fd = out[0], .events = POLLIN};
        if (poll(&wait, 1, 200) <= 0) continue;
        ssize_t count = read(out[0], data + used, DISC_ANSWER - used);
        if (count < 0 && errno == EINTR) continue;
        whole = count == 0;
        if (count <= 0) break;
        used += (size_t)count;
    }
    if (started) {
        if (!whole) kill(child, SIGKILL);
        while (waitpid(child, NULL, 0) < 0 && errno == EINTR);
    }
    if (data) data[used] = '\0';
    bool ok = whole && disc_read(data, facts);
    if (!ok) memset(facts, 0, sizeof(*facts));
    free(data);
    if (out[0] >= 0) close(out[0]);
    if (none >= 0) close(none);
    if (disc >= 0) close(disc);
    fprintf(stderr, "FOS_DISC kind=%d titles=%d protected=%s\n", facts->kind, facts->count, facts->protection[0] ? facts->protection : "no");
    return ok;
}

/* The drive */

static DriveState drive_look(char *source, size_t size) {
    const char *test = getenv("FOS_DISC_SOURCE");
    if (test && *test) {
        /* A file in place of a drive. */
        SDL_strlcpy(source, test, size);
        return access(test, R_OK) == 0 ? DRIVE_READY : DRIVE_EMPTY;
    }
    DriveState best = DRIVE_MISSING;
    for (int i = 0; i < 4; ++i) {
        char path[16];
        snprintf(path, sizeof(path), "/dev/sr%d", i);
        int drive = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (drive < 0) continue;
        int status = ioctl(drive, CDROM_DRIVE_STATUS, CDSL_CURRENT);
        close(drive);
        DriveState state = status == CDS_DISC_OK ? DRIVE_READY : status == CDS_DRIVE_NOT_READY ? DRIVE_READING : DRIVE_EMPTY;
        if (state == DRIVE_READING && best == DRIVE_READY) continue;
        if (best != DRIVE_MISSING && state == DRIVE_EMPTY) continue;
        best = state;
        SDL_strlcpy(source, path, size);
        if (state == DRIVE_READY) break;
    }
    return best;
}

/* A number that the kernel changes with every disc. */
static unsigned long drive_sequence(const char *source) {
    char path[64];
    const char *name = strrchr(source, '/');
    struct stat status;
    if (strncmp(source, "/dev/", 5) != 0) return stat(source, &status) == 0 ? (unsigned long)status.st_mtime * 31 + (unsigned long)status.st_ino : 0;
    snprintf(path, sizeof(path), "/sys/class/block/%.16s/diskseq", name + 1);
    return library_counter(path);
}

/* fos-usb-media shows the files of a disc that is not a film. */
static void drive_files(const char *source, bool show) {
    char path[PATH_MAX];
    const char *state = getenv("FOS_USB_STATE"), *name = strrchr(source, '/');
    if (strncmp(source, "/dev/", 5) != 0 || snprintf(path, sizeof(path), "%s/disc/%s", state && *state ? state : "/run/fos/usb", name + 1) >= (int)sizeof(path)) return;
    if (!show) unlink(path);
    else {
        int file = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
        if (file >= 0) close(file);
    }
}

static bool drive_eject(const char *source) {
    if (strncmp(source, "/dev/", 5) != 0) return false;
    drive_files(source, false);
    for (int i = 0; i < 20; ++i) {
        int drive = open(source, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (drive < 0) return false;
        ioctl(drive, CDROM_LOCKDOOR, 0);
        bool ok = ioctl(drive, CDROMEJECT, 0) == 0;
        close(drive);
        if (ok) return true;
        SDL_Delay(200); /* The files of the disc may still be there. */
    }
    return false;
}

static int disc_eject_run(void *context) {
    char *source = context;
    if (!drive_eject(source)) fprintf(stderr, "FOS_DISC_EJECT_FAILED\n");
    free(source);
    return 0;
}

static int disc_thread(void *context) {
    DiscWatch *watch = context;
    static DiscFacts facts;
    char source[PATH_MAX] = "", app[APP_ID];
    unsigned long sequence = 0;
    bool known = false;
    int waited = 0;
    SDL_LockMutex(watch->mutex);
    while (!SDL_AtomicGet(&watch->stopping)) {
        SDL_strlcpy(app, watch->app, sizeof(app));
        if (app[0] && watch->asked != watch->answered) {
            char image[PATH_MAX];
            int number = watch->asked;
            SDL_strlcpy(image, watch->wanted, sizeof(image));
            SDL_UnlockMutex(watch->mutex);
            disc_probe(watch, app, image, &facts);
            SDL_LockMutex(watch->mutex);
            if (number == watch->asked) {
                watch->image = facts;
                watch->answered = number;
                SDL_AtomicAdd(&watch->version, 1);
            }
            continue;
        }
        if (!app[0]) {
            if (watch->state != DRIVE_MISSING) SDL_AtomicAdd(&watch->version, 1);
            watch->state = DRIVE_MISSING;
            known = false;
            SDL_CondWaitTimeout(watch->condition, watch->mutex, 5000);
            continue;
        }
        bool busy = watch->busy;
        SDL_UnlockMutex(watch->mutex);
        char place[PATH_MAX] = "";
        DriveState state = drive_look(place, sizeof(place));
        unsigned long now = state == DRIVE_READY ? drive_sequence(place) : 0;
        /* A drive that is asked while it turns up may be slow to answer. Only an open or empty one has lost its disc. */
        if (known && state == DRIVE_READING) state = DRIVE_READY, now = sequence, SDL_strlcpy(place, source, sizeof(place));
        if (state == DRIVE_READING && ++waited > 30) state = DRIVE_FAILED;
        if (state != DRIVE_READING && state != DRIVE_FAILED) waited = 0;
        bool fresh = state == DRIVE_READY && (!known || now != sequence || strcmp(place, source) != 0) && !(busy && known && strcmp(place, source) == 0 && now == sequence);
        if (known && (state != DRIVE_READY || fresh)) drive_files(source, false);
        SDL_strlcpy(source, place, sizeof(source));
        if (fresh) {
            struct stat status;
            /* Tracks of music are read through the drive itself, so the app has to be able to open it. */
            if (geteuid() == 0 && stat(source, &status) == 0 && S_ISBLK(status.st_mode) && chown(source, app_user(app), 0) == 0) chmod(source, 0400);
            SDL_LockMutex(watch->mutex);
            watch->state = DRIVE_READING;
            SDL_strlcpy(watch->source, source, sizeof(watch->source));
            SDL_UnlockMutex(watch->mutex);
            SDL_AtomicAdd(&watch->version, 1);
            bool ok = disc_probe(watch, app, source, &facts);
            sequence = drive_sequence(source);
            known = true;
            if (ok && facts.kind == DISC_FILES) drive_files(source, true);
            SDL_LockMutex(watch->mutex);
            watch->facts = facts;
            watch->state = ok && facts.kind != DISC_NOTHING ? DRIVE_READY : DRIVE_FAILED;
            ++watch->discs;
            SDL_AtomicAdd(&watch->version, 1);
        } else {
            if (state != DRIVE_READY) known = false;
            SDL_LockMutex(watch->mutex);
            if (!known && watch->state != state) {
                watch->state = state;
                SDL_strlcpy(watch->source, source, sizeof(watch->source));
                memset(&watch->facts, 0, sizeof(watch->facts));
                SDL_AtomicAdd(&watch->version, 1);
            }
        }
        if (!SDL_AtomicGet(&watch->stopping) && watch->asked == watch->answered) SDL_CondWaitTimeout(watch->condition, watch->mutex, 1500);
    }
    SDL_UnlockMutex(watch->mutex);
    return 0;
}

static bool disc_watch_start(DiscWatch *watch) {
    watch->mutex = SDL_CreateMutex();
    watch->condition = SDL_CreateCond();
    if (watch->mutex && watch->condition) watch->thread = SDL_CreateThread(disc_thread, "fos-disc", watch);
    return watch->thread != NULL;
}

static void disc_watch_stop(DiscWatch *watch) {
    if (watch->thread) {
        SDL_LockMutex(watch->mutex);
        SDL_AtomicSet(&watch->stopping, 1);
        SDL_CondBroadcast(watch->condition);
        SDL_UnlockMutex(watch->mutex);
        SDL_WaitThread(watch->thread, NULL);
    }
    if (watch->condition) SDL_DestroyCond(watch->condition);
    if (watch->mutex) SDL_DestroyMutex(watch->mutex);
    memset(watch, 0, sizeof(*watch));
}

static void disc_watch_use(DiscWatch *watch, const char *app) {
    if (!watch->thread) return;
    SDL_LockMutex(watch->mutex);
    if (strcmp(watch->app, app) != 0) {
        SDL_strlcpy(watch->app, app, sizeof(watch->app));
        SDL_CondBroadcast(watch->condition);
    }
    SDL_UnlockMutex(watch->mutex);
}

static int disc_watch_image(DiscWatch *watch, const char *path) {
    SDL_LockMutex(watch->mutex);
    SDL_strlcpy(watch->wanted, path, sizeof(watch->wanted));
    int number = ++watch->asked;
    SDL_CondBroadcast(watch->condition);
    SDL_UnlockMutex(watch->mutex);
    return number;
}

/* Playing */

static char disc_feed_app[APP_ID];

static bool disc_feed(const char *path, double from, PlayerFeed *feed) {
    int number = 0, used = 0, out[2] = {-1, -1}, notes[2] = {-1, -1};
    long long length;
    memset(feed, 0, sizeof(*feed));
    if (sscanf(path, PLAYER_DISC "%*[a-z]:%d:%lld:%n", &number, &length, &used) != 2 || !used) return false;
    char title[16], start[24];
    snprintf(title, sizeof(title), "%d", number);
    snprintf(start, sizeof(start), "%lld", from > 0 ? (long long)(from * 1000) : 0);
    const char *order[] = {"play", title, start, path + used, NULL};
    int disc = disc_open(path + used);
    bool ok = disc >= 0 && pipe2(out, O_CLOEXEC) == 0 && pipe2(notes, O_CLOEXEC | O_NONBLOCK) == 0;
    if (ok) fcntl(out[1], F_SETPIPE_SZ, 1 << 20); /* Room for a drive that hesitates. */
    ok = ok && disc_spawn(disc_feed_app, order, disc, notes[1], out[1], &feed->child);
    if (disc >= 0) close(disc);
    if (out[1] >= 0) close(out[1]);
    if (notes[1] >= 0) close(notes[1]);
    if (ok) {
        feed->stream = out[0];
        feed->notes = notes[0];
        return true;
    }
    if (out[0] >= 0) close(out[0]);
    if (notes[0] >= 0) close(notes[0]);
    memset(feed, 0, sizeof(*feed));
    return false;
}

/* Copying */

typedef enum { PLACE_HERE, PLACE_USB, PLACE_SHARE } DiscPlace;

/*
 * The order of a copy, one value on each line: app, disc, place, its name, then for every file the number of the title
 * (0 for the whole disc), its size in megabytes, the folder, the name of the file, its ending, and the name inside.
 */
typedef struct {
    char app[APP_ID], source[PATH_MAX], name[64];
    DiscPlace place;
    struct {
        int number, megabytes;
        char folder[220], file[200], ending[8], title[160];
    } items[DISC_TITLES];
    int count;
} DiscOrder;

static volatile sig_atomic_t disc_job_end;

static void disc_job_signal(int number) {
    (void)number;
    disc_job_end = 1;
}

/* Names that every file system takes. */
static void disc_name_clean(char *name) {
    text_plain(name);
    for (char *c = name; *c; ++c) if ((unsigned char)*c < 32 || strchr("/\\:*?\"<>|", *c)) *c = ' ';
    char *to = name;
    for (const char *c = name; *c; ++c) if (*c != ' ' || (to > name && to[-1] != ' ')) *to++ = *c;
    *to = '\0';
    while (to > name && (to[-1] == ' ' || to[-1] == '.')) *--to = '\0';
    size_t dots = strspn(name, ". ");
    memmove(name, name + dots, strlen(name + dots) + 1);
}

static bool disc_line(FILE *file, char *value, size_t size) {
    char line[PATH_MAX + 2];
    if (!fgets(line, sizeof(line), file) || !strchr(line, '\n')) return false;
    line[strcspn(line, "\n")] = '\0';
    return SDL_strlcpy(value, line, size) < size;
}

static bool disc_order_read(FILE *file, DiscOrder *order) {
    char value[32];
    memset(order, 0, sizeof(*order));
    if (!disc_line(file, order->app, sizeof(order->app)) || !disc_line(file, order->source, sizeof(order->source)) || !disc_line(file, value, sizeof(value))) return false;
    order->place = (DiscPlace)atoi(value);
    if (!disc_line(file, order->name, sizeof(order->name)) || strchr(order->name, '/')) return false;
    while (order->count < DISC_TITLES && disc_line(file, value, sizeof(value))) {
        int i = order->count;
        order->items[i].number = atoi(value);
        if (!disc_line(file, value, sizeof(value))) return false;
        order->items[i].megabytes = atoi(value);
        if (!disc_line(file, order->items[i].folder, sizeof(order->items[i].folder)) || !disc_line(file, order->items[i].file, sizeof(order->items[i].file)) ||
            !disc_line(file, order->items[i].ending, sizeof(order->items[i].ending)) || !disc_line(file, order->items[i].title, sizeof(order->items[i].title)) ||
            strstr(order->items[i].folder, "..") || order->items[i].folder[0] == '/' || strchr(order->items[i].file, '/') || !order->items[i].file[0]) return false;
        ++order->count;
    }
    return order->count > 0;
}

static bool disc_order_write(int file, const DiscOrder *order) {
    bool ok = dprintf(file, "%s\n%s\n%d\n%s\n", order->app, order->source, order->place, order->name) > 0;
    for (int i = 0; i < order->count && ok; ++i)
        ok = dprintf(file, "%d\n%d\n%s\n%s\n%s\n%s\n", order->items[i].number, order->items[i].megabytes, order->items[i].folder, order->items[i].file, order->items[i].ending, order->items[i].title) > 0;
    return ok && lseek(file, 0, SEEK_SET) == 0;
}

static bool usb_write_path(char *path, size_t size, const char *name) {
    const char *state = getenv("FOS_USB_STATE");
    return snprintf(path, size, "%s/write/%s", state && *state ? state : "/run/fos/usb", name) < (int)size;
}

/* Make the place ready to be written to. Returns NULL or what is wrong. */
static const char *disc_place_open(const DiscOrder *order, char *root, size_t size) {
    char path[PATH_MAX];
    struct statvfs space;
    library_root(root, size);
    if (order->place == PLACE_USB) {
        size_t used = strlen(root);
        snprintf(root + used, size - used, "/USB/%s", order->name);
        if (statvfs(root, &space) != 0) return "place";
        if (space.f_flag & ST_RDONLY) {
            /* Drives are read-only until somebody asks. */
            int file = usb_write_path(path, sizeof(path), order->name) ? open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600) : -1;
            if (file < 0) return "place";
            close(file);
            for (int i = 0; i < 100 && !disc_job_end; ++i) {
                if (statvfs(root, &space) == 0 && !(space.f_flag & ST_RDONLY)) break;
                usleep(200000);
            }
        }
        return statvfs(root, &space) == 0 && !(space.f_flag & ST_RDONLY) ? NULL : "readonly";
    }
    if (order->place == PLACE_SHARE) {
        static Share shares[SHARE_LIMIT];
        const char *run = getenv("FOS_RUNTIME_DIR"), *test = getenv("FOS_TEST_SHARE");
        char address[80] = "";
        int count = shares_load(shares);
        for (int i = 0; i < count; ++i) {
            if (strcmp(shares[i].name, order->name) != 0) continue;
            if (test) return SDL_strlcpy(root, test, size) < size ? NULL : "place";
            snprintf(root, size, "%s/disc-share", run && *run ? run : "/run/fos-tv");
            mkdir(root, 0700);
            if (!share_reach(shares[i].host, address, sizeof(address))) return "place";
            /* Only this process sees the folder like this. It goes away with it. */
            if (unshare(CLONE_NEWNS) != 0 || mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) return "place";
            return share_mount(&shares[i], root, address, true) == SHARE_READY ? access(root, W_OK) == 0 ? NULL : "readonly" : "place";
        }
        return "place";
    }
    return statvfs(root, &space) == 0 && !(space.f_flag & ST_RDONLY) ? NULL : "place";
}

static void disc_place_close(const DiscOrder *order, const char *root) {
    char path[PATH_MAX];
    if (order->place == PLACE_USB && usb_write_path(path, sizeof(path), order->name)) unlink(path);
    if (order->place == PLACE_SHARE && !getenv("FOS_TEST_SHARE")) {
        umount2(root, 0);
        rmdir(root);
    }
    if (order->place != PLACE_USB) shares_announce();
}

/* Make the folders of a file. */
static bool disc_folders(const char *root, const char *folder, char *path, size_t size) {
    size_t used = (size_t)snprintf(path, size, "%s", root);
    for (const char *at = folder; *at && used < size;) {
        size_t length = strcspn(at, "/");
        used += (size_t)snprintf(path + used, size - used, "/%.*s", (int)length, at);
        if (used >= size || (mkdir(path, 0755) != 0 && errno != EEXIST)) return false;
        at += length;
        while (*at == '/') ++at;
    }
    return used < size;
}

/* Take away folders that are empty, from the inside. */
static void disc_folders_remove(const char *root, const char *folder) {
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/%s", root, folder) >= (int)sizeof(path)) return;
    while (strlen(path) > strlen(root) + 1) {
        const char *last = strrchr(path, '/');
        /* The large folders of the library stay. */
        if (!last || last == path + strlen(root) || rmdir(path) != 0) return;
        path[last - path] = '\0';
    }
}

static long disc_free(const char *path) {
    struct statvfs space;
    return statvfs(path, &space) == 0 ? (long)((unsigned long long)space.f_bavail * space.f_frsize >> 20) : -1;
}

/* One file. It has a hidden name until it is whole. */
static const char *disc_copy(const DiscOrder *order, int at, const char *root, bool fat) {
    char directory[PATH_MAX], part[PATH_MAX], name[PATH_MAX], number[16], line[256];
    size_t used = 0;
    const char *error = "failed", *title = order->items[at].title, *file_name = order->items[at].file, *ending = order->items[at].ending;
    if (!disc_folders(root, order->items[at].folder, directory, sizeof(directory)) ||
        snprintf(part, sizeof(part), "%s/.%s.part", directory, file_name) >= (int)sizeof(part)) return errno == ENOSPC ? "full" : errno == EACCES || errno == EPERM || errno == EROFS ? "readonly" : "failed";
    unlink(part);
    int source = disc_open(order->source), target = open(part, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0644), out[2] = {-1, -1};
    pid_t child = 0;
    snprintf(number, sizeof(number), "%d", order->items[at].number);
    const char *copy[] = {"copy", number, title, order->source, NULL}, *image[] = {"image", order->source, NULL};
    bool started = source >= 0 && target >= 0 && pipe2(out, O_CLOEXEC) == 0 && disc_spawn(order->app, order->items[at].number ? copy : image, source, target, out[1], &child);
    if (source < 0) error = "damaged";
    if (out[1] >= 0) close(out[1]);
    off_t kept = 0;
    while (started) {
        struct pollfd wait = {.fd = out[0], .events = POLLIN};
        if (disc_job_end) {
            error = "ended";
            break;
        }
        if (poll(&wait, 1, 200) <= 0) continue;
        ssize_t count = read(out[0], line + used, sizeof(line) - 1 - used);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        used += (size_t)count;
        line[used] = '\0';
        for (char *end; (end = strchr(line, '\n'));) {
            *end = '\0';
            if (strcmp(line, "OK") == 0) error = NULL;
            else if (strcmp(line, "E damaged") == 0) error = "damaged";
            else if (strcmp(line, "E protected") == 0) error = "protected";
            else if (strcmp(line, "E full") == 0) error = "full";
            else if (line[0] == 'P') {
                struct stat status;
                off_t size = fstat(target, &status) == 0 ? status.st_size : 0;
                printf("%s %lld\n", line, (long long)size >> 10);
                fflush(stdout);
                /* Do not let the memory fill with what a slow drive has not taken yet. */
                if (size - kept > (64 << 20)) {
                    fdatasync(target);
                    posix_fadvise(target, 0, size, POSIX_FADV_DONTNEED);
                    kept = size;
                }
            }
            used -= (size_t)(end + 1 - line);
            memmove(line, end + 1, used + 1);
        }
        if (used >= sizeof(line) - 1) used = 0;
    }
    if (started) {
        if (disc_job_end) kill(child, SIGKILL);
        int status = 0;
        while (waitpid(child, &status, 0) < 0 && errno == EINTR);
        if (!error && (!WIFEXITED(status) || WEXITSTATUS(status) != 0)) error = "failed";
    }
    if (out[0] >= 0) close(out[0]);
    if (source >= 0) close(source);
    struct stat status;
    if (error && fat && target >= 0 && fstat(target, &status) == 0 && status.st_size >> 20 >= DISC_FAT_LIMIT - 1 && strcmp(error, "full") == 0) error = "large";
    if (target >= 0) {
        if (!error && (fsync(target) != 0 || fstat(target, &status) != 0 || status.st_size < 1)) error = errno == ENOSPC ? "full" : "failed";
        if (close(target) != 0 && !error) error = "failed";
    }
    if (!error && disc_job_end) error = "ended";
    /* Never replace a file that is there. */
    for (int i = 1; !error && i < 100; ++i) {
        int length = i == 1 ? snprintf(name, sizeof(name), "%s/%s%s", directory, file_name, ending) : snprintf(name, sizeof(name), "%s/%s (%d)%s", directory, file_name, i, ending);
        if (length >= (int)sizeof(name)) error = "failed";
        else if (access(name, F_OK) != 0) {
            if (rename(part, name) != 0) error = "failed";
            else {
                int folder = open(directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
                if (folder >= 0) {
                    fsync(folder);
                    close(folder);
                }
                return NULL;
            }
        }
    }
    unlink(part);
    disc_folders_remove(root, order->items[at].folder);
    return error ? error : "failed";
}

/* The process that copies. The order comes on the standard input, and the progress goes to the standard output. */
static int disc_job_main(void) {
    static DiscOrder order;
    char root[PATH_MAX];
    struct sigaction action = {.sa_handler = disc_job_signal};
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    signal(SIGPIPE, SIG_IGN);
    /* If the interface ends, nobody is left to follow. */
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (!disc_order_read(stdin, &order)) return 2;
    const char *error = disc_place_open(&order, root, sizeof(root));
    struct statfs facts;
    bool fat = !error && statfs(root, &facts) == 0 && facts.f_type == DISC_FAT;
    long needed = 64;
    for (int i = 0; i < order.count; ++i) {
        needed += order.items[i].megabytes;
        if (!error && fat && order.items[i].megabytes >= DISC_FAT_LIMIT) error = "large";
    }
    if (!error && disc_free(root) < needed) error = "full";
    int done = 0;
    for (; !error && done < order.count; ++done) {
        printf("F %d\n", done);
        fflush(stdout);
        error = disc_copy(&order, done, root, fat);
        if (error) break;
    }
    if (disc_job_end) error = "ended";
    disc_place_close(&order, root);
    if (error) printf("E %s %d\n", error, done);
    else printf("OK\n");
    fflush(stdout);
    return error ? 1 : 0;
}

/* The copy as the interface sees it. */
typedef struct {
    pid_t child;
    int output;
    char line[128];
    size_t used;
    int file;           /* The one that is written, from 0. */
    double part;        /* Of this file. */
    long long written;  /* Kilobytes of this file. */
    long total, before; /* Megabytes of everything, and of the files that are done. */
    double speed;       /* Megabytes in a second. */
    double left;        /* Seconds, or below 0 when nobody can say. */
    Uint64 started_at, seen_at;
    double seen;
    bool ending;
    char error[16];     /* When it is over. "" for a good end. */
    int done;           /* Files that were finished. */
} DiscJob;

static bool disc_job_start(DiscJob *job, const DiscOrder *order) {
    int in = memfd_create("fos-disc", MFD_CLOEXEC), out[2] = {-1, -1};
    char *arguments[] = {"fos-shell", "--disc-job", NULL};
    posix_spawn_file_actions_t files;
    memset(job, 0, sizeof(*job));
    bool ok = in >= 0 && disc_order_write(in, order) && pipe2(out, O_CLOEXEC) == 0 && posix_spawn_file_actions_init(&files) == 0;
    if (ok) {
        posix_spawn_file_actions_adddup2(&files, in, STDIN_FILENO);
        posix_spawn_file_actions_adddup2(&files, out[1], STDOUT_FILENO);
        ok = posix_spawn(&job->child, "/proc/self/exe", &files, NULL, arguments, environ) == 0;
        posix_spawn_file_actions_destroy(&files);
    }
    if (in >= 0) close(in);
    if (out[1] >= 0) close(out[1]);
    if (!ok) {
        if (out[0] >= 0) close(out[0]);
        job->child = 0;
        return false;
    }
    fcntl(out[0], F_SETFL, O_NONBLOCK);
    job->output = out[0];
    job->left = -1;
    for (int i = 0; i < order->count; ++i) job->total += order->items[i].megabytes;
    job->started_at = job->seen_at = SDL_GetTicks64();
    return true;
}

/* Between 0 and 1, for everything together. */
static double disc_job_share(const DiscJob *job, const DiscOrder *order) {
    double now = job->file < order->count ? order->items[job->file].megabytes * job->part : 0;
    return job->total > 0 ? ((double)job->before + now) / (double)job->total : 0;
}

static void disc_job_line(DiscJob *job, const DiscOrder *order, const char *line) {
    int number;
    if (sscanf(line, "F %d", &number) == 1 && number >= 0 && number < order->count) {
        job->before = 0;
        for (int i = 0; i < number; ++i) job->before += order->items[i].megabytes;
        job->file = job->done = number;
        job->part = 0;
        job->written = 0;
    } else if (line[0] == 'P') {
        sscanf(line, "P %lf %lld", &job->part, &job->written);
        Uint64 now = SDL_GetTicks64();
        double share = disc_job_share(job, order), passed = (double)(now - job->seen_at) / 1000;
        if (passed >= 2) {
            double speed = (share - job->seen) * (double)job->total / passed;
            job->speed = job->speed > 0 ? job->speed * 0.85 + speed * 0.15 : speed;
            job->seen_at = now;
            job->seen = share;
        }
        /* The first seconds say little. */
        job->left = job->speed > 0.01 && now - job->started_at > 8000 ? (1 - share) * (double)job->total / job->speed : -1;
    } else if (strcmp(line, "OK") == 0) {
        job->error[0] = '\0';
        job->done = order->count;
    } else if (line[0] == 'E') sscanf(line, "E %15s %d", job->error, &job->done);
}

/* Returns 1 when something changed, 2 when the copy is over. */
static int disc_job_follow(DiscJob *job, const DiscOrder *order) {
    if (job->child <= 0) return 0;
    int changed = 0;
    for (;;) {
        ssize_t count = read(job->output, job->line + job->used, sizeof(job->line) - 1 - job->used);
        if (count < 0) return changed;
        if (count == 0) break;
        job->used += (size_t)count;
        job->line[job->used] = '\0';
        changed = 1;
        for (char *end; (end = strchr(job->line, '\n'));) {
            *end = '\0';
            if (job->line[0] == 'F' && !job->error[0]) strcpy(job->error, "failed"); /* Until it says how it ended. */
            disc_job_line(job, order, job->line);
            job->used -= (size_t)(end + 1 - job->line);
            memmove(job->line, end + 1, job->used + 1);
        }
        if (job->used >= sizeof(job->line) - 1) job->used = 0;
    }
    int status = 0;
    while (waitpid(job->child, &status, 0) < 0 && errno == EINTR);
    if ((!WIFEXITED(status) || WEXITSTATUS(status) != 0) && !job->error[0]) strcpy(job->error, "failed");
    close(job->output);
    job->child = 0;
    return 2;
}

static void disc_job_cancel(DiscJob *job) {
    if (job->child <= 0) return;
    job->ending = true;
    kill(job->child, SIGTERM);
}

/* At the end of the interface: wait, so that no half of a file stays. */
static void disc_job_stop(DiscJob *job) {
    if (job->child <= 0) return;
    kill(job->child, SIGTERM);
    for (int i = 0; i < 80; ++i) {
        if (waitpid(job->child, NULL, WNOHANG) == job->child) {
            job->child = 0;
            break;
        }
        SDL_Delay(50);
    }
    close(job->output);
}

/* Names */

/* Make "KAYIP_ADA_S02_D1" into "Kayip Ada" and season 2. */
static void disc_label_name(const char *label, char *name, size_t size, int *season) {
    char text[96], *words[24], *save = NULL;
    int count = 0, kept = 0;
    *season = 0;
    SDL_strlcpy(text, label, sizeof(text));
    for (char *c = text; *c; ++c) if (*c == '_' || *c == '.') *c = ' ';
    for (char *word = strtok_r(text, " ", &save); word && count < 24; word = strtok_r(NULL, " ", &save)) words[count++] = word;
    name[0] = '\0';
    bool shouting = true;
    for (const char *c = label; *c; ++c) shouting = shouting && !(*c >= 'a' && *c <= 'z');
    for (int i = 0; i < count; ++i) {
        char *word = words[i], *end;
        int number = 0, used = 0;
        const char *next = i + 1 < count ? words[i + 1] : "";
        bool counted = next[0] && strspn(next, "0123456789") == strlen(next) && strlen(next) < 3;
        if (kept && sscanf(word, "%*[Ss]%2d%n", &number, &used) == 1 && !word[used] && number > 0) *season = number;
        else if (kept && (strcasecmp(word, "season") == 0 || strcasecmp(word, "sezon") == 0 || strcasecmp(word, "staffel") == 0) && counted) *season = atoi(words[++i]);
        else if (kept && (strcasecmp(word, "disc") == 0 || strcasecmp(word, "disk") == 0 || strcasecmp(word, "cd") == 0) && counted) ++i;
        else if (kept && (strncasecmp(word, "disc", 4) == 0 || strncasecmp(word, "disk", 4) == 0) && strtol(word + 4, &end, 10) > 0 && !*end) continue;
        else if (kept && (word[0] == 'D' || word[0] == 'd') && strtol(word + 1, &end, 10) > 0 && !*end) continue;
        else {
            if (shouting) for (char *c = word + 1; *c; ++c) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32);
            size_t length = strlen(name);
            snprintf(name + length, size - length, "%s%s", length ? " " : "", word);
            ++kept;
        }
    }
    disc_name_clean(name);
}

#endif
