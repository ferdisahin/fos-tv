#ifndef FOS_PHONE_H
#define FOS_PHONE_H

/*
 * A phone as remote control and keyboard. The phone reads a QR code from the TV and opens a page that the TV
 * serves on the home network. No app and no service on the internet is involved.
 *
 * The key is in the address behind the "#", a part that browsers never send. Everything the phone says and
 * hears is sealed with it (ChaCha20-Poly1305), so nobody else on the network can press keys, or read a
 * password that is typed. Each message names the session of the TV and counts up, so none works twice.
 * Nothing listens on the network before a code has been shown for the first time.
 */

#include <SDL.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef FOS_HAVE_GSTREAMER
#include <nettle/chacha-poly1305.h>
#endif

#define PHONE_PORT 8035
#define PHONE_LINKS 12
#define PHONE_CLIENTS 32
#define PHONE_KEY 16
#define PHONE_CODE 22    /* The key as text */
#define PHONE_NONCE 12
#define PHONE_TAG 16
#define PHONE_BODY 2048
#define PHONE_REQUEST (PHONE_BODY + 4096)
#define PHONE_WAIT_MS 5000

typedef struct {
    int fd;
    Uint64 until;
    size_t length;
    char data[PHONE_REQUEST];
} PhoneLink;

/* What the phone may type into. */
typedef struct {
    unsigned field; /* 0 when there is nothing to type. */
    bool secret;
    char title[128], hint[160], text[512];
} PhoneField;

typedef struct {
    SDL_Thread *thread;
    SDL_mutex *mutex;
    SDL_atomic_t stopping, seen; /* When a phone last said something, in seconds, from 1. */
    int wake;
    /* Below the lock */
    uint8_t key[PHONE_KEY];
    char session[17];
    char language[8], name[64];
    PhoneField view;
    unsigned typed_field;
    bool typed, done;
    char typing[512];
    /* Of the thread */
    PhoneLink links[PHONE_LINKS];
    struct { char id[9]; uint64_t count; } clients[PHONE_CLIENTS];
    int client_count;
} Phone;

static const char phone_letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

static void phone_code(const uint8_t key[PHONE_KEY], char code[PHONE_CODE + 1]) {
    for (int i = 0; i < PHONE_CODE; ++i) {
        int at = i * 6;
        unsigned two = (unsigned)key[at / 8] << 8 | (at / 8 + 1 < PHONE_KEY ? key[at / 8 + 1] : 0);
        code[i] = phone_letters[two >> (10 - at % 8) & 63];
    }
    code[PHONE_CODE] = '\0';
}

static bool phone_decode(const char *code, uint8_t key[PHONE_KEY]) {
    memset(key, 0, PHONE_KEY);
    if (strlen(code) != PHONE_CODE) return false;
    for (int i = 0; i < PHONE_CODE * 6; ++i) {
        const char *letter = strchr(phone_letters, code[i / 6]);
        if (!letter) return false;
        if (i < PHONE_KEY * 8 && (letter - phone_letters) >> (5 - i % 6) & 1) key[i / 8] |= (uint8_t)(0x80 >> i % 8);
    }
    return true;
}

/* Seal or open a message. What goes to the TV and what comes from it cannot be taken for each other. */
static bool phone_crypt(const uint8_t key[PHONE_KEY], bool from_phone, bool seal, const uint8_t *nonce, size_t length, uint8_t *target, const uint8_t *source, uint8_t *tag) {
#ifdef FOS_HAVE_GSTREAMER
    struct chacha_poly1305_ctx context;
    uint8_t whole[CHACHA_POLY1305_KEY_SIZE], found[PHONE_TAG], differs = 0;
    memcpy(whole, key, PHONE_KEY);
    memcpy(whole + PHONE_KEY, key, PHONE_KEY);
    chacha_poly1305_set_key(&context, whole);
    chacha_poly1305_set_nonce(&context, nonce);
    chacha_poly1305_update(&context, 1, (const uint8_t *)(from_phone ? "p" : "t"));
    if (seal) chacha_poly1305_encrypt(&context, length, target, source);
    else chacha_poly1305_decrypt(&context, length, target, source);
    chacha_poly1305_digest(&context, PHONE_TAG, seal ? tag : found);
    if (!seal) for (int i = 0; i < PHONE_TAG; ++i) differs |= found[i] ^ tag[i];
    memset(&context, 0, sizeof(context));
    memset(whole, 0, sizeof(whole));
    if (differs) memset(target, 0, length);
    return !differs;
#else
    (void)key, (void)from_phone, (void)seal, (void)nonce, (void)length, (void)target, (void)source, (void)tag;
    return false;
#endif
}

