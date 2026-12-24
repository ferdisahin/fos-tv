#define _GNU_SOURCE /* For posix_spawn in a session of its own. */
#include <SDL.h>
#include <SDL_ttf.h>
#include <SDL_syswm.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <stdio.h>
#include <string.h>
#include <time.h>
#define FOS_VERSION "0.9.16"

#include "languages.h"
#include "system.h"
#include "library.h"
#include "surround.h"
#include "player.h"
#include "remote_client.h"
#include "cec_input.h"
#include "remote_keys.h"
#include "pads.h"
#include "sounds.h"
#include "art.h"
#include "catalog.h"
#include "wifi.h"
#include "direct.h"
#include "bluetooth.h"
#include "countries.h"
#include "live.h"
#include "record.h"
#include "archive.h"
#include "subtitles.h"
#include "app_ask.h"
#include "apps.h"
#include "shares.h"
#include "disc.h"
#include "app_screen.h"
#include "update.h"
#include "game_covers.h"
#include "qr.h"
#include "phone.h"
#include "profiles.h"
#include "history.h"
#include "intro.h"
#include "weather.h"

#define UI_WIDTH 1280
#define UI_HEIGHT 720
#define TEXT_CACHE_SIZE 160
#define FILE_ROWS 7
#define SETTINGS_COUNT 10
#define SETTINGS_STEP 60
#define SETTINGS_TOP 150
#define ITEM_LIMIT 96
#define DIALOG_OPTIONS 40
#define ROW_LIMIT 4100 /* Enough for all photos. */
#define FILM_SLOTS 72
#define HERO_SLIDES 6
#define SCENE_SLOTS 12
#define FILM_SEASONS 80
#define SUBTITLE_LINES 5
#define SIDE_X 372
#define SIDE_W 852
#define TV_ROWS 8
#define TV_LOGOS 48
#define TV_FAVORITES 500
#define FOS_EXIT_POWEROFF 70
#define FOS_EXIT_REBOOT 71
#define FOS_EXIT_DISPLAY 72 /* fos-session starts the shell again. */
#define USB_LIMIT 8
#define MARGIN_LIMIT 5
#define GRID_SIMILAR 6
#define FILM_TABS (FILM_SEASONS + 4)
#define TILE_LIMIT (APP_LIMIT + 6)
#define TILE_HOLD_MS 550
#define REMOTE_WAIT_MS 90000
#define HOME_ROW 2 /* The row of the home page with the first tiles, below the bar and the film. */
#define APP_SECTIONS 24
#define APP_ENTRIES 1200
#define APP_FAVORITES 200
#define APP_DEPTH 8

typedef enum { FONT_HERO, FONT_TITLE, FONT_LABEL, FONT_CLOCK, FONT_HEAD, FONT_BODY, FONT_SMALL, FONT_COUNT } FontRole;
typedef enum { PAGE_HOME, PAGE_FILMS, PAGE_MUSIC, PAGE_TV, PAGE_FILES, PAGE_APPS, PAGE_APP, PAGE_SETTINGS, PAGE_SEARCH, PAGE_PHOTOS, PAGE_COUNT } Page;
typedef enum {
    ROW_NAV, ROW_HERO, ROW_TILES, ROW_CONTINUE, ROW_RECENT, ROW_GRID, ROW_EMPTY, ROW_LIST, ROW_SETTINGS, ROW_TV,
    ROW_POSTERS, ROW_ACTIONS, ROW_SEASONS, ROW_EPISODE, ROW_SIMILAR, ROW_CARDS, ROW_APP_SEARCH, ROW_SHELF, ROW_SHEET, ROW_APP_WAIT,
    ROW_LETTERS, ROW_DIGITS, ROW_FOUND, ROW_PAST,
    ROW_PHOTO_SHOW, ROW_ALBUMS, ROW_PHOTOS, ROW_NO_PHOTOS
} RowKind;

typedef struct {
    RowKind kind;
    int count;
    int y;
    int height;
    int first;
} Row;

typedef struct {
    uint64_t key;
    int kind;
    bool done;
    SDL_Surface *surface;
    PictureHeader header;
    SDL_Texture *cards[2];
    int widths[2], radii[2];
    bool shaded[2];
    Uint64 used;
    Uint64 asked;
} PictureSlot;

/* What the film pages show, and the subtitles of the video that is playing. */
typedef struct {
    Archive *full; /* Everything there is. */
    Archive *data; /* The same, or only what a child may see. */
    int version;
    bool ready;
    int *grid; /* Works on the wall: series, then films, then other videos. */
    int grid_count;
    int series;
    int films;
    int recent[12];
    int recent_count;
    int continued[RESUME_LIMIT];
    int continue_count;
    /* The slides of the home page, and the picture behind them */
    int slides[HERO_SLIDES];
    int slide_count;
    int slide;
    int slide_old;
    int slide_step;
    uint64_t slide_key;
    Uint64 slide_changed;
    bool slide_by_itself;
    float slide_ease;
    uint64_t back_key; /* 0 for the wallpaper. */
    uint64_t back_old;
    Uint64 back_changed;
    float back_ease;
    uint64_t seek_key; /* The work whose picture should be behind the page. */
    Uint64 seek_since;
    int seek_step;
    uint64_t lead_key; /* The last poster that had the focus, for the top of the film page. */
    Uint64 lead_changed;
    float lead_ease;
    WatchedList watched;
    PictureSlot slots[FILM_SLOTS];
    Uint64 order;
    /* Details */
    uint64_t expected; /* The file to play when its folder is connected, or 0. */
    Uint64 expected_at;
    bool expected_restart;
    int arrived;
    uint64_t open;
    int work;
    int season;
    int seasons[FILM_SEASONS];
    int season_count;
    int tab; /* Of the lower half: a season, or one of the others. */
    int similar[GRID_SIMILAR];
    int similar_count;
    int from_page;
    int from_row;
    int from_column;
    float from_scroll;
    /* Playback */
    SubtitleFile files[SUBTITLE_FILES];
    int file_count;
    Subtitles subtitles;
    int choice; /* -1 for none, then files beside the video, then streams inside it. */
    bool decided;
    double delay;
    int size;
    char shown[1024];
    SDL_Texture *lines[SUBTITLE_LINES];
    SDL_Point spots[SUBTITLE_LINES]; /* Of subtitles that are pictures. */
    SDL_Rect canvas;
    float canvas_stretch;
    TTF_Font *subtitle_font;
    TTF_Font *subtitle_fallback;
    TTF_Font *subtitle_wide;
    int font_size;
    bool panel;
    int panel_row;
    Uint64 next_at;
    Uint64 decide_until;
    bool intro_begun;
    bool intro_inside;
    bool intro_shown;  /* The button is on the screen. */
    bool intro_skipped;
    Uint64 intro_until;
    /* Subtitles from the web */
    SubtitleWish wish;
    SubtitleOffer offers[OFFER_LIMIT];
    int offer_count;
    int asked; /* Number of the wish that is waited for, or 0. */
    bool held; /* The film was paused for the list. */
} FilmUi;

typedef struct {
    SDL_Texture *texture;
    int font;
    int limit;
    SDL_Color color;
    char value[256];
    float width;
    float height;
    Uint64 used;
} TextSprite;

typedef enum { ITEM_SECTION, ITEM_NOTE, ITEM_INFO, ITEM_ACTION, ITEM_TOGGLE, ITEM_SLIDER } ItemKind;

typedef struct {
    ItemKind kind;
    int id;
    int index;
    Icon icon;
    char title[160];
    char value[160];
    uint64_t key;
    int level; /* A bar from 0 to 100, or -1. */
    bool on;
    bool locked;
    int y;
    int height;
    int lines; /* Of a note. */
} Item;

/* The browser, see web_ui.h. */
#define WEB_SITES 15
#define WEB_RECENT 5

typedef struct {
    char url[600];
    char name[80];
} WebSite;

typedef enum { WEB_NO_FILM, WEB_PLAYING, WEB_PAUSED, WEB_WAITING, WEB_ENDED, WEB_FAILED } WebFilmState;

typedef struct {
    WebFilmState state;
    double position, duration; /* No duration when it is live. */
    int width, height;
    bool muted;
} WebFilm;

typedef struct {
    bool open;
    char app[32];
    AppScreen screen;
    bool ended;       /* The engine does not run. */
    Uint64 started_at;
    bool on_page;     /* Otherwise the first page of the browser. */
    int row, column;
    WebSite sites[WEB_SITES], recent[WEB_RECENT];
    int site_count, recent_count;
    char url[600], title[160], failed[200], blocked[120];
    bool back, secure, ads;
    bool fresh;       /* Nothing of the new page is in sight yet. */
    int load, zoom;
    Uint64 bar_until, blocked_at;
    WebFilm film;
    bool full, grown, busy;
    Uint64 controls_until, pressed_at;
    bool had_controls, had_bar;
    bool asking, asking_menu, field_sends;
    bool mouse;
    int x, y, speed;
    SDL_Keycode last_key;
    Uint64 moved_at, held_at;
    int held;
} WebUi;

/* The game center, see games_ui.h. */
#define GAME_SHOTS 32
#define GAMES_RECENT 24

typedef struct {
    char key[32];
    SDL_Texture *wide, *tile;
    bool played, boxed, scene, soft; /* The background is of this viewer; there is a box; a scene; only the colours of the box. */
    Uint64 used;
} GameShot;

typedef struct {
    bool open;
    char app[32];
    GameScan scan;
    GameList list;
    bool searched;
    int filters[GAME_SYSTEMS + 1], filter_count, filter; /* Systems that have games, -1 for all. */
    int *shown, shown_count;
    int *order, order_count; /* For the first page: the last ones first. */
    bool library; /* Otherwise the first page. */
    int at, before, button; /* The tile on the first page. */
    Uint64 changed, opened;
    bool kept;
    time_t played;
    int row, column, scroll; /* In the library row 0 are the systems. On the first page 1 is the rail and 2 the buttons. */
    struct { char key[32]; long seconds; } recent[GAMES_RECENT];
    int recent_count;
    GameCovers covers;
    int covers_version;
    GameShot shots[GAME_SHOTS];
    Uint64 shot_order;
    SDL_Texture *ramp_down, *ramp_side;
    int pads, pads_version;
    char pad[64];
    /* The game that runs */
    bool running, paused, failed;
    AppScreen screen;
    int game;
    double aspect;
    Uint64 started_at;
    uint32_t keys, sent[PADS_PLAYERS]; /* Buttons that the remote control holds. */
    Uint64 key_until[PAD_HOME + 1];
    int stick[PADS_PLAYERS][4];
} GamesUi;

/* Pictures and music from phones, see cast_ui.h. */
typedef enum { CAST_STARTING, CAST_READY, CAST_OFFLINE, CAST_FAILED } CastState;

typedef struct {
    bool open;            /* On the screen. */
    bool running;         /* Also behind other pages, so that devices always find the TV. */
    bool guest;           /* A device has opened the page, and it goes when the device goes. */
    Uint64 guest_until, look_at, retry_at;
    long number;          /* Version of the app that runs. */
    char shown_as[64];
    char app[32];
    AppScreen screen;
    CastState state;
    char code[8];
    Uint64 code_until;
    char name[80];        /* Of the device that is connected. */
    int width, height;    /* Of its picture, or 0. */
    bool music, cover;
    char song[160], artist[160], album[160];
    Direct direct;        /* Android and Windows. */
    DirectView peer;
    int peer_version, peer_failures;
    bool sent;            /* The app knows the address of the device. */
} CastUi;

/* Discs, see disc_ui.h. */
#define DISC_SETTLED 20000 /* A disc that is there at the start does not open the page. */

typedef enum { DISC_PAGE_ASK, DISC_PAGE_LIST, DISC_PAGE_COPY, DISC_PAGE_PICK, DISC_PAGE_JOB } DiscPage;

typedef struct {
    DiscPlace place;
    char name[64], title[64];
    long free; /* Megabytes, or below 0. */
} DiscTarget;

typedef struct {
    bool open;
    DiscPage page;
    int button, row, scroll;
    /* What is shown: the disc in the drive, or an image */
    bool image, waiting;
    int image_number;
    char source[PATH_MAX];
    DiscFacts facts;
    /* The drive */
    DiscWatch watch;
    DriveState state;
    char drive[PATH_MAX];
    int version, discs;
    Uint64 looked_at;
    /* The copy */
    int as, season, episode;
    char name[120];
    bool picked[DISC_TITLES];
    DiscTarget places[1 + USB_LIMIT + SHARE_LIMIT];
    int place_count, place;
    DiscOrder order;
    DiscJob job;
    bool over; /* It has ended, and the page tells how. */
} DiscUi;

typedef enum { DIALOG_NONE, DIALOG_LIST, DIALOG_KEYBOARD, DIALOG_FORM, DIALOG_PIN } DialogKind;

typedef struct {
    DialogKind kind;
    unsigned serial; /* Another one for every dialog. */
    int picture;     /* Room for the code for phones, or 0. */
    int id;
    char title[128];
    char text[160];
    bool large;
    bool broad; /* For long options. */
    /* List */
    char options[DIALOG_OPTIONS][100];
    char values[DIALOG_OPTIONS][24];
    int count;
    int selected;
    int scroll;
    int active;
    /* Keyboard */
    char input[512];
    int minimum;
    int limit;
    bool secret;
    bool reveal;
    int layer;
    int row;
    int column;
    /* Subject */
    WifiNetwork network;
    BluetoothDevice device;
    int number;
    uint64_t subject;
} Dialog;

typedef struct {
    char name[32]; /* The device, as sda1. */
    char title[64];
} UsbDrive;

/* The window for a folder on the network. It stays open until the folder is connected. */
typedef struct {
    Share share;
    char old[64]; /* The name of the entry that is changed, or of one that did not connect. */
    char message[160];
    int field;    /* Computer, folder, user, password, then the button. */
    bool typed;   /* The last key was a letter, so Enter goes on to the next field. */
    bool waiting;
    bool failed;
    bool created; /* Not in the list before, so that giving up removes it. */
} ShareForm;

typedef struct {
    int wifi;
    int bluetooth;
    int saver;
    int saver_look;
    int backdrop;
    int theme;
    int clock12;
    int resume;
    int margin; /* Free edge of the TV in percent. */
    int match; /* Run the TV at the pace of the film. */
    int sounds; /* Play a sound for keys in the menus. */
    int cast;   /* Devices always find the TV. */
    int phone;  /* A phone may be the remote control. */
    int weather; /* WEATHER_OFF, WEATHER_HERE or WEATHER_CHOSEN. */
    int fahrenheit;
    int news;   /* Look for new versions and tell of them. */
    int intro;  /* Find what the episodes of a series begin with. */
    int surround; /* Pass on the sound of a film as it is. */
    int web; /* Look up films on the web. */
    int zone;
    char name[48];
    char speaker[24];
    int lyrics; /* Shown beside the song that plays. */
    int music_web; /* Look up music on the web. */
    int faces;     /* Show photos of the artists. */
    int covers;    /* Show the boxes of games. */
    int repeat;    /* REPEAT_OFF, REPEAT_ALL or REPEAT_ONE. */
} Options;

