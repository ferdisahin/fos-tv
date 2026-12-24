#ifndef FOS_APP_SCREEN_H
#define FOS_APP_SCREEN_H

/*
 * Apps that draw their own pictures, for now the browser. Such an app brings a file system of its own, in one
 * file. It runs there without rights and sees few devices: the graphics processor and the video decoder, but no
 * screen, no remote control, no sound output and no files of the system. Its pictures, its sound and the keys go
 * through sockets, see sdk/fos_screen.h.
 */

#include <glob.h>
#include <linux/loop.h>
#include <sched.h>
#include <spawn.h>
#include <stdatomic.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <sys/wait.h>
#include "../sdk/fos_screen.h"
#include "app_run.h"
#include "gpu_video.h"
#include "sounds.h"

#define SCREEN_IMAGE "system.img"
#define SCREEN_PROGRAM "/usr/bin/fos-screen"
#define SCREEN_STREAMS 6
#define SCREEN_PERIOD 480

/* In the child process: the system of the app */

static bool box_failed(const char *step) {
    fprintf(stderr, "FOS_SCREEN_BOX %s: %s\n", step, strerror(errno));
    return false;
}

static void box_modules(void) {
    extern char **environ;
    static const char *const names[] = {"loop", "squashfs"};
    for (int i = 0; i < 2; ++i) {
        pid_t child;
        char *arguments[] = {"modprobe", "-q", (char *)names[i], NULL};
        if (posix_spawn(&child, "/sbin/modprobe", NULL, NULL, arguments, environ) == 0) while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {}
    }
}

/* The device goes away by itself with the last use of the file system. */
static bool box_image(const char *image, const char *place) {
    int file = open(image, O_RDONLY | O_CLOEXEC | O_NOFOLLOW), control = open("/dev/loop-control", O_RDWR | O_CLOEXEC);
    bool ok = false;
    for (int attempt = 0; file >= 0 && control >= 0 && !ok && attempt < 8; ++attempt) {
        char name[32];
        int number = ioctl(control, LOOP_CTL_GET_FREE);
        if (number < 0) break;
        snprintf(name, sizeof(name), "/dev/loop%d", number);
        int device = open(name, O_RDONLY | O_CLOEXEC);
        struct loop_config config = {.fd = (uint32_t)file, .info = {.lo_flags = LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR}};
        if (device >= 0 && ioctl(device, LOOP_CONFIGURE, &config) == 0) {
            ok = mount(name, place, "squashfs", MS_RDONLY | MS_NOSUID | MS_NODEV, NULL) == 0;
            if (!ok) attempt = 8;
        } else if (device >= 0 && errno != EBUSY) attempt = 8;
        int error = errno;
        if (device >= 0) close(device);
        errno = error;
    }
    int error = errno;
    if (file >= 0) close(file);
    if (control >= 0) close(control);
    errno = error;
    return ok || box_failed("image");
}

static void box_device(const char *name, uid_t user, bool all) {
    char from[80], to[80];
    struct stat status;
    if (snprintf(from, sizeof(from), "/dev/%s", name) >= (int)sizeof(from) || stat(from, &status) != 0 || !S_ISCHR(status.st_mode)) return;
    snprintf(to, sizeof(to), "dev/%s", name);
    if (mknod(to, S_IFCHR | 0600, status.st_rdev) == 0) {
        if (all) chmod(to, 0666);
        else if (chown(to, user, user) != 0) box_failed(name);
    }
}

/* A decoder is found by its name, because the numbers depend on the board. */
static void box_decoders(uid_t user) {
    glob_t found;
    if (glob("/sys/class/video4linux/video*/name", 0, NULL, &found) != 0) return;
    for (size_t i = 0; i < found.gl_pathc; ++i) {
        char name[64] = "", device[32];
        int file = open(found.gl_pathv[i], O_RDONLY | O_CLOEXEC);
        ssize_t count = file >= 0 ? read(file, name, sizeof(name) - 1) : 0;
        if (file >= 0) close(file);
        if (count <= 0 || !strstr(name, "codec-decode") || sscanf(found.gl_pathv[i], "/sys/class/video4linux/%31[^/]", device) != 1) continue;
        box_device(device, user, false);
    }
    globfree(&found);
}

