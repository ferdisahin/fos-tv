#ifndef FOS_HISTORY_H
#define FOS_HISTORY_H

/*
 * What was watched, for an app that records it in an account. Each profile has an own account and an own
 * list of what is still to be sent, so nothing is lost without a connection. One thread does the work.
 *
 * The account is a line that only the app understands. It may give out a new one with every answer, and
 * then the old one is used up. So a question that carries an account is never cut short.
 */

#include "app_run.h"

#define HISTORY_ACCOUNT 12600
#define HISTORY_QUEUE (256u << 10)
#define HISTORY_BATCH 5
#define HISTORY_TRIES 5
#define HISTORY_PROFILES 6
#define HISTORY_ENDED "-" /* In place of an account that the service no longer accepts. */

typedef enum { LINK_NONE, LINK_ASKING, LINK_CODE, LINK_DONE, LINK_FAILED } LinkState;

typedef struct {
    bool series;
    int season, episode, year, tmdb;
    char name[200], other[200];
} HistoryItem;

typedef struct {
    LinkState state;
    AppError error;
    char code[24];
    char address[80];
    bool ended;          /* An account has just stopped working. */
    AppError trouble[HISTORY_PROFILES]; /* Why the last sending failed. */
    char last[HISTORY_PROFILES][200];   /* What was recorded last, since the start. */
} HistoryView;

typedef struct {
    SDL_mutex *mutex; /* Also for the files. */
    SDL_cond *condition;
    SDL_Thread *thread;
    SDL_atomic_t version, serial, cut, done;
    bool stopping;
    AppHandle app; /* Empty when there is none. */
    bool link;
    int link_profile;
    AppHandle leave_app;
    char *leave;
    Uint64 retry_at;
    int failures;
    HistoryView view;
} History;

static bool history_file(const char *id, int profile, const char *what, char *path, size_t size, bool create) {
    char name[80];
    snprintf(name, sizeof(name), "app.%s.%s", id, what);
    return settings_place_of(profile, name, path, size, create);
}

/* The account as it is stored, or NULL. To be freed. */
static char *history_account(const char *id, int profile) {
    char path[PATH_MAX];
    char *data = history_file(id, profile, "account", path, sizeof(path), false) ? live_read(path, HISTORY_ACCOUNT, NULL) : NULL;
    if (data) data[strcspn(data, "\r\n")] = '\0';
    if (data && !data[0]) {
        free(data);
        data = NULL;
    }
    return data;
}

static bool history_account_save(const char *id, int profile, const char *account) {
    char path[PATH_MAX];
    return strlen(account) < HISTORY_ACCOUNT - 2 && !strpbrk(account, "\r\n") && history_file(id, profile, "account", path, sizeof(path), true) && settings_write(path, account);
}

static void history_erase(const char *id, int profile, const char *what) {
    char path[PATH_MAX];
    if (history_file(id, profile, what, path, sizeof(path), false)) unlink(path);
}

/* The list of what is to be sent. A line has the time, whether it was tried, how often it was refused, and the work. */

static char *history_queue(const char *id, int profile) {
    char path[PATH_MAX];
    return history_file(id, profile, "queue", path, sizeof(path), false) ? live_read(path, HISTORY_QUEUE, NULL) : NULL;
}

static bool history_queue_save(const char *id, int profile, const char *text) {
    char path[PATH_MAX];
    if (!text[0]) {
        history_erase(id, profile, "queue");
        return true;
    }
    return history_file(id, profile, "queue", path, sizeof(path), true) && live_write(path, text, strlen(text));
}

static int history_lines(const char *text) {
    int count = 0;
    for (; text && *text; ++text) count += *text == '\n';
    return count;
}

static void history_word(char *value) {
    for (; *value; ++value) if ((unsigned char)*value < 32) *value = ' ';
}

/* The length of the first lines. */
static size_t history_part(const char *text, int lines) {
    const char *at = text;
    for (const char *end; lines-- > 0 && (end = strchr(at, '\n')); at = end + 1);
    return (size_t)(at - text);
}

