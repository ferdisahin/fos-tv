#ifndef FOS_UPDATE_H
#define FOS_UPDATE_H

/*
 * New versions of FOS TV, from the releases of the project on GitHub. A release carries a package for
 * fos-update, and GitHub lists its SHA-256. A signature beside it names the version and that SHA-256, so
 * that nobody without the private key can offer a package, not even through GitHub. The list is looked at
 * once a day, unless the viewer has switched that off. Nothing is downloaded or installed until the viewer asks.
 */

#define UPDATE_SOURCE "https://api.github.com/repos/ferdisahin/fos-tv/releases?per_page=10"
#define UPDATE_FILES "https://github.com/ferdisahin/fos-tv/releases/download/"
#define UPDATE_LIMIT (96u << 20)
#define UPDATE_FIRST "90"      /* Seconds after the start, when the network is there and nothing else is busy. */
#define UPDATE_AGAIN 86400
#define UPDATE_RETRY 3600

#ifdef FOS_HAVE_GSTREAMER
#include <nettle/eddsa.h>
#endif

/* The public halves (Ed25519) of the key in use, and of a spare one for the day it is lost. */
static const unsigned char update_keys[2][32] = {
    {0xcb, 0x91, 0x3a, 0x75, 0x08, 0xb4, 0x1d, 0xd6, 0xa3, 0x0c, 0x62, 0x35, 0x5b, 0x60, 0x86, 0xc3,
     0x95, 0x95, 0xc3, 0x10, 0x59, 0x7b, 0x24, 0x81, 0xf6, 0x26, 0xd3, 0x62, 0xa7, 0x65, 0xe0, 0x47},
    {0x76, 0x65, 0xdd, 0x4b, 0xcd, 0x1a, 0x03, 0x04, 0x03, 0x79, 0x70, 0x13, 0xf7, 0x7d, 0x5d, 0x71,
     0xd9, 0x52, 0x71, 0x50, 0x86, 0xfa, 0xb1, 0x51, 0xb2, 0xcf, 0x2e, 0x30, 0x20, 0xb1, 0x5e, 0x84},
};

typedef enum {
    UPDATE_IDLE, UPDATE_CHECKING, UPDATE_CURRENT, UPDATE_FOUND, UPDATE_IMAGE_ONLY, UPDATE_FETCHING, UPDATE_INSTALLING,
    UPDATE_UNREACHABLE, UPDATE_DAMAGED, UPDATE_UNSIGNED, UPDATE_FAILED
} UpdateState;

typedef struct {
    char version[24];
    char url[512]; /* Empty when the release has no package. */
    char signature[512];
    char digest[65];
    long size;
} UpdateOffer;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *condition;
    SDL_Thread *thread;
    SDL_atomic_t stopping;
    SDL_atomic_t version;
    SDL_atomic_t received;
    int job; /* 0 for none, 1 to look, 2 to install, 3 to go back, 4 to look without a word. */
    bool watching;     /* Look by itself. */
    Uint64 look_at;    /* When to do so next. */
    UpdateState state;
    UpdateOffer offer;
} Updates;

/* Compares versions like 0.9.4 by their numbers. Returns 0 for anything else. */
static long update_number(const char *version) {
    long total = 0;
    int part = 0;
    if (*version == 'v') ++version;
    for (; part < 3; ++part) {
        long value = 0;
        int digits = 0;
        for (; *version >= '0' && *version <= '9' && digits < 4; ++version, ++digits) value = value * 10 + *version - '0';
        if (!digits || value > 999) return 0;
        total = total * 1000 + value;
        if (*version != '.') break;
        ++version;
    }
    if (*version) return 0;
    for (; part < 2; ++part) total *= 1000;
    return total;
}

static const char *update_setting(const char *name, const char *usual) {
    const char *value = getenv(name);
    return value && *value ? value : usual;
}

