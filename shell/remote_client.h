#ifndef FOS_REMOTE_CLIENT_H
#define FOS_REMOTE_CLIENT_H

#include <SDL.h>
#include <poll.h>
#include "remote_protocol.h"

typedef struct {
    FosRemotePaths paths;
    FosRemoteFrame *frame;
    SDL_Surface *surface;
    int frame_fd;
    int input_fd;
    int lock_fd;
    bool owns_input;
    bool enabled;
    /* On a TV the same picture is copied for a viewer, and only while one is connected. */
    bool mirror;
    bool pending;
    Uint64 viewer_at;
    Uint64 copied_at;
    SDL_Texture *copy;
    bool typing; /* Deliver characters as text instead of shortcuts. */
} RemoteDisplay;

#define REMOTE_VIEWER_MS 3000 /* The server reports a viewer every second. */

static bool remote_watched(const RemoteDisplay *remote) {
    return remote->mirror && remote->viewer_at && SDL_GetTicks64() - remote->viewer_at < REMOTE_VIEWER_MS;
}

static void remote_close(RemoteDisplay *remote) {
    if (remote->surface) SDL_FreeSurface(remote->surface);
    if (remote->frame) munmap(remote->frame, sizeof(FosRemoteFrame));
    if (remote->owns_input) unlink(remote->paths.input);
    if (remote->input_fd >= 0) close(remote->input_fd);
    if (remote->frame_fd >= 0) close(remote->frame_fd);
    if (remote->lock_fd >= 0) close(remote->lock_fd);
    remote->surface = NULL;
    remote->frame = NULL;
    remote->input_fd = remote->frame_fd = remote->lock_fd = -1;
    remote->enabled = remote->owns_input = remote->mirror = false;
}

static bool remote_open(RemoteDisplay *remote) {
    memset(remote, 0, sizeof(*remote));
    remote->input_fd = remote->frame_fd = remote->lock_fd = -1;
    if (!fos_remote_paths(&remote->paths)) return false;
    remote->lock_fd = fos_remote_open_file(remote->paths.lock, O_CREAT | O_RDWR);
    if (remote->lock_fd < 0 || flock(remote->lock_fd, LOCK_EX | LOCK_NB) != 0) goto fail;

    remote->frame_fd = fos_remote_open_file(remote->paths.frame, O_CREAT | O_RDWR);
    if (remote->frame_fd < 0 || flock(remote->frame_fd, LOCK_EX) != 0) goto fail;
    struct stat status;
    if (fstat(remote->frame_fd, &status) != 0) goto fail;
    if (status.st_size != (off_t)sizeof(FosRemoteFrame) &&
        ftruncate(remote->frame_fd, sizeof(FosRemoteFrame)) != 0) goto fail;

    void *mapping = mmap(NULL, sizeof(FosRemoteFrame), PROT_READ | PROT_WRITE, MAP_SHARED, remote->frame_fd, 0);
    if (mapping == MAP_FAILED) goto fail;
    remote->frame = mapping;
    if (!fos_remote_valid(remote->frame)) {
        memset(remote->frame, 0, sizeof(FosRemoteFrame));
        remote->frame->magic = FOS_REMOTE_MAGIC;
        remote->frame->width = FOS_REMOTE_WIDTH;
        remote->frame->height = FOS_REMOTE_HEIGHT;
        remote->frame->stride = FOS_REMOTE_STRIDE;
    }
    flock(remote->frame_fd, LOCK_UN);

    remote->input_fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (remote->input_fd < 0) goto fail;
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    snprintf(address.sun_path, sizeof(address.sun_path), "%s", remote->paths.input);
    // The private runtime directory and exclusive shell lock allow stale socket recovery.
    unlink(remote->paths.input);
    if (bind(remote->input_fd, (struct sockaddr *)&address, sizeof(address)) != 0) goto fail;
    remote->owns_input = true;
    remote->surface = SDL_CreateRGBSurfaceWithFormat(0, FOS_REMOTE_WIDTH, FOS_REMOTE_HEIGHT, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!remote->surface) goto fail;
    remote->enabled = true;
    return true;

fail:
    remote_close(remote);
    return false;
}

