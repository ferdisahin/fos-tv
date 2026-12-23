#include <arpa/inet.h>
#include <rfb/rfb.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "remote_protocol.h"

typedef struct {
    FosRemotePaths paths;
    int frame_fd;
    int input_fd;
    FosRemoteFrame *frame;
    uint64_t published;
} RemoteServer;

static volatile sig_atomic_t running = 1;

static void stop_signal(int signal_number) {
    (void)signal_number;
    running = 0;
}

static void keyboard(rfbBool down, rfbKeySym key, rfbClientPtr client) {
    /* Enter can be held for a menu, so the shell also hears of its release. */
    static rfbKeySym held;
    bool enter = key == 0xff0d || key == 0xff8d;
    if (!down && !enter) return;
    RemoteServer *server = client->screen->screenData;
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    snprintf(address.sun_path, sizeof(address.sun_path), "%s", server->paths.input);
    uint32_t keysym = key;
    if (enter) keysym |= !down ? FOS_REMOTE_RELEASED : held == key ? FOS_REMOTE_HELD | FOS_REMOTE_AGAIN : FOS_REMOTE_HELD;
    held = down ? key : 0;
    sendto(server->input_fd, &keysym, sizeof(keysym), MSG_DONTWAIT, (struct sockaddr *)&address, sizeof(address));
}

static void pointer_event(int buttons, int x, int y, rfbClientPtr client) {
    (void)buttons;
    (void)x;
    (void)y;
    (void)client;
}

static void clipboard(char *content, int length, rfbClientPtr client) {
    (void)content;
    (void)length;
    (void)client;
}

static bool map_frame(RemoteServer *server) {
    if (server->frame) return true;
    int fd = fos_remote_open_file(server->paths.frame, O_RDONLY);
    if (fd < 0) return false;
    struct stat status;
    if (fstat(fd, &status) != 0 || status.st_size != (off_t)sizeof(FosRemoteFrame)) {
        close(fd);
        return false;
    }
    void *data = mmap(NULL, sizeof(FosRemoteFrame), PROT_READ, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return false;
    }
    server->frame_fd = fd;
    server->frame = data;
    return true;
}

#define TILE_WIDTH 64
#define TILE_HEIGHT 16

static bool copy_tile(char *target, const unsigned char *source, int x, int y) {
    bool changed = false;
    for (int row = y; row < y + TILE_HEIGHT; ++row) {
        size_t offset = (size_t)row * FOS_REMOTE_STRIDE + (size_t)x * 4;
        if (!changed && memcmp(target + offset, source + offset, TILE_WIDTH * 4) == 0) continue;
        changed = true;
        memcpy(target + offset, source + offset, TILE_WIDTH * 4);
    }
    return changed;
}

