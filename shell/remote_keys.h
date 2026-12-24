#ifndef FOS_REMOTE_KEYS_H
#define FOS_REMOTE_KEYS_H

/* Keys of USB and Bluetooth remotes that SDL does not know: OK, Exit, the channels, Info and the like. */
#include <SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define REMOTE_DEVICES 32

typedef struct {
    SDL_Thread *thread;
    SDL_atomic_t stopping;
} RemoteKeys;

static SDL_Keycode remote_key(int code) {
    switch (code) {
        case KEY_OK:
        case KEY_SELECT: return SDLK_RETURN;
        case KEY_EXIT: return SDLK_ESCAPE;
        case KEY_CHANNELUP: return SDLK_PAGEUP;
        case KEY_CHANNELDOWN: return SDLK_PAGEDOWN;
        case KEY_INFO:
        case KEY_OPTION:
        case KEY_SUBTITLE:
        case KEY_LANGUAGE: return SDLK_MENU;
        case KEY_VOICECOMMAND:
        case KEY_ASSISTANT: return SDLK_AC_SEARCH;
        /* The keys for the guide, the settings and all apps have no code in SDL. */
        case KEY_PROGRAM:
        case KEY_EPG:
        case KEY_TV: return SDLK_F13;
        case KEY_CONTROLPANEL:
        case KEY_SETUP: return SDLK_F14;
        case KEY_APPSELECT:
        case KEY_DASHBOARD: return SDLK_F15;
        case KEY_NEXT: return SDLK_AUDIONEXT;
        case KEY_PREVIOUS: return SDLK_AUDIOPREV;
        default: break;
    }
    if (code >= KEY_NUMERIC_0 && code <= KEY_NUMERIC_9) return SDLK_0 + (code - KEY_NUMERIC_0);
    return SDLK_UNKNOWN;
}

static int remote_device_open(int number) {
    char path[64], name[128] = "";
    unsigned char keys[KEY_MAX / 8 + 1] = {0};
    snprintf(path, sizeof(path), "/dev/input/event%d", number);
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    bool useful = false;
    ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
    bool known = ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0;
    /* Controllers for games have their own way in too, see pads.h. */
#define HAS(code) (keys[(code) / 8] >> (code) % 8 & 1)
    if (HAS(BTN_SOUTH) && HAS(BTN_EAST) && !HAS(KEY_ENTER) && !HAS(KEY_UP)) known = false;
#undef HAS
    if (known)
        for (int code = 0; code <= KEY_MAX; ++code)
            if (keys[code / 8] & 1 << code % 8 && remote_key(code) != SDLK_UNKNOWN) useful = true;
    /* The remote of the TV has its own way in, see cec_input.h. */
    if (useful && strncmp(name, "vc4-hdmi", 8) != 0) return fd;
    close(fd);
    return -1;
}

static int remote_keys_thread(void *context) {
    RemoteKeys *keys = context;
    struct pollfd devices[REMOTE_DEVICES + 1];
    for (int i = 0; i < REMOTE_DEVICES; ++i) devices[i] = (struct pollfd){.fd = remote_device_open(i), .events = POLLIN};
    devices[REMOTE_DEVICES] = (struct pollfd){.fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC), .events = POLLIN};
    if (devices[REMOTE_DEVICES].fd >= 0) inotify_add_watch(devices[REMOTE_DEVICES].fd, "/dev/input", IN_CREATE | IN_ATTRIB);
    while (!SDL_AtomicGet(&keys->stopping)) {
        int result = poll(devices, REMOTE_DEVICES + 1, 250);
        if (result < 0 && errno != EINTR) break;
        if (result <= 0) continue;
        for (int i = 0; i < REMOTE_DEVICES; ++i) {
            if (devices[i].fd < 0 || !devices[i].revents) continue;
            struct input_event event;
            ssize_t size;
            while ((size = read(devices[i].fd, &event, sizeof(event))) == (ssize_t)sizeof(event)) {
                SDL_Keycode key = event.type == EV_KEY ? remote_key(event.code) : SDLK_UNKNOWN;
                if (key == SDLK_UNKNOWN) continue;
                SDL_Event press = {0};
                press.type = event.value ? SDL_KEYDOWN : SDL_KEYUP;
                press.key.state = event.value ? SDL_PRESSED : SDL_RELEASED;
                press.key.repeat = event.value == 2;
                press.key.keysym.sym = key;
                SDL_PushEvent(&press);
            }
            if (size == 0 || (size < 0 && errno != EAGAIN && errno != EINTR)) {
                close(devices[i].fd);
                devices[i].fd = -1;
            }
        }
        if (devices[REMOTE_DEVICES].revents & POLLIN) {
            char changes[4096];
            while (read(devices[REMOTE_DEVICES].fd, changes, sizeof(changes)) > 0) {}
            for (int i = 0; i < REMOTE_DEVICES; ++i)
                if (devices[i].fd < 0) devices[i].fd = remote_device_open(i);
        }
    }
    for (int i = 0; i <= REMOTE_DEVICES; ++i)
        if (devices[i].fd >= 0) close(devices[i].fd);
    return 0;
}

static void remote_keys_start(RemoteKeys *keys) {
    keys->thread = SDL_CreateThread(remote_keys_thread, "fos-keys", keys);
}

static void remote_keys_stop(RemoteKeys *keys) {
    if (!keys->thread) return;
    SDL_AtomicSet(&keys->stopping, 1);
    SDL_WaitThread(keys->thread, NULL);
    keys->thread = NULL;
}
#endif