typedef struct {
    uint64_t key;
    SDL_Surface *surface;
    SDL_Texture *texture;
    Uint64 used;
    bool bright;
} LogoSlot;

typedef struct {
    LiveList *list;
    Guide *guide;
    int version;
    bool loading;
    /* Browsing */
    int section;
    int section_scroll;
    Spring section_y;
    bool side; /* The channels have the focus, not the sections. */
    int *shown;
    int shown_count;
    int selected;
    int scroll;
    char search[72];
    uint64_t favorites[TV_FAVORITES];
    int favorite_count;
    LogoSlot logos[TV_LOGOS];
    Uint64 logo_order;
    /* Watching */
    bool playing;
    int channel;
    bool started;
    bool steady; /* The stream has shown a picture or played sound. */
    bool details;
    bool bar;
    char message[128];
    int attempts;
    int number;
    Uint64 number_until;
    Uint64 zap_at;
    Uint64 retry_at;
    Uint64 changed_at;
    Uint64 playing_since;
    int frames;
    double position;
    /* Behind the broadcast */
    bool held;       /* Paused by the viewer. */
    bool shifted;    /* The copy on the disk plays, not the channel. */
    double held_at;
    double held_position;
    double lag;      /* How far the picture was behind the end of what the server offers. */
    Uint64 second;
    double base;     /* The time at which the position of a live picture was 0. */
    double seek_to;  /* Where the player has to go first, or -1. */
    bool past;       /* Opened anew at an older place that the server keeps. */
    unsigned bitrate;
    double mark;     /* What a running recording had when the viewer paused. */
    int button;
    Recorder shift;
    Recorder record;
    Recorder *copy;  /* One of the two. */
    Recording *recordings;
    int recording_count;
} LiveUi;

/* One line or tile of a page that an app has filled, or a track. */
typedef struct {
    bool folder;
    const char *title, *detail, *picture;
    const char *path; /* What to ask the app for, for a folder. */
    const char *url;  /* What to play. */
} AppEntry;

typedef struct {
    char *text;
    AppEntry *entries;
    int count;
} EntryList;

typedef struct {
    char title[80];
    int first, count;
} AppSection;

typedef struct {
    char title[120];
    char search[60]; /* The name of the search, if there is one. */
    char path[400];
    char query[120];
    bool loading;
    AppError error;
    EntryList list;
    AppSection sections[APP_SECTIONS];
    int section_count;
    int row, column; /* Where the focus was when the next page opened. */
} AppPage;

/* A large tile: a page of FOS TV, or an app. */
typedef struct {
    char id[APP_ID];
    char name[48];
    Icon icon;
    SDL_Color top, bottom;
    int page;
    int logo;
} Tile;

typedef struct {
    AppList installed, offered;
    AppState states[APP_LIMIT];
    StoreState state;
    int version, asked_version, received;
    char installing[APP_ID];
    long installing_size;
    Tile tiles[TILE_LIMIT];
    int tile_count;
    int left_row, left_column; /* The tile that led away from the home page. */
    /* The order that the viewer chose, by tile_key(). */
    char order[TILE_LIMIT][APP_ID + 1];
    int order_count;
    bool ordered; /* It was read. */
    char menu[APP_ID + 1]; /* The tile whose menu is open. */
    char moving[APP_ID + 1]; /* The tile that the arrow keys move. */
    char before[TILE_LIMIT][APP_ID + 1]; /* The order when that began. */
    int before_count;
    SDL_FPoint shift[TILE_LIMIT]; /* Tiles glide from here to their place. */
    Uint64 shift_changed;
    float shift_ease;
    int held; /* Enter on a tile: 1 while it may become a long press, 2 when it was one. */
    Uint64 held_at;
    const AppFacts *cards[2 * APP_LIMIT];
    int card_count;
    char detail[APP_ID]; /* The app whose page is open. */
    int back_row, back_column;
    int from_page_back; /* One more than the page that opened it, or 0. */
    /* The app that is running */
    char running[APP_ID];
    AppPage *pages[APP_DEPTH];
    int depth;
    int asked;
    int from_page, from_row, from_column;
    bool from_detail;
    char favorites_of[APP_ID];
    EntryList favorites;
    bool subtitles; /* An app can look for them. */
    bool heirs, heir[2], heir_asked[2]; /* See apps_inherit. */
} StoreUi;

/* The search over everything */
#define FIND_TEXT 48
#define FIND_LIMIT 30
#define FIND_PAST 5

enum { SHELF_FILMS, SHELF_CHANNELS, SHELF_PLACES, SHELF_ELSEWHERE, SHELF_COUNT };
typedef enum { FIND_TILE, FIND_SETTING, FIND_OFFER, FIND_ALBUM } FindKind;

typedef struct {
    int index;
    int score;
} Found;

typedef struct {
    char *names, *other, *people; /* One piece of memory. */
} FindWords;

typedef struct {
    Tile tile;
    FindKind kind;
    int number;
    int score;
} FindPlace;

typedef struct {
    char text[FIND_TEXT];
    bool stale, stale_films; /* What was found is of an older text, or of an older archive. */
    int64_t minute;
    FindWords *words;
    int word_count;
    Found films[FIND_LIMIT];
    int film_count;
    Found channels[FIND_LIMIT];
    int channel_count;
    FindPlace places[12];
    int place_count;
    Tile elsewhere[4];
    int elsewhere_count;
    int shelves[SHELF_COUNT];
    int shelf_count;
    char past[FIND_PAST][FIND_TEXT];
    int past_count;
    bool past_known;
    int from_page;
} FindUi;

/* Photos */
#define PHOTO_PICTURES 4

typedef enum { SAVER_PHOTOS, SAVER_CLOCK } SaverLook;

typedef struct {
    uint64_t key;
    bool done;
    SDL_Texture *texture; /* NULL when the file could not be read. */
    SDL_Texture *soft;    /* What lies behind a tall photo. */
    int width, height;
    Uint64 asked, used;
} PhotoPicture;

typedef struct {
    Gallery *data;
    bool ready;
    bool inside; /* In an album, or in all photos with the album -1. */
    int album;
    int first, count; /* The photos of the page. */
    PhotoPicture pictures[PHOTO_PICTURES];
    Uint64 order;
    /* The photo on the whole screen, by its place in the list. -1 for none. */
    bool open;
    bool playing;
    bool saving; /* The same for the screen saver. */
    int at, old, wanted, next, kept;
    int step;
    int turn;
    int failures;
    bool slow;
    Uint64 changed, old_changed, wanted_at, drawn_at, label_until;
} PhotoUi;

enum { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE };

/* Music, see music_ui.h. The first ones are the pages of its menu. */
typedef enum { MUSIC_HOME, MUSIC_ALBUMS, MUSIC_ARTISTS, MUSIC_SONGS, MUSIC_LISTS_PAGE, MUSIC_SEARCH, MUSIC_SETTINGS, MUSIC_ALBUM, MUSIC_ARTIST, MUSIC_LIST } MusicView;
#define MUSIC_RECENT 12
#define MUSIC_HITS 100

typedef struct {
    int kind, first, count, y, height;
    const int *list;  /* What is at a place, or NULL when it is the place itself. */
    const char *name;
} MusicLine;

typedef struct {
    int view;
    uint64_t key;     /* Of an album or a list. */
    char name[160];   /* Of an artist. */
    int line, column;
} MusicPlace;

typedef struct {
    int line, length;
    const char *text;
    float y;
} LyricsRow;

typedef struct {
    MusicData *data;
    bool ready, known, asking;
    MusicPlace places[4];
    int depth;
    int zone, side, button;
    int album, artist; /* What is open. */
    MusicLists lists;
    char *picked;      /* The songs that go into a list, with a new line after each. */
    MusicLine *lines;
    int line_count, line_capacity;
    Spring scroll;
    uint64_t recent[MUSIC_RECENT];
    int recent_count, recent_albums[8], recent_shown;
    char search[60];
    int found[8], found_count, hits[MUSIC_HITS], hit_count;
    /* The words of what plays, see lyrics.h */
    Lyrics *lyrics;
    LyricsRow *rows;
    int row_count, sung;
    uint64_t song;      /* Whose words were asked for. */
    Uint64 song_retry;
    Spring words_scroll;
    SDL_Texture *soft; /* The cover behind the page of what plays. */
    uint64_t soft_key;
} MusicUi;

/* Who is watching, see profile_ui.h. */
typedef struct {
    ProfileList all;
    WatchedList films, channels; /* What children may see. */
    char places[1000];           /* Pages and apps for them, by tile_key(). */
    bool open;                   /* The question is on the screen. */
    bool must;                   /* It cannot be left without the PIN. */
    bool locked;                 /* Ask when the screen saver ends. */
    int at, old;
    Uint64 opened, changed;
    int wrong;
    Uint64 wait_until;
} WhoUi;

/* Radio and music */
typedef struct {
    Player player;
    EntryList list;
    char app[APP_ID]; /* Empty for files. */
    int at;
    int attempts;
    int button;
    bool open; /* Its page is on the screen. */
    bool steady;
    double moment;
    Uint64 moved_at;
    Uint64 retry_at;
} ListenUi;

typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    RemoteDisplay remote;
    RemoteKeys remote_keys;
    Pads controllers;
    CecInput cec;
    Sounds sounds;
    Phone phone;
    QrCode phone_qr;
    char phone_shown[QR_BYTES + 1]; /* The address in the code. */
    bool phone_here;
    History history;
    HistoryView history_view;
    int history_version;
    QrCode history_qr;
    bool history_coded; /* The address fits into the picture. */
    uint64_t history_key; /* The video that was recorded last, and until when it does not count again. */
    Uint64 history_until;
    TTF_Font *fonts[FONT_COUNT];
    TTF_Font *fallbacks[FONT_COUNT];
    TTF_Font *wide[FONT_COUNT]; /* With Chinese characters. */
    SDL_RendererInfo info;
    TextSprite cache[TEXT_CACHE_SIZE];
    Uint64 cache_order;
    Art art;
    SystemInfo system;
    Uint64 last_system_check;
    Uint64 last_screen_check;
    bool waits_for_screen;
    Uint64 last_library_check;
    Uint64 volume_changed_at;
    Library library;

    Films films;
    FilmUi film;
    Apps apps;
    Asker asker;
    StoreUi store;
    FindUi find;
    PhotoUi photo;
    MusicUi music;
    WebUi web;
    CastUi cast;
    DiscUi disc;
    GamesUi games;
    ListenUi listen;
    WhoUi who;
    Updates updates;
    Intros intros;
    Weather weather;
    struct {
        WeatherPlace place, found[WEATHER_FOUND];
        WeatherReport report;
        Uint64 reported;
        int found_count;
    } weather_seen; /* The copy of the interface. */
    int weather_version;
    bool weather_fresh;
    int updates_version, updates_received;
    char updates_new[24], updates_told[24]; /* The version that can be installed, and the one that was told of. */
    UsbDrive usb[USB_LIMIT];
    int usb_count;
    bool usb_known;
    unsigned long usb_generation;
    Uint64 usb_looked;
    char usb_leaving[32]; /* The drive that is being released. */
    Uint64 usb_leaving_since;
    char display_trial[16]; /* A mode that waits for a yes. */
    Uint64 display_until;
    Shares shares;
    ShareForm share_form;
    ResumeList resume;

    Player player;
    Uint64 player_controls_until;
    uint64_t playing_key;
    char playing_path[PATH_MAX];
    double resume_at;
    int seek_wait; /* Seconds the viewer went on before the film had opened. */
    Uint64 resume_saved_at;

    int page;
    Row rows[ROW_LIMIT];
    int row_count;
    int row;
    int columns[ROW_LIMIT];
    int old_row;
    int old_column;
    Uint64 focus_changed;
    Uint64 page_changed;
    Uint64 last_step;
    float focus_ease;
    Uint64 remote_until; /* Until then a new remote control is paired by itself. */
    Uint64 remote_retry;
    char remote_address[24]; /* The one that is being paired. */
    bool light; /* The pages are light now, see theme.h. */
    SDL_Texture *sheet; /* Darkens a large picture where words lie over it. */
    float page_ease;
    Spring nav_x;
    Spring nav_w;
    Spring scroll;
    Spring dim;
    Spring list_y;
    Spring continue_x;
    Spring recent_x;
    Spring shelf_x[APP_SECTIONS + 1];

    PerformancePreference preference;
    int volume;
    bool muted;
    bool volume_dirty;
    Options options;
    int settings_tab;
    Item items[ITEM_LIMIT];
    int item_count;
    int item;
    bool item_focus;
    int setup; /* The page of the first setup, or 0. */
    bool region_asked, setup_joined;
    Spring item_scroll;
    Uint64 section_changed; /* Going into a section of the settings and out of it. */
    float section_ease;
    Dialog dialog;
    char notice[160];
    Uint64 notice_until;
    Uint64 last_input;
    SDL_Texture *layer;    /* The interface above a film that has a display layer of its own. */
    bool layer_ready;
    bool layer_controls;
    bool layering;
    bool saver;
    Uint64 sleep_at;
    bool sleep_warned;
    Wifi wifi;
    WifiView wifi_view;
    int wifi_version;
    Uint64 wifi_since;
    Bluetooth bluetooth;
    BluetoothView bluetooth_view;
    int bluetooth_version;
    Uint64 bluetooth_since;
    char pairing[24];
    Live live;
    LiveUi tv;
    int power_request;
    int slow_frames;
    bool running;
    bool lite;
    bool hardware_lite;
    bool adaptive_lite;
    bool animating;
    Uint64 opening; /* Since when the logo of the start covers the page, or 0. */
    SDL_Texture *opening_logo;
    bool self_test;
    Uint64 slow_at;
    double last_frame_ms;
} Shell;

#include "ui.h"

static void apply_profile(Shell *shell) {
    bool pressure = (shell->system.memory_total_mb > 0 && shell->system.memory_available_mb < 180) ||
                    (shell->system.temperature_c >= 80.0);
    shell->lite = shell->preference == PERFORMANCE_LITE ||
        (shell->preference == PERFORMANCE_AUTO && (shell->hardware_lite || shell->adaptive_lite || pressure));
}

static void motion_start(Shell *shell) {
    if (shell->preference == PERFORMANCE_AUTO && shell->adaptive_lite && SDL_GetTicks64() - shell->slow_at >= 30000) {
        shell->adaptive_lite = false;
        shell->slow_frames = 0;
        system_read(&shell->system);
        apply_profile(shell);
    }
    shell->animating = !shell->lite && !shell->self_test;
    shell->last_step = SDL_GetTicks64() - 16;
}