static bool phone_random(void *target, size_t size) {
    return getrandom(target, size, 0) == (ssize_t)size;
}

static void phone_session(Phone *phone) {
    uint8_t raw[8] = {0};
    if (!phone_random(raw, sizeof(raw))) SDL_AtomicSet(&phone->stopping, 1); /* Never without. */
    for (int i = 0; i < 8; ++i) snprintf(phone->session + 2 * i, 3, "%02x", raw[i]);
    phone->client_count = 0;
}

static SDL_Keycode phone_key(const char *name) {
    static const struct { const char *name; SDL_Keycode key; } keys[] = {
        {"up", SDLK_UP}, {"down", SDLK_DOWN}, {"left", SDLK_LEFT}, {"right", SDLK_RIGHT}, {"ok", SDLK_RETURN}, {"back", SDLK_ESCAPE},
        {"home", SDLK_AC_HOME}, {"menu", SDLK_MENU}, {"play", SDLK_AUDIOPLAY}, {"louder", SDLK_VOLUMEUP}, {"softer", SDLK_VOLUMEDOWN},
        {"mute", SDLK_AUDIOMUTE}, {"power", SDLK_POWER},
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) if (strcmp(keys[i].name, name) == 0) return keys[i].key;
    return SDLK_UNKNOWN;
}

static size_t phone_quote(char *target, size_t size, size_t at, const char *value) {
    static const char hex[] = "0123456789abcdef";
    if (at + 1 < size) target[at++] = '"';
    for (; *value && at + 8 < size; ++value) {
        unsigned char letter = (unsigned char)*value;
        if (letter == '"' || letter == '\\' || letter < 32) {
            memcpy(target + at, "\\u00", 4);
            target[at + 4] = hex[letter >> 4];
            target[at + 5] = hex[letter & 15];
            at += 6;
        } else target[at++] = (char)letter;
    }
    if (at + 1 < size) target[at++] = '"';
    target[at] = '\0';
    return at;
}

/* A message that was opened: "session client count order", and for text a line with the text. Returns the status. */
static int phone_order(Phone *phone, char *message, char id[40]) {
    char session[17], client[9], order[8], name[16];
    unsigned long long count;
    int used = 0;
    char *content = strchr(message, '\n');
    if (content) *content++ = '\0';
    if (sscanf(message, "%16[0-9a-f] %8[0-9a-f] %19llu %7[a-z] %15[a-z0-9]%n", session, client, &count, order, name, &used) != 5 ||
        message[used] || strlen(client) != 8) return 400;
    if (strcmp(session, phone->session) != 0) return 409;
    int at = 0;
    while (at < phone->client_count && strcmp(phone->clients[at].id, client) != 0) ++at;
    if (at == PHONE_CLIENTS) {
        phone_session(phone); /* Everybody starts again. An old message must not become new when its phone is forgotten. */
        return 409;
    }
    if (at == phone->client_count) {
        strcpy(phone->clients[at].id, client);
        phone->clients[at].count = 0;
        ++phone->client_count;
    }
    if (count <= phone->clients[at].count) return 409;
    phone->clients[at].count = count;
    snprintf(id, 40, "%s.%llu", client, count);
    SDL_AtomicSet(&phone->seen, (int)(SDL_GetTicks64() / 1000) + 1);
    SDL_Event event = {0};
    if (strcmp(order, "key") == 0) {
        event.type = SDL_KEYDOWN;
        event.key.keysym.sym = phone_key(name);
        if (event.key.keysym.sym == SDLK_UNKNOWN) return 400;
        SDL_PushEvent(&event);
    } else if ((strcmp(order, "text") == 0 || strcmp(order, "done") == 0) && content) {
        unsigned field = (unsigned)strtoul(name, NULL, 10);
        if (field && field == phone->view.field) {
            phone->typed_field = field;
            phone->typed = true;
            phone->done = order[0] == 'd';
            SDL_strlcpy(phone->typing, content, sizeof(phone->typing));
            SDL_strlcpy(phone->view.text, content, sizeof(phone->view.text));
            event.type = SDL_USEREVENT; /* Only wakes the interface. */
            SDL_PushEvent(&event);
        }
    } else if (strcmp(order, "look") != 0) return 400;
    return 200;
}

