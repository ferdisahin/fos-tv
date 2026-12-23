#ifndef FOS_WIFI_H
#define FOS_WIFI_H

#include <SDL.h>
#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

/*
 * Wi-Fi through the wpa_supplicant control socket. The worker thread owns the
 * connection, so scanning or joining a network never holds up the interface.
 */

#define WIFI_LIMIT 40
#define WIFI_JOIN_MS 25000

typedef struct {
    unsigned char ssid[32];
    int ssid_length;
    char name[100];
    int signal;
    bool secure;
    bool psk;
    bool sae;
    bool unsupported;
    int saved; /* Profile number, or -1. */
    bool connected;
} WifiNetwork;

typedef enum { WIFI_OFF, WIFI_READY, WIFI_JOINING } WifiState;
typedef enum { WIFI_NONE, WIFI_JOIN, WIFI_FORGET, WIFI_COUNTRY } WifiAction;

typedef struct {
    WifiState state;
    WifiNetwork networks[WIFI_LIMIT];
    int count;
    char current[100];
    char target[100];
    char message[160]; /* Outcome of the last request. */
    char country[4];
    bool scanned;
} WifiView;

typedef struct {
    WifiAction action;
    WifiNetwork network;
    char secret[128];
} WifiRequest;

typedef struct {
    SDL_mutex *mutex;
    SDL_cond *wake;
    SDL_Thread *thread;
    SDL_atomic_t version;
    SDL_atomic_t visible;
    SDL_atomic_t stopping;
    WifiView view;       /* Guarded by the mutex. */
    WifiRequest request; /* Guarded by the mutex. */
    int fd;
    char local[108];
    const char *interface, *mark; /* Another control socket, see direct.h. */
} Wifi;

static void wifi_disconnect(Wifi *wifi) {
    if (wifi->fd >= 0) close(wifi->fd);
    if (wifi->local[0]) unlink(wifi->local);
    wifi->fd = -1;
    wifi->local[0] = '\0';
}

static bool wifi_connect(Wifi *wifi) {
    const char *directory = getenv("FOS_WPA_DIR"), *runtime = getenv("FOS_RUNTIME_DIR");
    struct sockaddr_un local = {.sun_family = AF_UNIX}, remote = {.sun_family = AF_UNIX};
    if (snprintf(remote.sun_path, sizeof(remote.sun_path), "%s/%s", directory && *directory ? directory : "/run/fos/wpa", wifi->interface ? wifi->interface : "wlan0") >=
            (int)sizeof(remote.sun_path) ||
        snprintf(local.sun_path, sizeof(local.sun_path), "%s/%s-%d", runtime && *runtime ? runtime : "/tmp", wifi->mark ? wifi->mark : "wpa", (int)getpid()) >=
            (int)sizeof(local.sun_path) ||
        access(remote.sun_path, F_OK) != 0) return false;
    wifi->fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (wifi->fd < 0) return false;
    unlink(local.sun_path);
    if (bind(wifi->fd, (struct sockaddr *)&local, sizeof(local)) == 0) {
        snprintf(wifi->local, sizeof(wifi->local), "%s", local.sun_path);
        if (connect(wifi->fd, (struct sockaddr *)&remote, sizeof(remote)) == 0) return true;
    }
    wifi_disconnect(wifi);
    return false;
}

/* Send one command and wait for its answer. */
static bool wifi_ask(Wifi *wifi, const char *command, char *answer, size_t size) {
    answer[0] = '\0';
    if (wifi->fd < 0 && !wifi_connect(wifi)) return false;
    if (send(wifi->fd, command, strlen(command), MSG_NOSIGNAL) < 0) {
        wifi_disconnect(wifi);
        return false;
    }
    Uint64 deadline = SDL_GetTicks64() + 3000;
    while (SDL_GetTicks64() < deadline) {
        struct pollfd ready = {.fd = wifi->fd, .events = POLLIN};
        if (poll(&ready, 1, (int)(deadline - SDL_GetTicks64())) <= 0) break;
        ssize_t length = recv(wifi->fd, answer, size - 1, 0);
        if (length < 0) break;
        answer[length] = '\0';
        if (answer[0] != '<') return true; /* Skip unsolicited events. */
    }
    /* A late answer would be mistaken for the next one, so start over. */
    wifi_disconnect(wifi);
    return false;
}

