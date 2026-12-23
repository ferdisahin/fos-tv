#ifndef FOS_APP_H
#define FOS_APP_H

/*
 * For writing an app of FOS TV. An app is a program that answers one question and ends:
 *
 *     app <question>        a JSON object on standard input, a JSON object on standard output
 *
 * The interface draws everything, so an app never touches the screen. It runs under a user of its own in
 * its data folder, which is the only place where it can write. See docs/apps.md for the questions.
 *
 *     #define FOS_APP_AGENT "FOS-TV-Radio/1.0.0"
 *     #include "fos_app.h"
 *     static void app_answer(const char *question, const char *input) { ... }
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef FOS_APP_AGENT
#error "Define FOS_APP_AGENT, the name that servers see, before including fos_app.h."
#endif
#define FOS_REQUEST_AGENT FOS_APP_AGENT

#pragma GCC diagnostic ignored "-Wunused-function"

/* The few parts of SDL that request.h needs. */
#define FOS_HAVE_GSTREAMER 1
typedef uint64_t Uint64;
typedef struct { atomic_int value; } SDL_atomic_t;
#define SDL_min(a, b) ((a) < (b) ? (a) : (b))
static inline int SDL_AtomicSet(SDL_atomic_t *a, int value) { return atomic_exchange(&a->value, value); }
static inline Uint64 SDL_GetTicks64(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (Uint64)now.tv_sec * 1000 + (Uint64)now.tv_nsec / 1000000;
}

#include "json.h"
#include "text.h"
#include "request.h"

/* The answer */

static char *app_output;
static size_t app_length, app_capacity;

static void app_put(const char *value, size_t length) {
    if (app_length + length + 1 > app_capacity) {
        app_capacity = (app_length + length + 1) * 2 + 4096;
        app_output = realloc(app_output, app_capacity);
        if (!app_output) exit(3);
    }
    memcpy(app_output + app_length, value, length);
    app_output[app_length += length] = '\0';
}

static void __attribute__((format(printf, 1, 2))) app_print(const char *format, ...) {
    char value[4096];
    va_list values;
    va_start(values, format);
    int length = vsnprintf(value, sizeof(value), format, values);
    va_end(values);
    if (length < 0 || length >= (int)sizeof(value)) exit(3);
    app_put(value, (size_t)length);
}

/* A text with its quotation marks. */
static void app_string(const char *value) {
    app_put("\"", 1);
    for (const char *from = value;; ++value) {
        unsigned char c = (unsigned char)*value;
        if (c >= 32 && c != '"' && c != '\\') continue;
        app_put(from, (size_t)(value - from));
        if (!c) break;
        char escaped[8];
        app_put(escaped, (size_t)snprintf(escaped, sizeof(escaped), "\\u%04x", c));
        from = value + 1;
    }
    app_put("\"", 1);
}

/* ,"name":"value" - after the first member of an object. */
static void app_member(const char *name, const char *value) {
    app_print(",\"%s\":", name);
    app_string(value);
}

/* Throw away what was written and answer with an error: unreachable, refused, busy, quota, inactive or failed. */
static void app_fail(const char *error) {
    app_length = 0;
    app_print("{\"error\":\"%s\"}", error);
}

/* Files in the data folder of the app */

static char *app_file_read(const char *name, long *age) {
    FILE *file = fopen(name, "rb");
    struct stat status;
    char *data = NULL;
    if (file && fstat(fileno(file), &status) == 0 && status.st_size >= 0 && status.st_size < 4 << 20 && (data = malloc((size_t)status.st_size + 1))) {
        data[fread(data, 1, (size_t)status.st_size, file)] = '\0';
        if (age) *age = labs((long)(time(NULL) - status.st_mtime));
    }
    if (file) fclose(file);
    return data;
}

static bool app_file_write(const char *name, const char *data) {
    char temporary[200];
    snprintf(temporary, sizeof(temporary), ".%.180s.new", name);
    FILE *file = fopen(temporary, "wb");
    if (!file) return false;
    bool ok = fputs(data, file) >= 0;
    ok = fclose(file) == 0 && ok;
    if (ok && rename(temporary, name) == 0) return true;
    unlink(temporary);
    return false;
}

/* What a status of HTTP means for the viewer. */
static const char *app_status(int status) {
    return status == 0 || status >= 500 ? "unreachable" : status == 429 ? "busy" : status == 401 || status == 403 ? "refused" : "failed";
}

/* The question */

/* A setting that the viewer entered. */
static bool app_setting(const char *input, const char *name, char *value, size_t size) {
    return json_text(json_member(json_member(input, "settings"), name), value, size);
}

/* The one of four texts in the language of the interface. */
static const char *app_word(const char *input, const char *tr, const char *en, const char *de, const char *zh) {
    char language[8];
    json_text(json_member(input, "language"), language, sizeof(language));
    return strcmp(language, "tr") == 0 ? tr : strcmp(language, "de") == 0 ? de : strcmp(language, "zh") == 0 ? zh : en;
}

#ifndef FOS_APP_NO_MAIN
static void app_answer(const char *question, const char *input);

int main(int argc, char **argv) {
    char *input = NULL;
    size_t length = 0, capacity = 0;
    if (argc != 2) return 2;
    for (;;) {
        if (length + 4097 > capacity && !(input = realloc(input, capacity = capacity * 2 + 8192))) return 3;
        ssize_t count = read(STDIN_FILENO, input + length, 4096);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        length += (size_t)count;
    }
    input[length] = '\0';
    request_open();
    app_answer(argv[1], input);
    if (!app_length) app_fail("failed");
    for (size_t done = 0; done < app_length;) {
        ssize_t count = write(STDOUT_FILENO, app_output + done, app_length - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return 1;
        done += (size_t)count;
    }
    return 0;
}
#endif

#endif