static void focus_move(Shell *shell, int row, int column) {
    if (row < 0 || row >= shell->row_count) return;
    shell->old_row = shell->row;
    shell->old_column = shell->columns[shell->row];
    shell->row = row;
    shell->columns[row] = column < 0 ? 0 : column >= shell->rows[row].count ? shell->rows[row].count - 1 : column;
    shell->focus_changed = SDL_GetTicks64();
    motion_start(shell);
}

static void settings_tab_open(Shell *shell, int tab);
static void settings_build(Shell *shell);
static void find_shown(Shell *shell);
static void find_open(Shell *shell);
static bool find_typing(const Shell *shell);
static void app_leave(Shell *shell);
static void tile_move_end(Shell *shell, bool keep);

static bool kids_page(const Shell *shell, int page);
static void music_open(Shell *shell);
static void music_forget(MusicUi *music);

static void page_open(Shell *shell, int page, int row) {
    /* Whatever leads there, a child stays where it may be. */
    if (profile_child && !kids_page(shell, page)) page = PAGE_HOME, row = 1;
    bool changed = page != shell->page;
    if (page != PAGE_PHOTOS) shell->photo.inside = false;
    /* The home page opens on its tiles, and on the one that led away from it. */
    if (changed && shell->page == PAGE_HOME) {
        bool tile = shell->row < shell->row_count && shell->rows[shell->row].kind == ROW_TILES;
        shell->store.left_row = tile ? shell->row : 0;
        shell->store.left_column = tile ? shell->columns[shell->row] : 0;
    }
    if (shell->store.moving[0]) tile_move_end(shell, true);
    shell->store.held = 0;
    shell->page = page;
    memset(shell->columns, 0, sizeof(shell->columns));
    shell->columns[0] = tab_of(page);
    if (page != PAGE_APP) app_leave(shell);
    if (page != PAGE_APP) shell->store.from_page_back = 0;
    if (page != PAGE_APP && page != PAGE_APPS) shell->store.detail[0] = '\0';
    if (page == PAGE_APPS) {
        apps_look(&shell->apps, false);
        shell->item_focus = shell->store.detail[0] != '\0';
        shell->item = shell->item_count = 0;
        shell->item_scroll = (Spring){0, 0};
    }
    if (changed) shell->page_changed = SDL_GetTicks64();
    if (page == PAGE_SEARCH) find_shown(shell);
    if (is_library_page(page)) library_open(&shell->library, LIBRARY_ALL);
    if (page == PAGE_MUSIC) music_open(shell);
    if (page == PAGE_SETTINGS) settings_tab_open(shell, shell->settings_tab);
    layout(shell);
    shell->old_row = shell->row == 0 && row == 0 ? 0 : -1;
    shell->old_column = -1;
    shell->row = row < shell->row_count ? row : shell->row_count - 1;
    if (page == PAGE_HOME && row == 1) {
        int left = changed ? shell->store.left_row : 0;
        shell->row = left && left < shell->row_count && shell->rows[left].kind == ROW_TILES ? left : HOME_ROW;
        if (shell->row == left) shell->columns[left] = SDL_min(shell->store.left_column, shell->rows[left].count - 1);
    }
    if (page == PAGE_PHOTOS && row == 1 && shell->row_count > 2) shell->row = 2; /* The albums, not the button above them. */
    shell->focus_changed = SDL_GetTicks64();
    if (changed) {
        shell->scroll = shell->continue_x = shell->recent_x = (Spring){0, 0};
        shell->list_y = (Spring){list_target(shell), 0};
    }
    if (page == PAGE_APPS && shell->store.detail[0]) settings_build(shell);
    motion_start(shell);
}

static bool is_enter(SDL_Keycode key) {
    return key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE;
}

static const AppFacts *cast_app(const Shell *shell);
static bool app_enabled(const char *id);
static bool draw_photo_saver(Shell *shell);
static bool phone_beside(Shell *shell);
static void draw_phone_beside(Shell *shell, float x, float y);
static bool draw_phone_code(Shell *shell, int x, int y, int module);
static void phone_page_open(Shell *shell);
static void phone_choice(Shell *shell, int choice);
static void phone_forget(Shell *shell);
static bool kids_known(const Shell *shell);
static bool kids_place(const Shell *shell, const Tile *tile);
static bool kids_film(const Shell *shell, uint64_t key);
static bool kids_channel(const Shell *shell, uint64_t key);
static void kids_turn(Shell *shell, bool film, uint64_t key);
static void draw_avatar(Shell *shell, const Profile *profile, float x, float y, int size, float grow, float alpha);
static const Profile *profile_now(const Shell *shell);
static void who_open(Shell *shell, bool must);
static void build_profiles(Shell *shell);
static void profile_activate(Shell *shell, const Item *item);
static void profile_accept(Shell *shell, const Dialog *done);
static void profile_typed(Shell *shell, int number, const char *value);
static void draw_pin(Shell *shell);
static bool pin_key(Shell *shell, SDL_Keycode key);
#include "settings.h"
#include "weather_ui.h"

static bool playback_silent(Shell *shell);
static void playback_stop(Shell *shell);
static void photo_arrived(Shell *shell, const PictureResult *result);
static void photos_take(Shell *shell, Gallery *fresh);
static void music_take(Shell *shell, MusicData *fresh);
static void music_answered(Shell *shell, MusicAnswer answer);
static SDL_Texture *photo_soft(Shell *shell, const SDL_Surface *surface);
static void draw_music_player(Shell *shell);
static void lyrics_arrived(Shell *shell, Lyrics *lyrics);
static bool lyrics_tick(Shell *shell);
static void lyrics_toggle(Shell *shell);
static int direct_video_fd(Shell *shell);
static int drm_connector_id(void);

static void playback_start(Shell *shell, const char *path, const char *title, bool video, uint64_t key);
static void note_position(Shell *shell);
static bool handle_key(Shell *shell, SDL_Keycode key);

static void draw_web(Shell *shell);
static void web_open(Shell *shell, const char *app);
static void web_close(Shell *shell);
static void games_open(Shell *shell, const char *app);
static void games_close(Shell *shell);
static void cast_open(Shell *shell, const char *app);
static void history_watched(Shell *shell, uint64_t key, double duration);
static void cast_close(Shell *shell);
static void cast_end(Shell *shell);
static void draw_receiver(Shell *shell);
static void disc_open_app(Shell *shell);
static bool disc_open_image(Shell *shell, const char *path);
static void disc_end(Shell *shell);
static bool controls_visible(Shell *shell);
static bool listening(const Shell *shell);
static void listen_stop(Shell *shell);
static void playback_start(Shell *shell, const char *path, const char *title, bool video, uint64_t key);

#include "live_ui.h"
#include "film_ui.h"
#include "intro_ui.h"
#include "device_ui.h"
#include "hero.h"
#include "setup.h"
#include "listen.h"
#include "subtitle_ui.h"
#include "web_ui.h"
#include "cast_ui.h"
#include "apps_ui.h"
#include "disc_ui.h"
#include "games_ui.h"
#include "photo_ui.h"
#include "music_ui.h"
#include "search_ui.h"
#include "phone_ui.h"
#include "about_ui.h"
#include "profile_ui.h"
#include "history_ui.h"


static void draw_screen(Shell *shell) {
    theme_use(page_light(shell));
    if (shell->saver) draw_saver(shell);
    else if (shell->who.open) draw_who(shell);
    else if (shell->player.active) draw_player(shell);
    else if (shell->setup) draw_setup(shell);
    else if (shell->web.open) draw_web(shell);
    else if (shell->cast.open) draw_receiver(shell);
    else if (shell->games.open) draw_games(shell);
    else if (shell->photo.open) draw_photo_page(shell);
    else if (shell->listen.open) draw_listen(shell);
    else if (shell->disc.open) draw_disc(shell);
    else if (shell->page == PAGE_MUSIC) draw_music(shell);
    else draw_page(shell);
    if (!shell->saver) {
        if (!shell->who.open && !shell->player.active && !shell->setup && !shell->web.open && !shell->games.open && !shell->cast.width && !shell->photo.open && !shell->disc.open) draw_edges(shell);
        if (shell->dialog.kind) draw_dialog(shell);
        if (cast_chip(shell) && !shell->who.open) draw_cast_chip(shell);
        draw_notice(shell);
    }
}

#ifdef FOS_HAVE_GSTREAMER
/* A film with a layer of its own: only draw what is above it. */
static void layer_draw(Shell *shell) {
    SDL_Renderer *renderer = shell->renderer;
    if (!shell->layer) {
        shell->layer = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, screen_video.width, screen_video.height);
        if (!shell->layer) return;
    }
    if (!shell->layer_ready) {
        /* The menu below shows beside a film that does not fill the screen. */
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_RenderPresent(renderer);
        shell->layer_ready = true;
    }
    shell->layer_controls = controls_visible(shell);
    if (SDL_SetRenderTarget(renderer, shell->layer) != 0) return;
    SDL_RenderSetScale(renderer, (float)screen_video.width / UI_WIDTH, (float)screen_video.height / UI_HEIGHT);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    shell->layering = true;
    draw_screen(shell);
    shell->layering = false;
    SDL_SetRenderTarget(renderer, NULL);
    bool subtitle = shell->film.choice >= 0 && shell->film.shown[0];
    if (!shell->layer_controls && !cast_chip(shell) && !subtitle && !shell->film.panel && !shell->film.intro_shown && !shell->who.open && !shell->dialog.kind && !shell->notice[0]) screen_layer_hide();
    else screen_layer_show(renderer, shell->layer);
}

/* Whether something above the film changed with the time. */
static bool layer_due(Shell *shell) {
    char value[sizeof(shell->film.shown)];
    if (shell->layer_controls != controls_visible(shell)) return true;
    if (shell->film.choice < 0) return false;
    subtitle_now(shell, value, sizeof(value));
    return strcmp(value, shell->film.shown) != 0;
}
#endif

static bool mirror_due(Shell *shell) {
    RemoteDisplay *remote = &shell->remote;
    /* Reading the picture back takes time, so leave more room for a film. */
    return remote->pending && remote_watched(remote) && SDL_GetTicks64() - remote->copied_at >= (shell->player.active || (shell->web.open && shell->web.full) || shell->games.running || shell->cast.width ? 200 : 66);
}

/* Draw the picture of the TV once more at the size of the remote display. */
static void mirror_draw(Shell *shell) {
    RemoteDisplay *remote = &shell->remote;
    SDL_Surface *surface = remote->surface;
    Uint64 begin = SDL_GetTicks64();
    /* In the other formats SDL trades red and blue of a film that the processor has decoded. */
    if (!remote->copy) remote->copy = SDL_CreateTexture(shell->renderer, SDL_PIXELFORMAT_BGR888, SDL_TEXTUREACCESS_TARGET, UI_WIDTH, UI_HEIGHT);
    remote->pending = false;
    remote->copied_at = begin;
#ifdef FOS_HAVE_GSTREAMER
    player_picture(&shell->player, shell->renderer);
#endif
    if (!remote->copy || SDL_SetRenderTarget(shell->renderer, remote->copy) != 0) return;
    draw_screen(shell);
    bool read = SDL_RenderReadPixels(shell->renderer, NULL, surface->format->format, surface->pixels, surface->pitch) == 0;
    SDL_SetRenderTarget(shell->renderer, NULL);
    if (read) remote_publish(remote);
    static bool reported;
    if (!reported) fprintf(stderr, "FOS_MIRROR copied=%s ms=%llu\n", read ? "yes" : "no", (unsigned long long)(SDL_GetTicks64() - begin));
    reported = true;
}

/* The interface comes out of the logo that fos-splash has shown until now. A key ends it early. */
#define OPENING_HOLD 700
#define OPENING_FADE 450

static void opening_start(Shell *shell) {
    const char *forced = getenv("FOS_OPENING");
    if (!(forced && *forced == '1') && (shell->remote.enabled || shell->system.uptime_s < 0 || shell->system.uptime_s > 40)) return;
    SDL_Surface *picture = art_embedded(fos_logo, fos_logo_size);
    if (!picture) return;
    shell->opening_logo = art_picture(&shell->art, picture, picture->w / 3, picture->h / 3, 0, false);
    SDL_FreeSurface(picture);
    if (shell->opening_logo) shell->opening = SDL_GetTicks64();
}

static void opening_end(Shell *shell) {
    if (shell->opening_logo) SDL_DestroyTexture(shell->opening_logo);
    shell->opening_logo = NULL;
    shell->opening = 0;
}

static void opening_draw(Shell *shell) {
    if (!shell->opening) return;
    Uint64 now = SDL_GetTicks64(), age = now - shell->opening;
    if (shell->last_input > shell->opening && age < OPENING_HOLD) {
        shell->opening = now - OPENING_HOLD;
        shell->last_input = shell->opening;
        age = OPENING_HOLD;
    }
    if (age >= OPENING_HOLD + OPENING_FADE) {
        opening_end(shell);
        return;
    }
    float left = age <= OPENING_HOLD ? 1 : 1 - (float)(age - OPENING_HOLD) / OPENING_FADE;
    left = left * left * (3 - 2 * left);
    int w = 0, h = 0;
    SDL_QueryTexture(shell->opening_logo, NULL, NULL, &w, &h);
    float width = w / shell->art.scale, height = h / shell->art.scale;
    fill(shell->renderer, 0, 0, UI_WIDTH, UI_HEIGHT, (SDL_Color){0, 0, 0, (Uint8)(255 * left)});
    /* Its black ground must not show as a box, so only its light is added. */
    SDL_SetTextureBlendMode(shell->opening_logo, SDL_BLENDMODE_ADD);
    SDL_SetTextureAlphaMod(shell->opening_logo, (Uint8)(255 * left * left));
    SDL_FRect place = {(UI_WIDTH - width) / 2, (UI_HEIGHT - height) / 2, width, height};
    SDL_RenderCopyF(shell->renderer, shell->opening_logo, NULL, &place);
    shell->animating = true;
}