static bool wifi_do(Wifi *wifi, const char *command) {
    char answer[64];
    return wifi_ask(wifi, command, answer, sizeof(answer)) && strncmp(answer, "OK", 2) == 0;
}

/* wpa_supplicant prints names with C style escapes. Returns the length in bytes. */
static int wifi_decode(const char *source, unsigned char *output, int size) {
    int length = 0;
    while (*source && length < size) {
        if (*source != '\\') {
            output[length++] = (unsigned char)*source++;
            continue;
        }
        ++source;
        unsigned value;
        if (*source == 'x' && sscanf(source + 1, "%2x", &value) == 1 && source[1] && source[2]) {
            output[length++] = (unsigned char)value;
            source += 3;
        } else if (*source) {
            output[length++] = *source == 'n' ? '\n' : *source == 't' ? '\t' : *source == 'r' ? '\r' :
                               *source == 'e' ? 27 : (unsigned char)*source;
            ++source;
        }
    }
    return length;
}

/* A printable version of the name: valid UTF-8 stays, anything else becomes a question mark. */
static void wifi_name(char *name, size_t size, const unsigned char *ssid, int length) {
    size_t used = 0;
    for (int i = 0; i < length && used + 5 < size;) {
        unsigned char c = ssid[i];
        int extra = c >= 0xf0 && c < 0xf5 ? 3 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xc2 && c < 0xe0 ? 1 : 0;
        bool valid = c >= 32 && c < 127;
        if (extra && i + extra < length) {
            valid = true;
            for (int k = 1; k <= extra; ++k) valid = valid && (ssid[i + k] & 0xc0) == 0x80;
        }
        if (!valid) {
            name[used++] = '?';
            ++i;
            continue;
        }
        for (int k = 0; k <= extra; ++k) name[used++] = (char)ssid[i++];
    }
    name[used] = '\0';
}

static int wifi_compare(const void *left, const void *right) {
    const WifiNetwork *a = left, *b = right;
    if (a->connected != b->connected) return a->connected ? -1 : 1;
    if ((a->signal <= -200) != (b->signal <= -200)) return a->signal <= -200 ? 1 : -1;
    if ((a->saved >= 0) != (b->saved >= 0)) return a->saved >= 0 ? -1 : 1;
    /* Coarse steps keep the order steady while the signal wobbles. */
    int bars = b->signal / 12 - a->signal / 12;
    return bars ? bars : strcmp(a->name, b->name);
}

static const char *wifi_field(const char *status, const char *key, char *value, size_t size) {
    size_t length = strlen(key);
    value[0] = '\0';
    for (const char *line = status; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        if (strncmp(line, key, length) != 0 || line[length] != '=') continue;
        snprintf(value, size, "%.*s", (int)strcspn(line + length + 1, "\n"), line + length + 1);
        break;
    }
    return value;
}

static WifiNetwork *wifi_find(WifiView *view, const unsigned char *ssid, int length) {
    for (int i = 0; i < view->count; ++i)
        if (view->networks[i].ssid_length == length && memcmp(view->networks[i].ssid, ssid, (size_t)length) == 0)
            return &view->networks[i];
    return NULL;
}

/* Split a tab separated line in place. */
static int wifi_split(char *line, char **fields, int limit) {
    int count = 0;
    while (line && count < limit) {
        fields[count++] = line;
        line = count < limit ? strchr(line, '\t') : NULL;
        if (line) *line++ = '\0';
    }
    return count;
}