static void update_frame(RemoteServer *server, rfbScreenInfoPtr screen) {
    if (!map_frame(server) || flock(server->frame_fd, LOCK_SH | LOCK_NB) != 0) return;
    bool changed = fos_remote_valid(server->frame) && server->frame->sequence != server->published;
    if (changed) {
        /* Send only the tiles that differ, so small animations stay smooth over the network. */
        for (int y = 0; y < FOS_REMOTE_HEIGHT; y += TILE_HEIGHT) {
            int first = -1;
            for (int x = 0; x <= FOS_REMOTE_WIDTH; x += TILE_WIDTH) {
                bool dirty = x < FOS_REMOTE_WIDTH && copy_tile(screen->frameBuffer, server->frame->pixels, x, y);
                if (dirty && first < 0) first = x;
                if (!dirty && first >= 0) {
                    rfbMarkRectAsModified(screen, first, y, x, y + TILE_HEIGHT);
                    first = -1;
                }
            }
        }
        server->published = server->frame->sequence;
    }
    flock(server->frame_fd, LOCK_UN);
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s port vnc-password-file\n", argv[0]);
        return 2;
    }
    char *end = NULL;
    long port = strtol(argv[1], &end, 10);
    if (!end || *end || port < 1024 || port > 65535) return 2;
    struct stat auth;
    if (lstat(argv[2], &auth) != 0 || !S_ISREG(auth.st_mode) || auth.st_uid != getuid() || (auth.st_mode & 0077) != 0) {
        fprintf(stderr, "VNC password file must be a private file owned by the display user.\n");
        return 2;
    }
    char *password = rfbDecryptPasswdFromFile(argv[2]);
    if (!password || !*password) {
        fprintf(stderr, "Cannot read VNC password.\n");
        free(password);
        return 2;
    }

    RemoteServer server = {.frame_fd = -1, .input_fd = -1};
    if (!fos_remote_paths(&server.paths)) return 1;
    server.input_fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (server.input_fd < 0) return 1;

    int rfb_argc = 1;
    char *rfb_argv[] = {argv[0], NULL};
    rfbScreenInfoPtr screen = rfbGetScreen(&rfb_argc, rfb_argv, FOS_REMOTE_WIDTH, FOS_REMOTE_HEIGHT, 8, 3, 4);
    if (!screen) return 1;
    screen->frameBuffer = calloc(1, FOS_REMOTE_BYTES);
    if (!screen->frameBuffer) return 1;
    screen->cursor = NULL; /* A TV has no pointer. */
    screen->desktopName = "FOS TV native display";
    screen->screenData = &server;
    screen->port = (int)port;
    screen->listenInterface = htonl(INADDR_LOOPBACK);
    screen->ipv6port = 0;
    screen->httpPort = 0;
    screen->http6Port = 0;
    screen->udpPort = 0;
    screen->serverFormat.bitsPerPixel = 32;
    screen->serverFormat.depth = 24;
    screen->serverFormat.bigEndian = FALSE;
    screen->serverFormat.trueColour = TRUE;
    screen->serverFormat.redMax = screen->serverFormat.greenMax = screen->serverFormat.blueMax = 255;
    screen->serverFormat.redShift = 16;
    screen->serverFormat.greenShift = 8;
    screen->serverFormat.blueShift = 0;
    screen->alwaysShared = TRUE;
    screen->dontDisconnect = TRUE;
    screen->permitFileTransfer = FALSE;
    screen->kbdAddEvent = keyboard;
    screen->ptrAddEvent = pointer_event;
    screen->setXCutText = clipboard;
    screen->deferUpdateTime = 5;
    char *passwords[] = {password, NULL};
    screen->authPasswdData = passwords;
    screen->passwordCheck = rfbCheckPasswordByList;
    screen->authPasswdFirstViewOnly = 1;

    signal(SIGINT, stop_signal);
    signal(SIGTERM, stop_signal);
    int result = 0;
    rfbInitServer(screen);
    if (screen->listenSock == RFB_INVALID_SOCKET) {
        fprintf(stderr, "Could not listen on loopback port %ld.\n", port);
        running = 0;
        result = 1;
    }
    if (running) printf("FOS_REMOTE_READY 127.0.0.1:%ld %dx%d\n", port, FOS_REMOTE_WIDTH, FOS_REMOTE_HEIGHT);
    fflush(stdout);
    struct sockaddr_un shell = {.sun_family = AF_UNIX};
    snprintf(shell.sun_path, sizeof(shell.sun_path), "%s", server.paths.input);
    time_t reported = 0;
    while (running && rfbIsActive(screen)) {
        /* Tell the shell that somebody is watching. */
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (screen->clientHead && now.tv_sec != reported) {
            const uint32_t viewer = 0;
            sendto(server.input_fd, &viewer, sizeof(viewer), MSG_DONTWAIT, (struct sockaddr *)&shell, sizeof(shell));
            reported = now.tv_sec;
        }
        update_frame(&server, screen);
        rfbProcessEvents(screen, 16000);
    }
    rfbShutdownServer(screen, TRUE);
    char *pixels = screen->frameBuffer;
    rfbScreenCleanup(screen);
    free(pixels);
    if (server.frame) munmap(server.frame, sizeof(FosRemoteFrame));
    if (server.frame_fd >= 0) close(server.frame_fd);
    close(server.input_fd);
    memset(password, 0, strlen(password));
    free(password);
    return result;
}