static void draw(Shell *shell, const char *snapshot) {
    Uint64 begin = SDL_GetPerformanceCounter();
    SDL_Renderer *renderer = shell->renderer;
    if ((shell->page == PAGE_SETTINGS || app_page_open(shell) || shell->setup) && !shell->player.active) settings_build(shell);
    hero_update(shell);
    motion_step(shell, !shell->animating || shell->lite || shell->self_test);
#ifdef FOS_HAVE_GSTREAMER
    if (shell->player.layered && !snapshot) {
        layer_draw(shell);
        if (shell->remote.mirror) shell->remote.pending = true;
        shell->last_frame_ms = (double)(SDL_GetPerformanceCounter() - begin) * 1000.0 / SDL_GetPerformanceFrequency();
        return;
    }
    shell->layer_ready = false;
    if (!shell->player.active) screen_match(0);
#endif
    draw_screen(shell);
    opening_draw(shell);

    if (snapshot) {
        SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, UI_WIDTH, UI_HEIGHT, 32, SDL_PIXELFORMAT_ARGB8888);
        if (surface) {
            if (SDL_RenderReadPixels(renderer, NULL, surface->format->format, surface->pixels, surface->pitch) == 0)
                SDL_SaveBMP(surface, snapshot);
            SDL_FreeSurface(surface);
        }
    }
    SDL_RenderPresent(renderer);
    if (shell->remote.mirror) shell->remote.pending = true;
    else remote_publish(&shell->remote);
    shell->last_frame_ms = (double)(SDL_GetPerformanceCounter() - begin) * 1000.0 / SDL_GetPerformanceFrequency();
    /* Note once in the log how smoothly the first few slides of the home page turned. */
    static int turns, turn_frames, turn_late;
    static double turn_worst;
    if (turns < 3 && shell->page == PAGE_HOME && !shell->player.active) {
        if (shell->film.slide_ease < 1) {
            ++turn_frames;
            turn_late += shell->last_frame_ms > 20;
            turn_worst = fmax(turn_worst, shell->last_frame_ms);
        } else if (turn_frames) {
            fprintf(stderr, "FOS_SLIDE frames=%d late=%d worst_ms=%.1f\n", turn_frames, turn_late, turn_worst);
            turn_worst = turn_frames = turn_late = 0;
            ++turns;
        }
    }
    if (shell->animating && !shell->player.active && shell->preference == PERFORMANCE_AUTO) {
        if (shell->last_frame_ms > 30.0) ++shell->slow_frames;
        else shell->slow_frames = 0;
        if (shell->slow_frames >= 4) {
            shell->adaptive_lite = true;
            shell->slow_at = SDL_GetTicks64();
            apply_profile(shell);
            draw(shell, NULL);
        }
    }
}

static int direct_video_fd(Shell *shell) {
#if defined(SDL_VIDEO_DRIVER_KMSDRM)
    const char *enabled = getenv("FOS_KMS_VIDEO");
    if (enabled && strcmp(enabled, "1") == 0 && shell->window) {
        SDL_SysWMinfo info;
        SDL_VERSION(&info.version);
        if (SDL_GetWindowWMInfo(shell->window, &info) && info.subsystem == SDL_SYSWM_KMSDRM)
            return info.info.kmsdrm.drm_fd;
    }
#else
    (void)shell;
#endif
    return -1;
}

static int drm_connector_id(void) {
    const char *value = getenv("FOS_DRM_CONNECTOR_ID");
    if (!value) return -1;
    char *end = NULL;
    long id = strtol(value, &end, 10);
    return end && *end == '\0' && id > 0 && id <= INT_MAX ? (int)id : -1;
}

/* Save where the viewer is, then refresh the continue row. */
static void note_position(Shell *shell) {
    Player *player = &shell->player;
    if (shell->self_test || !shell->playing_key || player->failed || shell->resume_at > 0) return;
    double position = player->finished ? player->duration : player->position;
    if (player->duration > 0 && resume_note(&shell->resume, shell->playing_key, position, player->duration))
        resume_save(&shell->resume);
    if (player->duration > 60 && position >= player->duration * 0.95) {
        watched_set(&shell->film.watched, shell->playing_key, true);
        history_watched(shell, shell->playing_key, player->duration);
    }
    shell->resume_saved_at = SDL_GetTicks64();
}

static void playback_stop(Shell *shell) {
    note_position(shell);
    tv_leave(shell);
    player_stop(&shell->player);
    subtitle_reset(shell);
    shell->film.panel = false;
    shell->playing_key = 0;
    shell->resume_at = 0;
    SDL_AtomicSet(&shell->films.paused, 0);
    refresh_continued(shell);
    motion_start(shell);
}

/* Choose the audio output. Returns true if there is none. */
static bool playback_silent(Shell *shell) {
    sounds_hold(&shell->sounds, true);
    const char *virtual_display = SDL_getenv("FOS_FORCE_SOFTWARE");
    const BluetoothDevice *speaker = active_speaker(shell);
    if (speaker) {
        snprintf(player_audio_device, sizeof(player_audio_device), "fos_bluetooth:DEV=%s", speaker->address);
        return false;
    }
    player_audio_device[0] = '\0';
    return shell->remote.enabled || (virtual_display && strcmp(virtual_display, "1") == 0);
}

/* What the key did, as a sound. */
static SoundKind key_sound(SDL_Keycode key, bool changed) {
    if (is_enter(key)) return changed ? SOUND_SELECT : SOUND_EDGE;
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) return changed ? SOUND_BACK : SOUND_EDGE;
    if (key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP || key == SDLK_DOWN || key == SDLK_PAGEUP || key == SDLK_PAGEDOWN || key == SDLK_TAB)
        return changed ? SOUND_MOVE : SOUND_EDGE;
    return key == SDLK_HOME && changed ? SOUND_BACK : SOUND_NONE;
}

static bool controls_visible(Shell *shell) {
    Player *player = &shell->player;
    return player->direct || player->failed || player->paused || player->finished || !player->texture || SDL_GetTicks64() < shell->player_controls_until;
}

static void playback_start(Shell *shell, const char *path, const char *title, bool video, uint64_t key) {
    listen_stop(shell);
    bool silent = playback_silent(shell);
    SDL_AtomicSet(&shell->films.paused, 1);
    film_begin(shell, path);
    snprintf(shell->playing_path, sizeof(shell->playing_path), "%s", path);
    shell->player.active = true;
    snprintf(shell->player.title, sizeof(shell->player.title), "%.255s", title);
    shell->player_controls_until = SDL_GetTicks64() + 4000;
    draw(shell, NULL);
    int width = UI_WIDTH, height = UI_HEIGHT;
    SDL_GetRendererOutputSize(shell->renderer, &width, &height);
    player_start(&shell->player, path, title, silent, width, height, video ? direct_video_fd(shell) : -1, drm_connector_id());
    player_set_volume(&shell->player, shell->volume, shell->muted);
    const ResumePoint *point = video && shell->options.resume ? resume_find(&shell->resume, key) : NULL;
    shell->playing_key = video ? key : 0;
    intro_begin(shell);
    shell->resume_at = point ? point->position : 0;
    shell->seek_wait = 0;
    shell->resume_saved_at = SDL_GetTicks64();
}

/* Go on or back. Until the film has opened the wish is kept. */
static bool playback_seek(Shell *shell, int seconds) {
    if (!shell->playing_key || shell->player.failed || (shell->player.frames > 0 && !shell->resume_at && !shell->seek_wait))
        return player_seek(&shell->player, seconds);
    shell->seek_wait += seconds;
    return true;
}

/* Jump to the saved position as soon as the stream can seek, and save progress now and then. */
static bool playback_tick(Shell *shell) {
    Player *player = &shell->player;
    if (player->failed || !shell->playing_key) return false;
    bool redraw = film_tick(shell);
    if ((shell->resume_at > 0 || shell->seek_wait) && player->frames > 0 && player->duration > 0) {
        double offset = shell->resume_at - player->position;
        if (offset <= 1 || shell->resume_at >= player->duration * 0.95) offset = 0;
        if (offset > 0 || shell->seek_wait) player_seek(player, (int)offset + shell->seek_wait);
        shell->resume_at = shell->seek_wait = 0;
    }
    if (SDL_GetTicks64() - shell->resume_saved_at >= 30000) note_position(shell);
    return redraw;
}

static bool activate(Shell *shell) {
    const Row *row = &shell->rows[shell->row];
    int column = shell->columns[shell->row];
    switch (row->kind) {
        case ROW_NAV:
            if (nav_tab(shell, column) == TAB_PROFILE) {
                who_open(shell, false);
                return true;
            }
            if (nav_tab(shell, column) == TAB_LISTEN) {
                listen_open(shell);
                return true;
            }
            if (shell->row_count > 1) focus_move(shell, shell->page == PAGE_HOME ? HOME_ROW : 1, shell->columns[shell->page == PAGE_HOME ? HOME_ROW : 1]);
            return true;
        case ROW_HERO:
            if (shell->page == PAGE_HOME && shell->film.slide_count) {
                int work = hero_work(shell);
                if (column == 0) return film_play(shell, film_target(shell, work), false);
                film_open(shell, work);
                return true;
            }
            if (shell->film.recent_count && column == 0) return film_play(shell, featured_film(shell), false);
            if (shell->page == PAGE_FILMS) {
                if (column == 1) film_open(shell, shell->film.data->files[featured_film(shell)].work);
                else find_open(shell);
                return true;
            }
            if (profile_child) who_open(shell, false);
            else page_open(shell, column == 0 ? PAGE_FILES : PAGE_SETTINGS, 1);
            return true;
        case ROW_TILES: tile_open(shell, row->first + column); return true;
        case ROW_CARDS: app_detail_open(shell, shell->store.cards[row->first + column]->id); return true;
        case ROW_APP_SEARCH:
        case ROW_APP_WAIT:
        case ROW_SHELF:
        case ROW_SHEET: return app_enter(shell);
        case ROW_LETTERS:
        case ROW_DIGITS:
        case ROW_FOUND:
        case ROW_PAST: return find_enter(shell);
        case ROW_PHOTO_SHOW:
        case ROW_ALBUMS:
        case ROW_PHOTOS:
        case ROW_NO_PHOTOS: return photos_enter(shell);
        case ROW_CONTINUE: return film_play(shell, shell->film.continued[column], false);
        case ROW_RECENT: film_open(shell, shell->film.recent[column]); return true;
        case ROW_EMPTY:
            if (profile_child) return false;
            page_open(shell, PAGE_FILES, 1);
            return true;
        default: return film_activate(shell);
    }
}

/* Play the chosen track, and then the others of its folder. */
static bool listen_folder(Shell *shell) {
    const Library *library = &shell->library;
    AppEntry *entries = calloc((size_t)library->count + 1, sizeof(*entries));
    char *text = malloc((size_t)(library->count + 1) * (PATH_MAX + 256));
    int count = 0, chosen = 0;
    for (int i = 0; entries && text && i < library->count; ++i) {
        const LibraryEntry *item = &library->entries[i];
        char *path = text + (size_t)count * (PATH_MAX + 256), *title = path + PATH_MAX;
        if (item->directory || !library_matches(item->name, LIBRARY_AUDIO) || snprintf(path, PATH_MAX, "%s/%s", library->path, item->name) >= PATH_MAX) continue;
        catalog_title(title, 256, item->name);
        if (i == library->selected) chosen = count;
        entries[count++] = (AppEntry){.title = title, .detail = "", .picture = "", .path = "", .url = path};
    }
    if (count) listen_start(shell, "", entries, count, chosen);
    free(entries);
    free(text);
    return count > 0;
}

static bool handle_library(Shell *shell, SDL_Keycode key) {
    Library *library = &shell->library;
    if (key == SDLK_UP || key == SDLK_DOWN) {
        if (key == SDLK_UP && (library->detail || library->selected == 0)) {
            focus_move(shell, 0, tab_of(shell->page));
            return true;
        }
        if (library->detail) return false;
        int scroll = library->scroll;
        library_move(library, key == SDLK_UP ? -1 : 1, FILE_ROWS);
        shell->old_row = shell->row;
        /* When the list itself scrolls the marker stays in place. */
        if (scroll != library->scroll) shell->list_y = (Spring){list_target(shell), 0};
        motion_start(shell);
        return true;
    }
    if (key == SDLK_LEFT) return library_back(library);
    if (!is_enter(key) || !library->count) return false;
    LibraryEntry *item = &library->entries[library->selected];
    char photo[PATH_MAX];
    if (!item->directory && photo_file(item->name) && snprintf(photo, sizeof(photo), "%s/%s", library->path, item->name) < (int)sizeof(photo) && photo_open_path(shell, photo)) return true;
    size_t length = strlen(item->name);
    if (!item->directory && length > 4 && strcasecmp(item->name + length - 4, ".iso") == 0) {
        char path[PATH_MAX];
        return snprintf(path, sizeof(path), "%s/%s", library->path, item->name) < (int)sizeof(path) && disc_open_image(shell, path);
    }
    bool video = library_matches(item->name, LIBRARY_VIDEO), audio = library_matches(item->name, LIBRARY_AUDIO);
    if (!shell->self_test && !library->detail && !item->directory && (video || audio)) {
        char path[PATH_MAX], title[256];
        if (snprintf(path, sizeof(path), "%s/%s", library->path, item->name) >= (int)sizeof(path)) return false;
        catalog_title(title, sizeof(title), item->name);
        if (audio) return listen_folder(shell);
        playback_start(shell, path, title, video, catalog_key(path, item->size));
        return true;
    }
    if (!library_select(library)) return false;
    shell->list_y = (Spring){list_target(shell), 0};
    return true;
}

/* Rows of one wall keep the column when the focus moves up or down. */
static int row_group(RowKind kind) {
    return kind == ROW_GRID || kind == ROW_POSTERS ? 1 : kind == ROW_TILES ? 2 : kind == ROW_CARDS ? 3 : kind == ROW_SHEET ? 4 : kind == ROW_ALBUMS ? 5 : kind == ROW_PHOTOS ? 6 : 0;
}