static size_t phone_state(const Phone *phone, const char *id, char *target, size_t size) {
    const PhoneField *view = &phone->view;
    size_t at = 0;
    #define PHONE_SAYS(form, value) do { \
        at += (size_t)snprintf(target + at, size - at, "%s", form); \
        at = phone_quote(target, size, at, value); } while (0)
    PHONE_SAYS("{\"id\":", id);
    PHONE_SAYS(",\"name\":", phone->name);
    at += (size_t)snprintf(target + at, size - at, ",\"field\":%u,\"secret\":%s", view->field, view->secret ? "true" : "false");
    PHONE_SAYS(",\"title\":", view->title);
    PHONE_SAYS(",\"hint\":", view->hint);
    PHONE_SAYS(",\"text\":", view->secret ? "" : view->text); /* A password only goes to the TV. */
    #undef PHONE_SAYS
    at += (size_t)snprintf(target + at, size - at, "}");
    return at;
}

static void phone_send(int fd, int status, const char *type, const void *data, size_t size) {
    char head[640];
    const char *reason = status == 200 ? "OK" : status == 403 ? "Forbidden" : status == 404 ? "Not Found" : status == 409 ? "Conflict" : "Bad Request";
    int length = snprintf(head, sizeof(head),
        "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
        "Referrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src 'self'; "
        "connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n\r\n", status, reason, type, size);
    /* Everything fits the buffer of the socket, so a slow phone keeps nobody waiting. */
    int buffer = 192 * 1024;
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &buffer, sizeof(buffer));
    if (send(fd, head, (size_t)length, MSG_NOSIGNAL | MSG_DONTWAIT | (size ? MSG_MORE : 0)) == length && size)
        if (send(fd, data, size, MSG_NOSIGNAL | MSG_DONTWAIT) < 0) return;
    shutdown(fd, SHUT_WR);
}

static void phone_message(Phone *phone, int fd, const uint8_t *body, size_t size) {
    uint8_t plain[PHONE_BODY + 1], reply[PHONE_NONCE + 4096 + PHONE_TAG];
    char state[4096], id[40];
    int status = 400;
    size_t length = 0;
    if (size > PHONE_NONCE + PHONE_TAG && size <= PHONE_BODY) {
        size_t inner = size - PHONE_NONCE - PHONE_TAG;
        uint8_t tag[PHONE_TAG];
        memcpy(tag, body + size - PHONE_TAG, PHONE_TAG);
        SDL_LockMutex(phone->mutex);
        if (!phone_crypt(phone->key, true, false, body, inner, plain, body + PHONE_NONCE, tag)) status = 403;
        else {
            plain[inner] = '\0';
            status = phone_order(phone, (char *)plain, id);
            if (status == 200) {
                length = phone_state(phone, id, state, sizeof(state));
                if (!phone_random(reply, PHONE_NONCE) ||
                    !phone_crypt(phone->key, false, true, reply, length, reply + PHONE_NONCE, (const uint8_t *)state, reply + PHONE_NONCE + length)) status = 400;
            }
        }
        SDL_UnlockMutex(phone->mutex);
        memset(plain, 0, sizeof(plain));
        memset(state, 0, sizeof(state));
    }
    phone_send(fd, status, "application/octet-stream", reply, status == 200 ? PHONE_NONCE + length + PHONE_TAG : 0);
}

