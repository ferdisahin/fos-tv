#ifndef FOS_DIRECT_H
#define FOS_DIRECT_H

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <signal.h>
#include <spawn.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include "wifi.h"

/*
 * Wi-Fi Direct for Miracast, while FOS Cast is open. Android and Windows make a connection of their own to the TV,
 * beside the one to the home network. This says that there is a display here, asks the viewer about every device
 * that wants to connect, and gives the address of the device to the app once there is one.
 */

typedef enum { DIRECT_OFF, DIRECT_READY, DIRECT_ASKING, DIRECT_JOINING, DIRECT_JOINED } DirectState;
typedef enum { DIRECT_OFTEN, DIRECT_SELDOM, DIRECT_SILENT } DirectPace;
typedef enum { DIRECT_NOTHING, DIRECT_YES, DIRECT_END } DirectOrder;

typedef struct {
    DirectState state;
    char name[80];
    char address[16];
    int port;
    int failures; /* Goes up with each connection that did not come about. */
} DirectView;

typedef struct {
    SDL_mutex *mutex;
    SDL_Thread *thread;
    SDL_atomic_t stopping, pace, order, version;
    DirectView view; /* Guarded by the mutex. */
    char device[33];
    /* The rest belongs to the thread. */
    Wifi ask, events;
    DirectView now;
    char peer[18], trusted[18], refused[18], group[IFNAMSIZ], files[108];
    Uint64 until, listen_at, refused_until;
    pid_t dhcp;
} Direct;

static bool direct_mac(const char *text, char *mac) {
    unsigned part[6];
    int length = 0;
    mac[0] = '\0';
    if (sscanf(text, "%2x:%2x:%2x:%2x:%2x:%2x%n", &part[0], &part[1], &part[2], &part[3], &part[4], &part[5], &length) != 6 || length != 17) return false;
    memcpy(mac, text, 17);
    mac[17] = '\0';
    return strspn(mac, "0123456789abcdefABCDEF:") == 17;
}

/* The port for the picture, from what the device says about itself: number, length and content of each part, as hex. */
static int direct_port(const char *parts) {
    unsigned id, length, port;
    while (sscanf(parts, "%2x%4x", &id, &length) == 2 && strlen(parts) >= 6 + (size_t)length * 2) {
        if (id == 0 && length >= 6 && sscanf(parts + 10, "%4x", &port) == 1 && port) return (int)port;
        parts += 6 + length * 2;
    }
    return 7236;
}

static bool direct_address(const char *interface, const char *address, const char *mask) {
    int file = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    struct ifreq request = {0};
    struct sockaddr_in *value = (struct sockaddr_in *)&request.ifr_addr;
    bool ok = file >= 0;
    SDL_strlcpy(request.ifr_name, interface, sizeof(request.ifr_name));
    value->sin_family = AF_INET;
    ok = ok && inet_pton(AF_INET, address, &value->sin_addr) == 1 && ioctl(file, SIOCSIFADDR, &request) == 0;
    ok = ok && inet_pton(AF_INET, mask, &value->sin_addr) == 1 && ioctl(file, SIOCSIFNETMASK, &request) == 0;
    if (file >= 0) close(file);
    return ok;
}

/* udhcpc starts the shell with this for an address. It gets no route and no name server: the internet stays where it is. */
static int direct_lease(const char *what) {
    const char *interface = getenv("interface"), *ip = getenv("ip"), *mask = getenv("subnet"), *server = getenv("serverid"), *path = getenv("FOS_DIRECT_LEASE");
    if ((strcmp(what, "bound") != 0 && strcmp(what, "renew") != 0) || !interface || strncmp(interface, "p2p-", 4) != 0 || !ip || !server) return 0;
    if (!direct_address(interface, ip, mask ? mask : "255.255.255.0")) return 1;
    FILE *file = fopen(path, "we");
    if (!file) return 1;
    fprintf(file, "%s\n", server);
    return fclose(file) == 0 ? 0 : 1;
}

static void direct_publish(Direct *direct) {
    SDL_LockMutex(direct->mutex);
    if (memcmp(&direct->view, &direct->now, sizeof(direct->view)) != 0) {
        direct->view = direct->now;
        SDL_AtomicAdd(&direct->version, 1);
    }
    SDL_UnlockMutex(direct->mutex);
}

static void direct_dhcp_stop(Direct *direct) {
    if (direct->dhcp > 0) {
        kill(direct->dhcp, SIGKILL);
        while (waitpid(direct->dhcp, NULL, 0) < 0 && errno == EINTR) {}
    }
    direct->dhcp = 0;
    if (direct->files[0]) unlink(direct->files);
}

