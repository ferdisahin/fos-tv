#ifndef FOS_CEC_INPUT_H
#define FOS_CEC_INPUT_H

#include <SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/cec.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

typedef struct {
    int fd;
    SDL_Thread *thread;
    SDL_atomic_t stopping;
    bool claimed;
    bool announce; /* Ask the TV to show this input once an address is given. */
    bool active;   /* The TV shows this input. */
    __u16 physical;
    __u8 logical;
    SDL_atomic_t answered; /* 1 if the TV accepts messages, -1 if it refuses them. */
    Uint64 asked_at;
    int heard;
    bool remembered;
    int asked_power;     /* The TV keeps asking a device that it shows. */
    Uint64 power_at;
    Uint64 claim_at;     /* Take over unless another device says that it is shown. */
} CecInput;

static SDL_Keycode cec_key(unsigned int command) {
    if (command >= 0x20 && command <= 0x29) return SDLK_0 + (SDL_Keycode)(command - 0x20);
    switch (command) {
        case CEC_OP_UI_CMD_SELECT: return SDLK_RETURN;
        case CEC_OP_UI_CMD_UP: return SDLK_UP;
        case CEC_OP_UI_CMD_DOWN: return SDLK_DOWN;
        case CEC_OP_UI_CMD_LEFT: return SDLK_LEFT;
        case CEC_OP_UI_CMD_RIGHT: return SDLK_RIGHT;
        case CEC_OP_UI_CMD_BACK: return SDLK_ESCAPE;
        case CEC_OP_UI_CMD_CHANNEL_UP: return SDLK_PAGEUP;
        case CEC_OP_UI_CMD_CHANNEL_DOWN: return SDLK_PAGEDOWN;
        case CEC_OP_UI_CMD_VOLUME_UP: return SDLK_VOLUMEUP;
        case CEC_OP_UI_CMD_VOLUME_DOWN: return SDLK_VOLUMEDOWN;
        case CEC_OP_UI_CMD_MUTE: return SDLK_AUDIOMUTE;
        case CEC_OP_UI_CMD_DEVICE_ROOT_MENU:
        case CEC_OP_UI_CMD_CONTENTS_MENU:
        case CEC_OP_UI_CMD_MEDIA_TOP_MENU: return SDLK_HOME;
        case CEC_OP_UI_CMD_PLAY:
        case CEC_OP_UI_CMD_PLAY_FUNCTION: return SDLK_AUDIOPLAY;
        case CEC_OP_UI_CMD_PAUSE:
        case CEC_OP_UI_CMD_PAUSE_PLAY_FUNCTION: return SDLK_PAUSE;
        case CEC_OP_UI_CMD_STOP:
        case CEC_OP_UI_CMD_STOP_FUNCTION: return SDLK_AUDIOSTOP;
        case CEC_OP_UI_CMD_REWIND:
        case CEC_OP_UI_CMD_SKIP_BACKWARD: return SDLK_LEFT;
        case CEC_OP_UI_CMD_FAST_FORWARD:
        case CEC_OP_UI_CMD_SKIP_FORWARD: return SDLK_RIGHT;
        default: return SDLK_UNKNOWN;
    }
}

