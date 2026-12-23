/*
 * Shows the FOS TV logo from the first second until the interface is there, in place of console text.
 *
 *   fos-splash                          runs in the background, started first by /etc/init.d/rcS
 *   fos-splash --test WIDTH HEIGHT BITS writes one picture of that size to standard output
 *
 * It draws on /dev/fb0, which changes while the system starts: first the plain one of the firmware, then
 * the one of the graphics driver. The console is switched to graphics, so nothing writes over the logo.
 * The logo stays in that memory. It is seen again whenever the interface ends, as when turning off.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

__asm__(".pushsection .rodata\n.balign 16\nlogo:\n.incbin \"logo.qoi\"\n.Lend:\n.balign 4\nlogo_size:\n.int .Lend - logo\n.popsection\n");
extern const unsigned char logo[];
extern const int logo_size;

#define LONGEST 90.0 /* Seconds. */
#define LOG "/run/fos-shell.log"

typedef struct {
    int file;
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    unsigned char *memory;
    size_t length;
} Screen;

static uint8_t *picture; /* RGB */
static int picture_w, picture_h;

static double now(void) {
    struct timespec time;
    clock_gettime(CLOCK_BOOTTIME, &time);
    return (double)time.tv_sec + time.tv_nsec / 1e9;
}

static bool unpack(void) {
    const unsigned char *data = logo + 14, *end = logo + logo_size - 8;
    picture_w = logo[6] << 8 | logo[7];
    picture_h = logo[10] << 8 | logo[11];
    size_t count = (size_t)picture_w * picture_h;
    picture = malloc(count * 3);
    if (!picture) return false;
    uint8_t table[64][3] = {{0}}, r = 0, g = 0, b = 0;
    int run = 0;
    for (size_t i = 0; i < count; ++i) {
        if (run > 0) --run;
        else if (data < end) {
            uint8_t code = *data++;
            if (code == 0xfe) {
                r = data[0], g = data[1], b = data[2];
                data += 3;
            } else if (code >> 6 == 0) {
                r = table[code][0], g = table[code][1], b = table[code][2];
            } else if (code >> 6 == 1) {
                r = (uint8_t)(r + (code >> 4 & 3) - 2);
                g = (uint8_t)(g + (code >> 2 & 3) - 2);
                b = (uint8_t)(b + (code & 3) - 2);
            } else if (code >> 6 == 2) {
                int green = (code & 63) - 32, rest = *data++;
                r = (uint8_t)(r + green - 8 + (rest >> 4));
                g = (uint8_t)(g + green);
                b = (uint8_t)(b + green - 8 + (rest & 15));
            } else run = code & 63;
            uint8_t *slot = table[(r * 3 + g * 5 + b * 7 + 255 * 11) % 64];
            slot[0] = r, slot[1] = g, slot[2] = b;
        }
        picture[i * 3] = r, picture[i * 3 + 1] = g, picture[i * 3 + 2] = b;
    }
    return true;
}

/* One channel. With fewer than 8 bits a fine pattern hides the steps between the shades. */
static uint32_t channel(const struct fb_bitfield *field, float value, float pattern) {
    unsigned lost = 8 - field->length;
    uint32_t level = (uint32_t)(value + (lost ? pattern * (float)(1u << lost) : 0.5f));
    return (level > 255 ? 255 : level) >> lost << field->offset;
}

