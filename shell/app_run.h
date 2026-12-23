#ifndef FOS_APP_RUN_H
#define FOS_APP_RUN_H

/*
 * Runs apps. An app is a program in a folder of its own. It gets one question, answers it in JSON and
 * ends, so a damaged or slow app never holds up the interface. Apps run without rights: under a user
 * of their own, with a folder for their data and only the settings that the viewer made for them.
 */

#include <grp.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include "live.h"

#define APP_ID 32
#define APP_SETTINGS 2400
#define APP_ANSWER (12u << 20)

/* What it takes to ask an app. */
typedef struct {
    char id[APP_ID]; /* Empty for none. */
    char settings[APP_SETTINGS]; /* The members of a JSON object. */
} AppHandle;

static bool app_id_valid(const char *id) {
    size_t length = strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-");
    return length > 1 && length < APP_ID && !id[length] && id[0] != '-';
}

static bool apps_root(char *path, size_t size) {
    const char *root = getenv("FOS_APPS_DIR");
    if (snprintf(path, size, "%s", root && *root ? root : "/var/lib/fos/apps") >= (int)size) return false;
    return mkdir(path, 0755) == 0 || errno == EEXIST;
}

/* Users 20000 to 29999 belong to apps. */
static uid_t app_user(const char *id) {
    uint32_t hash = 2166136261u;
    for (; *id; ++id) hash = (hash ^ (unsigned char)*id) * 16777619u;
    return 20000 + hash % 10000;
}

/* The folder where the app keeps its data. */
static bool app_data(const char *id, char *path, size_t size) {
    char root[PATH_MAX - 64];
    if (!apps_root(root, sizeof(root)) || snprintf(path, size, "%s/.data", root) >= (int)size) return false;
    if (mkdir(path, 0711) != 0 && errno != EEXIST) return false;
    if (snprintf(path, size, "%s/.data/%s", root, id) >= (int)size) return false;
    if (mkdir(path, 0700) != 0) return errno == EEXIST;
    return geteuid() != 0 || chown(path, app_user(id), app_user(id)) == 0;
}