static void remote_publish(RemoteDisplay *remote) {
    if ((!remote->enabled && !remote->mirror) || flock(remote->frame_fd, LOCK_EX) != 0) return;
    if (SDL_MUSTLOCK(remote->surface) && SDL_LockSurface(remote->surface) != 0) {
        flock(remote->frame_fd, LOCK_UN);
        return;
    }
    for (int y = 0; y < FOS_REMOTE_HEIGHT; ++y) {
        const unsigned char *source = (const unsigned char *)remote->surface->pixels + y * remote->surface->pitch;
        memcpy(remote->frame->pixels + (size_t)y * FOS_REMOTE_STRIDE, source, FOS_REMOTE_STRIDE);
    }
    if (SDL_MUSTLOCK(remote->surface)) SDL_UnlockSurface(remote->surface);
    remote->frame->sequence += 1;
    flock(remote->frame_fd, LOCK_UN);
}

static SDL_Keycode remote_keysym(uint32_t key) {
    if (key >= 0x30 && key <= 0x39) return SDLK_0 + (SDL_Keycode)(key - 0x30);
    switch (key) {
        case 0xff50: return SDLK_AC_HOME;
        case 0xff51: return SDLK_LEFT;
        case 0xff52: return SDLK_UP;
        case 0xff53: return SDLK_RIGHT;
        case 0xff54: return SDLK_DOWN;
        case 0xff0d: return SDLK_RETURN;
        case 0xff8d: return SDLK_KP_ENTER;
        case 0xff1b: return SDLK_ESCAPE;
        case 0xff08: return SDLK_BACKSPACE;
        case 0x20: return SDLK_SPACE;
        case 0xff67: return SDLK_MENU;
        case 0xff55: return SDLK_PAGEUP;
        case 0xff56: return SDLK_PAGEDOWN;
        case 0x2b: case 0x3d: case 0x1008ff13: return SDLK_VOLUMEUP;
        case 0x2d: case 0x1008ff11: return SDLK_VOLUMEDOWN;
        case 0x6d: case 0x4d: case 0x1008ff12: return SDLK_AUDIOMUTE;
        case 0x1008ff2a: return SDLK_POWER;
        default: return SDLK_UNKNOWN;
    }
}

static bool remote_wait(RemoteDisplay *remote, SDL_Event *event, int timeout) {
    struct pollfd input = {.fd = remote->input_fd, .events = POLLIN};
    int ready = poll(&input, 1, timeout);
    if (ready <= 0 || !(input.revents & POLLIN)) return false;
    uint32_t keysym;
    ssize_t length = recv(remote->input_fd, &keysym, sizeof(keysym), 0);
    if (length != sizeof(keysym)) return false;
    if (keysym == 0) {
        if (remote->mirror && !remote_watched(remote)) remote->pending = true;
        remote->viewer_at = SDL_GetTicks64();
        return false;
    }
    if (remote->typing && keysym >= 0x20 && keysym < 0x7f) {
        memset(event, 0, sizeof(*event));
        event->type = SDL_TEXTINPUT;
        event->text.text[0] = (char)keysym;
        return true;
    }
    uint32_t flags = keysym & (FOS_REMOTE_RELEASED | FOS_REMOTE_HELD | FOS_REMOTE_AGAIN);
    SDL_Keycode key = remote_keysym(keysym & ~flags);
    if (key == SDLK_UNKNOWN) return false;
    memset(event, 0, sizeof(*event));
    event->type = flags & FOS_REMOTE_RELEASED ? SDL_KEYUP : SDL_KEYDOWN;
    event->key.keysym.sym = key;
    event->key.state = flags & FOS_REMOTE_HELD ? SDL_PRESSED : SDL_RELEASED; /* See hold_key() */
    event->key.repeat = (flags & FOS_REMOTE_AGAIN) != 0;
    return true;
}

#endif
