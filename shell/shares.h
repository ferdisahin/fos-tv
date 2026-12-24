#ifndef FOS_SHARES_H
#define FOS_SHARES_H

#include <netdb.h>
#include <poll.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include "live.h"

/*
 * Folders of computers and network drives (SMB). A separate process mounts them read-only
 * and lets go of them when the other side disappears, so that waiting for the network
 * never blocks the interface.
 */

#define SHARE_LIMIT 6

typedef struct {
    char name[64];
    char host[128];
    char folder[200]; /* The share, and optionally a path inside it. */
    char user[80];
    char password[128];
} Share;

typedef enum { SHARE_WAITING, SHARE_READY, SHARE_UNREACHABLE, SHARE_DENIED, SHARE_MISSING, SHARE_FAILED } ShareState;

static const char *share_states[] = {"Bağlanıyor…", "Bağlı", "Ulaşılamıyor", "Kullanıcı adı veya parola yanlış", "Klasör bulunamadı", "Bağlanılamadı"};

static bool shares_path(char *path, size_t size) {
    char directory[PATH_MAX - 16];
    return settings_directory(directory, sizeof(directory), true) && snprintf(path, size, "%s/shares", directory) < (int)size;
}

static bool shares_status_path(char *path, size_t size) {
    const char *run = getenv("FOS_RUNTIME_DIR");
    return snprintf(path, size, "%s/shares", run && *run ? run : "/run/fos-tv") < (int)size;
}

/* One line per folder with tabs between the fields. The file holds passwords and is private. */
static int shares_load(Share *shares) {
    char path[PATH_MAX], line[800];
    int count = 0;
    FILE *file = shares_path(path, sizeof(path)) ? fopen(path, "r") : NULL;
    while (file && count < SHARE_LIMIT && fgets(line, sizeof(line), file)) {
        char *fields[5], *at = line;
        line[strcspn(line, "\r\n")] = '\0';
        int found = 0;
        while (found < 5 && at) {
            fields[found++] = at;
            at = strchr(at, '\t');
            if (at) *at++ = '\0';
        }
        if (found < 5 || !fields[0][0] || !fields[1][0] || !fields[2][0]) continue;
        Share *share = &shares[count++];
        snprintf(share->name, sizeof(share->name), "%.63s", fields[0]);
        snprintf(share->host, sizeof(share->host), "%.127s", fields[1]);
        snprintf(share->folder, sizeof(share->folder), "%.199s", fields[2]);
        snprintf(share->user, sizeof(share->user), "%.79s", fields[3]);
        snprintf(share->password, sizeof(share->password), "%.127s", fields[4]);
    }
    if (file) fclose(file);
    return count;
}

static bool shares_save(const Share *shares, int count) {
    char path[PATH_MAX], text[SHARE_LIMIT * 800];
    int used = 0;
    for (int i = 0; i < count; ++i)
        used += snprintf(text + used, sizeof(text) - (size_t)used, "%s\t%s\t%s\t%s\t%s\n", shares[i].name, shares[i].host,
                         shares[i].folder, shares[i].user, shares[i].password);
    return shares_path(path, sizeof(path)) && live_write(path, text, (size_t)used);
}

/* Read "192.168.1.20/Filmler", "smb://nas/Video/Film" or "\\nas\Video". */
static bool share_parse(const char *address, Share *share) {
    char text[330];
    snprintf(text, sizeof(text), "%s", address);
    for (char *c = text; *c; ++c) if (*c == '\\') *c = '/';
    char *host = strncasecmp(text, "smb://", 6) == 0 ? text + 6 : text;
    while (*host == '/' || *host == ' ') ++host;
    char *folder = strchr(host, '/');
    if (!folder) return false;
    while (*folder == '/') *folder++ = '\0';
    size_t length = strlen(folder);
    while (length && (folder[length - 1] == '/' || folder[length - 1] == ' ')) folder[--length] = '\0';
    if (!host[0] || !folder[0] || strlen(host) >= sizeof(share->host) || length >= sizeof(share->folder) || strpbrk(host, " ,") ||
        strstr(folder, "..") || strpbrk(folder, ",\t")) return false;
    strcpy(share->host, host);
    strcpy(share->folder, folder);
    const char *last = strrchr(folder, '/');
    snprintf(share->name, sizeof(share->name), "%.40s (%.16s)", last ? last + 1 : folder, host);
    text_trim(share->name);
    return true;
}