static bool direct_dhcp(Direct *direct, char *const arguments[]) {
    extern char **environ;
    posix_spawn_file_actions_t files;
    if (posix_spawn_file_actions_init(&files) != 0) return false;
    posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    if (!getenv("FOS_APP_DEBUG")) posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    bool ok = posix_spawnp(&direct->dhcp, arguments[0], &files, NULL, arguments, environ) == 0;
    posix_spawn_file_actions_destroy(&files);
    if (!ok) direct->dhcp = 0;
    return ok;
}

/* A network that the home does not use. */
static int direct_subnet(void) {
    struct ifaddrs *list;
    int subnet = 77;
    if (getifaddrs(&list) != 0) return subnet;
    for (struct ifaddrs *entry = list; entry; entry = entry->ifa_next) {
        if (!entry->ifa_addr || entry->ifa_addr->sa_family != AF_INET) continue;
        if (ntohl(((struct sockaddr_in *)entry->ifa_addr)->sin_addr.s_addr) >> 8 == (192u << 16 | 168u << 8 | 77u)) subnet = 78;
    }
    freeifaddrs(list);
    return subnet;
}

/* This side has made the network: the device gets the only address there is. */
static bool direct_serve(Direct *direct) {
    char own[16];
    int subnet = direct_subnet();
    snprintf(own, sizeof(own), "192.168.%d.1", subnet);
    FILE *file = fopen(direct->files, "we");
    if (!file) return false;
    fprintf(file, "start 192.168.%d.2\nend 192.168.%d.2\ninterface %s\nmax_leases 1\nlease_file /dev/null\npidfile /dev/null\noption subnet 255.255.255.0\noption lease 3600\n", subnet, subnet, direct->group);
    if (fclose(file) != 0 || !direct_address(direct->group, own, "255.255.255.0")) return false;
    char *arguments[] = {"udhcpd", "-f", direct->files, NULL};
    if (!direct_dhcp(direct, arguments)) return false;
    snprintf(direct->now.address, sizeof(direct->now.address), "192.168.%d.2", subnet);
    return true;
}

