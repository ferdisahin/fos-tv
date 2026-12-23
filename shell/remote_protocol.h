#ifndef FOS_REMOTE_PROTOCOL_H
#define FOS_REMOTE_PROTOCOL_H

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define FOS_REMOTE_WIDTH 1280
#define FOS_REMOTE_HEIGHT 720
#define FOS_REMOTE_STRIDE (FOS_REMOTE_WIDTH * 4)
#define FOS_REMOTE_BYTES (FOS_REMOTE_STRIDE * FOS_REMOTE_HEIGHT)
#define FOS_REMOTE_MAGIC UINT32_C(0x464f5356)

/* Beside the key in a message. A key without any of these is one short press. */
#define FOS_REMOTE_RELEASED 0x80000000u
#define FOS_REMOTE_HELD 0x40000000u /* A message about the release follows. */
#define FOS_REMOTE_AGAIN 0x20000000u /* Repeated, because the key stays down. */

typedef struct {
    uint32_t magic;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint64_t sequence;
    unsigned char pixels[FOS_REMOTE_BYTES];
} FosRemoteFrame;

typedef struct {
    char directory[sizeof(((struct sockaddr_un *)0)->sun_path) - 16];
    char frame[sizeof(((struct sockaddr_un *)0)->sun_path)];
    char input[sizeof(((struct sockaddr_un *)0)->sun_path)];
    char lock[sizeof(((struct sockaddr_un *)0)->sun_path)];
} FosRemotePaths;

static bool fos_remote_paths(FosRemotePaths *paths) {
    const char *explicit_directory = getenv("FOS_RUNTIME_DIR");
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    int length;
    if (explicit_directory && *explicit_directory)
        length = snprintf(paths->directory, sizeof(paths->directory), "%s", explicit_directory);
    else if (runtime && *runtime)
        length = snprintf(paths->directory, sizeof(paths->directory), "%s/fos-tv", runtime);
    else
        length = snprintf(paths->directory, sizeof(paths->directory), "/tmp/fos-tv-%lu", (unsigned long)getuid());
    if (length < 0 || (size_t)length >= sizeof(paths->directory)) return false;

    if (mkdir(paths->directory, 0700) != 0 && errno != EEXIST) return false;
    struct stat status;
    if (lstat(paths->directory, &status) != 0 || !S_ISDIR(status.st_mode) ||
        status.st_uid != getuid() || (status.st_mode & 0077) != 0) return false;

    int frame = snprintf(paths->frame, sizeof(paths->frame), "%s/framebuffer", paths->directory);
    int input = snprintf(paths->input, sizeof(paths->input), "%s/input.sock", paths->directory);
    int lock = snprintf(paths->lock, sizeof(paths->lock), "%s/shell.lock", paths->directory);
    return frame > 0 && (size_t)frame < sizeof(paths->frame) &&
           input > 0 && (size_t)input < sizeof(paths->input) &&
           lock > 0 && (size_t)lock < sizeof(paths->lock);
}

static bool fos_remote_valid(const FosRemoteFrame *frame) {
    return frame->magic == FOS_REMOTE_MAGIC &&
           frame->width == FOS_REMOTE_WIDTH &&
           frame->height == FOS_REMOTE_HEIGHT &&
           frame->stride == FOS_REMOTE_STRIDE;
}

static int fos_remote_open_file(const char *path, int flags) {
    int fd = open(path, flags | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    struct stat status;
    if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) ||
        status.st_uid != getuid() || (status.st_mode & 0077) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

#endif