static void wifi_read(Wifi *wifi, WifiView *view) {
    char answer[8192], value[160], *save = NULL, *fields[5];
    view->count = 0;
    view->current[0] = '\0';
    view->state = WIFI_OFF;
    if (!wifi_ask(wifi, "STATUS", answer, sizeof(answer))) return;
    view->state = WIFI_READY;
    unsigned char joined[32];
    int joined_length = 0;
    if (strcmp(wifi_field(answer, "wpa_state", value, sizeof(value)), "COMPLETED") == 0) {
        joined_length = wifi_decode(wifi_field(answer, "ssid", value, sizeof(value)), joined, sizeof(joined));
        wifi_name(view->current, sizeof(view->current), joined, joined_length);
    }
    if (wifi_ask(wifi, "SCAN_RESULTS", answer, sizeof(answer))) {
        char *line = strtok_r(answer, "\n", &save);
        while ((line = strtok_r(NULL, "\n", &save))) {
            unsigned char ssid[32];
            if (wifi_split(line, fields, 5) != 5) continue;
            int length = wifi_decode(fields[4], ssid, sizeof(ssid)), signal = atoi(fields[2]);
            if (!length || !ssid[0]) continue; /* Hidden network. */
            WifiNetwork *item = wifi_find(view, ssid, length);
            if (item && item->signal >= signal) continue;
            if (!item) {
                if (view->count == WIFI_LIMIT) continue;
                item = &view->networks[view->count++];
            }
            memset(item, 0, sizeof(*item));
            memcpy(item->ssid, ssid, (size_t)length);
            item->ssid_length = length;
            item->signal = signal;
            item->saved = -1;
            item->sae = strstr(fields[3], "SAE") != NULL;
            item->psk = strstr(fields[3], "PSK") != NULL;
            item->secure = strstr(fields[3], "WPA") || strstr(fields[3], "RSN") || strstr(fields[3], "WEP");
            item->unsupported = item->secure && !item->sae && !item->psk;
            wifi_name(item->name, sizeof(item->name), ssid, length);
        }
    }
    save = NULL;
    if (wifi_ask(wifi, "LIST_NETWORKS", answer, sizeof(answer))) {
        char *line = strtok_r(answer, "\n", &save);
        while ((line = strtok_r(NULL, "\n", &save))) {
            unsigned char ssid[32];
            if (wifi_split(line, fields, 4) != 4) continue;
            int length = wifi_decode(fields[1], ssid, sizeof(ssid));
            WifiNetwork *item = wifi_find(view, ssid, length);
            if (!item && view->count < WIFI_LIMIT) {
                /* Saved but out of range: listed so that it can be forgotten. */
                item = &view->networks[view->count++];
                memset(item, 0, sizeof(*item));
                memcpy(item->ssid, ssid, (size_t)length);
                item->ssid_length = length;
                item->signal = -200;
                item->secure = true;
                wifi_name(item->name, sizeof(item->name), ssid, length);
            }
            if (item) item->saved = atoi(fields[0]);
        }
    }
    if (wifi_ask(wifi, "GET country", answer, sizeof(answer)) && strlen(answer) == 2)
        snprintf(view->country, sizeof(view->country), "%.2s", answer);
    WifiNetwork *item = joined_length ? wifi_find(view, joined, joined_length) : NULL;
    if (item) item->connected = true;
    qsort(view->networks, (size_t)view->count, sizeof(view->networks[0]), wifi_compare);
}

static void wifi_publish(Wifi *wifi, const WifiView *view) {
    SDL_LockMutex(wifi->mutex);
    if (memcmp(&wifi->view, view, sizeof(*view)) != 0) {
        wifi->view = *view;
        SDL_AtomicAdd(&wifi->version, 1);
    }
    SDL_UnlockMutex(wifi->mutex);
}

/* A profile with this password is acceptable to wpa_supplicant. */
static bool wifi_secret_valid(const char *secret) {
    size_t length = strlen(secret);
    if (length == 64) return strspn(secret, "0123456789abcdefABCDEF") == 64;
    if (length < 8 || length > 63) return false;
    for (const char *c = secret; *c; ++c)
        if (*c < 32 || *c > 126) return false;
    return true;
}

static bool wifi_set(Wifi *wifi, int id, const char *key, const char *value) {
    char command[256];
    bool ok = snprintf(command, sizeof(command), "SET_NETWORK %d %s %s", id, key, value) < (int)sizeof(command) &&
              wifi_do(wifi, command);
    memset(command, 0, sizeof(command));
    return ok;
}