static bool handle_key(Shell *shell, SDL_Keycode key) {
    /* A letter comes once more as text, which goes into the field. */
    if (find_typing(shell) && key >= SDLK_SPACE && key < SDLK_DELETE) return false;
    if (key == SDLK_AC_BACK) key = SDLK_ESCAPE;
    if (key == SDLK_APPLICATION) key = SDLK_MENU;
    if (key == SDLK_POWER || key == SDLK_SLEEP) {
        if (shell->player.active) playback_stop(shell);
        dialog_confirm(shell, SET_POWEROFF, T("Cihaz kapatılsın mı?"), shell->tv.record.thread ? T("Süren kayıt burada biter.") : "", T("Kapat"));
        return true;
    }
    if (shell->dialog.kind && (!shell->player.active || shell->who.open || shell->dialog.id == SET_SUBTITLE_WAIT || shell->dialog.id == SET_SUBTITLE_PICK ||
        shell->dialog.id == SET_LIVE_RECORD || shell->dialog.id == SET_LIVE_RECORD_END)) {
        bool typing = shell->dialog.kind == DIALOG_KEYBOARD || shell->dialog.kind == DIALOG_FORM;
        if (typing || (key != SDLK_HOME && key != SDLK_AC_HOME)) return dialog_key(shell, key);
        dialog_key(shell, SDLK_ESCAPE);
    }
    if (shell->player.active && shell->film.panel && !shell->who.open && !shell->tv.playing && key != SDLK_HOME && key != SDLK_AC_HOME &&
        key != SDLK_VOLUMEUP && key != SDLK_VOLUMEDOWN && key != SDLK_AUDIOMUTE) return panel_key(shell, key);
    if (key == SDLK_VOLUMEUP || key == SDLK_VOLUMEDOWN || key == SDLK_AUDIOMUTE ||
        key == SDLK_PLUS || key == SDLK_EQUALS || key == SDLK_MINUS || key == SDLK_m) {
        if (key == SDLK_AUDIOMUTE || key == SDLK_m) shell->muted = !shell->muted;
        else {
            int change = key == SDLK_VOLUMEDOWN || key == SDLK_MINUS ? -5 : 5;
            shell->volume += change;
            if (shell->volume < 0) shell->volume = 0;
            if (shell->volume > 100) shell->volume = 100;
            shell->muted = false;
            shell->volume_dirty = true;
            shell->volume_changed_at = SDL_GetTicks64();
        }
        if (listening(shell)) player_set_volume(&shell->listen.player, shell->volume, shell->muted);
        if (shell->player.active) {
            player_set_volume(&shell->player, shell->volume, shell->muted);
            shell->player_controls_until = SDL_GetTicks64() + 4000;
        }
        return true;
    }
    if (shell->setup && !shell->player.active) return setup_key(shell, key);
    if (shell->who.open) return who_key(shell, key);
    if (key == SDLK_HOME || key == SDLK_AC_HOME) {
        if (shell->player.active) playback_stop(shell);
        shell->listen.open = false;
        web_close(shell);
        games_close(shell);
        cast_close(shell);
        photo_close(shell);
        disc_close(shell);
        page_open(shell, PAGE_HOME, 1);
        return true;
    }
    if (shell->web.open) return web_key(shell, key);
    if (shell->cast.open) return cast_key(shell, key);
    if (shell->games.open) return games_key(shell, key);
    if (shell->photo.open && !shell->player.active && key != SDLK_AC_SEARCH && key != SDLK_F13 && key != SDLK_F14 && key != SDLK_F15) return photo_key(shell, key);
    if (!shell->player.active && listening(shell)) {
        if (shell->listen.open) return listen_key(shell, key);
        /* The keys of the remote control also work from the menus. */
        if (key == SDLK_AUDIOPLAY || key == SDLK_PAUSE || key == SDLK_AUDIOSTOP || key == SDLK_AUDIONEXT || key == SDLK_AUDIOPREV) return listen_key(shell, key);
    }

    if (key >= SDLK_KP_1 && key <= SDLK_KP_0) key = key == SDLK_KP_0 ? SDLK_0 : SDLK_1 + (key - SDLK_KP_1);
    if (shell->tv.playing) return tv_playing_key(shell, key);
    if (shell->player.active) {
        shell->player_controls_until = SDL_GetTicks64() + 4000;
        if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE || key == SDLK_AUDIOSTOP) playback_stop(shell);
        else if (shell->film.next_at && (is_enter(key) || key == SDLK_AUDIOPLAY)) film_play(shell, film_next(shell), false);
        else if (shell->film.intro_shown && is_enter(key)) intro_skip(shell);
        else if ((key == SDLK_UP || key == SDLK_DOWN || key == SDLK_MENU) && !shell->player.failed) {
            player_languages(&shell->player);
            shell->film.panel = true;
        }
        else if (key == SDLK_AUDIOPLAY) {
            if (shell->player.paused || shell->player.finished) player_toggle(&shell->player);
        } else if (key == SDLK_PAUSE) {
            if (!shell->player.paused) player_toggle(&shell->player);
        } else if (is_enter(key)) player_toggle(&shell->player);
        else if (key == SDLK_LEFT) playback_seek(shell, -10);
        else if (key == SDLK_RIGHT) playback_seek(shell, 10);
        else if (key == SDLK_AUDIOREWIND) playback_seek(shell, -30);
        else if (key == SDLK_AUDIOFASTFORWARD) playback_seek(shell, 30);
        else if (key == SDLK_AUDIONEXT && film_next(shell) >= 0) {
            note_position(shell);
            film_play(shell, film_next(shell), false);
        }
        else return false;
        return true;
    }

    if (shell->disc.open) {
        if (key != SDLK_AC_SEARCH && key != SDLK_F13 && key != SDLK_F14 && key != SDLK_F15) return disc_key(shell, key);
        disc_close(shell);
    }
    if (shell->store.moving[0]) return tile_move_key(shell, key);
    /* Keys of remote controls for Google TV and the like. */
    if (key == SDLK_AC_SEARCH) {
        find_open(shell);
        return true;
    }
    if (key == SDLK_F13 || key == SDLK_F14 || key == SDLK_F15) {
        if (profile_child && key != SDLK_F13) return false;
        photo_close(shell);
        page_open(shell, key == SDLK_F13 ? PAGE_TV : key == SDLK_F14 ? PAGE_SETTINGS : PAGE_APPS, 1);
        return true;
    }
    if (shell->page == PAGE_MUSIC) return music_key(shell, key);
    if (shell->page == PAGE_SEARCH) {
        bool changed = false;
        if (find_key(shell, key, &changed)) return changed;
    }
    if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
        if (shell->page == PAGE_SETTINGS && shell->row > 0 && settings_leave_items(shell)) return true;
        if (app_page_open(shell)) {
            app_detail_close(shell);
            return true;
        }
        if (shell->page == PAGE_APP) return app_back(shell);
        if (shell->page == PAGE_PHOTOS && photos_back(shell)) return true;
        if (shell->page == PAGE_TV && shell->row > 0 && shell->tv.side) return handle_tv(shell, SDLK_ESCAPE);
        if (shell->row > 0 && is_library_page(shell->page) && library_back(&shell->library)) {
            shell->list_y = (Spring){list_target(shell), 0};
            return true;
        }
        if (shell->page == PAGE_FILMS && shell->film.open) {
            film_close(shell);
            return true;
        }
        if (shell->page != PAGE_HOME) page_open(shell, PAGE_HOME, 1);
        else if (shell->row != HOME_ROW) focus_move(shell, HOME_ROW, shell->columns[HOME_ROW]);
        else return false;
        return true;
    }

    RowKind kind = shell->rows[shell->row].kind;
    if (kind == ROW_NAV && (key == SDLK_LEFT || key == SDLK_RIGHT)) {
        int next = shell->columns[0] + (key == SDLK_LEFT ? -1 : 1);
        if (next < 0 || next >= shell->rows[0].count) return false;
        int tab = nav_tab(shell, next);
        if (tabs[tab].page < 0) focus_move(shell, 0, next);
        else {
            shell->settings_tab = 0;
            if (tabs[tab].page == PAGE_SEARCH) {
                shell->find.text[0] = '\0';
                shell->find.from_page = PAGE_HOME;
            }
            page_open(shell, tabs[tab].page, 0);
        }
        return true;
    }
    if (kind == ROW_SETTINGS) return handle_settings(shell, key);
    if (kind == ROW_LIST) return handle_library(shell, key);
    if (kind == ROW_TV) return handle_tv(shell, key);
    if (is_enter(key)) return activate(shell);
    if (key == SDLK_MENU && kind == ROW_TILES && shell->page == PAGE_HOME) return tile_menu(shell);
    if (key == SDLK_MENU && kids_wall(shell) >= 0) return kids_wall_turn(shell);
    if (key == SDLK_MENU && shell->page == PAGE_APP) return app_favorite_key(shell);
    int column = shell->columns[shell->row];
    if (kind == ROW_HERO && shell->page == PAGE_HOME && shell->film.slide_count > 1 &&
        ((key == SDLK_LEFT && column == 0) || (key == SDLK_RIGHT && column + 1 == shell->rows[shell->row].count))) {
        hero_turn(shell, key == SDLK_LEFT ? -1 : 1, false);
        return true;
    }
    if (key == SDLK_LEFT && column > 0) focus_move(shell, shell->row, column - 1);
    else if (key == SDLK_RIGHT && column + 1 < shell->rows[shell->row].count) focus_move(shell, shell->row, column + 1);
    else if (key == SDLK_UP && shell->row > 0) {
        int up = shell->row - 1;
        if (up == 0 && shell->page == PAGE_FILMS && shell->film.open) return false;
        focus_move(shell, up, up == 0 ? tab_of(shell->page) : row_group(shell->rows[up].kind) && row_group(kind) == row_group(shell->rows[up].kind) ? column : shell->columns[up]);
    } else if (key == SDLK_DOWN && shell->row + 1 < shell->row_count) {
        int down = shell->row + 1;
        focus_move(shell, down, row_group(shell->rows[down].kind) && row_group(kind) == row_group(shell->rows[down].kind) ? column : shell->columns[down]);
    } else return false;
    if (kind == ROW_SEASONS && shell->rows[shell->row].kind == ROW_SEASONS) film_tab_choose(shell, shell->columns[shell->row]);
    return true;
}

/*
 * A long press on Enter opens the menu of a tile, so on tiles a short one counts when the key is released.
 * Returns true when the event is used up. A key that was pressed without SDL_PRESSED has no release.
 */
static bool hold_key(Shell *shell, SDL_Event *event) {
    StoreUi *store = &shell->store;
    bool down = event->type == SDL_KEYDOWN;
    if (games_event(shell, event)) return true;
    if (shell->who.open) {
        store->held = 0;
        return !down || (event->key.repeat && is_enter(event->key.keysym.sym));
    }
    if (shell->web.open && is_enter(event->key.keysym.sym)) return web_hold(shell, event);
    if (shell->games.open) return !down;
    if (!is_enter(event->key.keysym.sym)) {
        if (down) store->held = 0;
        return !down;
    }
    if (!down) {
        bool tap = store->held == 1;
        store->held = 0;
        if (tap) event->type = SDL_KEYDOWN;
        return !tap;
    }
    if (event->key.repeat && store->held) return true;
    store->held = 0;
    if (event->key.state != SDL_PRESSED || ((shell->page != PAGE_HOME || shell->rows[shell->row].kind != ROW_TILES) && kids_wall(shell) < 0) || shell->dialog.kind ||
        shell->player.active || shell->saver || shell->setup || shell->listen.open || store->moving[0]) return false;
    if (event->key.repeat) return true; /* Still down from the page before. */
    store->held = 1;
    store->held_at = SDL_GetTicks64();
    return true;
}

static bool hold_due(Shell *shell) {
    StoreUi *store = &shell->store;
    if (store->held != 1 || SDL_GetTicks64() - store->held_at < TILE_HOLD_MS) return false;
    store->held = 2;
    if (!shell->dialog.kind && kids_wall(shell) >= 0) return kids_wall_turn(shell);
    return shell->page == PAGE_HOME && !shell->dialog.kind && tile_menu(shell);
}

/* The 1080-line mode with the highest rate up to 60 pictures per second. */
static bool display_smooth(SDL_DisplayMode *best) {
    SDL_DisplayMode mode;
    best->refresh_rate = 0;
    for (int i = 0; i < SDL_GetNumDisplayModes(0); ++i)
        if (SDL_GetDisplayMode(0, i, &mode) == 0 && mode.w == 1920 && mode.h == 1080 && mode.refresh_rate <= 60 && mode.refresh_rate > best->refresh_rate) *best = mode;
    return best->refresh_rate >= 50;
}

static int init(Shell *shell, bool self_test, bool remote_mode) {
    shell->remote.frame_fd = shell->remote.input_fd = shell->remote.lock_fd = -1;
    shell->cec.fd = -1;
    shell->old_row = -1;
    shell->row = HOME_ROW;
    shell->photo.at = shell->photo.old = shell->photo.wanted = shell->photo.next = shell->photo.kept = -1;
    shell->self_test = self_test;
    shell->preference = self_test ? PERFORMANCE_AUTO : settings_load();
    shell->volume = self_test ? 100 : settings_volume();
    shell->options.resume = 1;
    languages_open();
    if (!self_test) options_load(shell);
    theme_use(false);
    if (self_test) SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    Uint32 subsystems = SDL_INIT_EVENTS | SDL_INIT_TIMER;
    if (!remote_mode) subsystems |= SDL_INIT_VIDEO;
    if (SDL_Init(subsystems) != 0) {
        fprintf(stderr, "SDL initialization: %s\n", SDL_GetError());
        return 1;
    }
    if (TTF_Init() != 0) {
        fprintf(stderr, "Font initialization: %s\n", TTF_GetError());
        return 1;
    }
    if (remote_mode) {
        if (!remote_open(&shell->remote)) {
            fprintf(stderr, "Native remote framebuffer initialization failed: %s\n", strerror(errno));
            return 1;
        }
        shell->renderer = SDL_CreateSoftwareRenderer(shell->remote.surface);
    } else {
        Uint32 flags = self_test ? SDL_WINDOW_HIDDEN : SDL_WINDOW_FULLSCREEN_DESKTOP;
        /* 4K runs at 30 pictures per second here, which makes films and menus uneven. */
        SDL_DisplayMode wanted;
        const char *driver = SDL_GetCurrentVideoDriver();
        bool smooth = !self_test && driver && strcmp(driver, "KMSDRM") == 0 && (display_wanted(shell, &wanted) || display_smooth(&wanted));
        /* The graphics processor without a screen, for tests on a device that has no TV. */
        bool unseen = driver && strcmp(driver, "offscreen") == 0;
        if (unseen) wanted = (SDL_DisplayMode){.w = 1920, .h = 1080};
        if (smooth || unseen) flags = smooth ? SDL_WINDOW_FULLSCREEN : 0;
        shell->window = SDL_CreateWindow("FOS TV", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, smooth || unseen ? wanted.w : UI_WIDTH, smooth || unseen ? wanted.h : UI_HEIGHT, flags);
        if (!shell->window) return 1;
        if (smooth) {
            if (SDL_SetWindowDisplayMode(shell->window, &wanted) != 0) fprintf(stderr, "FOS_DISPLAY_MODE %s\n", SDL_GetError());
            fprintf(stderr, "FOS_DISPLAY_MODE %dx%d %d Hz\n", wanted.w, wanted.h, wanted.refresh_rate);
        }
        const char *force_software = SDL_getenv("FOS_FORCE_SOFTWARE");
        if (self_test || (force_software && strcmp(force_software, "1") == 0)) {
            shell->renderer = SDL_CreateRenderer(shell->window, -1, SDL_RENDERER_SOFTWARE);
        } else {
            /* Films need OpenGL ES, see gpu_video.h. */
            if (smooth || unseen) SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2");
            shell->renderer = SDL_CreateRenderer(shell->window, -1, SDL_RENDERER_ACCELERATED);
#ifdef FOS_HAVE_GSTREAMER
            if (shell->renderer && (smooth || unseen) && gpu_video_open(shell->renderer) && smooth) screen_video_open(shell->window);
#endif
            if (!shell->renderer) shell->renderer = SDL_CreateRenderer(shell->window, -1, SDL_RENDERER_SOFTWARE);
        }
    }
    if (!shell->renderer) return 1;
    /* Rasterise text and cards at the real output size, up to 1440 lines. */
    int output_width = UI_WIDTH, output_height = UI_HEIGHT;
    SDL_GetRendererOutputSize(shell->renderer, &output_width, &output_height);
    float scale = fminf((float)output_width / UI_WIDTH, (float)output_height / UI_HEIGHT);
    scale = scale < 1.0f ? 1.0f : scale > 2.0f ? 2.0f : scale;
    if (!art_open(&shell->art, shell->renderer, shell->remote.surface, scale) || !open_fonts(shell)) return 1;
    layout(shell);
    SDL_GetRendererInfo(shell->renderer, &shell->info);
    shell->hardware_lite = SDL_GetSystemRAM() <= 1536 || SDL_GetCPUCount() <= 2 ||
        (!remote_mode && (shell->info.flags & SDL_RENDERER_SOFTWARE));
    apply_profile(shell);
    SDL_RenderSetLogicalSize(shell->renderer, UI_WIDTH, UI_HEIGHT);
    if (!shell->remote.enabled) SDL_ShowCursor(SDL_DISABLE);
    const char *mirror = getenv("FOS_MIRROR");
    if (!self_test && !remote_mode && mirror && strcmp(mirror, "1") == 0) {
        if (remote_open(&shell->remote)) {
            shell->remote.enabled = false; /* The TV stays the display. */
            shell->remote.mirror = true;
        } else fprintf(stderr, "FOS_MIRROR_UNAVAILABLE\n");
    }
    if (!self_test && !remote_mode) {
        const char *cec_device = getenv("FOS_CEC_DEVICE");
        if (cec_device && *cec_device && !cec_start(&shell->cec, cec_device))
            fprintf(stderr, "FOS_CEC_UNAVAILABLE device=%s\n", cec_device);
        remote_keys_start(&shell->remote_keys);
        if (!pads_start(&shell->controllers)) fprintf(stderr, "FOS_PADS_UNAVAILABLE\n");
        surround_prepare(); /* Before the first sound. */
        sounds_start(&shell->sounds, getenv("FOS_ALSA_DEVICE"));
    }
    return 0;
}

