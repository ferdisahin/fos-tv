#ifndef FOS_PADS_H
#define FOS_PADS_H

/*
 * Game controllers on USB and Bluetooth. In a game every controller belongs to a player. In the menus they
 * work like a remote control: the cross moves, the lower button is OK and the right one goes back.
 */
#include <SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#include "../sdk/fos_screen.h"

#define PADS_DEVICES 32
#define PADS_PLAYERS 8
#define PADS_REPEAT_FIRST 420
#define PADS_REPEAT_NEXT 130

/* The buttons by their place, in the order that the engines of the games use. */
enum { PAD_DOWN_BUTTON, PAD_LEFT_BUTTON, PAD_SELECT, PAD_START, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_RIGHT_BUTTON, PAD_UP_BUTTON, PAD_L, PAD_R, PAD_L2, PAD_R2, PAD_L3, PAD_R3, PAD_HOME };
#define PAD_BIT(button) (1u << (button))

typedef struct {
    int fd, player;
    char name[64];
    bool letters, nintendo; /* Its X is on the left. Its A is on the right. */
    int low[ABS_CNT], high[ABS_CNT];
    int right_x, right_y, left_trigger, right_trigger; /* Axes, or -1. */
    uint32_t pressed;       /* Real buttons. */
    int axis[ABS_CNT];
} Pad;

typedef struct {
    SDL_Thread *thread;
    SDL_atomic_t stopping;
    SDL_atomic_t playing; /* A game gets the buttons. */
    SDL_atomic_t version; /* Counts controllers that come and go. */
    SDL_mutex *mutex;
    /* Under the mutex */
    struct { bool there; char name[64]; uint32_t buttons, real, old; int stick[4], trigger[2]; } players[PADS_PLAYERS]; /* `real` are the buttons without the stick, `old` those that were for a menu. */
    int wire; /* A stream gets the controllers at once and not with the next picture. A file for the words, or 0. */
    int moved;
} Pads;

static bool pad_bit(const unsigned char *bits, int bit) {
    return bits[bit / 8] >> (bit % 8) & 1;
}

/* Which place a button has. `letters`: the names of the kernel mean X and Y and not up and left. */
static int pad_button(int code, bool letters) {
    static const signed char old[] = {PAD_UP_BUTTON, PAD_RIGHT_BUTTON, PAD_DOWN_BUTTON, PAD_LEFT_BUTTON, PAD_L, PAD_R, PAD_L2, PAD_R2, PAD_SELECT, PAD_START, PAD_L3, PAD_R3};
    if (code >= BTN_TRIGGER && code < BTN_TRIGGER + (int)sizeof(old)) return old[code - BTN_TRIGGER];
    switch (code) {
        case BTN_SOUTH: return PAD_DOWN_BUTTON;
        case BTN_EAST: return PAD_RIGHT_BUTTON;
        case BTN_NORTH: return letters ? PAD_LEFT_BUTTON : PAD_UP_BUTTON;
        case BTN_WEST: return letters ? PAD_UP_BUTTON : PAD_LEFT_BUTTON;
        case BTN_TL: return PAD_L;
        case BTN_TR: return PAD_R;
        case BTN_TL2: return PAD_L2;
        case BTN_TR2: return PAD_R2;
        case BTN_SELECT: return PAD_SELECT;
        case BTN_START: return PAD_START;
        case BTN_THUMBL: return PAD_L3;
        case BTN_THUMBR: return PAD_R3;
        case KEY_BACK: return PAD_SELECT; /* So says an older Xbox controller by Bluetooth. */
        case KEY_HOMEPAGE:
        case BTN_MODE: return PAD_HOME;
        case BTN_DPAD_UP: return PAD_UP;
        case BTN_DPAD_DOWN: return PAD_DOWN;
        case BTN_DPAD_LEFT: return PAD_LEFT;
        case BTN_DPAD_RIGHT: return PAD_RIGHT;
        default: return -1;
    }
}