/* Answer when the request is complete. Returns true when the connection is finished. */
static bool phone_answer(Phone *phone, PhoneLink *link) {
    link->data[link->length] = '\0';
    char *end = strstr(link->data, "\r\n\r\n");
    if (!end) return link->length + 1 >= sizeof(link->data);
    char *body = end + 4, *line = link->data;
    size_t size = 0;
    while (line < end && (line = strstr(line, "\r\n")) && line < end) {
        line += 2;
        if (strncasecmp(line, "content-length:", 15) == 0) {
            const char *digits = line + 15 + strspn(line + 15, " ");
            size_t count = strspn(digits, "0123456789");
            size = count && count < 6 ? (size_t)atoi(digits) : PHONE_BODY + 1;
        }
    }
    if (size > PHONE_BODY || (size_t)(body - link->data) + size >= sizeof(link->data)) {
        phone_send(link->fd, 400, "text/plain", "", 0);
        return true;
    }
    if (link->length - (size_t)(body - link->data) < size) return false;
    if (strncmp(link->data, "GET / ", 6) == 0 || strncmp(link->data, "GET /?", 6) == 0) phone_send(link->fd, 200, "text/html; charset=utf-8", fos_phone_page, (size_t)fos_phone_page_size);
    else if (strncmp(link->data, "GET /icon.png ", 14) == 0) phone_send(link->fd, 200, "image/png", fos_phone_icon, (size_t)fos_phone_icon_size);
    else if (strncmp(link->data, "GET /hello ", 11) == 0) {
        char hello[80];
        SDL_LockMutex(phone->mutex);
        int length = snprintf(hello, sizeof(hello), "%s %s", phone->session, phone->language);
        SDL_UnlockMutex(phone->mutex);
        phone_send(link->fd, 200, "text/plain", hello, (size_t)length);
    } else if (strncmp(link->data, "POST /say ", 10) == 0) phone_message(phone, link->fd, (const uint8_t *)body, size);
    else phone_send(link->fd, 404, "text/plain", "", 0);
    return true;
}

/* Only for the home network, even if the router lets others through. */
static bool phone_near(const struct sockaddr_in *peer) {
    uint32_t address = ntohl(peer->sin_addr.s_addr);
    return address >> 24 == 10 || address >> 24 == 127 || address >> 20 == 0xac1 || address >> 16 == 0xc0a8 || address >> 16 == 0xa9fe;
}

static int phone_listen(void) {
    const char *other = getenv("FOS_TEST_PHONE_PORT");
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_port = htons((uint16_t)(other ? atoi(other) : PHONE_PORT)), .sin_addr.s_addr = htonl(INADDR_ANY)};
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0), yes = 1;
    if (fd < 0) return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    if (bind(fd, (struct sockaddr *)&address, sizeof(address)) == 0 && listen(fd, 16) == 0) return fd;
    close(fd);
    return -1;
}

static void phone_drop(PhoneLink *link) {
    if (link->fd >= 0) close(link->fd);
    memset(link->data, 0, link->length);
    link->fd = -1;
    link->length = 0;
}