static int wifi_add(Wifi *wifi, const WifiNetwork *network, const char *secret) {
    char answer[64], value[160] = "", quoted[160];
    if (!wifi_ask(wifi, "ADD_NETWORK", answer, sizeof(answer)) || answer[0] < '0' || answer[0] > '9') return -1;
    int id = atoi(answer);
    for (int i = 0; i < network->ssid_length; ++i) snprintf(value + i * 2, 3, "%02x", network->ssid[i]);
    snprintf(quoted, sizeof(quoted), strlen(secret) == 64 ? "%s" : "\"%s\"", secret);
    bool ok = wifi_set(wifi, id, "ssid", value);
    if (!network->secure) {
        ok = ok && wifi_set(wifi, id, "key_mgmt", "NONE");
    } else if (network->psk) {
        ok = ok && wifi_set(wifi, id, "key_mgmt", "WPA-PSK") && wifi_set(wifi, id, "psk", quoted);
    } else {
        ok = ok && wifi_set(wifi, id, "key_mgmt", "SAE") && wifi_set(wifi, id, "ieee80211w", "2") &&
             wifi_set(wifi, id, "sae_password", quoted);
    }
    memset(quoted, 0, sizeof(quoted));
    if (ok) return id;
    snprintf(value, sizeof(value), "REMOVE_NETWORK %d", id);
    wifi_do(wifi, value);
    return -1;
}