/* The newest release after this version. Returns false when the answer is not a list of releases. */
static bool update_read(const char *data, long current, const char *files, UpdateOffer *best) {
    memset(best, 0, sizeof(*best));
    if (!data || data[strspn(data, " \r\n\t")] != '[') return false;
    long newest = current;
    for (const char *release = json_first(data); release; release = json_next(release)) {
        UpdateOffer offer = {0};
        char tag[32], wanted[80], proof[80], name[120], digest[80];
        const char *draft = json_member(release, "draft");
        if ((draft && strncmp(draft, "true", 4) == 0) || !json_text(json_member(release, "tag_name"), tag, sizeof(tag))) continue;
        long number = update_number(tag);
        if (number <= newest) continue;
        snprintf(offer.version, sizeof(offer.version), "%.23s", tag[0] == 'v' ? tag + 1 : tag);
        snprintf(wanted, sizeof(wanted), "fos-tv-%s-update.tar", offer.version);
        snprintf(proof, sizeof(proof), "fos-tv-%s-update.sig", offer.version);
        for (const char *asset = json_first(json_member(release, "assets")); asset; asset = json_next(asset)) {
            char url[sizeof(offer.url)];
            if (!json_text(json_member(asset, "name"), name, sizeof(name)) ||
                !json_text(json_member(asset, "browser_download_url"), url, sizeof(url)) || strncmp(url, files, strlen(files)) != 0) continue;
            if (strcmp(name, proof) == 0) strcpy(offer.signature, url);
            if (strcmp(name, wanted) != 0 || !json_text(json_member(asset, "digest"), digest, sizeof(digest)) || strncmp(digest, "sha256:", 7) != 0 ||
                strlen(digest + 7) != 64 || strspn(digest + 7, "0123456789abcdef") != 64) continue;
            long size = (long)json_number(json_member(asset, "size"));
            if (size <= 0 || size > (long)UPDATE_LIMIT) continue;
            strcpy(offer.url, url);
            strcpy(offer.digest, digest + 7);
            offer.size = size;
        }
        newest = number;
        *best = offer;
    }
    return true;
}

static void update_show(Updates *updates, UpdateState state) {
    SDL_LockMutex(updates->mutex);
    updates->state = state;
    SDL_UnlockMutex(updates->mutex);
    SDL_AtomicAdd(&updates->version, 1);
}

static bool update_digest(const char *data, size_t length, const char *expected) {
#ifdef FOS_HAVE_GSTREAMER
    char *digest = g_compute_checksum_for_data(G_CHECKSUM_SHA256, (const guchar *)data, length);
    bool same = digest && strcmp(digest, expected) == 0;
    g_free(digest);
    return same;
#else
    (void)data; (void)length; (void)expected;
    return false;
#endif
}

/* Whether one of our keys has signed this version with this digest. The signature is 128 hexadecimal digits. */
static bool update_signed(const char *signature, size_t length, const char *version, const char *digest) {
#ifdef FOS_HAVE_GSTREAMER
    unsigned char raw[ED25519_SIGNATURE_SIZE];
    char message[128];
    while (length && (signature[length - 1] == '\n' || signature[length - 1] == '\r')) --length;
    if (length != sizeof(raw) * 2) return false;
    for (size_t i = 0; i < length; ++i) {
        int digit = g_ascii_xdigit_value(signature[i]);
        if (digit < 0) return false;
        raw[i / 2] = (unsigned char)(i % 2 ? raw[i / 2] << 4 | digit : digit);
    }
    int size = snprintf(message, sizeof(message), "fos-tv update %s %s\n", version, digest);
    if (size < 0 || size >= (int)sizeof(message)) return false;
    for (size_t i = 0; i < sizeof(update_keys) / sizeof(update_keys[0]); ++i)
        if (ed25519_sha512_verify(update_keys[i], (size_t)size, (const uint8_t *)message, raw)) return true;
#else
    (void)signature; (void)length; (void)version; (void)digest;
#endif
    return false;
}