static void cleanup(Shell *shell) {
    web_close(shell);
    games_close(shell);
    pads_stop(&shell->controllers);
    cast_end(shell);
    disc_end(shell);
    disc_watch_stop(&shell->disc.watch);
    cec_stop(&shell->cec);
    remote_keys_stop(&shell->remote_keys);
    phone_stop(&shell->phone);
    sounds_stop(&shell->sounds);
    shares_close(&shell->shares);
    live_stop(&shell->live);
    tv_free(shell);
    wifi_stop(&shell->wifi);
    bluetooth_stop(&shell->bluetooth);
    player_stop(&shell->player);
    apps_free(shell);
    asker_stop(&shell->asker);
    history_stop(&shell->history);
    apps_stop(&shell->apps);
    app_logos_free();
    request_close();
    updates_stop(&shell->updates);
    weather_stop(&shell->weather);
    intros_stop(&shell->intros);
    films_stop(&shell->films);
    film_free(shell);
    photo_free(&shell->photo);
    music_unload(shell);
    gallery_free(shell->photo.data);
    free(shell->photo.data);
    find_words_free(&shell->find);
    for (int i = 0; i < TEXT_CACHE_SIZE; ++i)
        if (shell->cache[i].texture) SDL_DestroyTexture(shell->cache[i].texture);
    for (int i = 0; i < FONT_COUNT; ++i) {
        if (shell->fonts[i]) TTF_CloseFont(shell->fonts[i]);
        if (shell->fallbacks[i]) TTF_CloseFont(shell->fallbacks[i]);
        if (shell->wide[i]) TTF_CloseFont(shell->wide[i]);
    }
    opening_end(shell);
    art_close(&shell->art);
    if (shell->remote.copy) SDL_DestroyTexture(shell->remote.copy);
    if (shell->layer) SDL_DestroyTexture(shell->layer);
#ifdef FOS_HAVE_GSTREAMER
    screen_video_close();
    gpu_video_close();
#endif
    if (shell->renderer) SDL_DestroyRenderer(shell->renderer);
    if (shell->window) SDL_DestroyWindow(shell->window);
    remote_close(&shell->remote);
    TTF_Quit();
    SDL_Quit();
}

static int test_failed(int line) {
    fprintf(stderr, "FOS_CORE_TEST check failed at main.c:%d\n", line);
    return 2;
}

#include "live_test.h"

/* Every translation takes the same values in the same order. */
static bool language_test(void) {
    bool failed = false;
    for (int i = 0; i < WORD_COUNT; ++i)
        for (int language = 1; language < LANGUAGE_COUNT; ++language) {
            const char *a = words[i][0], *b = words[i][language];
            bool same = b && *b;
            while (same) {
                for (; *a && (*a != '%' || a[1] == '%'); ++a) a += *a == '%';
                for (; *b && (*b != '%' || b[1] == '%'); ++b) b += *b == '%';
                if (!*a || !*b) {
                    same = *a == *b;
                    break;
                }
                size_t length = strcspn(a, "dsf") + 1;
                same = strncmp(a, b, length) == 0;
                a += length;
                b += length;
            }
            if (!same) {
                fprintf(stderr, "translation %d of: %s\n", language, words[i][0]);
                failed = true;
            }
        }
    const char *unknown = "Bir Film";
    /* The font has every character of the Chinese texts. */
    TTF_Font *wide = open_wide(20);
    for (int i = 0; wide && i < WORD_COUNT; ++i)
        for (const unsigned char *c = (const unsigned char *)words[i][LANGUAGE_ZH]; *c; ++c)
            if ((*c & 0xf0) == 0xe0 && !TTF_GlyphIsProvided32(wide, (Uint32)(*c & 15) << 12 | (Uint32)(c[1] & 63) << 6 | (c[2] & 63))) {
                fprintf(stderr, "no character in the font for: %s\n", words[i][LANGUAGE_ZH]);
                failed = true;
            }
    if (!wide) failed = true;
    else TTF_CloseFont(wide);
    SDL_AtomicSet(&language_now, LANGUAGE_DE);
    failed = failed || strcmp(T("Ayarlar"), "Einstellungen") != 0 || strcmp(T(unknown), unknown) != 0;
    SDL_AtomicSet(&language_now, LANGUAGE_TR);
    return failed || strcmp(T("Ayarlar"), "Ayarlar") != 0;
}
#include "film_test.h"
#include "apps_test.h"
#include "phone_test.h"
#include "search_test.h"
#include "profile_test.h"
#include "history_test.h"
#include "photo_test.h"
#include "music_test.h"
#include "games_test.h"
#include "device_test.h"
#include "intro_test.h"
#include "weather_test.h"
#include "disc_test.h"

