#ifndef FOS_REQUEST_H
#define FOS_REQUEST_H

/*
 * Small HTTP requests with headers and a body, which the media source of GStreamer cannot send.
 * GIO brings the connection and TLS with checked certificates. Nothing here is written to the log,
 * because addresses and headers carry keys.
 */

#define DOWNLOAD_LARGE -1

typedef struct {
    int status; /* An HTTP status, 200 for success, or 0 when the server was not reached. */
    char *data;
    size_t length;
    char address[4096]; /* Where redirects led. */
} Download;

#ifdef FOS_HAVE_GSTREAMER
#include <gio/gio.h>
static GCancellable *request_cancel;
#endif

#ifndef FOS_REQUEST_AGENT
#define FOS_REQUEST_AGENT "FOS-TV v" FOS_VERSION
#endif

/* Counts the bytes of a long download for the thread that set it. */
static _Thread_local SDL_atomic_t *request_received;

/* When it is set, an answer that says its length goes into this file instead of the memory. The result has no data then. */
static _Thread_local int request_file = -1;

/* Before the first thread that sends requests. */
static void request_open(void) {
#ifdef FOS_HAVE_GSTREAMER
    if (!request_cancel) request_cancel = g_cancellable_new();
#endif
}

/* Ends all requests, so that no thread has to be waited for. */
static void request_close(void) {
#ifdef FOS_HAVE_GSTREAMER
    if (request_cancel) g_cancellable_cancel(request_cancel);
#endif
}

typedef struct {
    bool secure;
    char host[256];
    int port;
    const char *path; /* In the address itself, or "". */
} RequestAddress;

static bool request_address(const char *url, RequestAddress *address) {
    memset(address, 0, sizeof(*address));
    if (strncmp(url, "https://", 8) == 0) address->secure = true;
    else if (strncmp(url, "http://", 7) != 0) return false;
    const char *host = url + (address->secure ? 8 : 7);
    size_t whole = strcspn(host, "/?#"), length = strcspn(host, ":/?#");
    if (!length || length >= sizeof(address->host) || memchr(host, '@', whole)) return false;
    for (const char *at = url; *at; ++at) if ((unsigned char)*at <= 32 || *at == 127) return false;
    memcpy(address->host, host, length);
    address->port = address->secure ? 443 : 80;
    if (host[length] == ':') address->port = atoi(host + length + 1);
    address->path = host + whole;
    return address->port > 0 && address->port < 65536;
}

/* Value of a header, copied. The head ends before the empty line. */
static bool request_header(const char *head, const char *name, char *value, size_t size) {
    size_t length = strlen(name);
    value[0] = '\0';
    for (const char *line = strstr(head, "\r\n"); line; line = strstr(line, "\r\n")) {
        line += 2;
        if (strncasecmp(line, name, length) != 0 || line[length] != ':') continue;
        line += length + 1;
        while (*line == ' ' || *line == '\t') ++line;
        size_t count = strcspn(line, "\r\n");
        if (count >= size) return false;
        memcpy(value, line, count);
        value[count] = '\0';
        return true;
    }
    return false;
}

/* Join the parts of a chunked body in place. False while the last part is missing. */
static bool request_join(char *data, size_t *length) {
    size_t in = 0, out = 0;
    while (in < *length) {
        char *end = NULL;
        const char *line = memchr(data + in, '\n', *length - in);
        if (!line || !isxdigit((unsigned char)data[in])) return false;
        unsigned long long size = strtoull(data + in, &end, 16);
        in = (size_t)(line - data) + 1;
        if (!size) {
            *length = out;
            return true;
        }
        if (size > *length - in || *length - in - size < 2) return false;
        memmove(data + out, data + in, (size_t)size);
        out += (size_t)size;
        in += (size_t)size + 2;
    }
    return false;
}

/* Whether the last part of a chunked body has arrived. Leaves the data as it is. */
static bool request_whole(const char *data, size_t length) {
    size_t at = 0;
    while (at < length) {
        const char *line = memchr(data + at, '\n', length - at);
        if (!line || !isxdigit((unsigned char)data[at])) return false;
        unsigned long long size = strtoull(data + at, NULL, 16);
        at = (size_t)(line - data) + 1;
        if (!size) return true;
        if (size > length - at || length - at - size < 2) return false;
        at += (size_t)size + 2;
    }
    return false;
}