static void put(const Screen *screen, int x, int y, float r, float g, float b) {
    const struct fb_var_screeninfo *var = &screen->var;
    if (x < 0 || y < 0 || x >= (int)var->xres || y >= (int)var->yres) return;
    static const uint8_t pattern[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    float part = pattern[y & 3][x & 3] / 16.0f;
    uint32_t value = channel(&var->red, r, part) | channel(&var->green, g, part) | channel(&var->blue, b, part);
    unsigned char *at = screen->memory + (size_t)(y + var->yoffset) * screen->fix.line_length + (size_t)(x + var->xoffset) * (var->bits_per_pixel / 8);
    if (var->bits_per_pixel == 32) *(uint32_t *)at = value;
    else *(uint16_t *)at = (uint16_t)value;
}

/*
 * How large to draw. The display of the firmware can have another shape than the TV, which it is stretched to.
 * TVs are 16:9, so each direction has its own scale there.
 */
static void screen_scale(const Screen *screen, float *across, float *down) {
    *across = screen->var.xres / 3840.0f;
    *down = screen->var.yres / 2160.0f;
    if (strncmp(screen->fix.id, "simple", 6)) *across = *down = *across < *down ? *across : *down;
    if (*across > 1) *across = 1;
    if (*down > 1) *down = 1;
}

static void draw_logo(const Screen *screen, float alpha) {
    float across, down;
    screen_scale(screen, &across, &down);
    int w = (int)(picture_w * across), h = (int)(picture_h * down);
    int left = ((int)screen->var.xres - w) / 2, top = ((int)screen->var.yres - h) / 2;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        /* The mean of the area that one dot covers. */
        int x0 = (int)(x / across), x1 = (int)((x + 1) / across), y0 = (int)(y / down), y1 = (int)((y + 1) / down);
        if (x1 <= x0) x1 = x0 + 1;
        if (y1 <= y0) y1 = y0 + 1;
        if (x1 > picture_w) x1 = picture_w;
        if (y1 > picture_h) y1 = picture_h;
        float sum[3] = {0}, part = alpha / (float)((x1 - x0) * (y1 - y0));
        for (int sy = y0; sy < y1; ++sy) for (int sx = x0; sx < x1; ++sx)
            for (int c = 0; c < 3; ++c) sum[c] += picture[((size_t)sy * picture_w + sx) * 3 + c];
        put(screen, left + x, top + y, sum[0] * part, sum[1] * part, sum[2] * part);
    }
}

/* A thin line below the logo with a light that runs along it. */
static void draw_line(const Screen *screen, double time, float alpha) {
    float across, down;
    screen_scale(screen, &across, &down);
    int w = (int)(360 * across), h = (int)(8 * down), left = ((int)screen->var.xres - w) / 2;
    int top = (int)(screen->var.yres / 2.0f + 330 * down);
    if (h < 2) h = 2;
    double turn = time / 1.5 - (int)(time / 1.5);
    float light = (float)(turn * 1.6 - 0.3);
    for (int x = 0; x < w; ++x) {
        float away = ((x + 0.5f) / w - light) / 0.22f, near = 1 - away * away;
        near = near < 0 ? 0 : near * near;
        float level = (0.16f + 0.84f * near) * alpha;
        /* Round ends. */
        for (int y = 0; y < h; ++y) {
            float r = h / 2.0f, dx = x + 0.5f < r ? r - x - 0.5f : x + 0.5f > w - r ? x + 0.5f - w + r : 0, dy = y + 0.5f - r;
            float cover = r + 0.5f - __builtin_sqrtf(dx * dx + dy * dy);
            cover = cover < 0 ? 0 : cover > 1 ? 1 : cover;
            put(screen, left + x, top + y, 255 * level * cover, 176 * level * cover, 96 * level * cover);
        }
    }
}

static bool usable(const Screen *screen) {
    unsigned bits = screen->var.bits_per_pixel;
    return (bits == 32 || bits == 16) && screen->var.red.length && screen->var.red.length <= 8 && screen->var.green.length &&
        screen->var.green.length <= 8 && screen->var.blue.length && screen->var.blue.length <= 8 &&
        (size_t)(screen->var.yoffset + screen->var.yres) * screen->fix.line_length <= screen->length;
}

static void screen_close(Screen *screen) {
    if (screen->memory) munmap(screen->memory, screen->length);
    if (screen->file >= 0) close(screen->file);
    memset(screen, 0, sizeof(*screen));
    screen->file = -1;
}