static int core_test(Shell *shell) {
    char directory[] = "/tmp/fos-core-test-XXXXXX";
    if (!mkdtemp(directory)) return 2;
    char settings_path[PATH_MAX], subdirectory[PATH_MAX], media_path[PATH_MAX], text_path[PATH_MAX];
    char generation_path[PATH_MAX], second_media[PATH_MAX], volume_path[PATH_MAX];
    snprintf(settings_path, sizeof(settings_path), "%s/performance", directory);
    snprintf(subdirectory, sizeof(subdirectory), "%s/Movies", directory);
    snprintf(media_path, sizeof(media_path), "%s/Movies/example.mp4", directory);
    snprintf(text_path, sizeof(text_path), "%s/readme.txt", directory);
    snprintf(generation_path, sizeof(generation_path), "%s/.generation", directory);
    snprintf(second_media, sizeof(second_media), "%s/new.mp4", directory);
    snprintf(volume_path, sizeof(volume_path), "%s/volume", directory);
    SDL_setenv("FOS_MEDIA_GENERATION", generation_path, 1);
    SDL_setenv("FOS_SETTINGS_DIR", directory, 1);
    SDL_setenv("FOS_MEDIA_DIR", directory, 1);
    int result = 0;
    handle_key(shell, SDLK_VOLUMEDOWN);
    if (shell->volume != 95) result = test_failed(__LINE__);
    handle_key(shell, SDLK_AUDIOMUTE);
    if (!shell->muted) result = test_failed(__LINE__);
    handle_key(shell, SDLK_VOLUMEUP);
    if (shell->volume != 100 || shell->muted) result = test_failed(__LINE__);
    shell->volume_dirty = false;
    if (cec_key(CEC_OP_UI_CMD_SELECT) != SDLK_RETURN || cec_key(CEC_OP_UI_CMD_BACK) != SDLK_ESCAPE ||
        cec_key(CEC_OP_UI_CMD_UP) != SDLK_UP || cec_key(CEC_OP_UI_CMD_DEVICE_ROOT_MENU) != SDLK_HOME ||
        cec_key(0x25) != SDLK_5 || cec_key(0xff) != SDLK_UNKNOWN) result = test_failed(__LINE__);
    if (remote_key(KEY_OK) != SDLK_RETURN || remote_key(KEY_NUMERIC_9) != SDLK_9 || remote_key(KEY_ENTER) != SDLK_UNKNOWN ||
        remote_key(KEY_SELECT) != SDLK_RETURN || remote_key(KEY_ASSISTANT) != SDLK_AC_SEARCH || remote_key(KEY_PROGRAM) != SDLK_F13) result = test_failed(__LINE__);
    CecInput remote = {.fd = -1, .physical = 0x2000, .logical = 4};
    struct cec_msg ask = {.len = 2, .msg = {0x04, CEC_MSG_GIVE_DEVICE_POWER_STATUS}}, answer;
    if (!cec_answer(&remote, &ask, &answer) || answer.msg[0] != 0x40 || answer.msg[2] != CEC_OP_POWER_STATUS_ON) result = test_failed(__LINE__);
    ask = (struct cec_msg){.len = 2, .msg = {0x0f, CEC_MSG_REQUEST_ACTIVE_SOURCE}};
    if (cec_answer(&remote, &ask, &answer)) result = test_failed(__LINE__);
    ask = (struct cec_msg){.len = 4, .msg = {0x0f, CEC_MSG_SET_STREAM_PATH, 0x20, 0x00}};
    if (!cec_answer(&remote, &ask, &answer) || answer.msg[0] != 0x4f || answer.msg[1] != CEC_MSG_ACTIVE_SOURCE || answer.msg[2] != 0x20 || !remote.active) result = test_failed(__LINE__);
    ask = (struct cec_msg){.len = 6, .msg = {0x0f, CEC_MSG_ROUTING_CHANGE, 0x20, 0x00, 0x10, 0x00}};
    if (cec_answer(&remote, &ask, &answer) || remote.active) result = test_failed(__LINE__);

    if (!settings_save(PERFORMANCE_LITE) || settings_load() != PERFORMANCE_LITE) result = test_failed(__LINE__);
    char stored[48];
    if (!settings_save_text("device_name", "Salon TV") || !settings_text("device_name", stored, sizeof(stored)) ||
        strcmp(stored, "Salon TV") != 0 || settings_number("device_name", 7, 0, 9) != 7 ||
        settings_text("missing", stored, sizeof(stored))) result = test_failed(__LINE__);
    snprintf(settings_path, sizeof(settings_path), "%s/device_name", directory);
    unlink(settings_path);
    snprintf(settings_path, sizeof(settings_path), "%s/performance", directory);

    /* Network names arrive escaped, and passwords are checked before use. */
    unsigned char ssid[32];
    char name[100], line[] = "a\tb\tc d";
    char *fields[3];
    int length = wifi_decode("Ev\\xc4\\x9f \\\"1\\\\", ssid, sizeof(ssid));
    wifi_name(name, sizeof(name), ssid, length);
    if (length != 8 || strcmp(name, "Evğ \"1\\") != 0) result = test_failed(__LINE__);
    wifi_name(name, sizeof(name), (const unsigned char *)"a\xff\x01", 3);
    if (strcmp(name, "a??") != 0) result = test_failed(__LINE__);
    if (wifi_split(line, fields, 3) != 3 || strcmp(fields[2], "c d") != 0) result = test_failed(__LINE__);
    if (wifi_secret_valid("short") || !wifi_secret_valid("long enough") || wifi_secret_valid("parolağğğ")) result = test_failed(__LINE__);
    if (mkdir(subdirectory, 0700) != 0) result = test_failed(__LINE__);
    FILE *file = fopen(media_path, "w");
    if (file) fclose(file); else result = test_failed(__LINE__);
    file = fopen(text_path, "w");
    if (file) fclose(file); else result = test_failed(__LINE__);
    if (!settings_save_number("volume", 45) || settings_volume() != 45) result = test_failed(__LINE__);
    unlink(volume_path);
    Library hotplug;
    library_open(&hotplug, LIBRARY_VIDEO);
    file = fopen(second_media, "w");
    if (file) fclose(file); else result = test_failed(__LINE__);
    file = fopen(generation_path, "w");
    if (file) { fputs("1\n", file); fclose(file); } else result = test_failed(__LINE__);
    if (!library_refresh(&hotplug, FILE_ROWS) || hotplug.count != 2 ||
        strcmp(hotplug.entries[hotplug.selected].name, "Movies") != 0) result = test_failed(__LINE__);
    unlink(second_media);
    unlink(generation_path);

    if (language_test()) result = test_failed(__LINE__);
    if (apps_test(shell)) result = test_failed(__LINE__);
    if (phone_test(shell)) result = test_failed(__LINE__);
    if (search_test(shell)) result = test_failed(__LINE__);
    if (photo_test(shell)) result = test_failed(__LINE__);
    if (music_test(shell)) result = test_failed(__LINE__);
    if (games_test(shell)) result = test_failed(__LINE__);
    if (device_test() || intro_test() || weather_test() || disc_test()) result = test_failed(__LINE__);
    /* Page order and focus: up to the bar, across to the settings, down into them. */
    if (shell->page != PAGE_HOME || shell->row != HOME_ROW) result = test_failed(__LINE__);
    handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_UP);
    for (int i = 0; i < TAB_COUNT + 1; ++i) handle_key(shell, SDLK_RIGHT);
    if (shell->page != PAGE_SETTINGS || shell->row != 0) result = test_failed(__LINE__);
    handle_key(shell, SDLK_DOWN);
    if (shell->row != 1) result = test_failed(__LINE__);
    /* Draw every tab, and visit every item in it. */
    for (int tab = 0; tab < SETTINGS_COUNT; ++tab) {
        if (shell->settings_tab != tab) result = test_failed(__LINE__);
        draw(shell, NULL);
        handle_key(shell, SDLK_RIGHT);
        if (!shell->item_focus) result = test_failed(__LINE__);
        for (int i = 0; i < ITEM_LIMIT; ++i) handle_key(shell, SDLK_DOWN);
        draw(shell, NULL);
        handle_key(shell, SDLK_ESCAPE);
        if (shell->item_focus) result = test_failed(__LINE__);
        handle_key(shell, SDLK_DOWN);
    }
    /* Above the last tab is power. Restarting needs an explicit yes. */
    handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    if (shell->dialog.id != SET_RESTART) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    if (shell->power_request || shell->dialog.kind) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    if (shell->power_request != FOS_EXIT_REBOOT) result = test_failed(__LINE__);
    shell->power_request = 0;
    /* A choice from a list, and typing on the screen keyboard. */
    settings_tab_open(shell, 3);
    handle_key(shell, SDLK_RIGHT);
    /* The edge of the TV: a slider with a stop at both ends. */
    for (int i = 0; i < MARGIN_LIMIT + 2; ++i) handle_key(shell, SDLK_RIGHT);
    if (shell->options.margin != MARGIN_LIMIT || settings_number("screen_margin", 0, 0, 9) != MARGIN_LIMIT) result = test_failed(__LINE__);
    draw(shell, NULL);
    for (int i = 0; i < MARGIN_LIMIT; ++i) handle_key(shell, SDLK_LEFT);
    if (shell->options.margin != 0 || !shell->item_focus) result = test_failed(__LINE__);
    /* The light look, on the page at once. A film and the saver stay dark. */
    for (int i = 0; i < 2; ++i) handle_key(shell, SDLK_DOWN);
    if (shell->items[shell->item].id != SET_THEME) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    if (!shell->light || !theme_light || theme.strong.r > 60 || settings_number("theme", 0, 0, 9) != THEME_LIGHT || shell->items[shell->item].id != SET_THEME) result = test_failed(__LINE__);
    shell->saver = true;
    if (page_light(shell)) result = test_failed(__LINE__);
    shell->saver = false;
    draw_page(shell);
    handle_key(shell, SDLK_RETURN);
    handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    if (shell->light || theme_light || theme.strong.r < 200) result = test_failed(__LINE__);
    if (theme_wants_light(THEME_AUTO, 6) || !theme_wants_light(THEME_AUTO, 7) || !theme_wants_light(THEME_AUTO, 18) || theme_wants_light(THEME_AUTO, 19) ||
        theme_wants_light(THEME_DARK, 12) || !theme_wants_light(THEME_LIGHT, 0)) result = test_failed(__LINE__);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    if (shell->preference != PERFORMANCE_LITE || !shell->lite || settings_load() != PERFORMANCE_LITE) result = test_failed(__LINE__);
    Dialog *keyboard = dialog_open(shell, DIALOG_KEYBOARD, SET_NAME, "Test", "");
    keyboard->minimum = 1;
    keyboard->limit = 3;
    handle_key(shell, SDLK_RETURN);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    keyboard_type(keyboard, "\x01xyz");
    if (strcmp(keyboard->input, "qax") != 0) result = test_failed(__LINE__);
    handle_key(shell, SDLK_BACKSPACE);
    if (strcmp(keyboard->input, "qa") != 0) result = test_failed(__LINE__);
    draw(shell, NULL);
    handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_UP);
    handle_key(shell, SDLK_LEFT);
    if (keyboard->row != 5 || keyboard->column != 5) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    if (shell->dialog.kind || strcmp(shell->options.name, "qa") != 0) result = test_failed(__LINE__);
    settings_reset(shell);
    if (strcmp(shell->options.name, "FOS TV") != 0 || shell->preference != PERFORMANCE_AUTO) result = test_failed(__LINE__);
    /* Letters of other languages: a row of their own, whole or not at all, and not where only plain ones work. */
    keyboard = dialog_open(shell, DIALOG_KEYBOARD, SET_FILM_SEARCH, "Test", "");
    keyboard->limit = 5;
    for (int i = 0; i < 3; ++i) handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RETURN);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    draw(shell, NULL);
    keyboard_type(keyboard, "\xc4\u0131\u015f\xff");
    if (keyboard->row != 4 || strcmp(keyboard->input, "çğ") != 0) result = test_failed(__LINE__);
    keyboard_type(keyboard, "ab");
    if (strcmp(keyboard->input, "\u00e7\u011fa") != 0) result = test_failed(__LINE__);
    handle_key(shell, SDLK_BACKSPACE);
    handle_key(shell, SDLK_BACKSPACE);
    if (strcmp(keyboard->input, "ç") != 0) result = test_failed(__LINE__);
    keyboard = dialog_open(shell, DIALOG_KEYBOARD, SET_SECRET, "Test", "");
    keyboard->limit = 64;
    keyboard_type(keyboard, "a\u015f" "b");
    for (int i = 0; i < 3; ++i) handle_key(shell, SDLK_DOWN);
    draw(shell, NULL);
    if (keyboard->row != 4 || keyboard_rows(keyboard) != 4 || strcmp(keyboard->input, "ab") != 0) result = test_failed(__LINE__);
    dialog_close(shell);
    /* A wish to go on is kept until the film has opened. */
    shell->playing_key = 1;
    if (!playback_seek(shell, 10) || !playback_seek(shell, 30) || !playback_seek(shell, -10) || shell->seek_wait != 30) result = test_failed(__LINE__);
    shell->playing_key = 0;
    shell->seek_wait = 0;
    settings_save(PERFORMANCE_AUTO); /* Listed as a file further down. */
    shell->saver = true;
    draw(shell, NULL);
    shell->saver = false;
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    if (shell->page != PAGE_HOME || shell->row != HOME_ROW) result = test_failed(__LINE__);
    page_open(shell, PAGE_FILES, 1);
    draw(shell, NULL);
    /* The folder, which sorts first, the readme and the saved setting. */
    if (shell->library.count != 3 || !shell->library.entries[0].directory) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    if (shell->library.count != 1 || strcmp(shell->library.entries[0].name, "example.mp4") != 0) result = test_failed(__LINE__);
    handle_key(shell, SDLK_RETURN);
    if (!shell->library.detail) result = test_failed(__LINE__);
    draw(shell, NULL);
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    handle_key(shell, SDLK_ESCAPE);
    if (shell->page != PAGE_HOME) result = test_failed(__LINE__);

    /* Viewing positions survive a restart, and the credits clear them. */
    ResumeList saved = {0}, loaded = {0};
    if (resume_note(&saved, 7, 5, 600) || !resume_note(&saved, 7, 120, 600) || !resume_note(&saved, 9, 300, 900) ||
        !resume_save(&saved)) result = test_failed(__LINE__);
    resume_load(&loaded);
    const ResumePoint *point = resume_find(&loaded, 7);
    if (loaded.count != 2 || loaded.points[0].key != 9 || !point || point->position != 120) result = test_failed(__LINE__);
    if (!resume_note(&loaded, 7, 595, 600) || resume_find(&loaded, 7)) result = test_failed(__LINE__);

    char resume_file[PATH_MAX], title[256];
    snprintf(resume_file, sizeof(resume_file), "%s/resume", directory);
    unlink(resume_file);
    catalog_title(title, sizeof(title), "Some.Film.2024.mkv");
    if (strcmp(title, "Some Film 2024") != 0) result = test_failed(__LINE__);
    if (film_test(shell, directory)) result = 1;

    if (live_test(shell)) result = 1;
    if (record_test(shell)) result = 1;
    if (profile_test(shell)) result = 1;
    if (!history_test()) result = 1;
    unlink(media_path);
    unlink(text_path);
    unlink(settings_path);
    rmdir(subdirectory);
    rmdir(directory);
    return result;
}

static int media_test(Shell *shell, const char *path) {
    if (!player_start(&shell->player, path, "FOS medya testi", true, UI_WIDTH, UI_HEIGHT, -1, -1)) {
        fprintf(stderr, "FOS_MEDIA_TEST FAIL: %s\n", shell->player.error);
        return 2;
    }
    Uint64 deadline = SDL_GetTicks64() + 12000;
    while (SDL_GetTicks64() < deadline && shell->player.frames < 30 && !shell->player.failed) {
        if (player_poll(&shell->player, shell->renderer)) draw(shell, NULL);
        SDL_Delay(10);
    }
    bool passed = shell->player.frames >= 30 && shell->player.position > 0 && !shell->player.failed;
    bool controls = passed && player_toggle(&shell->player) && shell->player.paused &&
        player_seek(&shell->player, shell->player.duration > 6.0 ? 3 : -2) && player_toggle(&shell->player) && !shell->player.paused;
    int previous_frames = shell->player.frames;
    deadline = SDL_GetTicks64() + 5000;
    while (controls && SDL_GetTicks64() < deadline && shell->player.frames < previous_frames + 12 && !shell->player.failed) {
        if (player_poll(&shell->player, shell->renderer)) draw(shell, NULL);
        SDL_Delay(10);
    }
    passed = passed && controls && shell->player.frames >= previous_frames + 12 && !shell->player.failed;
    const char *require_hw = getenv("FOS_REQUIRE_HARDWARE");
    if (require_hw && strcmp(require_hw, "1") == 0 && !shell->player.hardware_decoder) passed = false;
    printf("FOS_MEDIA_TEST %s frames=%d video=%dx%d position=%.2f duration=%.2f controls=%s decoder=%s hardware=%s\n",
           passed ? "PASS" : "FAIL", shell->player.frames, shell->player.width,
           shell->player.height, shell->player.position, shell->player.duration, controls ? "ok" : "failed",
           shell->player.decoder[0] ? shell->player.decoder : "unknown", shell->player.hardware_decoder ? "yes" : "no");
    if (!passed && shell->player.error[0]) fprintf(stderr, "%s\n", shell->player.error);
    return passed ? 0 : 2;
}

static int audio_test(Shell *shell, const char *path) {
    surround_prepare();
    player_surround = settings_number("surround", 0, 0, 1);
    if (!player_start(&shell->player, path, "FOS audio test", false, UI_WIDTH, UI_HEIGHT, -1, -1)) {
        fprintf(stderr, "FOS_AUDIO_TEST FAIL: %s\n", shell->player.error);
        return 2;
    }
    Uint64 deadline = SDL_GetTicks64() + 8000;
    while (SDL_GetTicks64() < deadline && shell->player.position < 1.0 && !shell->player.failed) {
        player_poll(&shell->player, shell->renderer);
        SDL_Delay(20);
    }
    bool passed = !shell->player.failed && shell->player.position >= 1.0;
    printf("FOS_AUDIO_TEST %s position=%.2f\n", passed ? "PASS" : "FAIL", shell->player.position);
    if (!passed) fprintf(stderr, "%s\n", shell->player.error);
    return passed ? 0 : 2;
}

static bool saver_due(Shell *shell) {
    const Player *player = &shell->player;
    if (player->active && !player->paused && !player->finished && !player->failed) shell->last_input = SDL_GetTicks64();
    if (web_playing(shell) || cast_playing(shell) || (shell->photo.open && shell->photo.playing)) shell->last_input = SDL_GetTicks64();
    return !shell->saver && shell->options.saver && SDL_GetTicks64() - shell->last_input >= (Uint64)shell->options.saver * 60000;
}