#ifdef FOS_HAVE_GSTREAMER
/* One request without redirects. The body is kept for errors too, as it explains them. */
static Download request_once(const char *method, const char *url, const char *headers, const char *body, size_t limit, int patience, char *location, size_t size) {
    Download result = {0};
    RequestAddress address;
    location[0] = '\0';
    if (!request_address(url, &address) || !request_cancel || g_cancellable_is_cancelled(request_cancel)) return result;
    GSocketClient *client = g_socket_client_new();
    g_socket_client_set_tls(client, address.secure);
    g_socket_client_set_enable_proxy(client, FALSE);
    g_socket_client_set_timeout(client, 10);
    GSocketConnection *connection = g_socket_client_connect_to_host(client, address.host, (guint16)address.port, request_cancel, NULL);
    g_object_unref(client);
    if (!connection) return result;
    GString *text = g_string_new(NULL);
    const char *slash = address.path[0] == '/' ? "" : "/";
    g_string_append_printf(text, "%s %s%.*s HTTP/1.1\r\nHost: %s", method, slash, (int)strcspn(address.path, "#"), address.path, address.host);
    if (address.port != (address.secure ? 443 : 80)) g_string_append_printf(text, ":%d", address.port);
    g_string_append_printf(text, "\r\nUser-Agent: " FOS_REQUEST_AGENT "\r\nAccept: */*\r\nConnection: close\r\n%s", headers ? headers : "");
    if (body) g_string_append_printf(text, "Content-Type: application/json\r\nContent-Length: %zu\r\n", strlen(body));
    g_string_append_printf(text, "\r\n%s", body ? body : "");
    bool sent = g_output_stream_write_all(g_io_stream_get_output_stream(G_IO_STREAM(connection)), text->str, text->len, NULL, request_cancel, NULL);
    memset(text->str, 0, text->len);
    g_string_free(text, TRUE);

    GInputStream *input = g_io_stream_get_input_stream(G_IO_STREAM(connection));
    size_t capacity = 32768, used = 0, start = 0, filed = 0;
    bool filing = false;
    long long expected = -1;
    char *data = malloc(capacity), value[64];
    bool chunked = false, whole = false;
    Uint64 deadline = SDL_GetTicks64() + (Uint64)patience * 1000;
    while (sent && data && !whole && SDL_GetTicks64() < deadline) {
        if (used + 16385 > capacity) {
            if (capacity > limit) break;
            char *grown = realloc(data, capacity *= 2);
            if (!grown) break;
            data = grown;
        }
        gssize count = g_input_stream_read(input, data + used, 16384, request_cancel, NULL);
        if (count <= 0) {
            whole = count == 0 && start && expected < 0 && !chunked; /* The end of the connection ends the body. */
            break;
        }
        used += (size_t)count;
        if (request_received) SDL_AtomicSet(request_received, (int)(filed + used));
        data[used] = '\0';
        if (!start) {
            char *end = strstr(data, "\r\n\r\n");
            if (!end && used > 65536) break;
            if (!end) continue;
            *end = '\0';
            start = (size_t)(end - data) + 4;
            if (strncmp(data, "HTTP/1.", 7) != 0) break;
            result.status = atoi(data + 8);
            request_header(data, "Location", location, size);
            chunked = request_header(data, "Transfer-Encoding", value, sizeof(value)) && strcasecmp(value, "chunked") == 0;
            if (!chunked && request_header(data, "Content-Length", value, sizeof(value))) expected = atoll(value);
            if (result.status == 204 || result.status == 304) expected = 0;
            filing = request_file >= 0 && result.status == 200;
            if (filing && (expected < 0 || (unsigned long long)expected > limit)) break;
        }
        if (filing) {
            size_t part = SDL_min(used - start, (size_t)expected - filed), done = 0;
            while (done < part) {
                ssize_t written = write(request_file, data + start + done, part - done);
                if (written < 0 && errno == EINTR) continue;
                if (written <= 0) break;
                done += (size_t)written;
            }
            if (done < part) break;
            filed += part;
            used = start; /* The head stays, so that the offsets do. */
            whole = filed == (size_t)expected;
            continue;
        }
        whole = chunked ? used >= start + 5 && memcmp(data + used - 2, "\r\n", 2) == 0 && request_whole(data + start, used - start)
                        : expected >= 0 && used - start >= (size_t)expected;
    }
    g_io_stream_close(G_IO_STREAM(connection), NULL, NULL);
    g_object_unref(connection);
    if (filing) {
        free(data);
        if (!whole) result.status = 0;
        result.length = whole ? filed : 0;
        return result;
    }
    size_t length = whole ? used - start : 0;
    if (whole && expected >= 0) length = (size_t)expected;
    if (whole) memmove(data, data + start, length);
    if (!whole || (chunked && !request_join(data, &length)) || length > limit) {
        free(data);
        result.status = whole && length > limit ? DOWNLOAD_LARGE : 0;
        return result;
    }
    data[length] = '\0';
    result.data = data;
    result.length = length;
    return result;
}
#endif

/* Follows redirects. Headers, which carry keys, only go to the server they are meant for. */
static Download request_send(const char *method, const char *url, const char *headers, const char *body, size_t limit, int patience) {
    Download result = {0};
#ifdef FOS_HAVE_GSTREAMER
    char next[sizeof(result.address)], location[sizeof(result.address)];
    RequestAddress first, address;
    if (strlen(url) >= sizeof(next) || !request_address(url, &first)) return result;
    strcpy(next, url);
    for (int hop = 0; hop < 5; ++hop) {
        free(result.data);
        bool same = request_address(next, &address) && address.secure == first.secure && address.port == first.port && strcmp(address.host, first.host) == 0;
        result = request_once(method, next, same ? headers : NULL, same ? body : NULL, limit, patience, location, sizeof(location));
        snprintf(result.address, sizeof(result.address), "%s", next);
        if (result.status < 301 || result.status > 308 || result.status == 304 || !location[0]) return result;
        if (body && !same) break;
        if (location[0] == '/' && location[1] != '/') {
            char port[16] = "";
            if (address.port != (address.secure ? 443 : 80)) snprintf(port, sizeof(port), ":%d", address.port);
            if (snprintf(next, sizeof(next), "%s://%s%s%s", address.secure ? "https" : "http", address.host, port, location) >= (int)sizeof(next)) break;
        } else {
            strcpy(next, location);
            if (!request_address(next, &address) || (first.secure && !address.secure)) break;
        }
    }
    free(result.data);
    result = (Download){0};
#else
    (void)method; (void)url; (void)headers; (void)body; (void)limit; (void)patience;
#endif
    return result;
}

/* Text for a JSON string. */
static void request_quote(const char *value, char *output, size_t size) {
    size_t used = 0;
    for (; *value && used + 7 < size; ++value) {
        if (*value == '"' || *value == '\\') {
            output[used++] = '\\';
            output[used++] = *value;
        } else if ((unsigned char)*value < 32) used += (size_t)snprintf(output + used, size - used, "\\u%04x", (unsigned char)*value);
        else output[used++] = *value;
    }
    output[used] = '\0';
}

#endif