/* The first lines again, marked as tried. Those that were refused too often are left out. */
static char *history_mark(const char *text, size_t length, bool refused) {
    char *marked = malloc(length + 16 * HISTORY_BATCH + 1);
    size_t used = 0;
    if (!marked) return NULL;
    for (const char *at = text; at < text + length;) {
        const char *end = strchr(at, '\n') + 1, *rest = at;
        long long when = 0;
        int tried = 0, tries = 0, skip = 0;
        if (sscanf(at, "%lld\t%d\t%d\t%n", &when, &tried, &tries, &skip) == 3 && skip) {
            rest = at + skip;
            tries = SDL_clamp(tries, 0, HISTORY_TRIES) + refused;
            if (tries < HISTORY_TRIES) used += (size_t)sprintf(marked + used, "%lld\t1\t%d\t%.*s", when, tries, (int)(end - rest), rest);
        }
        at = end;
    }
    marked[used] = '\0';
    return marked;
}

/* The question for the app. The name of the last work goes to `last`. */
static char *history_question(const char *account, const char *text, size_t length, char last[200]) {
    size_t size = strlen(account) * 2 + length * 6 + 200 * HISTORY_BATCH + 100, used;
    char *fields = malloc(size), *quoted = malloc(size), *copy = SDL_strdup(text);
    bool first = true;
    last[0] = '\0';
    if (!fields || !quoted || !copy) {
        free(fields);
        free(quoted);
        SDL_free(copy);
        return NULL;
    }
    copy[length] = '\0';
    request_quote(account, quoted, size);
    used = (size_t)snprintf(fields, size, "\"account\":\"%s\",\"items\":[", quoted);
    for (char *rest = copy, *line; (line = strsep(&rest, "\n")) && line[0];) {
        char *parts[10] = {0};
        for (int i = 0; i < 10 && line; ++i) parts[i] = strsep(&line, "\t");
        if (!parts[9]) continue;
        request_quote(parts[8], quoted, size);
        used += (size_t)snprintf(fields + used, size - used, "%s{\"kind\":\"%s\",\"at\":%lld,\"again\":%s,\"season\":%d,\"episode\":%d,\"year\":%d,\"tmdb\":%d,\"name\":\"%s\"", first ? "" : ",",
                                 atoi(parts[3]) ? "series" : "film", atoll(parts[0]), atoi(parts[1]) ? "true" : "false", atoi(parts[4]), atoi(parts[5]), atoi(parts[6]), atoi(parts[7]), quoted);
        request_quote(parts[9], quoted, size);
        used += (size_t)snprintf(fields + used, size - used, ",\"other\":\"%s\"}", quoted);
        if (atoi(parts[3])) snprintf(last, 200, "%.150s  %d. %d", parts[8], atoi(parts[4]), atoi(parts[5]));
        else snprintf(last, 200, "%.199s", parts[8]);
        first = false;
    }
    snprintf(fields + used, size - used, "]");
    free(quoted);
    SDL_free(copy);
    return fields;
}