static bool box_enter(const char *directory, const char *data, uid_t user) {
    char image[PATH_MAX];
    glob_t cards;
    const char *root = "/run/fos/screen";
    if (snprintf(image, sizeof(image), "%s/" SCREEN_IMAGE, directory) >= (int)sizeof(image)) return false;
    mkdir("/run/fos", 0755);
    mkdir(root, 0755);
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) return box_failed("private");
    if (!box_image(image, root) || chdir(root) != 0) return false;
    if (mount("tmpfs", "dev", "tmpfs", MS_NOSUID | MS_NOEXEC, "mode=755,size=64k") != 0) return box_failed("dev");
    if (mkdir("dev/shm", 0755) != 0 || mkdir("dev/dri", 0755) != 0 || mkdir("dev/pts", 0755) != 0 || symlink("/proc/self/fd", "dev/fd") != 0) return box_failed("dev");
    if (mount("tmpfs", "dev/shm", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=1777,size=40%") != 0 ||
        mount("devpts", "dev/pts", "devpts", MS_NOSUID | MS_NOEXEC, "newinstance,ptmxmode=0666,mode=600") != 0 || symlink("pts/ptmx", "dev/ptmx") != 0) return box_failed("dev");
    static const char *const plain[] = {"null", "zero", "full", "random", "urandom", "tty"};
    for (size_t i = 0; i < sizeof(plain) / sizeof(plain[0]); ++i) box_device(plain[i], user, true);
    box_device("dri/renderD128", user, false);
    /* The card that belongs to the graphics processor. The one with the screens is another. */
    if (glob("/sys/class/drm/renderD128/device/drm/card*", 0, NULL, &cards) == 0) {
        for (size_t i = 0; i < cards.gl_pathc; ++i) {
            char name[32], screens[PATH_MAX];
            glob_t connectors;
            snprintf(name, sizeof(name), "dri/%.20s", strrchr(cards.gl_pathv[i], '/') + 1);
            snprintf(screens, sizeof(screens), "%s/card*-*", cards.gl_pathv[i]);
            if (glob(screens, 0, NULL, &connectors) == 0) globfree(&connectors);
            else box_device(name, user, false);
        }
        globfree(&cards);
    }
    box_decoders(user);
    if (mount("proc", "proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL) != 0) return box_failed("proc");
    if (mount("sysfs", "sys", "sysfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL) != 0) return box_failed("sys");
    if (mount("tmpfs", "tmp", "tmpfs", MS_NOSUID | MS_NODEV, "mode=1777,size=30%") != 0 ||
        mount("tmpfs", "run", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=755,size=16m") != 0) return box_failed("tmp");
    if (mkdir("run/web", 0700) != 0 || chown("run/web", user, user) != 0) return box_failed("run");
    if (mount(data, "data", NULL, MS_BIND, NULL) != 0 || mount(NULL, "data", NULL, MS_REMOUNT | MS_BIND | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL) != 0) return box_failed("data");
    /* Letters that the app does not have, such as Chinese. */
    if (access("usr/share/fonts/system", F_OK) == 0 && access("/usr/share/fonts", F_OK) == 0) mount("/usr/share/fonts", "usr/share/fonts/system", NULL, MS_BIND, NULL);
    if (mount("/etc/resolv.conf", "etc/resolv.conf", NULL, MS_BIND, NULL) != 0) box_failed("names");
    return true;
}

static bool box_leave_host(void) {
    if (syscall(SYS_pivot_root, ".", ".") != 0 || umount2(".", MNT_DETACH) != 0 || chdir("/") != 0) return box_failed("root");
    return true;
}

/* The socket for sound is made here, where the app cannot put another one in its place, and handed to FOS. */
static bool box_sound(const char *path, uid_t user) {
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    int port = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    snprintf(address.sun_path, sizeof(address.sun_path), "%s", path);
    if (port < 0 || bind(port, (struct sockaddr *)&address, sizeof(address)) != 0 || listen(port, 8) != 0) return box_failed("sound");
    if (geteuid() == 0 && chown(path, user, user) != 0) return box_failed("sound");
    char control[CMSG_SPACE(sizeof(int))] = {0};
    uint32_t head[5] = {SCREEN_READY};
    struct iovec part = {head, sizeof(head)};
    struct msghdr message = {.msg_iov = &part, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof(control)};
    struct cmsghdr *header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(header), &port, sizeof(port));
    bool ok = sendmsg(SCREEN_SOCKET, &message, MSG_NOSIGNAL) > 0;
    close(port);
    return ok || box_failed("sound");
}

/* fos-shell --screen ID */
static int screen_main(const char *id) {
    char root[PATH_MAX - 64], data[PATH_MAX], directory[PATH_MAX], zone[80] = "TZ=";
    if (!app_id_valid(id) || !apps_root(root, sizeof(root)) || !app_data(id, data, sizeof(data)) ||
        snprintf(directory, sizeof(directory), "%s/%s", root, id) >= (int)sizeof(directory) || geteuid() != 0) return 3;
    for (int fd = SCREEN_SOCKET + 1; fd < 1024; ++fd) close(fd);
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    uid_t user = app_user(id);
    box_modules();
    if (unshare(CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWIPC | CLONE_NEWUTS) != 0) return box_failed("unshare"), 3;
    pid_t child = fork();
    if (child < 0) return 3;
    if (child) {
        /* All processes of the app end with its first one, and that ends with this one. */
        int status = 0;
        close(SCREEN_SOCKET);
        while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
        return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    }
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (!box_enter(directory, data, user) || !box_leave_host() || !box_sound("/run/web/" SCREEN_SOUND, user)) return 3;
    /* When the memory runs out, the app goes first and not the interface. */
    int score = open("/proc/self/oom_score_adj", O_WRONLY | O_CLOEXEC);
    if (score >= 0) {
        if (write(score, "600", 3) != 3) box_failed("score");
        close(score);
    }
    setrlimit(RLIMIT_CORE, &(struct rlimit){0, 0});
    setrlimit(RLIMIT_NOFILE, &(struct rlimit){4096, 4096});
    if (setgroups(0, NULL) != 0 || setresgid(user, user, user) != 0 || setresuid(user, user, user) != 0) return box_failed("user"), 3;
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return 3;
    prctl(PR_SET_PDEATHSIG, SIGKILL); /* A change of the user clears it. */
    umask(077);
    const char *value = getenv("TZ");
    snprintf(zone, sizeof(zone), "TZ=%s", value ? value : "");
    char *environment[24] = {"HOME=/data", "XDG_RUNTIME_DIR=/run/web", "PATH=/usr/bin", "LANG=C.UTF-8", "TMPDIR=/tmp", zone};
    int count = 6;
    for (char **entry = environ; *entry && count < 23; ++entry) if (strncmp(*entry, "FOS_TEST_", 9) == 0) environment[count++] = *entry;
    char *arguments[] = {"fos-screen", NULL};
    execve(SCREEN_PROGRAM, arguments, environment);
    box_failed("program");
    return 4;
}

/* Sound: a thread mixes what the app plays and gives it to the TV or to the chosen speaker */

typedef struct {
    int file;
    _Atomic uint32_t *heard;
    uint32_t taken;
    int filled; /* Bytes */
    unsigned char data[SCREEN_PERIOD * 4 * 2];
} ScreenStream;

typedef struct {
    SDL_Thread *thread;
    SDL_atomic_t stopping, volume, sounding;
    Sounds *sounds; /* The sounds of the menus use the same output. */
    char device[160];
    int port;
    ScreenStream streams[SCREEN_STREAMS];
    int count;
} ScreenSound;

static void screen_stream_open(ScreenSound *sound) {
    int file = accept4(sound->port, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (file < 0) return;
    ScreenStream *stream = &sound->streams[sound->count];
    int memory = sound->count < SCREEN_STREAMS ? memfd_create("fos-sound", MFD_CLOEXEC) : -1;
    void *shared = memory >= 0 && ftruncate(memory, 4096) == 0 ? mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, memory, 0) : MAP_FAILED;
    char byte = 1, control[CMSG_SPACE(sizeof(int))] = {0};
    struct iovec part = {&byte, 1};
    struct msghdr message = {.msg_iov = &part, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof(control)};
    struct cmsghdr *header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(header), &memory, sizeof(memory));
    if (shared != MAP_FAILED && sendmsg(file, &message, MSG_NOSIGNAL) == 1) {
        memset(stream, 0, sizeof(*stream));
        stream->file = file;
        stream->heard = shared;
        ++sound->count;
    } else {
        if (shared != MAP_FAILED) munmap(shared, 4096);
        close(file);
    }
    if (memory >= 0) close(memory);
}

static void screen_stream_close(ScreenSound *sound, int index) {
    munmap((void *)sound->streams[index].heard, 4096);
    close(sound->streams[index].file);
    sound->streams[index] = sound->streams[--sound->count];
}

/* Add the next piece of every stream that has one. Returns how many had. */
static int screen_mix(ScreenSound *sound, Sint16 *output, int volume) {
    int mixed[SCREEN_PERIOD * 2] = {0}, playing = 0;
    for (int i = 0; i < sound->count; ++i) {
        ScreenStream *stream = &sound->streams[i];
        const int piece = SCREEN_PERIOD * 4;
        if (stream->filled < piece) {
            ssize_t count = recv(stream->file, stream->data + stream->filled, sizeof(stream->data) - (size_t)stream->filled, MSG_DONTWAIT);
            if (count == 0 || (count < 0 && errno != EAGAIN && errno != EINTR)) {
                screen_stream_close(sound, i--);
                continue;
            }
            if (count > 0) stream->filled += (int)count;
        }
        if (stream->filled < piece) continue;
        Sint16 samples[SCREEN_PERIOD * 2];
        memcpy(samples, stream->data, sizeof(samples));
        stream->filled -= piece;
        memmove(stream->data, stream->data + piece, (size_t)stream->filled);
        stream->taken += SCREEN_PERIOD;
        ++playing;
        for (int s = 0; s < SCREEN_PERIOD * 2; ++s) mixed[s] += samples[s];
    }
    for (int s = 0; s < SCREEN_PERIOD * 2; ++s) output[s] = (Sint16)SDL_clamp(mixed[s] * volume / 100, -32768, 32767);
    return playing;
}

static int screen_sound_thread(void *context) {
    ScreenSound *sound = context;
    snd_pcm_t *output = NULL;
    Sint16 buffer[SCREEN_PERIOD * 2];
    Uint64 last = 0, retry = 0, clock = 0;
    while (!SDL_AtomicGet(&sound->stopping)) {
        struct pollfd wait[SCREEN_STREAMS + 1] = {{.fd = sound->port, .events = POLLIN}};
        for (int i = 0; i < sound->count; ++i) wait[i + 1] = (struct pollfd){.fd = sound->streams[i].file, .events = POLLIN};
        if (poll(wait, (nfds_t)sound->count + 1, output ? 0 : 100) > 0 && wait[0].revents) screen_stream_open(sound);
        int playing = screen_mix(sound, buffer, SDL_AtomicGet(&sound->volume));
        Uint64 now = SDL_GetTicks64();
        SDL_AtomicSet(&sound->sounding, playing || (last && now - last < 1000));
        if (playing) last = now;
        else if (!output || now - last > 1500) {
            if (output) {
                snd_pcm_close(output);
                output = NULL;
                sounds_hold(sound->sounds, false);
            }
            if (sound->count) SDL_Delay(2);
            continue;
        }
        if (!output && sound->device[0] && now >= retry) {
            sounds_hold(sound->sounds, true);
            int error = snd_pcm_open(&output, sound->device, SND_PCM_STREAM_PLAYBACK, 0);
            if (error == 0) error = snd_pcm_set_params(output, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, SOUND_RATE, 1, 60000);
            if (error != 0) {
                if (!retry) fprintf(stderr, "FOS_SCREEN_SOUND %s\n", snd_strerror(error));
                if (output) snd_pcm_close(output);
                output = NULL;
                sounds_hold(sound->sounds, false);
                retry = now + 500; /* A film that has just ended may still hold it. */
            }
        }
        snd_pcm_sframes_t delay = 0;
        if (output) {
            snd_pcm_sframes_t written = snd_pcm_writei(output, buffer, SCREEN_PERIOD);
            if (written < 0 && snd_pcm_recover(output, (int)written, 1) < 0) {
                snd_pcm_close(output); /* The TV has gone. */
                output = NULL;
                sounds_hold(sound->sounds, false);
                retry = now + 1000;
            } else if (snd_pcm_delay(output, &delay) != 0 || delay < 0) delay = 0;
            clock = 0;
        } else {
            /* Without an output the film goes on at its pace. */
            if (!clock || now > clock + 200) clock = now;
            clock += SCREEN_PERIOD * 1000 / SOUND_RATE;
            if (clock > now) SDL_Delay((Uint32)(clock - now));
        }
        for (int i = 0; i < sound->count; ++i) atomic_store(sound->streams[i].heard, sound->streams[i].taken > (uint32_t)delay ? sound->streams[i].taken - (uint32_t)delay : 0);
    }
    if (output) {
        snd_pcm_drop(output);
        snd_pcm_close(output);
        sounds_hold(sound->sounds, false);
    }
    while (sound->count) screen_stream_close(sound, 0);
    close(sound->port);
    return 0;
}

/* The app, seen from the interface */

typedef struct {
    bool used;
    int width, height;
    uint32_t format;
    ScreenPlanes planes;
    ScreenColors colors;
    int files[4];
    void *memory;
    size_t size;
#ifdef FOS_HAVE_GSTREAMER
    EGLImageKHR image;
#endif
    SDL_Texture *texture;
} AppBuffer;

typedef struct {
    pid_t child;
    int file; /* -1 when nothing runs. */
    bool ready;
    int width, height;
    AppBuffer buffers[SCREEN_SLOTS];
    int frame; /* Waits to be drawn, or -1. */
    SDL_Texture *texture; /* The newest picture: that of a buffer, or the copy. */
    SDL_Texture *copy; /* For pictures in memory. */
    AppBuffer kept; /* The app has given this one up, but it is still on the screen. */
    long frames;
    ScreenSound sound;
} AppScreen;

static bool screen_send(AppScreen *screen, ScreenKind kind, int a, int b, int c, int d, const char *text) {
    ScreenPacket packet = {.kind = kind, .a = a, .b = b, .c = c, .d = d};
    if (screen->file < 0) return false;
    size_t length = text ? SDL_strlcpy(packet.text, text, sizeof(packet.text)) : 0;
    if (length >= sizeof(packet.text)) length = sizeof(packet.text) - 1;
    return send(screen->file, &packet, SCREEN_HEAD + length, MSG_NOSIGNAL | MSG_DONTWAIT) > 0;
}

/* Hand an open file to the app. */
static bool screen_file(AppScreen *screen, const char *name, int file) {
    ScreenPacket packet = {.kind = SCREEN_DO};
    char control[CMSG_SPACE(sizeof(int))] = {0};
    int length = snprintf(packet.text, sizeof(packet.text), "file %s", name);
    struct iovec part = {&packet, SCREEN_HEAD + (size_t)length};
    struct msghdr message = {.msg_iov = &part, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof(control)};
    struct cmsghdr *header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(header), &file, sizeof(file));
    return screen->file >= 0 && length < (int)sizeof(packet.text) && sendmsg(screen->file, &message, MSG_NOSIGNAL) > 0;
}

static void screen_do(AppScreen *screen, const char *word, const char *value) {
    char text[SCREEN_TEXT];
    snprintf(text, sizeof(text), "%s%s%s", word, value && *value ? " " : "", value ? value : "");
    screen_send(screen, SCREEN_DO, 0, 0, 0, 0, text);
}

static void screen_do_number(AppScreen *screen, const char *word, int number) {
    char value[16];
    snprintf(value, sizeof(value), "%d", number);
    screen_do(screen, word, value);
}

static void screen_buffer_free(AppBuffer *buffer) {
    if (!buffer->used) return;
    if (buffer->texture) SDL_DestroyTexture(buffer->texture);
#ifdef FOS_HAVE_GSTREAMER
    if (buffer->image) gpu_image_free(buffer->image);
#endif
    if (buffer->memory) munmap(buffer->memory, buffer->size);
    for (uint32_t i = 0; i < SDL_max(buffer->planes.planes, 1); ++i) close(buffer->files[i]);
    memset(buffer, 0, sizeof(*buffer));
}

static void screen_buffer_lose(AppScreen *screen, AppBuffer *buffer) {
    if (buffer->texture && buffer->texture == screen->texture) {
        screen_buffer_free(&screen->kept);
        screen->kept = *buffer;
        memset(buffer, 0, sizeof(*buffer));
    } else screen_buffer_free(buffer);
}

static void screen_stop(AppScreen *screen) {
    if (screen->child > 0) {
        kill(screen->child, SIGKILL);
        while (waitpid(screen->child, NULL, 0) < 0 && errno == EINTR) {}
    }
    if (screen->sound.thread) {
        SDL_AtomicSet(&screen->sound.stopping, 1);
        SDL_WaitThread(screen->sound.thread, NULL);
    }
    if (screen->file >= 0) close(screen->file);
    for (int i = 0; i < SCREEN_SLOTS; ++i) screen_buffer_free(&screen->buffers[i]);
    screen_buffer_free(&screen->kept);
    if (screen->copy) SDL_DestroyTexture(screen->copy);
    memset(screen, 0, sizeof(*screen));
    screen->file = screen->frame = -1;
}

/* `plain`: pictures in normal memory, for a display that does not use the graphics processor. */
static bool screen_start(AppScreen *screen, const char *id, int width, int height, int scale, bool plain, const char *device, Sounds *sounds, int volume) {
    extern char **environ;
    int pair[2];
    screen_stop(screen);
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) != 0) return false;
    posix_spawn_file_actions_t files;
    bool started = false;
    if (posix_spawn_file_actions_init(&files) == 0) {
        int other = fcntl(pair[1], F_DUPFD_CLOEXEC, SCREEN_SOCKET + 1);
        posix_spawn_file_actions_adddup2(&files, other, SCREEN_SOCKET);
        posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
        posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
        if (!getenv("FOS_APP_DEBUG")) posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
        char *arguments[] = {"fos-shell", "--screen", (char *)id, NULL};
        started = posix_spawn(&screen->child, "/proc/self/exe", &files, NULL, arguments, environ) == 0;
        posix_spawn_file_actions_destroy(&files);
        if (other >= 0) close(other);
    }
    close(pair[1]);
    screen->file = pair[0];
    if (!started) {
        screen->child = 0;
        screen_stop(screen);
        return false;
    }
    screen->width = width;
    screen->height = height;
    screen->sound.sounds = sounds;
    SDL_strlcpy(screen->sound.device, device ? device : "", sizeof(screen->sound.device));
    SDL_AtomicSet(&screen->sound.volume, volume);
    char text[24];
    snprintf(text, sizeof(text), "%s%s", language_code_now(), plain ? " plain" : "");
    return screen_send(screen, SCREEN_HELLO, width, height, scale, SCREEN_PROTOCOL, text);
}

static bool screen_buffer_take(AppScreen *screen, const ScreenPacket *packet, size_t size, const int *files, int count) {
    ScreenPlanes planes;
    ScreenColors colors = {709, 0};
    if (packet->a < 0 || packet->a >= SCREEN_SLOTS || size < SCREEN_HEAD + sizeof(planes) || packet->b < 1 || packet->b > 4096 || packet->c < 1 || packet->c > 4096) return false;
    memcpy(&planes, packet->text, sizeof(planes));
    if (size >= SCREEN_HEAD + sizeof(planes) + sizeof(ScreenColors)) memcpy(&colors, packet->text + sizeof(planes), sizeof(colors));
    if (planes.planes > 4 || count != (int)SDL_max(planes.planes, 1)) return false;
    AppBuffer *buffer = &screen->buffers[packet->a];
    AppBuffer fresh = {.used = true, .width = packet->b, .height = packet->c, .format = (uint32_t)packet->d, .planes = planes, .colors = colors};
    if (!planes.planes) {
        struct stat status;
        fresh.size = (size_t)planes.strides[0] * (size_t)packet->c;
        if (planes.strides[0] < (uint32_t)packet->b * 4 || planes.strides[0] > 65536 || fstat(files[0], &status) != 0 || (size_t)status.st_size < fresh.size) return false;
        fresh.memory = mmap(NULL, fresh.size, PROT_READ, MAP_SHARED, files[0], 0);
        if (fresh.memory == MAP_FAILED) return false;
    }
    memcpy(fresh.files, files, sizeof(int) * (size_t)count);
    screen_buffer_lose(screen, buffer);
    *buffer = fresh;
    return true;
}

typedef enum { SCREEN_NOTHING, SCREEN_PICTURE, SCREEN_WORD, SCREEN_ENDED } ScreenNews;

/* The next packet. A word is put in `text`. */
static ScreenNews screen_next(AppScreen *screen, char *text, size_t length) {
    static ScreenPacket packet;
    for (;;) {
        char control[CMSG_SPACE(sizeof(int) * 4)];
        int files[4], count = 0;
        struct iovec part = {&packet, sizeof(packet) - 1};
        struct msghdr message = {.msg_iov = &part, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof(control)};
        if (screen->file < 0) return SCREEN_NOTHING;
        ssize_t size = recvmsg(screen->file, &message, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
        if (size < 0 && (errno == EAGAIN || errno == EINTR)) return SCREEN_NOTHING;
        for (struct cmsghdr *header = size >= 0 ? CMSG_FIRSTHDR(&message) : NULL; header; header = CMSG_NXTHDR(&message, header)) {
            if (header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS) continue;
            int given = (int)((header->cmsg_len - CMSG_LEN(0)) / sizeof(int));
            for (int i = 0; i < given && count < 4; ++i) memcpy(&files[count++], CMSG_DATA(header) + sizeof(int) * (size_t)i, sizeof(int));
        }
        if (size < (ssize_t)SCREEN_HEAD) {
            for (int i = 0; i < count; ++i) close(files[i]);
            return SCREEN_ENDED;
        }
        ((char *)&packet)[size] = '\0';
        bool kept = false, picture = false;
        if (packet.kind == SCREEN_READY) {
            if (count == 1 && !screen->sound.thread) {
                screen->sound.port = files[0];
                screen->sound.thread = SDL_CreateThread(screen_sound_thread, "fos-screen", &screen->sound);
                kept = screen->sound.thread != NULL;
            } else screen->ready = true;
        } else if (packet.kind == SCREEN_BUFFER) kept = count > 0 && screen_buffer_take(screen, &packet, (size_t)size, files, count);
        else if (packet.kind == SCREEN_LOST) {
            for (int i = 0; i < SCREEN_SLOTS; ++i) if (packet.a < 0 || packet.a == i) {
                screen_buffer_lose(screen, &screen->buffers[i]);
                if (screen->frame == i) screen->frame = -1;
            }
        } else if (packet.kind == SCREEN_FRAME && packet.a >= 0 && packet.a < SCREEN_SLOTS && screen->buffers[packet.a].used) {
            screen->frame = packet.a;
            picture = true;
        }
        for (int i = 0; i < count && !kept; ++i) close(files[i]);
        if (picture) return SCREEN_PICTURE;
        if (packet.kind == SCREEN_TELL) {
            SDL_strlcpy(text, packet.text, length);
            return SCREEN_WORD;
        }
    }
}

/* Show the newest picture, and say so. The app leaves it alone until the next one is shown. */
static void screen_update(AppScreen *screen, SDL_Renderer *renderer) {
    if (screen->frame < 0) return;
    int number = screen->frame, width = 0, height = 0;
    AppBuffer *buffer = &screen->buffers[number];
    screen->frame = -1;
    if (buffer->memory) {
        if (screen->copy) SDL_QueryTexture(screen->copy, NULL, NULL, &width, &height);
        Uint32 format = 0;
        if (screen->copy) SDL_QueryTexture(screen->copy, &format, NULL, NULL, NULL);
        if (width != buffer->width || height != buffer->height || format != SDL_PIXELFORMAT_RGB888) {
            if (screen->copy) SDL_DestroyTexture(screen->copy);
            screen->copy = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, buffer->width, buffer->height);
        }
        if (screen->copy) SDL_UpdateTexture(screen->copy, NULL, buffer->memory, (int)buffer->planes.strides[0]);
        screen->texture = screen->copy;
    }
#ifdef FOS_HAVE_GSTREAMER
    else if (gpu_image_mixed(buffer->format)) {
        /* A picture of the video decoder. SDL cannot draw it, so it is turned into a normal one. */
        gpu_video_size(buffer->width, buffer->height, &width, &height);
        int had_width = 0, had_height = 0;
        if (screen->copy) SDL_QueryTexture(screen->copy, NULL, NULL, &had_width, &had_height);
        if (had_width != width || had_height != height) {
            if (screen->copy) SDL_DestroyTexture(screen->copy);
            screen->copy = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, width, height);
        }
        bool first = !buffer->image;
        if (first) buffer->image = gpu_image_film(buffer->width, buffer->height, buffer->format, buffer->planes.modifier, (int)buffer->planes.planes,
                                                 buffer->files, buffer->planes.offsets, buffer->planes.strides, (int)buffer->colors.matrix, buffer->colors.full != 0);
        bool ok = buffer->image && screen->copy && gpu_image_draw(renderer, screen->copy, buffer->image);
        if (!ok || (first && getenv("FOS_TEST_SCREEN")))
            fprintf(stderr, "FOS_SCREEN_FILM %s %.4s %dx%d modifier=%llx\n", ok ? "ready" : "failed", (const char *)&buffer->format, buffer->width, buffer->height, (unsigned long long)buffer->planes.modifier);
        screen->texture = screen->copy;
    } else {
        gpu_flush(renderer);
        if (!buffer->image) {
            buffer->image = gpu_image_planes(buffer->width, buffer->height, buffer->format, buffer->planes.modifier, (int)buffer->planes.planes,
                                             buffer->files, buffer->planes.offsets, buffer->planes.strides);
            if (buffer->image) buffer->texture = gpu_image_texture(renderer, buffer->width, buffer->height, buffer->image);
            if (getenv("FOS_TEST_SCREEN") || !buffer->texture)
                fprintf(stderr, "FOS_SCREEN_PICTURE %s %.4s %dx%d modifier=%llx\n", buffer->texture ? "ready" : "failed", (const char *)&buffer->format, buffer->width, buffer->height, (unsigned long long)buffer->planes.modifier);
        }
        if (buffer->texture) screen->texture = buffer->texture;
    }
#endif
    if (screen->texture) {
        SDL_SetTextureBlendMode(screen->texture, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(screen->texture, SDL_ScaleModeLinear);
    }
    if (screen->texture != screen->kept.texture) screen_buffer_free(&screen->kept);
    ++screen->frames;
    screen_send(screen, SCREEN_SHOWN, number, 0, 0, 0, NULL);
}

/* Wait until the app has something, or for some milliseconds. */
static bool screen_wait(const AppScreen *screen, int milliseconds) {
    struct pollfd wait = {.fd = screen->file, .events = POLLIN};
    return screen->file >= 0 && poll(&wait, 1, milliseconds) > 0;
}

#endif