/* The device has made the network, and gives an address. */
static bool direct_request(Direct *direct) {
    static char self[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (length <= 0) return false;
    self[length] = '\0';
    unlink(direct->files);
    char *arguments[] = {"udhcpc", "-f", "-t", "10", "-T", "1", "-A", "2", "-i", direct->group, "-s", self, NULL};
    return direct_dhcp(direct, arguments);
}

static void direct_ready(Direct *direct) {
    const int failures = direct->now.failures;
    direct_dhcp_stop(direct);
    memset(&direct->now, 0, sizeof(direct->now));
    direct->now.failures = failures;
    direct->now.state = DIRECT_READY;
    direct->peer[0] = direct->group[0] = '\0';
    direct->listen_at = 0;
}

static void direct_leave(Direct *direct) {
    char command[64];
    if (direct->group[0]) {
        snprintf(command, sizeof(command), "P2P_GROUP_REMOVE %s", direct->group);
        wifi_do(&direct->ask, command);
    } else if (direct->now.state == DIRECT_JOINING) wifi_do(&direct->ask, "P2P_CANCEL");
    direct_ready(direct);
}

static void direct_failed(Direct *direct) {
    direct_leave(direct);
    ++direct->now.failures;
}

static void direct_join(Direct *direct) {
    char command[80];
    /* The middle: phones want the TV to make the network, and Windows does it itself. */
    snprintf(command, sizeof(command), "P2P_CONNECT %s pbc go_intent=7", direct->peer);
    snprintf(direct->trusted, sizeof(direct->trusted), "%s", direct->peer);
    direct->now.state = DIRECT_JOINING;
    direct->until = SDL_GetTicks64() + 60000;
    if (!wifi_do(&direct->ask, command)) direct_failed(direct);
}

/* A device knocks. */
static void direct_knock(Direct *direct, const char *mac, const char *name) {
    static char answer[4096];
    char command[40], value[600];
    if (direct->now.state != DIRECT_READY || SDL_AtomicGet(&direct->pace) == DIRECT_SILENT ||
        (strcmp(mac, direct->refused) == 0 && SDL_GetTicks64() < direct->refused_until)) return;
    snprintf(command, sizeof(command), "P2P_PEER %s", mac);
    if (!wifi_ask(&direct->ask, command, answer, sizeof(answer))) answer[0] = '\0';
    direct->now.port = direct_port(wifi_field(answer, "wfd_subelems", value, sizeof(value)));
    if (!name[0]) name = wifi_field(answer, "device_name", value, sizeof(value));
    unsigned char plain[79];
    int length = wifi_decode(name, plain, sizeof(plain));
    wifi_name(direct->now.name, sizeof(direct->now.name), plain, length);
    snprintf(direct->peer, sizeof(direct->peer), "%s", mac);
    direct->now.state = DIRECT_ASKING;
    direct->until = SDL_GetTicks64() + 60000;
    if (strcmp(mac, direct->trusted) == 0) direct_join(direct);
}

static void direct_event(Direct *direct, char *text) {
    char mac[18], name[160] = "", kind[16], interface[IFNAMSIZ];
    if (text[0] == '<' && strchr(text, '>')) text = strchr(text, '>') + 1;
#define SAYS(word) (strncmp(text, word, sizeof(word) - 1) == 0)
    if (SAYS("P2P-PROV-DISC-PBC-REQ ") || SAYS("P2P-GO-NEG-REQUEST ")) {
        char *start = strstr(text, " name='"), *end = start ? strstr(start + 7, "' config_methods") : NULL, *device = strstr(text, " p2p_dev_addr=");
        if (end) snprintf(name, sizeof(name), "%.*s", (int)(end - start - 7), start + 7);
        if (direct_mac(device && (!start || device < start) ? device + 14 : strchr(text, ' ') + 1, mac)) direct_knock(direct, mac, name);
    } else if (SAYS("P2P-GROUP-STARTED ") && sscanf(text + 18, "%15s %15s", interface, kind) == 2) {
        if (direct->now.state != DIRECT_JOINING || direct->group[0]) return;
        snprintf(direct->group, sizeof(direct->group), "%s", interface);
        direct->until = SDL_GetTicks64() + 20000;
        if (strcmp(kind, "GO") == 0) {
            if (direct_serve(direct)) direct->now.state = DIRECT_JOINED;
            else direct_failed(direct);
        } else if (!direct_request(direct)) direct_failed(direct);
    } else if (SAYS("P2P-GROUP-REMOVED ") && sscanf(text + 18, "%15s", interface) == 1) {
        if (direct->group[0] && strcmp(interface, direct->group) == 0) direct_ready(direct);
    } else if (SAYS("P2P-GO-NEG-FAILURE") || SAYS("P2P-GROUP-FORMATION-FAILURE")) {
        if (direct->now.state == DIRECT_JOINING) direct_failed(direct);
    }
#undef SAYS
}

static void direct_orders(Direct *direct) {
    char command[40];
    DirectOrder order = (DirectOrder)SDL_AtomicSet(&direct->order, DIRECT_NOTHING);
    if (order == DIRECT_YES && direct->now.state == DIRECT_ASKING) direct_join(direct);
    else if (order == DIRECT_END) {
        if (direct->now.state == DIRECT_ASKING) {
            snprintf(command, sizeof(command), "P2P_REJECT %s", direct->peer);
            wifi_do(&direct->ask, command);
            snprintf(direct->refused, sizeof(direct->refused), "%s", direct->peer);
            direct->refused_until = SDL_GetTicks64() + 30000;
        }
        if (direct->now.state == DIRECT_JOINED) SDL_Delay(300); /* The app says goodbye to the device. */
        if (direct->now.state > DIRECT_READY) direct_leave(direct);
    }
}

static void direct_times(Direct *direct) {
    Uint64 now = SDL_GetTicks64();
    if (direct->now.state == DIRECT_JOINING && direct->group[0] && !direct->now.address[0]) {
        char address[16] = "";
        FILE *file = fopen(direct->files, "re");
        struct in_addr value;
        if (file) {
            if (fscanf(file, "%15s", address) == 1 && inet_pton(AF_INET, address, &value) == 1) {
                snprintf(direct->now.address, sizeof(direct->now.address), "%s", address);
                direct->now.state = DIRECT_JOINED;
            }
            fclose(file);
        }
    }
    if (direct->now.state == DIRECT_ASKING && now > direct->until) direct_leave(direct);
    if (direct->now.state == DIRECT_JOINING && now > direct->until) direct_failed(direct);
    /* While it listens for devices, the Wi-Fi is a third slower. So it does that three seconds in four on the page of
     * FOS Cast, two in eight in the menus, and never while something plays. */
    if (direct->now.state == DIRECT_READY) {
        DirectPace pace = (DirectPace)SDL_AtomicGet(&direct->pace);
        if (pace == DIRECT_OFTEN && direct->listen_at > now + 4000) direct->listen_at = now;
        if (pace == DIRECT_SILENT) {
            if (direct->listen_at) wifi_do(&direct->ask, "P2P_STOP_FIND");
            direct->listen_at = 0;
        } else if (now >= direct->listen_at) {
            wifi_do(&direct->ask, pace == DIRECT_OFTEN ? "P2P_LISTEN 3" : "P2P_LISTEN 2");
            direct->listen_at = now + (pace == DIRECT_OFTEN ? 4000 : 8000);
        }
    }
}

static bool direct_begin(Direct *direct) {
    char command[80];
    direct->ask = (Wifi){.fd = -1, .interface = "p2p-dev-wlan0", .mark = "p2p"};
    direct->events = (Wifi){.fd = -1, .interface = "p2p-dev-wlan0", .mark = "p2p-events"};
    if (!wifi_connect(&direct->ask) || !wifi_connect(&direct->events) || !wifi_do(&direct->events, "ATTACH")) return false;
    snprintf(command, sizeof(command), "SET device_name %s", direct->device);
    /* A television. A display that takes a picture now, without copy protection, and with 300 Mbit/s at most. */
    return wifi_do(&direct->ask, "P2P_FLUSH") && wifi_do(&direct->ask, command) && wifi_do(&direct->ask, "SET device_type 7-0050F204-1") &&
           wifi_do(&direct->ask, "SET config_methods virtual_push_button") && wifi_do(&direct->ask, "SET wifi_display 1") &&
           wifi_do(&direct->ask, "WFD_SUBELEM_SET 0 000600111c44012c");
}

static int direct_thread(void *context) {
    Direct *direct = context;
    static char text[4096];
    /* Again after a while, because Wi-Fi may be off or not up yet. */
    while (!SDL_AtomicGet(&direct->stopping)) {
        if (!direct_begin(direct)) {
            wifi_disconnect(&direct->events);
            wifi_disconnect(&direct->ask);
            for (int i = 0; i < 50 && !SDL_AtomicGet(&direct->stopping); ++i) SDL_Delay(100);
            continue;
        }
        direct_ready(direct);
        while (!SDL_AtomicGet(&direct->stopping)) {
            struct pollfd wait = {.fd = direct->events.fd, .events = POLLIN};
            direct_orders(direct);
            direct_times(direct);
            direct_publish(direct);
            if (direct->ask.fd < 0) break; /* Wi-Fi was switched off. */
            if (poll(&wait, 1, 150) <= 0) continue;
            ssize_t length = recv(direct->events.fd, text, sizeof(text) - 1, 0);
            if (length < 0) break;
            text[length] = '\0';
            direct_event(direct, text);
        }
        if (direct->ask.fd >= 0) {
            direct_leave(direct);
            wifi_do(&direct->ask, "P2P_STOP_FIND");
            wifi_do(&direct->ask, "SET wifi_display 0");
        }
        direct_dhcp_stop(direct);
        if (direct->events.fd >= 0) wifi_do(&direct->events, "DETACH");
        wifi_disconnect(&direct->events);
        wifi_disconnect(&direct->ask);
        memset(&direct->now, 0, sizeof(direct->now));
        direct_publish(direct);
    }
    return 0;
}

static void direct_start(Direct *direct, const char *name) {
    const char *runtime = getenv("FOS_RUNTIME_DIR");
    memset(direct, 0, sizeof(*direct));
    SDL_utf8strlcpy(direct->device, name, sizeof(direct->device));
    snprintf(direct->files, sizeof(direct->files), "%s/direct-%d", runtime && *runtime ? runtime : "/tmp", (int)getpid());
    setenv("FOS_DIRECT_LEASE", direct->files, 1);
    direct->mutex = SDL_CreateMutex();
    if (direct->mutex) direct->thread = SDL_CreateThread(direct_thread, "fos-direct", direct);
}

static void direct_stop(Direct *direct) {
    SDL_AtomicSet(&direct->stopping, 1);
    if (direct->thread) SDL_WaitThread(direct->thread, NULL);
    if (direct->mutex) SDL_DestroyMutex(direct->mutex);
    memset(direct, 0, sizeof(*direct));
}

static void direct_order(Direct *direct, DirectOrder order) {
    SDL_AtomicSet(&direct->order, order);
}

/* True when something is new. */
static bool direct_look(Direct *direct, DirectView *view, int *version) {
    if (!direct->thread || SDL_AtomicGet(&direct->version) == *version) return false;
    SDL_LockMutex(direct->mutex);
    *version = SDL_AtomicGet(&direct->version);
    *view = direct->view;
    SDL_UnlockMutex(direct->mutex);
    return true;
}

#endif
