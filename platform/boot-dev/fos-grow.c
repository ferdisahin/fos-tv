/*
 * Let the data partition use the whole card. The image is small, cards are not.
 *
 *   fos-grow /var/lib/fos
 *
 * Works on the mounted partition and only on a card with the table that FOS writes: its own disk
 * signature, the data as the third partition and nothing after it. Anything else is left alone.
 * The table is written first, in one sector, then the file system grows into the new room. After a
 * power cut in between, the next start sees the larger partition and does the rest.
 * Does nothing when there is nothing to gain, so it can run at every start.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/blkpg.h>
#include <linux/fs.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <unistd.h>

#define SECTOR 512u
#define ALIGNMENT 2048u /* Sectors. */
#define WORTH (64u * 2048u) /* Less than 64 MiB is not worth a change. */
#define DISK_SIGNATURE 0x464F5303u
#define EXT4_MAGIC 0xEF53
#define EXT4_RESIZE _IOW('f', 16, uint64_t)

static int stop(const char *reason) {
    printf("FOS_GROW_SKIPPED %s\n", reason);
    return 1;
}

static uint32_t little(const unsigned char *data) {
    return data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static bool number(const char *directory, const char *name, uint64_t *value) {
    char path[400];
    unsigned long long found;
    snprintf(path, sizeof(path), "%s/%s", directory, name);
    FILE *file = fopen(path, "re");
    if (!file) return false;
    bool read = fscanf(file, "%llu", &found) == 1;
    fclose(file);
    if (read) *value = found;
    return read;
}

/* The device file of a disk or partition, from its entry in /sys. */
static bool device(const char *directory, char *path, size_t size) {
    char line[300], file_name[400];
    snprintf(file_name, sizeof(file_name), "%s/uevent", directory);
    FILE *file = fopen(file_name, "re");
    bool found = false;
    if (!file) return false;
    while (!found && fgets(line, sizeof(line), file)) {
        line[strcspn(line, "\n")] = 0;
        if (strncmp(line, "DEVNAME=", 8) || strstr(line, "..")) continue;
        found = snprintf(path, size, "/dev/%s", line + 8) < (int)size;
    }
    fclose(file);
    return found;
}

int main(int count, char **arguments) {
    char part[128], whole[160], path[300];
    unsigned char table[SECTOR], check[SECTOR], super[1024];
    struct stat mounted, node;
    struct statfs space;
    uint64_t index, start, size, disk_size;
    if (count != 2) return 2;

    int directory = open(arguments[1], O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory < 0 || fstat(directory, &mounted) || fstatfs(directory, &space)) return stop("no data directory");
    if (space.f_type != EXT4_MAGIC) return stop("the data is not on ext4");
    snprintf(part, sizeof(part), "/sys/dev/block/%u:%u", major(mounted.st_dev), minor(mounted.st_dev));
    snprintf(whole, sizeof(whole), "%s/..", part);
    if (!number(part, "partition", &index) || index != 3 || !number(part, "start", &start) || !number(part, "size", &size) ||
        !number(whole, "size", &disk_size)) return stop("the data is not on the third partition");

    if (!device(whole, path, sizeof(path))) return stop("no disk");
    int disk = open(path, O_RDWR | O_CLOEXEC);
    if (disk < 0 || fstat(disk, &node) || !S_ISBLK(node.st_mode)) return stop("the disk does not open");
    if (pread(disk, table, SECTOR, 0) != SECTOR) return stop("the table is not readable");
    if (table[510] != 0x55 || table[511] != 0xaa || little(table + 440) != DISK_SIGNATURE) return stop("not a FOS card");
    unsigned char *entry = table + 446 + 2 * 16;
    static const unsigned char empty[16];
    if (entry[4] != 0x83 || little(entry + 8) != start || memcmp(entry + 16, empty, 16)) return stop("unknown partitions");
    for (int i = 0; i < 2; ++i) {
        const unsigned char *other = table + 446 + i * 16;
        if ((uint64_t)little(other + 8) + little(other + 12) > start) return stop("the data is not the last partition");
    }
    uint32_t listed = little(entry + 12);
    if (listed < size || disk_size < start + size) return stop("the table and the system disagree");

    /* The last MiB stays free, as some tools expect. The table holds 32 bits. */
    uint64_t wanted = (disk_size - start) / ALIGNMENT * ALIGNMENT;
    if (wanted > ALIGNMENT) wanted -= ALIGNMENT;
    if (wanted > UINT32_MAX / ALIGNMENT * ALIGNMENT) wanted = UINT32_MAX / ALIGNMENT * ALIGNMENT;
    if (wanted < listed || wanted - listed < WORTH) wanted = listed;
    if (wanted > listed) {
        for (int i = 0; i < 4; ++i) entry[12 + i] = (unsigned char)(wanted >> (8 * i));
        if (pwrite(disk, table, SECTOR, 0) != SECTOR || fsync(disk)) return stop("the table was not written");
        if (pread(disk, check, SECTOR, 0) != SECTOR || memcmp(table, check, SECTOR)) return stop("the table differs after writing");
    }
    if (wanted > size) {
        struct blkpg_partition range = {.start = (long long)(start * SECTOR), .length = (long long)(wanted * SECTOR), .pno = 3};
        struct blkpg_ioctl_arg request = {.op = BLKPG_RESIZE_PARTITION, .datalen = sizeof(range), .data = &range};
        /* Without this the next start has the new size. */
        if (ioctl(disk, BLKPG, &request)) return stop("the new size counts from the next start");
        size = wanted;
    }
    close(disk);

    if (!device(part, path, sizeof(path))) return stop("no partition");
    int data = open(path, O_RDONLY | O_CLOEXEC);
    if (data < 0 || pread(data, super, sizeof(super), 1024) != (ssize_t)sizeof(super)) return stop("the file system is not readable");
    close(data);
    uint64_t block = 1024ull << little(super + 24), blocks = little(super + 4);
    if ((super[56] | super[57] << 8) != EXT4_MAGIC || block > 65536) return stop("unknown file system");
    if (little(super + 96) & 0x80) blocks |= (uint64_t)little(super + 336) << 32;
    uint64_t room = size * SECTOR / block;
    if (room < blocks || (room - blocks) * block < (uint64_t)WORTH * SECTOR) {
        puts("FOS_GROW_NOT_NEEDED");
        return 0;
    }
    if (ioctl(directory, EXT4_RESIZE, &room)) {
        printf("FOS_GROW_FAILED %s\n", strerror(errno));
        return 1;
    }
    sync();
    printf("FOS_GROW_READY %llu MiB\n", (unsigned long long)(size / 2048));
    return 0;
}