/* From -32767 to 32767. The middle has some room, because sticks never rest exactly there. */
static int pad_axis(const Pad *pad, int axis) {
    if (axis < 0 || pad->high[axis] <= pad->low[axis]) return 0;
    double value = 2.0 * (pad->axis[axis] - pad->low[axis]) / ((double)pad->high[axis] - pad->low[axis]) - 1;
    return value > -0.12 && value < 0.12 ? 0 : (int)(SDL_clamp(value, -1, 1) * 32767);
}

static bool pad_trigger(const Pad *pad, int axis) {
    return axis >= 0 && pad->high[axis] > pad->low[axis] && (double)(pad->axis[axis] - pad->low[axis]) / ((double)pad->high[axis] - pad->low[axis]) > 0.35;
}

/* From 0 to 255. */
static int pad_pull(const Pad *pad, int axis) {
    if (axis < 0 || pad->high[axis] <= pad->low[axis]) return 0;
    int value = (int)(255.0 * (pad->axis[axis] - pad->low[axis]) / ((double)pad->high[axis] - pad->low[axis]));
    return value < 8 ? 0 : SDL_min(value, 255);
}

/* The buttons that are pressed, without the sticks. */
static uint32_t pad_real(const Pad *pad) {
    int hat_x = pad_axis(pad, ABS_HAT0X), hat_y = pad_axis(pad, ABS_HAT0Y);
    return pad->pressed | (hat_x < 0 ? PAD_BIT(PAD_LEFT) : 0) | (hat_x > 0 ? PAD_BIT(PAD_RIGHT) : 0) | (hat_y < 0 ? PAD_BIT(PAD_UP) : 0) | (hat_y > 0 ? PAD_BIT(PAD_DOWN) : 0);
}

/* All buttons, where the left stick counts as the cross. */
static uint32_t pad_state(const Pad *pad) {
    uint32_t state = pad->pressed;
    int x = pad_axis(pad, ABS_X), y = pad_axis(pad, ABS_Y), hat_x = pad_axis(pad, ABS_HAT0X), hat_y = pad_axis(pad, ABS_HAT0Y);
    if (x < -16000 || hat_x < 0) state |= PAD_BIT(PAD_LEFT);
    if (x > 16000 || hat_x > 0) state |= PAD_BIT(PAD_RIGHT);
    if (y < -16000 || hat_y < 0) state |= PAD_BIT(PAD_UP);
    if (y > 16000 || hat_y > 0) state |= PAD_BIT(PAD_DOWN);
    if (pad_trigger(pad, pad->left_trigger)) state |= PAD_BIT(PAD_L2);
    if (pad_trigger(pad, pad->right_trigger)) state |= PAD_BIT(PAD_R2);
    return state;
}

/* Where the second stick and the triggers are depends on the maker. */
static void pad_axes(Pad *pad, const unsigned char *axes) {
    pad->right_x = pad->right_y = pad->left_trigger = pad->right_trigger = -1;
    if (pad_bit(axes, ABS_GAS) || pad_bit(axes, ABS_BRAKE)) {
        pad->left_trigger = pad_bit(axes, ABS_BRAKE) ? ABS_BRAKE : -1;
        pad->right_trigger = pad_bit(axes, ABS_GAS) ? ABS_GAS : -1;
        if (pad_bit(axes, ABS_Z) && pad_bit(axes, ABS_RZ)) pad->right_x = ABS_Z, pad->right_y = ABS_RZ;
    } else if (pad_bit(axes, ABS_RX) && pad_bit(axes, ABS_RY)) {
        pad->right_x = ABS_RX;
        pad->right_y = ABS_RY;
        if (pad_bit(axes, ABS_Z) && pad_bit(axes, ABS_RZ)) pad->left_trigger = ABS_Z, pad->right_trigger = ABS_RZ;
    } else if (pad_bit(axes, ABS_Z) && pad_bit(axes, ABS_RZ)) pad->right_x = ABS_Z, pad->right_y = ABS_RZ;
}

static void pad_read_all(Pad *pad) {
    unsigned char keys[KEY_CNT / 8 + 1] = {0};
    pad->pressed = 0;
    if (ioctl(pad->fd, EVIOCGKEY(sizeof(keys)), keys) >= 0)
        for (int code = BTN_MISC; code < KEY_CNT; ++code) if (pad_bit(keys, code) && pad_button(code, pad->letters) >= 0) pad->pressed |= PAD_BIT(pad_button(code, pad->letters));
    for (int axis = 0; axis < ABS_CNT; ++axis) {
        struct input_absinfo info;
        if (pad->high[axis] > pad->low[axis] && ioctl(pad->fd, EVIOCGABS(axis), &info) >= 0) pad->axis[axis] = info.value;
    }
}