/* Called with the lock. Returns how many seconds to wait after a failure, or 0 to go on. -1 when there was nothing to send. */
static int history_send(History *history, int profile) {
    static const int waits[] = {60, 120, 300, 900};
    AppHandle app = history->app;
    char last[200];
    char *account = history_account(app.id, profile), *queue = account && strcmp(account, HISTORY_ENDED) != 0 ? history_queue(app.id, profile) : NULL;
    size_t length = queue ? history_part(queue, HISTORY_BATCH) : 0;
    char *fields = length ? history_question(account, queue, length, last) : NULL, *marked = fields ? history_mark(queue, length, false) : NULL;
    if (marked) {
        /* Before it is sent, so that after a loss of power the app looks first whether it had arrived. */
        char *all = malloc(strlen(marked) + strlen(queue + length) + 1);
        if (all) {
            strcpy(all, marked);
            strcat(all, queue + length);
        }
        bool ok = all && history_queue_save(app.id, profile, all);
        free(all);
        if (!ok) {
            free(marked);
            marked = NULL;
        }
    }
    free(queue);
    if (!marked) {
        if (fields) memset(fields, 0, strlen(fields));
        free(fields);
        free(account);
        return length ? 900 : -1;
    }
    SDL_UnlockMutex(history->mutex);
    Download answer = app_run(&app, "watched", fields, 240, &history->cut, 0);
    memset(fields, 0, strlen(fields));
    free(fields);
    AppError error = app_error(&answer);
    char *renewed = answer.data ? json_copy(json_member(answer.data, "account")) : NULL;
    SDL_LockMutex(history->mutex);
    /* The viewer may have ended the connection, or deleted the profile. */
    char *now = history_account(app.id, profile);
    bool same = now && strcmp(now, account) == 0;
    if (same && renewed) history_account_save(app.id, profile, renewed);
    if (same && error == APP_REFUSED) {
        history_account_save(app.id, profile, HISTORY_ENDED);
        history->view.ended = true;
    }
    queue = history_queue(app.id, profile);
    length = strlen(marked);
    if (same && queue && strncmp(queue, marked, length) == 0 && (error == APP_FINE || error == APP_FAILED)) {
        char *kept = error == APP_FINE ? NULL : history_mark(marked, length, true);
        char *all = malloc(strlen(queue) + 16 * HISTORY_BATCH + 1);
        if (all) {
            strcpy(all, kept ? kept : "");
            strcat(all, queue + length);
            history_queue_save(app.id, profile, all);
        }
        free(all);
        free(kept);
    }
    if (same) {
        history->view.trouble[profile] = error;
        if (error == APP_FINE && json_number(json_member(answer.data, "sent")) > 0 && !json_first(json_member(answer.data, "unknown"))) snprintf(history->view.last[profile], sizeof(last), "%s", last);
    }
    SDL_AtomicAdd(&history->version, 1);
    free(queue);
    free(now);
    free(renewed);
    free(account);
    free(marked);
    free(answer.data);
    if (error == APP_FINE || error == APP_REFUSED) return 0;
    if (error == APP_INACTIVE || error == APP_QUOTA) return 3 * 3600;
    return waits[SDL_min(history->failures, 3)];
}

static void history_state(History *history, LinkState state, AppError error) {
    history->view.state = state;
    history->view.error = error;
    if (state != LINK_CODE) history->view.code[0] = '\0';
    SDL_AtomicAdd(&history->version, 1);
}

/* Called with the lock. The viewer opens an address on the phone and types a code. */
static void history_link(History *history) {
    AppHandle app = history->app;
    int serial = SDL_AtomicGet(&history->serial), profile = history->link_profile;
    char device[300] = "", quoted[640], fields[700];
    SDL_UnlockMutex(history->mutex);
    Download answer = app_run(&app, "connect", "", 40, &history->serial, serial);
    AppError error = app_error(&answer);
    SDL_LockMutex(history->mutex);
    if (SDL_AtomicGet(&history->serial) != serial) {
        free(answer.data);
        return;
    }
    if (!error && (!json_text(json_member(answer.data, "code"), history->view.code, sizeof(history->view.code)) || !json_text(json_member(answer.data, "device"), device, sizeof(device)) ||
                   !json_text(json_member(answer.data, "address"), history->view.address, sizeof(history->view.address)) || strncmp(history->view.address, "https://", 8) != 0)) error = APP_FAILED;
    int interval = error ? 0 : SDL_clamp(json_number(json_member(answer.data, "interval")), 1, 60);
    Uint64 until = SDL_GetTicks64() + (Uint64)(error ? 0 : SDL_clamp(json_number(json_member(answer.data, "expires")), 30, 3600)) * 1000;
    free(answer.data);
    history_state(history, error ? LINK_FAILED : LINK_CODE, error);
    request_quote(device, quoted, sizeof(quoted));
    snprintf(fields, sizeof(fields), "\"device\":\"%s\"", quoted);
    while (!error) {
        Uint64 next = SDL_GetTicks64() + (Uint64)interval * 1000, now;
        while (!history->stopping && SDL_AtomicGet(&history->serial) == serial && (now = SDL_GetTicks64()) < next) SDL_CondWaitTimeout(history->condition, history->mutex, (Uint32)(next - now));
        if (history->stopping || SDL_AtomicGet(&history->serial) != serial) return;
        if (SDL_GetTicks64() >= until) {
            history_state(history, LINK_FAILED, APP_REFUSED);
            return;
        }
        SDL_UnlockMutex(history->mutex);
        answer = app_run(&app, "wait", fields, 40, &history->cut, 0);
        error = app_error(&answer);
        char *account = error ? NULL : json_copy(json_member(answer.data, "account"));
        if (!error && json_true(json_member(answer.data, "slower"))) interval += 5;
        free(answer.data);
        SDL_LockMutex(history->mutex);
        bool wanted = SDL_AtomicGet(&history->serial) == serial;
        if (account && !wanted && !history->leave) {
            /* Too late: nobody wants it any more. */
            history->leave = account;
            history->leave_app = app;
            return;
        }
        if (!wanted) {
            free(account);
            return;
        }
        if (account) {
            bool ok = history_account_save(app.id, profile, account);
            free(account);
            history->view.trouble[profile] = APP_FINE;
            history->retry_at = 0;
            history_state(history, ok ? LINK_DONE : LINK_FAILED, ok ? APP_FINE : APP_FAILED);
            return;
        }
        /* A gap in the connection is no answer. */
        if (error == APP_UNREACHABLE || error == APP_BUSY || error == APP_FAILED) error = APP_FINE;
        else if (error) history_state(history, LINK_FAILED, error);
    }
}