static void wifi_join(Wifi *wifi, WifiView *view, const WifiRequest *request) {
    const WifiNetwork *network = &request->network;
    char command[64], answer[4096], value[160];
    /* A new password replaces the stored profile only once it has worked. */
    bool fresh = network->saved < 0 || request->secret[0];
    int id = fresh ? wifi_add(wifi, network, request->secret) : network->saved;
    if (id < 0) {
        snprintf(view->message, sizeof(view->message), T("%s ağına bağlanılamadı."), network->name);
        return;
    }
    view->state = WIFI_JOINING;
    snprintf(view->target, sizeof(view->target), "%s", network->name);
    view->message[0] = '\0';
    wifi_publish(wifi, view);

    snprintf(command, sizeof(command), "SELECT_NETWORK %d", id);
    bool joined = false, refused = false;
    if (wifi_do(wifi, command)) {
        Uint64 deadline = SDL_GetTicks64() + WIFI_JOIN_MS;
        while (!joined && !refused && SDL_GetTicks64() < deadline && !SDL_AtomicGet(&wifi->stopping)) {
            SDL_Delay(300);
            if (wifi_ask(wifi, "STATUS", answer, sizeof(answer)))
                joined = strcmp(wifi_field(answer, "wpa_state", value, sizeof(value)), "COMPLETED") == 0 &&
                         atoi(wifi_field(answer, "id", value, sizeof(value))) == id;
            if (joined || !wifi_ask(wifi, "LIST_NETWORKS", answer, sizeof(answer))) continue;
            for (char *save = NULL, *line = strtok_r(answer, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
                if (atoi(line) == id && line[0] >= '0' && line[0] <= '9') refused = strstr(line, "TEMP-DISABLED") != NULL;
        }
    }
    if (joined) {
        if (fresh && network->saved >= 0) {
            snprintf(command, sizeof(command), "REMOVE_NETWORK %d", network->saved);
            wifi_do(wifi, command);
        }
        snprintf(view->message, sizeof(view->message), T("%s ağına bağlandı."), network->name);
    } else {
        if (fresh) {
            snprintf(command, sizeof(command), "REMOVE_NETWORK %d", id);
            wifi_do(wifi, command);
        }
        snprintf(view->message, sizeof(view->message), refused && network->secure ?
                 T("%s: parola kabul edilmedi.") : T("%s ağına bağlanılamadı."), network->name);
    }
    /* Selecting one network switches the others off, so bring them back. */
    wifi_do(wifi, "ENABLE_NETWORK all");
    if (!joined) wifi_do(wifi, "REASSOCIATE");
    if ((joined || !fresh) && !wifi_do(wifi, "SAVE_CONFIG"))
        snprintf(view->message, sizeof(view->message), T("Bağlandı, ancak ağ kaydedilemedi."));
    view->target[0] = '\0';
}

static int wifi_thread(void *context) {
    Wifi *wifi = context;
    static WifiView view;
    Uint64 scan_at = 0;
    while (!SDL_AtomicGet(&wifi->stopping)) {
        SDL_LockMutex(wifi->mutex);
        WifiRequest request = wifi->request;
        memset(&wifi->request, 0, sizeof(wifi->request));
        SDL_UnlockMutex(wifi->mutex);

        char command[64];
        if (request.action == WIFI_JOIN) {
            wifi_join(wifi, &view, &request);
        } else if (request.action == WIFI_FORGET) {
            snprintf(command, sizeof(command), "REMOVE_NETWORK %d", request.network.saved);
            bool ok = wifi_do(wifi, command) && wifi_do(wifi, "SAVE_CONFIG");
            snprintf(view.message, sizeof(view.message), ok ? T("%s unutuldu.") : T("%s unutulamadı."), request.network.name);
        } else if (request.action == WIFI_COUNTRY) {
            snprintf(command, sizeof(command), "SET country %.2s", request.secret);
            bool ok = wifi_do(wifi, command) && wifi_do(wifi, "SAVE_CONFIG");
            snprintf(view.message, sizeof(view.message), ok ? T("Wi-Fi bölgesi değiştirildi.") : T("Wi-Fi bölgesi değiştirilemedi."));
        }
        memset(&request, 0, sizeof(request));

        bool visible = SDL_AtomicGet(&wifi->visible);
        wifi_read(wifi, &view);
        if (view.state == WIFI_OFF) {
            view.scanned = false;
            scan_at = 0;
        } else if (visible && SDL_GetTicks64() >= scan_at) {
            wifi_do(wifi, "SCAN");
            if (scan_at) view.scanned = true;
            scan_at = SDL_GetTicks64() + (scan_at ? 12000 : 4000);
        }
        if (view.count) view.scanned = true;
        wifi_publish(wifi, &view);

        SDL_LockMutex(wifi->mutex);
        if (!wifi->request.action && !SDL_AtomicGet(&wifi->stopping))
            SDL_CondWaitTimeout(wifi->wake, wifi->mutex, visible ? 1000 : 10000);
        SDL_UnlockMutex(wifi->mutex);
    }
    wifi_disconnect(wifi);
    return 0;
}

static bool wifi_start(Wifi *wifi) {
    wifi->fd = -1;
    wifi->mutex = SDL_CreateMutex();
    wifi->wake = SDL_CreateCond();
    if (wifi->mutex && wifi->wake) wifi->thread = SDL_CreateThread(wifi_thread, "fos-wifi", wifi);
    return wifi->thread != NULL;
}

static void wifi_stop(Wifi *wifi) {
    if (wifi->thread) {
        SDL_LockMutex(wifi->mutex);
        SDL_AtomicSet(&wifi->stopping, 1);
        SDL_CondSignal(wifi->wake);
        SDL_UnlockMutex(wifi->mutex);
        SDL_WaitThread(wifi->thread, NULL);
    }
    if (wifi->wake) SDL_DestroyCond(wifi->wake);
    if (wifi->mutex) SDL_DestroyMutex(wifi->mutex);
    memset(wifi, 0, sizeof(*wifi));
}

static void wifi_show(Wifi *wifi, bool visible) {
    if (!wifi->thread || SDL_AtomicGet(&wifi->visible) == visible) return;
    SDL_AtomicSet(&wifi->visible, visible);
    if (visible) SDL_CondSignal(wifi->wake);
}

static void wifi_request(Wifi *wifi, WifiAction action, const WifiNetwork *network, const char *secret) {
    if (!wifi->thread) return;
    SDL_LockMutex(wifi->mutex);
    wifi->request.action = action;
    if (network) wifi->request.network = *network;
    snprintf(wifi->request.secret, sizeof(wifi->request.secret), "%s", secret ? secret : "");
    SDL_CondSignal(wifi->wake);
    SDL_UnlockMutex(wifi->mutex);
}

#endif