static bool pad_open(Pad *pad, int number) {
    char path[64];
    unsigned char keys[KEY_CNT / 8 + 1] = {0}, axes[ABS_CNT / 8 + 1] = {0};
    struct input_id id = {0};
    memset(pad, 0, sizeof(*pad));
    pad->player = -1;
    snprintf(path, sizeof(path), "/dev/input/event%d", number);
    pad->fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (pad->fd < 0) return false;
    if (ioctl(pad->fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0 || ioctl(pad->fd, EVIOCGBIT(EV_ABS, sizeof(axes)), axes) < 0 ||
        !(pad_bit(axes, ABS_X) || pad_bit(axes, ABS_HAT0X) || pad_bit(keys, BTN_DPAD_LEFT)) || !(pad_bit(keys, BTN_SOUTH) || pad_bit(keys, BTN_TRIGGER)) || pad_bit(keys, BTN_TOUCH)) {
        close(pad->fd);
        pad->fd = -1;
        return false;
    }
    ioctl(pad->fd, EVIOCGNAME(sizeof(pad->name) - 1), pad->name);
    ioctl(pad->fd, EVIOCGID, &id);
    /* The drivers for Sony and Nintendo go by the place of a button, all others by its letter. */
    pad->nintendo = id.vendor == 0x057e;
    pad->letters = id.vendor != 0x054c && id.vendor != 0x057e;
    for (int axis = 0; axis < ABS_CNT; ++axis) {
        struct input_absinfo info;
        if (!pad_bit(axes, axis) || ioctl(pad->fd, EVIOCGABS(axis), &info) < 0) continue;
        pad->low[axis] = info.minimum;
        pad->high[axis] = info.maximum;
        pad->axis[axis] = info.value;
    }
    pad_axes(pad, axes);
    pad_read_all(pad);
    return true;
}

static void pads_push(SDL_Keycode key, bool repeat) {
    SDL_Event press = {0};
    press.type = SDL_KEYDOWN;
    press.key.repeat = repeat;
    press.key.keysym.sym = key;
    SDL_PushEvent(&press);
}

static SDL_Keycode pad_menu_key(int button, bool nintendo) {
    switch (button) {
        case PAD_UP: return SDLK_UP;
        case PAD_DOWN: return SDLK_DOWN;
        case PAD_LEFT: return SDLK_LEFT;
        case PAD_RIGHT: return SDLK_RIGHT;
        case PAD_START: return SDLK_RETURN;
        case PAD_DOWN_BUTTON: return nintendo ? SDLK_ESCAPE : SDLK_RETURN;
        case PAD_RIGHT_BUTTON: return nintendo ? SDLK_RETURN : SDLK_ESCAPE;
        case PAD_UP_BUTTON:
        case PAD_SELECT: return SDLK_MENU;
        case PAD_L: return SDLK_PAGEUP;
        case PAD_R: return SDLK_PAGEDOWN;
        case PAD_HOME: return SDLK_AC_HOME;
        default: return SDLK_UNKNOWN;
    }
}

/* Tells the stream how a controller is. With the mutex. */
static void pads_wire(const Pads *pads, int player) {
    ScreenPacket packet = {.kind = SCREEN_DO};
    const int *stick = pads->players[player].stick, *trigger = pads->players[player].trigger;
    if (pads->wire <= 0) return;
    int length = snprintf(packet.text, sizeof(packet.text), "pad %d %x %d %d %d %d %d %d", player, pads->players[player].real & ~pads->players[player].old & 0xffff, trigger[0], trigger[1], stick[0], stick[1], stick[2], stick[3]);
    send(pads->wire, &packet, SCREEN_HEAD + (size_t)length, MSG_NOSIGNAL | MSG_DONTWAIT);
}

/* What a controller has sent together. */
static void pads_whole(Pads *pads, const Pad *pad) {
    SDL_LockMutex(pads->mutex);
    pads->players[pad->player].real = pad_real(pad);
    pads->players[pad->player].old &= pads->players[pad->player].real;
    pads->players[pad->player].trigger[0] = pad_pull(pad, pad->left_trigger);
    pads->players[pad->player].trigger[1] = pad_pull(pad, pad->right_trigger);
    ++pads->moved;
    pads_wire(pads, pad->player);
    SDL_UnlockMutex(pads->mutex);
}

/* From now on a stream gets them, or with 0 no more. Returns which players there are. */
static unsigned pads_connect(Pads *pads, int wire) {
    unsigned there = 0;
    if (!pads->mutex) return there;
    SDL_LockMutex(pads->mutex);
    pads->wire = wire;
    for (int i = 0; i < PADS_PLAYERS; ++i) if (pads->players[i].there) {
        there |= 1u << i;
        if (wire > 0) pads->players[i].old = pads->players[i].real;
        pads_wire(pads, i);
    }
    SDL_UnlockMutex(pads->mutex);
    return there;
}

/* Tell the interface or the game about a controller. `before` is what was pressed until now. */
static void pads_turn(Pads *pads, const Pad *pad, uint32_t before) {
    const uint32_t both = PAD_BIT(PAD_START) | PAD_BIT(PAD_SELECT);
    uint32_t state = pad_state(pad), fresh = state & ~before;
    SDL_LockMutex(pads->mutex);
    pads->players[pad->player].buttons = state;
    const int axes[4] = {ABS_X, ABS_Y, pad->right_x, pad->right_y};
    for (int i = 0; i < 4; ++i) pads->players[pad->player].stick[i] = pad_axis(pad, axes[i]);
    SDL_UnlockMutex(pads->mutex);
    if (SDL_AtomicGet(&pads->playing)) {
        /* Not all controllers have a button in the middle. */
        if (fresh & PAD_BIT(PAD_HOME) || ((fresh & both) && (state & both) == both)) pads_push(SDLK_MENU, false);
        return;
    }
    for (int button = 0; button <= PAD_HOME; ++button) {
        SDL_Keycode key = fresh & PAD_BIT(button) ? pad_menu_key(button, pad->nintendo) : SDLK_UNKNOWN;
        if (key != SDLK_UNKNOWN) pads_push(key, false);
    }
}

static void pads_leave(Pads *pads, Pad *pad) {
    close(pad->fd);
    pad->fd = -1;
    if (pad->player < 0) return;
    SDL_LockMutex(pads->mutex);
    memset(&pads->players[pad->player], 0, sizeof(pads->players[0]));
    SDL_UnlockMutex(pads->mutex);
    SDL_AtomicAdd(&pads->version, 1);
    if (SDL_AtomicGet(&pads->playing)) pads_push(SDLK_MENU, false); /* The battery is empty: the game waits. */
}

static void pads_join(Pads *pads, Pad *pad) {
    SDL_LockMutex(pads->mutex);
    for (int i = 0; i < PADS_PLAYERS && pad->player < 0; ++i) if (!pads->players[i].there) {
        pad->player = i;
        pads->players[i].there = true;
        SDL_strlcpy(pads->players[i].name, pad->name, sizeof(pads->players[i].name));
    }
    SDL_UnlockMutex(pads->mutex);
    if (pad->player < 0) {
        close(pad->fd);
        pad->fd = -1;
        return;
    }
    fprintf(stderr, "FOS_PAD player=%d %s\n", pad->player + 1, pad->name);
    SDL_AtomicAdd(&pads->version, 1);
}

static int pads_thread(void *context) {
    static Pad list[PADS_DEVICES];
    static struct pollfd waits[PADS_DEVICES + 1];
    Pads *pads = context;
    SDL_Keycode held = SDLK_UNKNOWN;
    Uint64 repeat_at = 0;
    for (int i = 0; i < PADS_DEVICES; ++i) if (pad_open(&list[i], i)) pads_join(pads, &list[i]);
    int watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (watch >= 0) inotify_add_watch(watch, "/dev/input", IN_CREATE | IN_ATTRIB);
    while (!SDL_AtomicGet(&pads->stopping)) {
        for (int i = 0; i < PADS_DEVICES; ++i) waits[i] = (struct pollfd){.fd = list[i].fd, .events = POLLIN};
        waits[PADS_DEVICES] = (struct pollfd){.fd = watch, .events = POLLIN};
        int result = poll(waits, PADS_DEVICES + 1, held != SDLK_UNKNOWN ? 30 : 250);
        if (result < 0 && errno != EINTR) break;
        for (int i = 0; result > 0 && i < PADS_DEVICES; ++i) {
            Pad *pad = &list[i];
            if (pad->fd < 0 || !waits[i].revents) continue;
            struct input_event event;
            ssize_t size;
            while ((size = read(pad->fd, &event, sizeof(event))) == (ssize_t)sizeof(event)) {
                if (event.type == EV_SYN && event.code == SYN_REPORT) {
                    pads_whole(pads, pad);
                    continue;
                }
                uint32_t before = pad_state(pad);
                if (event.type == EV_SYN && event.code == SYN_DROPPED) pad_read_all(pad);
                else if (event.type == EV_ABS && event.code < ABS_CNT) pad->axis[event.code] = event.value;
                else if (event.type == EV_KEY && pad_button(event.code, pad->letters) >= 0) {
                    uint32_t bit = PAD_BIT(pad_button(event.code, pad->letters));
                    if (event.value == 1) pad->pressed |= bit;
                    else if (event.value == 0) pad->pressed &= ~bit;
                } else continue;
                pads_turn(pads, pad, before);
            }
            if (size == 0 || (size < 0 && errno != EAGAIN && errno != EINTR)) pads_leave(pads, pad);
        }
        /* The cross goes on in the menus while it is held. */
        SDL_Keycode now = SDLK_UNKNOWN;
        for (int i = 0; i < PADS_DEVICES && now == SDLK_UNKNOWN; ++i) {
            uint32_t state = list[i].fd >= 0 ? pad_state(&list[i]) : 0;
            for (int button = PAD_UP; button <= PAD_RIGHT; ++button) if (state & PAD_BIT(button)) now = pad_menu_key(button, false);
        }
        if (SDL_AtomicGet(&pads->playing)) now = SDLK_UNKNOWN;
        if (now != held) repeat_at = SDL_GetTicks64() + PADS_REPEAT_FIRST;
        else if (now != SDLK_UNKNOWN && SDL_GetTicks64() >= repeat_at) {
            pads_push(now, true);
            repeat_at = SDL_GetTicks64() + PADS_REPEAT_NEXT;
        }
        held = now;
        if (result > 0 && waits[PADS_DEVICES].revents & POLLIN) {
            char changes[4096];
            while (read(watch, changes, sizeof(changes)) > 0) {}
            for (int i = 0; i < PADS_DEVICES; ++i) if (list[i].fd < 0 && pad_open(&list[i], i)) pads_join(pads, &list[i]);
        }
    }
    for (int i = 0; i < PADS_DEVICES; ++i) if (list[i].fd >= 0) close(list[i].fd);
    if (watch >= 0) close(watch);
    return 0;
}

static bool pads_start(Pads *pads) {
    pads->mutex = SDL_CreateMutex();
    if (pads->mutex) pads->thread = SDL_CreateThread(pads_thread, "fos-pads", pads);
    return pads->thread != NULL;
}

static void pads_stop(Pads *pads) {
    SDL_AtomicSet(&pads->stopping, 1);
    if (pads->thread) SDL_WaitThread(pads->thread, NULL);
    if (pads->mutex) SDL_DestroyMutex(pads->mutex);
    memset(pads, 0, sizeof(*pads));
}

/* How many there are, and the name of the first one. */
static int pads_count(Pads *pads, char *name, size_t size) {
    int count = 0;
    if (!pads->mutex) return 0;
    SDL_LockMutex(pads->mutex);
    for (int i = PADS_PLAYERS - 1; i >= 0; --i) if (pads->players[i].there) {
        ++count;
        SDL_utf8strlcpy(name, pads->players[i].name, size);
    }
    SDL_UnlockMutex(pads->mutex);
    return count;
}

#endif