/* Opens the display again when it was replaced. Returns true for a new one. */
static bool screen_follow(Screen *screen) {
    Screen next = {.file = open("/dev/fb0", O_RDWR | O_CLOEXEC)};
    if (next.file < 0) {
        screen_close(screen);
        return false;
    }
    if (ioctl(next.file, FBIOGET_FSCREENINFO, &next.fix) || ioctl(next.file, FBIOGET_VSCREENINFO, &next.var)) {
        close(next.file);
        return false;
    }
    if (screen->memory && !memcmp(screen->fix.id, next.fix.id, sizeof(next.fix.id)) && screen->fix.smem_start == next.fix.smem_start &&
        screen->var.xres == next.var.xres && screen->var.yres == next.var.yres && screen->var.yoffset == next.var.yoffset) {
        close(next.file);
        return false;
    }
    next.length = next.fix.smem_len;
    void *memory = mmap(NULL, next.length, PROT_READ | PROT_WRITE, MAP_SHARED, next.file, 0);
    next.memory = memory == MAP_FAILED ? NULL : memory;
    if (!next.memory || !usable(&next)) {
        screen_close(&next);
        return false;
    }
    screen_close(screen);
    *screen = next;
    memset(screen->memory, 0, (size_t)(screen->var.yoffset + screen->var.yres) * screen->fix.line_length);
    /* Makes the driver show it, also when the console leaves it alone. */
    next.var.activate = FB_ACTIVATE_NOW | FB_ACTIVATE_FORCE;
    ioctl(screen->file, FBIOPUT_VSCREENINFO, &next.var);
    return true;
}

/* The remote display does not count, the TV still shows the logo then. */
static bool interface_ready(void) {
    char line[256];
    FILE *file = fopen(LOG, "re");
    bool ready = false;
    if (!file) return false;
    while (!ready && fgets(line, sizeof(line), file)) ready = !strncmp(line, "FOS_READY driver=KMSDRM", 23);
    fclose(file);
    return ready;
}

static int test(char **arguments) {
    Screen screen = {.file = -1};
    int bits = atoi(arguments[2]);
    screen.var.xres = (unsigned)atoi(arguments[0]);
    screen.var.yres = (unsigned)atoi(arguments[1]);
    screen.var.bits_per_pixel = (unsigned)bits;
    screen.fix.line_length = screen.var.xres * (unsigned)bits / 8;
    screen.length = (size_t)screen.fix.line_length * screen.var.yres;
    screen.var.red = (struct fb_bitfield){.offset = bits == 32 ? 16 : 11, .length = bits == 32 ? 8 : 5};
    screen.var.green = (struct fb_bitfield){.offset = bits == 32 ? 8 : 5, .length = bits == 32 ? 8 : 6};
    screen.var.blue = (struct fb_bitfield){.length = bits == 32 ? 8 : 5};
    screen.memory = calloc(1, screen.length ? screen.length : 1);
    if (!screen.memory || !usable(&screen)) return 1;
    double begin = now();
    draw_logo(&screen, 1);
    fprintf(stderr, "logo %.1f ms\n", (now() - begin) * 1000);
    begin = now();
    draw_line(&screen, 0.75, 1);
    fprintf(stderr, "line %.2f ms\n", (now() - begin) * 1000);
    return fwrite(screen.memory, 1, screen.length, stdout) != screen.length;
}

int main(int count, char **arguments) {
    if (!unpack()) return 1;
    if (count == 5 && !strcmp(arguments[1], "--test")) return test(arguments + 2);
    if (daemon(0, 0)) return 1;
    FILE *log = fopen("/run/fos-splash.log", "we");
    int console = open("/dev/tty1", O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (console >= 0) ioctl(console, KDSETMODE, KD_GRAPHICS);
    Screen screen = {.file = -1};
    double begin = now(), shown = 0;
    bool full = false;
    int frame = 0;
    while (now() - begin < LONGEST) {
        if (screen_follow(&screen)) {
            if (!shown) shown = now();
            full = false;
            if (log) {
                fprintf(log, "FOS_SPLASH %.16s %ux%u %u bits uptime=%.2f\n", screen.fix.id, screen.var.xres, screen.var.yres, screen.var.bits_per_pixel, now());
                fflush(log);
            }
        }
        if (screen.memory) {
            float alpha = (float)((now() - shown) / 0.35);
            alpha = alpha > 1 ? 1 : alpha;
            if (!full) draw_logo(&screen, alpha);
            full = alpha >= 1;
            draw_line(&screen, now() - shown, alpha);
        }
        if (++frame % 6 == 0 && interface_ready()) break;
        usleep(30000);
    }
    if (screen.memory) {
        /* Without the line it is right for a pause and for turning off, too. */
        memset(screen.memory, 0, (size_t)(screen.var.yoffset + screen.var.yres) * screen.fix.line_length);
        draw_logo(&screen, 1);
    }
    if (log) fprintf(log, "FOS_SPLASH_END uptime=%.2f\n", now());
    return 0;
}