static int cec_probe(void) {
    int found = 0;
    for (int i = 0; i < 8; ++i) {
        char path[32];
        snprintf(path, sizeof(path), "/dev/cec%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        struct cec_caps caps = {0};
        __u16 physical = CEC_PHYS_ADDR_INVALID;
        if (ioctl(fd, CEC_ADAP_G_CAPS, &caps) == 0 && ioctl(fd, CEC_ADAP_G_PHYS_ADDR, &physical) == 0) {
            printf("FOS_CEC_PROBE %s driver=%s adapter=%s capabilities=0x%x physical=%04x connected=%s\n",
                   path, caps.driver, caps.name, caps.capabilities, physical,
                   physical != CEC_PHYS_ADDR_INVALID ? "yes" : "no");
            ++found;
        }
        close(fd);
    }
    return found ? 0 : 1;
}

/* What the TV wants to know before it passes on the keys of its remote. Returns false when there is nothing to answer. */
static bool cec_answer(CecInput *input, const struct cec_msg *message, struct cec_msg *answer) {
    const __u8 *data = message->msg;
    const __u8 from = data[0] >> 4;
    memset(answer, 0, sizeof(*answer));
    if (message->len < 2) return false;
    __u16 address = message->len >= 4 ? (__u16)(data[2] << 8 | data[3]) : CEC_PHYS_ADDR_INVALID;
    bool asked = false;
    answer->msg[0] = (__u8)(input->logical << 4 | from);
    switch (data[1]) {
        case CEC_MSG_USER_CONTROL_PRESSED:
            input->active = true; /* Keys are sent to the shown device only. */
            return false;
        case CEC_MSG_GIVE_DEVICE_POWER_STATUS: {
            Uint64 now = SDL_GetTicks64();
            input->asked_power = now - input->power_at < 15000 ? input->asked_power + 1 : 1;
            input->power_at = now;
            answer->msg[1] = CEC_MSG_REPORT_POWER_STATUS;
            answer->msg[2] = CEC_OP_POWER_STATUS_ON;
            answer->len = 3;
            return true;
        }
        case CEC_MSG_MENU_REQUEST:
            answer->msg[1] = CEC_MSG_MENU_STATUS;
            answer->msg[2] = CEC_OP_MENU_STATE_ACTIVATED;
            answer->len = 3;
            return true;
        case CEC_MSG_ACTIVE_SOURCE:
            input->active = address == input->physical;
            input->claim_at = 0;
            input->asked_power = 0;
            return false;
        case CEC_MSG_ROUTING_CHANGE:
            if (message->len < 6) return false;
            address = (__u16)(data[4] << 8 | data[5]);
            asked = input->active = address == input->physical;
            break;
        case CEC_MSG_SET_STREAM_PATH:
            asked = input->active = address == input->physical;
            break;
        case CEC_MSG_REQUEST_ACTIVE_SOURCE:
            asked = input->active;
            break;
        default:
            return false;
    }
    if (!asked) return false;
    answer->msg[0] = (__u8)(input->logical << 4 | CEC_LOG_ADDR_BROADCAST);
    answer->msg[1] = CEC_MSG_ACTIVE_SOURCE;
    answer->msg[2] = (__u8)(input->physical >> 8);
    answer->msg[3] = (__u8)input->physical;
    answer->len = 4;
    return true;
}

static void cec_path(char *path, size_t size, const char *name) {
    const char *directory = getenv("FOS_RUNTIME_DIR");
    snprintf(path, size, "%s/%s", directory && *directory ? directory : "/run/fos-tv", name);
}

/* Say that this device is shown and that its menu takes the keys of the remote. */
static bool cec_show(CecInput *input) {
    struct cec_msg source = {.len = 4}, menu = {.len = 3};
    source.msg[0] = (__u8)(input->logical << 4 | CEC_LOG_ADDR_BROADCAST);
    source.msg[1] = CEC_MSG_ACTIVE_SOURCE;
    source.msg[2] = (__u8)(input->physical >> 8);
    source.msg[3] = (__u8)input->physical;
    menu.msg[0] = (__u8)(input->logical << 4 | CEC_LOG_ADDR_TV);
    menu.msg[1] = CEC_MSG_MENU_STATUS;
    menu.msg[2] = CEC_OP_MENU_STATE_ACTIVATED;
    input->claim_at = 0;
    if (ioctl(input->fd, CEC_TRANSMIT, &source) != 0) return false;
    ioctl(input->fd, CEC_TRANSMIT, &menu);
    input->active = true;
    return true;
}

/* A restart of the shell must not forget that the TV shows it. */
static void cec_remember(CecInput *input) {
    char path[512];
    if (input->active == input->remembered) return;
    input->remembered = input->active;
    cec_path(path, sizeof(path), "cec-active");
    if (input->active) {
        int file = open(path, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
        if (file >= 0) close(file);
    } else unlink(path);
}

/*
 * The TV keeps asking for the power state of the device that it shows. If it does so while nobody
 * claims to be shown, the keys of the remote go nowhere. Ask first, so that nothing is taken from another device.
 */
static void cec_claim(CecInput *input) {
    Uint64 now = SDL_GetTicks64();
    if (input->active || !input->logical) return;
    if (input->claim_at) {
        if (now < input->claim_at) return;
        input->asked_power = 0;
        if (cec_show(input)) fprintf(stderr, "FOS_CEC_CLAIMED\n");
    } else if (input->asked_power >= 3) {
        struct cec_msg question = {.len = 2};
        question.msg[0] = (__u8)(input->logical << 4 | CEC_LOG_ADDR_BROADCAST);
        question.msg[1] = CEC_MSG_REQUEST_ACTIVE_SOURCE;
        if (ioctl(input->fd, CEC_TRANSMIT, &question) == 0) input->claim_at = now + 2500;
    }
}

/* Wake the TV and show this input. Once per start of the system, so that a restart of the shell
   does not take the picture from another device. */
static void cec_announce(CecInput *input) {
    char path[512];
    cec_path(path, sizeof(path), "cec-announced");
    int marker = open(path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    input->announce = false;
    if (marker < 0) {
        cec_path(path, sizeof(path), "cec-active");
        if (access(path, F_OK) == 0) cec_show(input);
        return;
    }
    close(marker);
    struct cec_msg view = {.len = 2};
    view.msg[0] = (__u8)(input->logical << 4 | CEC_LOG_ADDR_TV);
    view.msg[1] = CEC_MSG_IMAGE_VIEW_ON;
    if (ioctl(input->fd, CEC_TRANSMIT, &view) != 0 || !cec_show(input)) return;
    fprintf(stderr, "FOS_CEC_ANNOUNCED\n");
}

static void cec_address(CecInput *input, __u16 physical, unsigned int mask) {
    input->physical = physical;
    if (!mask || physical == CEC_PHYS_ADDR_INVALID) return;
    for (__u8 i = 0; i < 15; ++i) if (mask & (1u << i)) input->logical = i;
    input->asked_at = 0;
}

/* Ask the TV who it is, until it answers. Many TVs refuse everything while HDMI-CEC is switched off in their menu. */
static void cec_ask(CecInput *input) {
    Uint64 now = SDL_GetTicks64();
    if (!input->logical || (input->asked_at && now - input->asked_at < (SDL_AtomicGet(&input->answered) > 0 ? 60000 : 5000))) return;
    struct cec_msg question = {.len = 2};
    question.msg[0] = (__u8)(input->logical << 4 | CEC_LOG_ADDR_TV);
    question.msg[1] = CEC_MSG_GIVE_DEVICE_VENDOR_ID;
    ioctl(input->fd, CEC_TRANSMIT, &question);
    input->asked_at = now ? now : 1;
}

/* The result of a message to the TV. */
static void cec_sent(CecInput *input, const struct cec_msg *message) {
    if ((message->msg[0] & 15) != CEC_LOG_ADDR_TV || message->len < 2) return;
    int answered = message->tx_status & CEC_TX_STATUS_OK ? 1 : -1;
    if (SDL_AtomicSet(&input->answered, answered) != answered) fprintf(stderr, "FOS_CEC_TV answers=%s\n", answered > 0 ? "yes" : "no");
    if (answered > 0 && input->announce) cec_announce(input);
}

static int cec_thread(void *context) {
    CecInput *input = context;
    struct pollfd descriptor = {.fd = input->fd, .events = POLLIN | POLLPRI};
    SDL_Keycode held = SDLK_UNKNOWN;
    Uint64 held_at = 0;
    while (!SDL_AtomicGet(&input->stopping)) {
        int result = poll(&descriptor, 1, 250);
        if (result < 0 && errno == EINTR) continue;
        if (result < 0 || (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))) break;
        cec_ask(input);
        cec_claim(input);
        cec_remember(input);
        if (result == 0) continue;
        if (descriptor.revents & POLLPRI) {
            struct cec_event event;
            memset(&event, 0, sizeof(event));
            while (ioctl(input->fd, CEC_DQEVENT, &event) == 0) {
                if (event.event != CEC_EVENT_STATE_CHANGE) continue;
                fprintf(stderr, "FOS_CEC_STATE physical=%04x logical_mask=%04x\n",
                        event.state_change.phys_addr, event.state_change.log_addr_mask);
                cec_address(input, event.state_change.phys_addr, event.state_change.log_addr_mask);
            }
        }
        if (!(descriptor.revents & POLLIN)) continue;
        for (int i = 0; i < 16; ++i) {
            struct cec_msg message = {0}, answer;
            if (ioctl(input->fd, CEC_RECEIVE, &message) != 0) break;
            if (message.tx_status) cec_sent(input, &message);
            if (!(message.rx_status & CEC_RX_STATUS_OK)) continue;
            if (message.len > 1 && input->heard < 200) {
                ++input->heard;
                fprintf(stderr, "FOS_CEC_HEARD %02x %02x %02x\n", message.msg[0], message.msg[1], message.len > 2 ? message.msg[2] : 0);
            }
            bool reply = cec_answer(input, &message, &answer);
            if (reply && answer.msg[1] == CEC_MSG_ACTIVE_SOURCE) reply = !cec_show(input);
            if (reply && ioctl(input->fd, CEC_TRANSMIT, &answer) != 0)
                fprintf(stderr, "FOS_CEC_ANSWER_FAILED %s\n", strerror(errno));
            bool released = message.len > 1 && message.msg[1] == CEC_MSG_USER_CONTROL_RELEASED;
            if (!released && (message.len < 3 || message.msg[1] != CEC_MSG_USER_CONTROL_PRESSED)) continue;
            /* A key that stays down comes again and again, at least twice a second. */
            Uint64 now = SDL_GetTicks64();
            SDL_Keycode key = released ? held : cec_key(message.msg[2]);
            bool again = !released && key == held && now - held_at < 600;
            held = released ? SDLK_UNKNOWN : key;
            held_at = now;
            if (key == SDLK_UNKNOWN) continue;
            SDL_Event event = {0};
            event.key.repeat = again;
            event.type = released ? SDL_KEYUP : SDL_KEYDOWN;
            event.key.state = SDL_PRESSED;
            event.key.keysym.sym = key;
            SDL_PushEvent(&event);
        }
    }
    return 0;
}

static void cec_stop(CecInput *input) {
    if (input->thread) {
        SDL_AtomicSet(&input->stopping, 1);
        SDL_WaitThread(input->thread, NULL);
    }
    if (input->fd >= 0) {
        if (input->claimed) {
            struct cec_log_addrs current = {0};
            if (ioctl(input->fd, CEC_ADAP_G_LOG_ADDRS, &current) == 0 &&
                strncmp(current.osd_name, "FOS TV", sizeof(current.osd_name)) == 0) {
                struct cec_log_addrs clear = {0};
                ioctl(input->fd, CEC_ADAP_S_LOG_ADDRS, &clear);
            }
        }
        close(input->fd);
    }
    input->fd = -1;
    input->thread = NULL;
    input->claimed = false;
}

static bool cec_start(CecInput *input, const char *path) {
    input->fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (input->fd < 0) return false;
    struct cec_caps caps = {0};
    __u16 physical = CEC_PHYS_ADDR_INVALID;
    if (ioctl(input->fd, CEC_ADAP_G_CAPS, &caps) != 0 ||
        ioctl(input->fd, CEC_ADAP_G_PHYS_ADDR, &physical) != 0 ||
        physical == CEC_PHYS_ADDR_INVALID || !(caps.capabilities & CEC_CAP_LOG_ADDRS) ||
        !(caps.capabilities & CEC_CAP_TRANSMIT)) goto fail;

    __u32 mode = CEC_MODE_INITIATOR | CEC_MODE_FOLLOWER;
    if (ioctl(input->fd, CEC_S_MODE, &mode) != 0) goto fail;
    struct cec_log_addrs addresses = {0};
    if (ioctl(input->fd, CEC_ADAP_G_LOG_ADDRS, &addresses) != 0) goto fail;
    if (addresses.num_log_addrs > 0) {
        // Do not replace another application or generate duplicate kernel RC input.
        if (strncmp(addresses.osd_name, "FOS TV", sizeof(addresses.osd_name)) != 0) goto fail;
        /* Left by an earlier shell. Start over, so that the TV meets this device again. */
        struct cec_log_addrs clear = {0};
        if (ioctl(input->fd, CEC_ADAP_S_LOG_ADDRS, &clear) != 0) goto fail;
        memset(&addresses, 0, sizeof(addresses));
    }
    {
        addresses.cec_version = CEC_OP_CEC_VERSION_1_4;
        addresses.num_log_addrs = 1;
        addresses.vendor_id = 0xd83add; /* Raspberry Pi. Some TVs ignore a device without one. */
        addresses.primary_device_type[0] = CEC_OP_PRIM_DEVTYPE_PLAYBACK;
        addresses.log_addr_type[0] = CEC_LOG_ADDR_TYPE_PLAYBACK;
        addresses.all_device_types[0] = CEC_OP_ALL_DEVTYPE_PLAYBACK;
        snprintf(addresses.osd_name, sizeof(addresses.osd_name), "FOS TV");
        if (ioctl(input->fd, CEC_ADAP_S_LOG_ADDRS, &addresses) != 0) goto fail;
        input->claimed = true;
    }
    input->announce = true;
    input->active = false;
    input->physical = physical;
    input->logical = 0;
    SDL_AtomicSet(&input->answered, 0);
    SDL_AtomicSet(&input->stopping, 0);
    input->thread = SDL_CreateThread(cec_thread, "fos-cec", input);
    if (!input->thread) goto fail;
    fprintf(stderr, "FOS_CEC_REQUESTED device=%s physical=%04x\n", path, physical);
    return true;

fail:
    cec_stop(input);
    return false;
}

#endif