static bool update_store(const char *path, const char *data, size_t length) {
    int file = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (file < 0) return false;
    size_t done = 0;
    while (done < length) {
        ssize_t count = write(file, data + done, length - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        done += (size_t)count;
    }
    return close(file) == 0 && done == length;
}

/*
 * Runs fos-update in a session of its own, because it stops this program on the way.
 * Returns false when it reports a failure. After a success this program is about to be stopped.
 */
static bool update_run(Updates *updates, const char *action, const char *package) {
    const char *tool = update_setting("FOS_UPDATE_TOOL", "/usr/bin/fos-update");
    const char *log = update_setting("FOS_UPDATE_LOG", "/run/fos/update.log");
    char *arguments[] = {(char *)tool, (char *)action, NULL};
    posix_spawn_file_actions_t files;
    posix_spawnattr_t attributes;
    sigset_t none;
    pid_t child;
    sigemptyset(&none);
    if (posix_spawn_file_actions_init(&files) != 0) return false;
    if (posix_spawnattr_init(&attributes) != 0) {
        posix_spawn_file_actions_destroy(&files);
        return false;
    }
    posix_spawn_file_actions_addopen(&files, 0, package ? package : "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&files, 1, log, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_adddup2(&files, 1, 2);
    posix_spawnattr_setsigmask(&attributes, &none);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID | POSIX_SPAWN_SETSIGMASK);
    bool started = posix_spawn(&child, tool, &files, &attributes, arguments, environ) == 0;
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&attributes);
    if (!started) return false;
    int status;
    /* It waits for this program to end, so never wait for it while ending. */
    while (!SDL_AtomicGet(&updates->stopping)) {
        pid_t done = waitpid(child, &status, WNOHANG);
        if (done == child) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (done < 0 && errno != EINTR) return false;
        SDL_Delay(100);
    }
    return true;
}

static void update_forget(const char *name) {
    char directory[PATH_MAX], path[PATH_MAX];
    if (settings_directory(directory, sizeof(directory), false) && snprintf(path, sizeof(path), "%s/%s", directory, name) < (int)sizeof(path)) unlink(path);
}

static UpdateState update_look(Updates *updates) {
    UpdateOffer offer;
    Download answer = request_send("GET", update_setting("FOS_UPDATE_URL", UPDATE_SOURCE), "Accept: application/vnd.github+json\r\n", NULL, 4u << 20, 20);
    UpdateState state = UPDATE_UNREACHABLE;
    if (answer.status == 200 && update_read(answer.data, update_number(FOS_VERSION), update_setting("FOS_UPDATE_FILES", UPDATE_FILES), &offer)) {
        state = !offer.version[0] ? UPDATE_CURRENT : offer.url[0] ? UPDATE_FOUND : UPDATE_IMAGE_ONLY;
        SDL_LockMutex(updates->mutex);
        updates->offer = offer;
        SDL_UnlockMutex(updates->mutex);
    }
    free(answer.data);
    return state;
}

static UpdateState update_install(Updates *updates) {
    const char *package = update_setting("FOS_UPDATE_PACKAGE", "/run/fos/update-package.tar");
    SDL_LockMutex(updates->mutex);
    UpdateOffer offer = updates->offer;
    SDL_UnlockMutex(updates->mutex);
    if (!offer.url[0]) return UPDATE_FAILED;
    if (!offer.signature[0]) return UPDATE_UNSIGNED;
    Download proof = request_send("GET", offer.signature, NULL, NULL, 1024, 20);
    bool reached = proof.status == 200, genuine = reached && update_signed(proof.data, proof.length, offer.version, offer.digest);
    free(proof.data);
    if (!genuine) return reached ? UPDATE_UNSIGNED : UPDATE_UNREACHABLE;
    SDL_AtomicSet(&updates->received, 0);
    request_received = &updates->received;
    Download file = request_send("GET", offer.url, NULL, NULL, UPDATE_LIMIT, 1800);
    request_received = NULL;
    if (file.status != 200) {
        free(file.data);
        return UPDATE_UNREACHABLE;
    }
    bool whole = (long)file.length == offer.size && update_digest(file.data, file.length, offer.digest);
    bool stored = whole && update_store(package, file.data, file.length);
    free(file.data);
    if (!whole) return UPDATE_DAMAGED;
    update_show(updates, UPDATE_INSTALLING);
    /* fos-session goes back to the old version when the new one does not stay up. */
    bool ready = stored && settings_save_text("update_from", FOS_VERSION) && settings_save_text("update_trial", offer.version);
    bool installed = ready && !SDL_AtomicGet(&updates->stopping) && update_run(updates, "apply", package);
    unlink(package);
    if (installed) return UPDATE_INSTALLING;
    update_forget("update_from");
    update_forget("update_trial");
    return UPDATE_FAILED;
}