/* The child process: give up all rights, then become the app. */
static int app_main(const char *id, const char *question) {
    char root[PATH_MAX - 64], data[PATH_MAX], program[PATH_MAX];
    if (!app_id_valid(id) || !apps_root(root, sizeof(root)) || !app_data(id, data, sizeof(data)) ||
        snprintf(program, sizeof(program), "%s/%s/app", root, id) >= (int)sizeof(program) || chdir(data) != 0) return 3;
    for (int fd = 3; fd < 1024; ++fd) close(fd);
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    setrlimit(RLIMIT_CORE, &(struct rlimit){0, 0});
    setrlimit(RLIMIT_NOFILE, &(struct rlimit){64, 64});
    setrlimit(RLIMIT_FSIZE, &(struct rlimit){16 << 20, 16 << 20});
    setrlimit(RLIMIT_DATA, &(struct rlimit){256 << 20, 256 << 20});
    setrlimit(RLIMIT_CPU, &(struct rlimit){20, 20});
    if (geteuid() == 0) {
        uid_t user = app_user(id);
        if (setgroups(0, NULL) != 0 || setresgid(user, user, user) != 0 || setresuid(user, user, user) != 0) return 3;
        prctl(PR_SET_PDEATHSIG, SIGKILL); /* A change of the user clears it. */
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return 3;
    umask(077);
    char home[PATH_MAX + 8], library[PATH_MAX] = "LD_LIBRARY_PATH=", modules[PATH_MAX] = "GIO_EXTRA_MODULES=";
    snprintf(home, sizeof(home), "HOME=%s", data);
    const char *value = getenv("LD_LIBRARY_PATH");
    snprintf(library, sizeof(library), "LD_LIBRARY_PATH=%s", value ? value : "");
    value = getenv("GIO_EXTRA_MODULES");
    snprintf(modules, sizeof(modules), "GIO_EXTRA_MODULES=%s", value ? value : "");
    /* Nothing else of the surroundings, except addresses of servers for tests. */
    char *environment[24] = {home, "PATH=/bin:/usr/bin", "LANG=C.UTF-8", library, modules};
    int count = 5;
    for (char **entry = environ; *entry && count < 23; ++entry) if (strncmp(*entry, "FOS_TEST_", 9) == 0) environment[count++] = *entry;
    char *arguments[] = {"app", (char *)question, NULL};
    execve(program, arguments, environment);
    return 4;
}

/*
 * Ask an app. `fields` are more members of the question, or "". Ends early when the counter changes.
 * The status is 200 with a JSON object as data, or 0.
 */
static Download app_run(const AppHandle *app, const char *question, const char *fields, int seconds, SDL_atomic_t *counter, int expected) {
    extern char **environ;
    Download result = {0};
    int out[2] = {-1, -1}, status = 0;
    pid_t child;
    if (!app->id[0]) return result;
    int in = memfd_create("fos-app", MFD_CLOEXEC);
    if (in < 0) return result;
    bool ready = dprintf(in, "{\"language\":\"%s\",\"version\":\"" FOS_VERSION "\",\"settings\":{%s}%s%s}", language_code_now(), app->settings, fields[0] ? "," : "", fields) > 0 &&
                 lseek(in, 0, SEEK_SET) == 0 && pipe2(out, O_CLOEXEC) == 0;
    posix_spawn_file_actions_t files;
    if (!ready || posix_spawn_file_actions_init(&files) != 0) {
        close(in);
        if (out[0] >= 0) close(out[0]), close(out[1]);
        return result;
    }
    posix_spawn_file_actions_adddup2(&files, in, STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&files, out[1], STDOUT_FILENO);
    if (!getenv("FOS_APP_DEBUG")) posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    char *arguments[] = {"fos-shell", "--app", (char *)app->id, (char *)question, NULL};
    bool started = posix_spawn(&child, "/proc/self/exe", &files, NULL, arguments, environ) == 0;
    posix_spawn_file_actions_destroy(&files);
    close(in);
    close(out[1]);
    size_t capacity = 16384, used = 0;
    char *data = malloc(capacity);
    bool whole = false;
    Uint64 deadline = SDL_GetTicks64() + (Uint64)seconds * 1000;
    while (started && data && used < APP_ANSWER && SDL_GetTicks64() < deadline && SDL_AtomicGet(counter) == expected) {
        struct pollfd wait = {.fd = out[0], .events = POLLIN};
        if (poll(&wait, 1, 100) <= 0) continue;
        if (used + 8193 > capacity) {
            char *grown = realloc(data, capacity *= 2);
            if (!grown) break;
            data = grown;
        }
        ssize_t count = read(out[0], data + used, 8192);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            whole = count == 0;
            break;
        }
        used += (size_t)count;
    }
    close(out[0]);
    if (started) {
        /* Its output has ended, so it is about to end as well. */
        for (int i = 0; whole && i < 100; ++i) {
            pid_t done = waitpid(child, &status, WNOHANG);
            if (done == child) {
                started = false;
                break;
            }
            SDL_Delay(5);
        }
        if (started) {
            kill(child, SIGKILL);
            while (waitpid(child, &status, 0) < 0 && errno == EINTR);
        }
    }
    if (data) data[used] = '\0';
    const char *end = whole && WIFEXITED(status) && WEXITSTATUS(status) == 0 && data[0] == '{' && !memchr(data, 0, used) ? json_skip(data) : NULL;
    if (!end) {
        fprintf(stderr, "FOS_APP_FAILED id=%s question=%s\n", app->id, question);
        free(data);
        return result;
    }
    result.status = 200;
    result.data = data;
    result.length = used;
    return result;
}

typedef enum { APP_FINE, APP_UNREACHABLE, APP_REFUSED, APP_BUSY, APP_QUOTA, APP_INACTIVE, APP_FAILED } AppError;

/* What an answer says about itself. */
static AppError app_error(const Download *answer) {
    static const char *const names[] = {"", "unreachable", "refused", "busy", "quota", "inactive"};
    char value[24];
    if (answer->status != 200) return APP_FAILED;
    if (!json_text(json_member(answer->data, "error"), value, sizeof(value))) return APP_FINE;
    for (int i = 1; i < 6; ++i) if (strcmp(value, names[i]) == 0) return (AppError)i;
    return APP_FAILED;
}

#endif