static void history_leave_now(History *history) {
    char *account = history->leave;
    AppHandle app = history->leave_app;
    size_t size = strlen(account) * 2 + 40;
    char *quoted = malloc(size), *fields = malloc(size + 20);
    history->leave = NULL;
    SDL_UnlockMutex(history->mutex);
    if (quoted && fields) {
        request_quote(account, quoted, size);
        snprintf(fields, size + 20, "\"account\":\"%s\"", quoted);
        Download answer = app_run(&app, "leave", fields, 40, &history->cut, 0);
        free(answer.data);
        memset(fields, 0, strlen(fields));
        memset(quoted, 0, strlen(quoted));
    }
    memset(account, 0, strlen(account));
    free(account);
    free(quoted);
    free(fields);
    SDL_LockMutex(history->mutex);
}

static int history_thread(void *context) {
    History *history = context;
    SDL_LockMutex(history->mutex);
    while (!history->stopping) {
        if (history->leave) {
            history_leave_now(history);
            continue;
        }
        if (history->link && history->app.id[0]) {
            history->link = false;
            history_link(history);
            continue;
        }
        Uint64 now = SDL_GetTicks64();
        if (history->retry_at > now) {
            SDL_CondWaitTimeout(history->condition, history->mutex, (Uint32)(history->retry_at - now));
            continue;
        }
        int wait = -1;
        for (int i = 0; i < HISTORY_PROFILES && wait < 0 && history->app.id[0]; ++i) wait = history_send(history, i);
        if (wait > 0) {
            ++history->failures;
            history->retry_at = SDL_GetTicks64() + (Uint64)wait * 1000;
        } else if (wait == 0) {
            history->failures = 0;
            /* Services count how often they are asked. */
            history->retry_at = SDL_GetTicks64() + 2000;
        } else if (!history->stopping && !history->link && !history->leave) SDL_CondWait(history->condition, history->mutex);
    }
    SDL_UnlockMutex(history->mutex);
    SDL_AtomicSet(&history->done, 1);
    return 0;
}

static bool history_start(History *history) {
    history->mutex = SDL_CreateMutex();
    history->condition = SDL_CreateCond();
    if (history->mutex && history->condition) history->thread = SDL_CreateThread(history_thread, "fos-history", history);
    return history->thread != NULL;
}