static int updates_thread(void *context) {
    Updates *updates = context;
    SDL_LockMutex(updates->mutex);
    while (!SDL_AtomicGet(&updates->stopping)) {
        if (!updates->job && updates->watching) {
            Uint64 now = SDL_GetTicks64();
            if (now >= updates->look_at) updates->job = 4;
            else SDL_CondWaitTimeout(updates->condition, updates->mutex, (Uint32)SDL_min(updates->look_at - now, 3600000));
        } else if (!updates->job) SDL_CondWait(updates->condition, updates->mutex);
        if (!updates->job || SDL_AtomicGet(&updates->stopping)) continue;
        int job = updates->job;
        updates->job = 0;
        SDL_UnlockMutex(updates->mutex);
        if (job != 4) update_show(updates, job == 1 ? UPDATE_CHECKING : job == 2 ? UPDATE_FETCHING : UPDATE_INSTALLING);
        UpdateState state = job == 1 || job == 4 ? update_look(updates) : job == 2 ? update_install(updates) :
                            update_run(updates, "rollback", NULL) ? UPDATE_INSTALLING : UPDATE_FAILED;
        /* Nobody asked, so nobody hears of a server that does not answer. */
        if (job != 4 || state != UPDATE_UNREACHABLE) update_show(updates, state);
        SDL_LockMutex(updates->mutex);
        updates->look_at = SDL_GetTicks64() + (state == UPDATE_UNREACHABLE ? UPDATE_RETRY : UPDATE_AGAIN) * 1000ull;
    }
    SDL_UnlockMutex(updates->mutex);
    return 0;
}

static bool updates_start(Updates *updates, bool watching) {
    updates->watching = watching;
    updates->look_at = SDL_GetTicks64() + (Uint64)atoi(update_setting("FOS_UPDATE_WAIT", UPDATE_FIRST)) * 1000;
    updates->mutex = SDL_CreateMutex();
    updates->condition = SDL_CreateCond();
    if (updates->mutex && updates->condition) updates->thread = SDL_CreateThread(updates_thread, "fos-updates", updates);
    return updates->thread != NULL;
}

static void updates_stop(Updates *updates) {
    if (updates->thread) {
        SDL_LockMutex(updates->mutex);
        SDL_AtomicSet(&updates->stopping, 1);
        SDL_CondBroadcast(updates->condition);
        SDL_UnlockMutex(updates->mutex);
        SDL_WaitThread(updates->thread, NULL);
    }
    if (updates->condition) SDL_DestroyCond(updates->condition);
    if (updates->mutex) SDL_DestroyMutex(updates->mutex);
    memset(updates, 0, sizeof(*updates));
}

static void updates_ask(Updates *updates, int job) {
    if (!updates->thread) return;
    SDL_LockMutex(updates->mutex);
    updates->job = job;
    SDL_CondBroadcast(updates->condition);
    SDL_UnlockMutex(updates->mutex);
}

/* Look by itself from now on, or not any more. */
static void updates_watch(Updates *updates, bool watching) {
    if (!updates->thread) return;
    SDL_LockMutex(updates->mutex);
    if (watching && !updates->watching) updates->look_at = SDL_GetTicks64();
    updates->watching = watching;
    SDL_CondBroadcast(updates->condition);
    SDL_UnlockMutex(updates->mutex);
}

#endif