static bool share_target(char *path, size_t size, const char *name) {
    char root[PATH_MAX - 300];
    library_root(root, sizeof(root));
    return snprintf(path, size, "%s/%s%s%s", root, LIBRARY_SHARES, *name ? "/" : "", name) < (int)size;
}

/* Mounts of our own below the media directory, with special characters written as \ooo. */
static bool share_mounted(const char *target) {
    char line[2048], mount[1024];
    bool found = false;
    FILE *file = fopen("/proc/self/mounts", "r");
    while (file && !found && fgets(line, sizeof(line), file)) {
        if (sscanf(line, "%*s %1023s", mount) != 1) continue;
        char *output = mount;
        for (const char *at = mount; *at; ++output) {
            unsigned code;
            if (*at == '\\' && sscanf(at + 1, "%3o", &code) == 1) *output = (char)code, at += 4;
            else *output = *at++;
        }
        *output = '\0';
        found = strcmp(mount, target) == 0;
    }
    if (file) fclose(file);
    return found;
}

static bool share_reach(const char *host, char *address, size_t size) {
    struct addrinfo hints = {.ai_socktype = SOCK_STREAM, .ai_family = AF_UNSPEC}, *list = NULL;
    const char *port = getenv("FOS_SMB_PORT");
    bool ok = false;
    if (getaddrinfo(host, port && *port ? port : "445", &hints, &list) != 0) return false;
    for (struct addrinfo *item = list; item && !ok; item = item->ai_next) {
        int handle = socket(item->ai_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (handle < 0) continue;
        struct pollfd wait = {handle, POLLOUT, 0};
        int error = 0;
        socklen_t length = sizeof(error);
        if (connect(handle, item->ai_addr, item->ai_addrlen) == 0 || errno == EINPROGRESS)
            ok = poll(&wait, 1, 2500) == 1 && getsockopt(handle, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error == 0;
        close(handle);
        if (ok) ok = getnameinfo(item->ai_addr, item->ai_addrlen, address, (socklen_t)size, NULL, 0, NI_NUMERICHOST) == 0;
    }
    freeaddrinfo(list);
    return ok;
}

/* The kernel separates its options with commas. A comma inside a value is doubled. */
static void share_option(char *options, size_t size, const char *name, const char *value) {
    size_t used = strlen(options);
    used += (size_t)snprintf(options + used, size - used, ",%s=", name);
    for (; *value && used + 3 < size; ++value) {
        options[used++] = *value;
        if (*value == ',') options[used++] = ',';
    }
    options[used] = '\0';
}

/* Folders are read-only, except for a copy of a disc. */
static ShareState share_mount(const Share *share, const char *target, const char *address, bool writable) {
    char device[400], share_only[200], options[1024];
    const char *port = getenv("FOS_SMB_PORT");
    snprintf(device, sizeof(device), "//%s/%s", share->host, share->folder);
    snprintf(share_only, sizeof(share_only), "%.*s", (int)strcspn(share->folder, "/"), share->folder);
    const char *inside = strchr(share->folder, '/');
    char unc[400];
    snprintf(unc, sizeof(unc), "\\\\%s\\%s", share->host, share_only);
    snprintf(options, sizeof(options), "ip=%s,soft,noperm,iocharset=utf8,echo_interval=10,actimeo=30", address);
    share_option(options, sizeof(options), "unc", unc);
    if (inside) share_option(options, sizeof(options), "prefixpath", inside + 1);
    if (port && *port) share_option(options, sizeof(options), "port", port);
    share_option(options, sizeof(options), "user", share->user[0] ? share->user : "guest");
    share_option(options, sizeof(options), "pass", share->password);
    int result = mount(device, target, "cifs", (writable ? 0 : MS_RDONLY) | MS_NOSUID | MS_NODEV | MS_NOEXEC | MS_NOATIME, options);
    int error = errno;
    memset(options, 0, sizeof(options));
    if (result == 0) return SHARE_READY;
    fprintf(stderr, "FOS_SHARE_FAILED %s\n", strerror(error));
    return error == EACCES || error == EPERM || error == EKEYREJECTED ? SHARE_DENIED : error == ENOENT || error == ENXIO || error == ENODEV ? SHARE_MISSING :
           error == EHOSTDOWN || error == EHOSTUNREACH || error == ETIMEDOUT || error == ECONNREFUSED ? SHARE_UNREACHABLE : SHARE_FAILED;
}

/* Tell the interface that the media changed. */
static void shares_announce(void) {
    char path[PATH_MAX], text[24];
    unsigned long value = 0;
    if (!library_share_generation(path, sizeof(path))) return;
    FILE *file = fopen(path, "r");
    if (file) {
        if (fscanf(file, "%lu", &value) != 1) value = 0;
        fclose(file);
    }
    live_write(path, text, (size_t)snprintf(text, sizeof(text), "%lu\n", value + 1));
}

static bool shares_release(const char *target) {
    if (share_mounted(target) && umount2(target, MNT_DETACH) != 0) return false;
    return rmdir(target) == 0;
}

static uint64_t share_hash(const Share *share) {
    char all[640];
    snprintf(all, sizeof(all), "%.63s\n%.127s\n%.199s\n%.79s\n%.127s", share->name, share->host, share->folder, share->user, share->password);
    return catalog_key(all, 0);
}

/* The mounting process. It ends with the interface that started it. The mounts stay, and the next one takes them over. */
static int shares_main(void) {
    static Share shares[SHARE_LIMIT];
    uint64_t mounted[SHARE_LIMIT] = {0};
    char mounted_name[SHARE_LIMIT][64] = {{0}};
    char status_path[PATH_MAX], base[PATH_MAX], previous[SHARE_LIMIT * 4 + 40] = "";
    int missed[SHARE_LIMIT] = {0};
    Uint64 begun = SDL_GetTicks64();
    pid_t parent = getppid();
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (!shares_status_path(status_path, sizeof(status_path)) || !share_target(base, sizeof(base), "")) return 1;
    for (bool first = true; getppid() == parent; first = false) {
        /* The first line tells which state of the list the others describe. */
        char path[PATH_MAX], status[SHARE_LIMIT * 4 + 40];
        struct stat before = {0}, after = {0};
        if (shares_path(path, sizeof(path))) stat(path, &before);
        int count = shares_load(shares);
        bool changed = false, soon = false;
        snprintf(status, sizeof(status), "%lld.%ld\n", (long long)before.st_mtim.tv_sec, before.st_mtim.tv_nsec);
        mkdir(base, 0755);
        /* Let go of folders that were removed or changed. */
        DIR *directory = opendir(base);
        struct dirent *entry;
        while (directory && (entry = readdir(directory))) {
            if (entry->d_name[0] == '.') continue;
            bool wanted = false;
            for (int i = 0; i < count; ++i) wanted = wanted || strcmp(shares[i].name, entry->d_name) == 0;
            for (int i = 0; i < SHARE_LIMIT && wanted; ++i)
                if (mounted[i] && strcmp(mounted_name[i], entry->d_name) == 0) {
                    wanted = false;
                    for (int j = 0; j < count; ++j) wanted = wanted || share_hash(&shares[j]) == mounted[i];
                    if (!wanted) mounted[i] = 0;
                }
            char target[PATH_MAX];
            if (!wanted && share_target(target, sizeof(target), entry->d_name)) {
                changed = shares_release(target) || changed;
            }
        }
        if (directory) closedir(directory);
        memset(mounted, 0, sizeof(mounted));
        for (int i = 0; i < count; ++i) {
            char target[PATH_MAX], address[80] = "";
            ShareState state = SHARE_UNREACHABLE;
            if (!share_target(target, sizeof(target), shares[i].name)) continue;
            bool there = share_mounted(target), reached = share_reach(shares[i].host, address, sizeof(address));
            missed[i] = reached ? 0 : missed[i] + 1;
            if (there && missed[i] < 2) state = SHARE_READY;
            else if (there) {
                shares_release(target);
                changed = true;
            } else if (reached) {
                mkdir(target, 0755);
                state = share_mount(&shares[i], target, address, false);
                if (state == SHARE_READY) changed = true;
                else rmdir(target);
            } else soon = true;
            if (state == SHARE_READY) {
                mounted[i] = share_hash(&shares[i]);
                SDL_strlcpy(mounted_name[i], shares[i].name, sizeof(mounted_name[i]));
            }
            size_t used = strlen(status);
            snprintf(status + used, sizeof(status) - used, "%d\n", (int)state);
        }
        if (!count) rmdir(base);
        if (first || strcmp(status, previous) != 0) live_write(status_path, status, strlen(status));
        strcpy(previous, status);
        if (changed) shares_announce();
        if (!count) return 0;
        /*
         * Look again soon after a change of the list, otherwise every ten seconds. In the first minute the
         * network may still be on its way, so a computer that does not answer is tried twice a second.
         */
        soon = soon && SDL_GetTicks64() - begun < 60000;
        for (int i = 0; i < (soon ? 1 : 20) && getppid() == parent; ++i) {
            usleep(500000);
            if (stat(path, &after) != 0 || after.st_mtim.tv_sec != before.st_mtim.tv_sec || after.st_mtim.tv_nsec != before.st_mtim.tv_nsec) break;
        }
    }
    return 0;
}

typedef struct {
    pid_t child;
    Share list[SHARE_LIMIT];
    int count;
    ShareState states[SHARE_LIMIT];
    Uint64 checked_at;
    Uint64 started_at;
} Shares;

static void shares_spawn(Shares *shares) {
    extern char **environ;
    char *arguments[] = {"fos-shell", "--shares", NULL};
    shares->started_at = SDL_GetTicks64();
    if (posix_spawn(&shares->child, "/proc/self/exe", NULL, NULL, arguments, environ) != 0) shares->child = 0;
}

static void shares_open(Shares *shares) {
    char base[PATH_MAX];
    shares->count = shares_load(shares->list);
    /* Without a list there may still be a mount to let go of. */
    if (shares->count || (share_target(base, sizeof(base), "") && access(base, F_OK) == 0)) shares_spawn(shares);
}

static void shares_changed(Shares *shares, int count) {
    shares->count = count;
    for (int i = 0; i < SHARE_LIMIT; ++i) shares->states[i] = SHARE_WAITING;
    if (!shares->child) shares_spawn(shares);
}

/* Follow the mounting process, and start it again if it ended. Returns true when a state changed. */
static bool shares_tick(Shares *shares) {
    Uint64 now = SDL_GetTicks64();
    char path[PATH_MAX], line[16];
    bool changed = false;
    if ((!shares->child && !shares->count) || now - shares->checked_at < 1000) return false;
    shares->checked_at = now;
    if (shares->child && waitpid(shares->child, NULL, WNOHANG) == shares->child) shares->child = 0;
    if (!shares->child && shares->count && now - shares->started_at > 5000) shares_spawn(shares);
    struct stat list;
    char list_path[PATH_MAX], wanted[40], found[40];
    if (!shares_status_path(path, sizeof(path)) || !shares_path(list_path, sizeof(list_path)) || stat(list_path, &list) != 0) return false;
    FILE *file = fopen(path, "r");
    snprintf(wanted, sizeof(wanted), "%lld.%ld\n", (long long)list.st_mtim.tv_sec, list.st_mtim.tv_nsec);
    if (file && (!fgets(found, sizeof(found), file) || strcmp(found, wanted) != 0)) {
        fclose(file);
        return false;
    }
    for (int i = 0; file && i < shares->count && fgets(line, sizeof(line), file); ++i) {
        int state = atoi(line);
        if (state < 0 || state > SHARE_FAILED || shares->states[i] == (ShareState)state) continue;
        shares->states[i] = (ShareState)state;
        changed = true;
    }
    if (file) fclose(file);
    return changed;
}

static void shares_close(Shares *shares) {
    if (!shares->child) return;
    kill(shares->child, SIGTERM); /* Not waited for: it may be inside the network. */
    shares->child = 0;
}

#endif