static void history_stop(History *history) {
    if (history->thread) {
        SDL_LockMutex(history->mutex);
        history->stopping = true;
        SDL_AtomicAdd(&history->serial, 1);
        SDL_CondBroadcast(history->condition);
        SDL_UnlockMutex(history->mutex);
        /* An answer may bring a new account. */
        for (int i = 0; i < 80 && !SDL_AtomicGet(&history->done); ++i) SDL_Delay(50);
        SDL_AtomicSet(&history->cut, 1);
        SDL_WaitThread(history->thread, NULL);
    }
    free(history->leave);
    if (history->condition) SDL_DestroyCond(history->condition);
    if (history->mutex) SDL_DestroyMutex(history->mutex);
    memset(history, 0, sizeof(*history));
}

static void history_lock(History *history) {
    if (history->mutex) SDL_LockMutex(history->mutex);
}

static void history_unlock(History *history) {
    if (!history->mutex) return;
    SDL_CondBroadcast(history->condition);
    SDL_UnlockMutex(history->mutex);
}

/* The app that records, or NULL. Switching it off and on tries again at once. */
static void history_use(History *history, const AppHandle *app) {
    history_lock(history);
    if (!app || !history->app.id[0]) history->retry_at = 0;
    if (app) history->app = *app;
    else memset(&history->app, 0, sizeof(history->app));
    history_unlock(history);
}

/* Something was watched to the end. Without an account nothing is kept. */
static bool history_note(History *history, int profile, const HistoryItem *item, long long when) {
    char path[PATH_MAX], name[200], other[200];
    bool ok = false;
    if (item->series ? item->episode < 1 : !item->tmdb && !item->year) return false; /* A title alone may be anything. */
    snprintf(name, sizeof(name), "%s", item->name);
    snprintf(other, sizeof(other), "%s", item->other);
    history_word(name);
    history_word(other);
    /* A clock that was never set tells nothing. */
    if (when < 1735689600) when = 0;
    history_lock(history);
    char *account = history->app.id[0] ? history_account(history->app.id, profile) : NULL;
    struct stat status;
    if (account && history_file(history->app.id, profile, "queue", path, sizeof(path), true) && (stat(path, &status) != 0 || status.st_size < (off_t)HISTORY_QUEUE - 2000)) {
        int descriptor = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
        FILE *file = descriptor >= 0 ? fdopen(descriptor, "a") : NULL;
        if (file) {
            ok = fprintf(file, "%lld\t0\t0\t%d\t%d\t%d\t%d\t%d\t%s\t%s\n", when, item->series, item->season, item->episode, item->year, item->tmdb, name, other) > 0;
            ok = fflush(file) == 0 && fsync(descriptor) == 0 && ok;
            ok = fclose(file) == 0 && ok;
        }
    }
    free(account);
    SDL_AtomicAdd(&history->version, 1);
    history_unlock(history);
    return ok;
}

static void history_connect(History *history, int profile) {
    history_lock(history);
    SDL_AtomicAdd(&history->serial, 1);
    history->link = true;
    history->link_profile = profile;
    history_state(history, LINK_ASKING, APP_FINE);
    history_unlock(history);
}

static void history_cancel(History *history) {
    history_lock(history);
    SDL_AtomicAdd(&history->serial, 1);
    history->link = false;
    history_state(history, LINK_NONE, APP_FINE);
    history_unlock(history);
}

/* Forget what was not sent yet. */
static void history_forget(History *history, int profile) {
    history_lock(history);
    if (history->app.id[0]) history_erase(history->app.id, profile, "queue");
    SDL_AtomicAdd(&history->version, 1);
    history_unlock(history);
}

/* Forget the account and what was not sent. The app tells the service when it can. */
static void history_disconnect(History *history, int profile) {
    history_lock(history);
    if (history->app.id[0]) {
        char *account = history_account(history->app.id, profile);
        history_erase(history->app.id, profile, "account");
        history_erase(history->app.id, profile, "queue");
        if (account && strcmp(account, HISTORY_ENDED) != 0 && !history->leave) {
            history->leave = account;
            history->leave_app = history->app;
        } else free(account);
        history->view.last[profile][0] = '\0';
        history->view.trouble[profile] = APP_FINE;
        SDL_AtomicAdd(&history->version, 1);
    }
    history_unlock(history);
}

#endif