int main(int argc, char **argv) {
#ifdef __GLIBC__
    /* Streams start many short-lived threads. Few heaps keep their memory reusable. */
    mallopt(M_ARENA_MAX, 2);
#endif
    if (argc > 1 && strcmp(argv[1], "--cec-probe") == 0) return cec_probe();
    if (argc == 4 && strcmp(argv[1], "--picture") == 0) return picture_main(argv[2], argv[3], PICTURE_FRAME);
    if (argc == 4 && strcmp(argv[1], "--scene") == 0) return picture_main(argv[2], argv[3], PICTURE_SCENE);
    if (argc == 4 && strcmp(argv[1], "--poster") == 0) return poster_main(argv[2], argv[3], PICTURE_POSTER);
    if (argc == 4 && strcmp(argv[1], "--backdrop") == 0) return poster_main(argv[2], argv[3], PICTURE_SCENE);
    if (argc == 4 && strcmp(argv[1], "--face") == 0) return poster_main(argv[2], argv[3], PICTURE_FACE);
    if (argc == 4 && strcmp(argv[1], "--thumb") == 0) return photo_main(argv[2], argv[3], PICTURE_THUMB);
    if (argc == 4 && strcmp(argv[1], "--cover") == 0) return poster_main(argv[2], argv[3], PICTURE_COVER);
    if (argc == 4 && strcmp(argv[1], "--box") == 0) return poster_main(argv[2], argv[3], PICTURE_BOX);
    if (argc == 4 && strcmp(argv[1], "--tags") == 0) return music_main(argv[2], argv[3]);
    if (argc == 4 && strcmp(argv[1], "--photo") == 0) return photo_main(argv[2], argv[3], PICTURE_PHOTO);
    if (argc == 4 && strcmp(argv[1], "--intro") == 0) return intro_main(argv[2], argv[3]);
    if (argc == 2 && strcmp(argv[1], "--shares") == 0) return shares_main();
    if (argc == 4 && strcmp(argv[1], "--app") == 0) return app_main(argv[2], argv[3]);
    if (argc == 2 && argv[1][0] != '-' && getenv("FOS_DIRECT_LEASE")) return direct_lease(argv[1]);
    if (argc > 3 && strcmp(argv[1], "--disc") == 0) return disc_main(argc - 2, argv + 2);
    if (argc == 2 && strcmp(argv[1], "--disc-job") == 0) return disc_job_main();
    if (argc == 3 && strcmp(argv[1], "--screen") == 0) return screen_main(argv[2]);
    if (argc == 4 && strcmp(argv[1], "--logo") == 0) return logo_main(argv[2], argv[3]);

    bool self_test = argc > 1 && strcmp(argv[1], "--self-test") == 0;
    bool test_media = argc > 2 && strcmp(argv[1], "--media-test") == 0;
    bool test_audio = argc > 2 && strcmp(argv[1], "--audio-test") == 0;
    bool remote_mode = argc > 1 && strcmp(argv[1], "--remote") == 0;
    const char *snapshot = self_test && argc > 2 ? argv[2] : NULL;
    static Shell shell; /* Too large for the stack. */
    if (init(&shell, self_test || test_media || test_audio, remote_mode) != 0) {
        fprintf(stderr, "Display initialization failed: %s\n", SDL_GetError());
        cleanup(&shell);
        return 1;
    }
    if (!shell.self_test) {
        who_start(&shell);
        resume_load(&shell.resume);
    }
    system_read(&shell.system);
    if (!shell.self_test && !test_media && !test_audio) opening_start(&shell);
    draw(&shell, snapshot);
    Uint64 ready_ticks = SDL_GetTicks64();
    shell.last_system_check = SDL_GetTicks64();
    bool previous_lite = shell.lite;
    apply_profile(&shell);
    if (previous_lite != shell.lite) draw(&shell, NULL);
    printf("FOS_READY driver=%s renderer=%s profile=%s shell_ms=%llu boot_s=%.2f\n",
           display_driver(&shell), shell.info.name ? shell.info.name : "unknown",
           shell.lite ? "lite" : "standard", (unsigned long long)ready_ticks, shell.system.uptime_s);
    fflush(stdout);

    if (test_media || test_audio) {
        int result = test_audio ? audio_test(&shell, argv[2]) : media_test(&shell, argv[2]);
        cleanup(&shell);
        return result;
    }
    if (self_test) {
        int result = core_test(&shell);
        printf("FOS_CORE_TEST %s\n", result ? "FAIL" : "PASS");
        cleanup(&shell);
        return result;
    }

    profile_read(&shell);
    web_apply(&shell);
    request_open();
    apps_repair();
    apps_installed(&shell.store.installed);
    apps_inherit(&shell);
    if (!films_start(&shell.films)) fprintf(stderr, "FOS_ARCHIVE_UNAVAILABLE\n");
    if (!intros_start(&shell.intros, &shell.films.paused)) fprintf(stderr, "FOS_INTROS_UNAVAILABLE\n");
    if (!asker_start(&shell.asker)) fprintf(stderr, "FOS_ASK_UNAVAILABLE\n");
    if (!history_start(&shell.history)) fprintf(stderr, "FOS_HISTORY_UNAVAILABLE\n");
    apps_apply(&shell); /* The app for films is known before the first lookup. */
    player_feed_open = disc_feed;
    if (!disc_watch_start(&shell.disc.watch)) fprintf(stderr, "FOS_DISC_UNAVAILABLE\n");
    if (!apps_start(&shell.apps)) fprintf(stderr, "FOS_APPS_UNAVAILABLE\n");
    if (shell.store.heirs) apps_look(&shell.apps, false);
    if (!updates_start(&shell.updates, shell.options.news)) fprintf(stderr, "FOS_UPDATES_UNAVAILABLE\n");
    if (weather_start(&shell.weather)) weather_apply(&shell);
    else fprintf(stderr, "FOS_WEATHER_UNAVAILABLE\n");
    margin_apply(&shell);
    theme_update(&shell);
    update_report(&shell);
    shares_open(&shell.shares);
    shell.tv.section = shell.tv.favorite_count ? TV_SECTION_FAVORITES : TV_SECTION_ALL;
    shell.tv.loading = true;
    tv_home(&shell);
    if (!live_start(&shell.live)) fprintf(stderr, "FOS_LIVE_UNAVAILABLE\n");
    if (!wifi_start(&shell.wifi)) fprintf(stderr, "FOS_WIFI_UNAVAILABLE\n");
    if (!bluetooth_start(&shell.bluetooth, shell.options.speaker)) fprintf(stderr, "FOS_BLUETOOTH_UNAVAILABLE\n");
    if (shell.options.phone) phone_start(&shell.phone, false);
    if (setup_wanted()) setup_open(&shell, SETUP_REMOTE);
    else display_trial_open(&shell);
    shell.last_input = SDL_GetTicks64();
    if (shell.opening) shell.opening = shell.last_input;
    shell.running = true;
    Uint64 beat_at = 0;
    while (shell.running) {
        SDL_Event event;
        bool playing = shell.player.active;
        bool browsing = is_library_page(shell.page) && !playing;
        int timeout = shell.page == PAGE_SETTINGS || shell.setup ? 5000 : 30000;
        /* Wake on the minute so the clock is never late. */
        int minute = (int)(60 - time(NULL) % 60) * 1000;
        if (timeout > minute) timeout = minute;
        Uint64 clock_at = SDL_GetTicks64() + (Uint64)timeout;
        bool redraw = false, received = false;
        shell.remote.typing = shell.dialog.kind == DIALOG_KEYBOARD || shell.dialog.kind == DIALOG_FORM || find_typing(&shell);
        services_show(&shell);
        setup_region(&shell);
        while (!received) {
            Uint64 now = SDL_GetTicks64();
            int wait = now < clock_at ? (int)(clock_at - now) : 0;
            /* The catalogue thread reports through a counter, which costs nothing to check. */
            int step = SDL_AtomicGet(&shell.films.working) ? 100 : 1000;
            if (SDL_AtomicGet(&shell.films.version) != shell.film.version) step = 1;
            if (shell.games.open && step > 100) step = 100;
            if (shell.cast.running && step > 200) step = 200; /* A device may want to connect. */
            if ((shell.disc.open || shell.disc.job.child > 0) && step > 200) step = 200;
            if (shell.animating) step = shell.last_frame_ms < 15.0 ? 16 - (int)shell.last_frame_ms : 1;
            if (step > 100 && (shell.page == PAGE_TV || backdrop_waits(&shell))) step = 100;
            if (step > 150 && (shell.page == PAGE_SETTINGS || shell.page == PAGE_APPS || shell.page == PAGE_APP || shell.page == PAGE_SEARCH || shell.setup || shell.notice[0] || listening(&shell))) step = 150;
            if (playing) step = shell.player.failed ? 1000 : shell.player.paused ? 250 : shell.tv.playing && !shell.tv.steady ? 40 :
                                      shell.last_frame_ms < 11.0 ? 12 - (int)shell.last_frame_ms : 1;
            if (shell.store.held == 1 && step > 30) step = 30;
            step = photo_pace(&shell, step);
            bool beating = shell.setup == SETUP_REMOTE && !playing && !shell.saver && !shell.lite;
            if (beating) step = now < beat_at ? (int)(beat_at - now) : 0;
            if (shell.remote.enabled && step > 40 && phone_recent(&shell.phone, 60)) step = 40; /* This loop waits for the viewer, not for SDL. */
            if (wait > step) wait = step;
            bool waited = false;
            if (playing && wait > 0) {
                /* Wait for the next picture instead of a timer. Otherwise it is shown at uneven moments. */
                received = SDL_PollEvent(&event) != 0 || ((shell.remote.enabled || shell.remote.mirror) && remote_wait(&shell.remote, &event, 0));
                waited = !received && player_wait(&shell.player, wait > 15 ? wait : 15);
            }
            const AppScreen *drawn = shell.web.open ? &shell.web.screen : shell.games.running ? &shell.games.screen : shell.cast.open ? &shell.cast.screen : NULL;
            if (drawn && !playing && drawn->file >= 0 && !shell.saver && wait > 0) {
                /* The app sets the pace. */
                received = SDL_PollEvent(&event) != 0 || ((shell.remote.enabled || shell.remote.mirror) && remote_wait(&shell.remote, &event, 0));
                if (!received) screen_wait(drawn, wait > 15 ? 15 : wait);
                waited = !received;
            }
            if (received || waited) {
            } else if (shell.remote.enabled) {
                received = SDL_PollEvent(&event) != 0;
                if (!received) received = remote_wait(&shell.remote, &event, wait);
                if (!received) received = SDL_PollEvent(&event) != 0;
            } else {
                if (shell.remote.mirror) received = remote_wait(&shell.remote, &event, 0);
                if (remote_watched(&shell.remote) && wait > 40) wait = 40; /* Also listen for the keys of the viewer. */
                if (!received) received = SDL_WaitEventTimeout(&event, wait);
            }
            if (hold_due(&shell)) redraw = true;
            if (beating && SDL_GetTicks64() >= beat_at) {
                beat_at = SDL_GetTicks64() + 40;
                redraw = true;
            }
            if (tv_sync(&shell) && shell.page == PAGE_TV) redraw = true;
            if (services_sync(&shell)) redraw = true;
            if (find_tick(&shell)) redraw = true;
            if (photo_tick(&shell)) redraw = true;
            if (phone_tick(&shell)) redraw = true;
            if (web_tick(&shell)) redraw = true;
            if (games_tick(&shell)) redraw = true;
            if (cast_tick(&shell)) redraw = true;
            if (disc_tick(&shell)) redraw = true;
            if (!playing && listen_tick(&shell)) redraw = true;
            /* What plays draws all the time, and must not keep words and covers from arriving. */
            if (!playing && listening(&shell) && films_sync(&shell)) redraw = true;
            if (shell.notice[0] && SDL_GetTicks64() >= shell.notice_until) {
                shell.notice[0] = '\0';
                redraw = true;
            }
            if (received || playing || shell.animating || redraw || mirror_due(&shell)) break;
            if (shares_tick(&shell.shares)) {
                share_form_follow(&shell);
                if (shell.page == PAGE_SETTINGS || shell.setup) redraw = true;
            }
            if (films_sync(&shell)) {
                redraw = true;
                break;
            }
            if (saver_due(&shell) || shell.sleep_at) break;
            if (backdrop_due(&shell)) {
                redraw = true;
                break;
            }
            if (hero_due(&shell)) {
                hero_turn(&shell, 1, true);
                redraw = true;
                break;
            }
            if (browsing || shell.volume_dirty) break;
            if (SDL_GetTicks64() >= clock_at) {
                theme_update(&shell);
                if (shell.page == PAGE_SETTINGS) {
                    system_read(&shell.system);
                    apply_profile(&shell);
                }
                redraw = true;
                break;
            }
        }
        if (received) {
            if (event.type == SDL_QUIT) shell.running = false;
            else if ((event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) && hold_key(&shell, &event)) shell.last_input = SDL_GetTicks64();
            else if (event.type == SDL_KEYDOWN || event.type == SDL_TEXTINPUT) {
                /* SDL gives the same key for Play and for Play/Pause. Only the remote of the TV has a real Play. */
                if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_AUDIOPLAY && event.key.keysym.scancode && shell.player.active &&
                    !shell.player.paused && !shell.player.finished && !shell.film.next_at) event.key.keysym.sym = SDLK_PAUSE;
                shell.last_input = SDL_GetTicks64();
                if (shell.saver) {
                    /* The key that wakes the screen does nothing else. */
                    shell.saver = false;
                    photo_saver_end(&shell);
                    redraw = true;
                } else if (event.type == SDL_KEYDOWN) {
                    bool menus = !shell.player.active, changed = handle_key(&shell, event.key.keysym.sym);
                    if (menus && !shell.player.active && shell.options.sounds && !shell.muted)
                        sounds_play(&shell.sounds, key_sound(event.key.keysym.sym, changed), shell.volume);
                    redraw = changed || redraw;
                } else if (shell.dialog.kind == DIALOG_KEYBOARD) {
                    keyboard_type(&shell.dialog, event.text.text);
                    /* After typing on a real keyboard, Enter confirms. */
                    shell.dialog.row = keyboard_rows(&shell.dialog);
                    shell.dialog.column = KEYBOARD_ACTIONS - 1;
                    redraw = true;
                } else if (shell.dialog.kind == DIALOG_FORM) {
                    share_form_type(&shell, event.text.text);
                    redraw = true;
                } else if (find_typing(&shell)) {
                    find_type(&shell, event.text.text);
                    redraw = true;
                }
            }
            else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_EXPOSED) redraw = true;
        }
        if (shell.player.active) {
            shell.player.ticked = false;
            redraw = player_poll(&shell.player, shell.renderer) || redraw;
            /* The position is only worth a picture while it is on the screen. */
            redraw = redraw || (shell.player.ticked && controls_visible(&shell));
            redraw = playback_tick(&shell) || redraw;
#ifdef FOS_HAVE_GSTREAMER
            if (shell.player.layered) {
                redraw = redraw || layer_due(&shell);
                if (shell.remote.mirror) shell.remote.pending = true;
            }
#endif
            redraw = tv_tick(&shell) || redraw;
        }
        if (playing && !shell.player.active) sounds_hold(&shell.sounds, false);
        Uint64 now = SDL_GetTicks64();
#ifdef FOS_HAVE_GSTREAMER
        /* A film waits while the TV is away, for example while it changes its input. */
        if (now - shell.last_screen_check >= 500) {
            shell.last_screen_check = now;
            bool away = !screen_connected();
            if (away && shell.player.active && !shell.tv.playing && !shell.player.paused && !shell.player.finished)
                shell.waits_for_screen = player_toggle(&shell.player);
            else if (!away && shell.waits_for_screen) {
                shell.waits_for_screen = false;
                if (shell.player.active && shell.player.paused) player_toggle(&shell.player);
            }
        }
#endif
        if (saver_due(&shell)) {
            shell.saver = true;
            photo_saver_start(&shell);
            redraw = true;
        }
        if (shell.sleep_at && now >= shell.sleep_at) {
            shell.power_request = FOS_EXIT_POWEROFF;
            shell.running = false;
        } else if (shell.sleep_at && !shell.sleep_warned && shell.sleep_at - now <= 60000) {
            shell.sleep_warned = true;
            shell.saver = false;
            shell.last_input = now;
            notice(&shell, T("Uyku zamanlayıcısı: cihaz 1 dakika sonra kapanacak."));
            redraw = true;
        }
        if (browsing && now - shell.last_library_check >= 1000) {
            shell.last_library_check = now;
            redraw = library_refresh(&shell.library, FILE_ROWS) || redraw;
            /* This loop returns every second while browsing, so keep the clock current here. */
            static time_t shown;
            time_t current = time(NULL) / 60;
            redraw = redraw || current != shown;
            shown = current;
        }
        if (shell.volume_dirty && now - shell.volume_changed_at >= 1000) {
            settings_save_number("volume", shell.volume);
            shell.volume_dirty = false;
        }
        if (now - shell.last_system_check >= (shell.system.interface_name[0] ? 5000 : 1000)) {
            bool previous = shell.lite, online = shell.system.interface_name[0] != '\0', warned = shell.system.uptime_s > 40;
            system_read(&shell.system);
            shell.last_system_check = now;
            apply_profile(&shell);
            bool connected = shell.system.interface_name[0] != '\0';
            if (previous != shell.lite || online != connected || (!connected && warned != (shell.system.uptime_s > 40))) redraw = true;
            if (connected && !online) {
                /* What failed without a network is worth another try now. */
                SDL_AtomicAdd(&shell.films.online, 1);
                live_wake(&shell.live);
                weather_wake(&shell.weather);
            }
        }
        if (who_due(&shell)) redraw = true;
        if (shell.running && (redraw || (shell.animating && !shell.player.active))) draw(&shell, NULL);
        if (shell.running && mirror_due(&shell)) mirror_draw(&shell);
    }
    if (shell.player.active) note_position(&shell);
    int result = shell.power_request;
    if (shell.volume_dirty) settings_save_number("volume", shell.volume);
    cleanup(&shell);
    return result;
}
