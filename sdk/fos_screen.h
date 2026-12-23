#ifndef FOS_SCREEN_PROTOCOL_H
#define FOS_SCREEN_PROTOCOL_H

/*
 * How FOS TV and an app that draws its own pictures talk to each other, for example a browser or FOS Cast. The app never
 * touches the screen, the sound output or the remote control. It hands over finished pictures, and gets the
 * keys that are meant for it. FOS draws them, with its own menus above.
 *
 * Both sides send packets of this form through the socket 3 (SOCK_SEQPACKET). A packet ends after the text.
 */

#include <stdint.h>

#define SCREEN_PROTOCOL 1
#define SCREEN_SOCKET 3
#define SCREEN_TEXT 4000
#define SCREEN_SLOTS 16
#define SCREEN_SOUND "sound" /* Name of the socket for sound in $XDG_RUNTIME_DIR. */

typedef enum {
    /* From FOS */
    SCREEN_HELLO = 1, /* a, b: size of the pictures. c: scale in percent. d: SCREEN_PROTOCOL. text: language. */
    SCREEN_SHOWN,     /* a: number of the buffer that is on the screen now. The one before it is free again. */
    SCREEN_DO,        /* text: a word, and what belongs to it after a space. The words depend on the ability. */
    SCREEN_POINTER,   /* a, b: place in the picture. c: 1 while the button is held. d: 0 moves, 1 presses or lets go. */
    SCREEN_WHEEL,     /* a, b: distance. */
    SCREEN_KEY,       /* a: keysym of X11. */
    SCREEN_TYPE,      /* text: for the field that has the focus. a: 1 to replace what is in it, b: 1 to send the form. */
    /* From the app */
    SCREEN_READY = 100,
    SCREEN_BUFFER,    /* A new buffer. a: number. b, c: size. d: DRM format. text: a ScreenPlanes. With one descriptor for each plane. */
    SCREEN_FRAME,     /* a: number of the buffer to show. */
    SCREEN_LOST,      /* a: number of a buffer that is gone, or -1 for all of them. */
    SCREEN_TELL,      /* text: a word, and what belongs to it after a space. */
} ScreenKind;

typedef struct {
    uint32_t kind;
    int32_t a, b, c, d;
    char text[SCREEN_TEXT];
} ScreenPacket;

#define SCREEN_HEAD ((size_t)20)

typedef struct {
    uint64_t modifier;
    uint32_t planes; /* 0 for plain memory: one descriptor, BGRX, with the first stride. */
    uint32_t offsets[4], strides[4];
} ScreenPlanes;

/* May follow the ScreenPlanes of a picture in NV12 or YU12. */
typedef struct {
    uint32_t matrix; /* 601 or 709 */
    uint32_t full; /* 1 when black is 0 and not 16. */
} ScreenColors;

/*
 * Sound: the app connects to the socket and gets one byte with a descriptor of 4096 bytes of memory. It
 * writes 48 kHz, stereo, signed 16 bit. The first 32 bits of the memory count the frames that were heard.
 */

#endif