static void phone_accept(Phone *phone, int server) {
    struct sockaddr_in peer;
    socklen_t size = sizeof(peer);
    int fd = accept4(server, (struct sockaddr *)&peer, &size, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (fd < 0) return;
    if (peer.sin_family != AF_INET || !phone_near(&peer)) {
        close(fd);
        return;
    }
    PhoneLink *link = &phone->links[0];
    for (int i = 0; i < PHONE_LINKS; ++i) {
        if (phone->links[i].fd < 0) {
            link = &phone->links[i];
            break;
        }
        if (phone->links[i].until < link->until) link = &phone->links[i];
    }
    phone_drop(link); /* The oldest one when all are taken. */
    link->fd = fd;
    link->until = SDL_GetTicks64() + PHONE_WAIT_MS;
}

static int phone_thread(void *context) {
    Phone *phone = context;
    int server = -1;
    for (int i = 0; i < PHONE_LINKS; ++i) phone->links[i].fd = -1;
    while (!SDL_AtomicGet(&phone->stopping)) {
        struct pollfd waits[PHONE_LINKS + 2];
        if (server < 0) server = phone_listen();
        waits[0] = (struct pollfd){.fd = phone->wake, .events = POLLIN};
        waits[1] = (struct pollfd){.fd = server, .events = POLLIN};
        bool open = false;
        for (int i = 0; i < PHONE_LINKS; ++i) {
            waits[i + 2] = (struct pollfd){.fd = phone->links[i].fd, .events = POLLIN};
            open = open || phone->links[i].fd >= 0;
        }
        if (poll(waits, PHONE_LINKS + 2, open ? 1000 : server < 0 ? 5000 : -1) < 0 && errno != EINTR) break;
        Uint64 now = SDL_GetTicks64();
        for (int i = 0; i < PHONE_LINKS; ++i) {
            PhoneLink *link = &phone->links[i];
            if (link->fd < 0) continue;
            if (waits[i + 2].revents) {
                ssize_t size = recv(link->fd, link->data + link->length, sizeof(link->data) - 1 - link->length, 0);
                if (size > 0) link->length += (size_t)size;
                else if (size == 0 || (errno != EAGAIN && errno != EINTR)) {
                    phone_drop(link);
                    continue;
                }
                if (size > 0 && phone_answer(phone, link)) {
                    phone_drop(link);
                    continue;
                }
            }
            if (now >= link->until) phone_drop(link);
        }
        if (waits[1].revents) phone_accept(phone, server);
    }
    for (int i = 0; i < PHONE_LINKS; ++i) phone_drop(&phone->links[i]);
    if (server >= 0) close(server);
    return 0;
}

static void phone_stop(Phone *phone) {
    if (!phone->thread) return;
    uint64_t one = 1;
    SDL_AtomicSet(&phone->stopping, 1);
    if (write(phone->wake, &one, sizeof(one)) < 0) fprintf(stderr, "FOS_PHONE_WAKE\n");
    SDL_WaitThread(phone->thread, NULL);
    close(phone->wake);
    SDL_DestroyMutex(phone->mutex);
    memset(phone, 0, sizeof(*phone));
}

/* With the key of the phones that are paired. When there is none, only a new code (fresh) makes one. */
static bool phone_start(Phone *phone, bool fresh) {
#ifdef FOS_HAVE_GSTREAMER
    char code[PHONE_CODE + 8];
    uint8_t key[PHONE_KEY];
    if (phone->thread) return true;
    bool known = settings_text("phone_key", code, sizeof(code)) && phone_decode(code, key);
    if (!known) {
        if (!fresh || !phone_random(key, sizeof(key))) return false;
        phone_code(key, code);
        if (!settings_save_text("phone_key", code)) return false;
    }
    memset(phone, 0, sizeof(*phone));
    memcpy(phone->key, key, sizeof(key));
    memset(code, 0, sizeof(code));
    strcpy(phone->language, "en");
    phone_session(phone);
    phone->wake = eventfd(0, EFD_CLOEXEC);
    phone->mutex = SDL_CreateMutex();
    if (phone->wake >= 0 && phone->mutex && !SDL_AtomicGet(&phone->stopping)) phone->thread = SDL_CreateThread(phone_thread, "fos-phone", phone);
    if (phone->thread) return true;
    if (phone->wake >= 0) close(phone->wake);
    if (phone->mutex) SDL_DestroyMutex(phone->mutex);
    memset(phone, 0, sizeof(*phone));
#else
    (void)phone, (void)fresh;
#endif
    return false;
}

static bool phone_recent(Phone *phone, int seconds) {
    int seen = SDL_AtomicGet(&phone->seen);
    return seen && (int)(SDL_GetTicks64() / 1000) + 1 - seen < seconds;
}

#endif
