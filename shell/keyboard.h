#ifndef FOS_KEYBOARD_H
#define FOS_KEYBOARD_H

/*
 * The keyboard on the screen. Its letters stand where the viewer knows them from: every language has its own
 * arrangement, and one can be chosen in the settings. The search page uses the same letters. Included by settings.h.
 */

#define BOARD_ROWS 5       /* Digits, three rows of letters, and the wide keys. */
#define BOARD_KEYS 13      /* The most in one row. */
#define BOARD_W 840
#define BOARD_STEP 60
#define BOARD_H (BOARD_ROWS * BOARD_STEP)
#define BOARD_EXTRAS 7

/* The setting holds these numbers: new ones go to the end. */
enum { BOARD_AUTO, BOARD_TURKISH_Q, BOARD_TURKISH_F, BOARD_ENGLISH, BOARD_GERMAN, BOARD_FRENCH, BOARD_SPANISH, BOARD_COUNT };

static const struct { const char *name, *small[3], *large[3]; } boards[BOARD_COUNT] = {
    [BOARD_TURKISH_Q] = {"Türkçe Q", {"qwertyuıopğü", "asdfghjklşi", "zxcvbnmöç"}, {"QWERTYUIOPĞÜ", "ASDFGHJKLŞİ", "ZXCVBNMÖÇ"}},
    [BOARD_TURKISH_F] = {"Türkçe F", {"fgğıodrnhpqw", "uieaütkmlyşx", "jövcçzsb,"}, {"FGĞIODRNHPQW", "UİEAÜTKMLYŞX", "JÖVCÇZSB,"}},
    [BOARD_ENGLISH] = {"English QWERTY", {"qwertyuiop", "asdfghjkl", "zxcvbnm"}, {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"}},
    [BOARD_GERMAN] = {"Deutsch QWERTZ", {"qwertzuiopü", "asdfghjklöä", "yxcvbnmß"}, {"QWERTZUIOPÜ", "ASDFGHJKLÖÄ", "YXCVBNMẞ"}},
    [BOARD_FRENCH] = {"Français AZERTY", {"azertyuiop", "qsdfghjklm", "wxcvbn'"}, {"AZERTYUIOP", "QSDFGHJKLM", "WXCVBN'"}},
    [BOARD_SPANISH] = {"Español QWERTY", {"qwertyuiop", "asdfghjklñ", "zxcvbnm"}, {"QWERTYUIOP", "ASDFGHJKLÑ", "ZXCVBNM"}},
};

/* All signs a password can have, in three rows. */
static const char *board_signs[3] = {"@#$%&*-+=_/\\", "()[]{}<>|~^`", "!?.,:;'\""};

/* What a long press on a letter offers. */
static const struct { const char *key, *extras; } board_extras[] = {
    {"a", "âáàäãåæ"}, {"A", "ÂÁÀÄÃÅÆ"}, {"c", "çćč"}, {"C", "ÇĆČ"}, {"e", "éèêëę"}, {"E", "ÉÈÊËĘ"}, {"g", "ğ"}, {"G", "Ğ"},
    {"i", "ıîíìï"}, {"ı", "iîíìï"}, {"İ", "IÎÍÌÏ"}, {"I", "İÎÍÌÏ"}, {"l", "ł"}, {"L", "Ł"}, {"n", "ñń"}, {"N", "ÑŃ"},
    {"o", "öóòôõøœ"}, {"O", "ÖÓÒÔÕØŒ"}, {"s", "şßśš"}, {"S", "ŞẞŚŠ"}, {"u", "üûúù"}, {"U", "ÜÛÚÙ"}, {"y", "ýÿ"}, {"Y", "ÝŸ"}, {"z", "žźż"}, {"Z", "ŽŹŻ"},
    {".", ",-'!?:…"}, {"-", "–—_"}, {"'", "’‘"}, {"\"", "“”„«»"}, {"!", "¡"}, {"?", "¿"}, {"€", "£$¥₺"}, {"$", "€£¥₺"},
};

typedef enum { BOARD_LETTER, BOARD_WORD, BOARD_SHIFT, BOARD_ERASE, BOARD_SIGNS, BOARD_LEFT, BOARD_RIGHT, BOARD_SPACE, BOARD_CLEAR, BOARD_DONE } BoardKind;

typedef struct {
    BoardKind kind;
    char label[12]; /* What it types. */
    float x, width;
} BoardKey;

/* The arrangement in use. The Chinese interface has the Latin letters of the English one. */
static int board_chosen(int setting) {
    static const int automatic[LANGUAGE_COUNT] = {
        [LANGUAGE_TR] = BOARD_TURKISH_Q, [LANGUAGE_EN] = BOARD_ENGLISH, [LANGUAGE_DE] = BOARD_GERMAN, [LANGUAGE_ZH] = BOARD_ENGLISH,
    };
    return setting > BOARD_AUTO && setting < BOARD_COUNT ? setting : automatic[SDL_AtomicGet(&language_now)];
}

/* The bytes of the letter that begins here. */
static size_t letter_size(const char *value) {
    size_t size = *value != '\0';
    while (size && ((unsigned char)value[size] & 0xc0) == 0x80) ++size;
    return size;
}

/* Add the letters of a text as keys. Plain fields leave out what they cannot take. */
static int board_letters(const char *letters, bool plain, BoardKey *keys, int count) {
    for (size_t size; (size = letter_size(letters)) && count < BOARD_KEYS; letters += size) {
        if (plain && size > 1) continue;
        keys[count] = (BoardKey){.kind = BOARD_LETTER};
        memcpy(keys[count++].label, letters, size);
    }
    return count;
}

/* One of the three rows of letters, and in columns how many letters the board is wide. */
static int board_row(int layout, int row, bool large, bool plain, BoardKey keys[BOARD_KEYS], int *columns) {
    /* Without its own letters, Turkish Q is the English board. The small i then stays where the eye expects it. */
    if (plain && layout == BOARD_TURKISH_Q) layout = BOARD_ENGLISH;
    *columns = 0;
    for (int i = 0; i < 3; ++i) *columns = SDL_max(*columns, board_letters(boards[layout].small[i], plain, keys, 0) + (i == 2 ? 3 : 0));
    int count = board_letters(large && !plain ? boards[layout].large[row] : boards[layout].small[row], plain, keys, 0);
    for (int i = 0; large && plain && i < count; ++i) keys[i].label[0] = (char)toupper((unsigned char)keys[i].label[0]); /* The Turkish letters differ: i and I are one key here. */
    return count;
}

/* Wi-Fi passwords, codes and addresses of lists and computers are plain. */
static bool keyboard_plain(const Dialog *dialog) {
    return dialog->id == SET_SECRET || dialog->id == SET_PAIRING || dialog->id == SET_LIVE_ADDRESS || dialog->id == SET_LIVE_GUIDE ||
           dialog->id == SET_SHARE_ADDRESS || dialog->id == SET_FAR_ADD;
}

/* What saves typing in the address of a site or of a computer, or NULL. */
static const char *keyboard_word(const Dialog *dialog) {
    switch (dialog->id) {
        case SET_LIVE_ADDRESS:
        case SET_LIVE_GUIDE: return dialog->input[0] ? ".com" : "http://";
        case SET_WEB_ADDRESS: return dialog->input[0] ? ".com" : "www.";
        case SET_SHARE_ADDRESS:
        case SET_FAR_ADD: return "192.168.";
        default: return NULL;
    }
}

/* Names begin with a large letter, unless the viewer presses Shift. */
static bool keyboard_large(const Dialog *dialog) {
    bool name = dialog->id == SET_NAME || dialog->id == SET_PROFILE_NAME || dialog->id == SET_MUSIC_LIST_NEW || dialog->id == SET_MUSIC_LIST_NAME || dialog->id == SET_DISC_NAME;
    return dialog->shift || (name && !dialog->input[0] && !dialog->lower);
}

static int keyboard_row(const Dialog *dialog, int row, BoardKey keys[BOARD_KEYS]) {
    const bool plain = keyboard_plain(dialog);
    int columns, count;
    if (row == BOARD_ROWS - 1) {
        const char *word = keyboard_word(dialog);
        static const struct { BoardKind kind; float width; } wide[] = {
            {BOARD_SIGNS, 92}, {BOARD_LEFT, 58}, {BOARD_RIGHT, 58}, {BOARD_SPACE, 0}, {BOARD_LETTER, 58}, {BOARD_LETTER, 58}, {BOARD_WORD, 92}, {BOARD_CLEAR, 122}, {BOARD_DONE, 140},
        };
        float x = 0, rest = BOARD_W;
        count = 0;
        for (int i = 0; i < COUNT_OF(wide); ++i) {
            if (!word && (i == 4 || i == 6)) continue; /* The slash and the word are for addresses. */
            keys[count] = (BoardKey){.kind = wide[i].kind, .width = wide[i].width};
            if (wide[i].kind == BOARD_LETTER) strcpy(keys[count].label, i == 4 ? "/" : ".");
            if (wide[i].kind == BOARD_WORD) SDL_strlcpy(keys[count].label, word, sizeof(keys[count].label));
            rest -= wide[i].width;
            ++count;
        }
        for (int i = 0; i < count; ++i) {
            if (keys[i].kind == BOARD_SPACE) keys[i].width = rest;
            keys[i].x = x;
            x += keys[i].width;
        }
        return count;
    }
    if (dialog->signs) columns = 12;
    else board_row(dialog->layout, 0, false, plain, keys, &columns);
    const float step = (float)BOARD_W / (float)columns;
    if (row == 0) {
        /* The digits are over the letters: signs that names have fill the rest. */
        count = board_letters("1234567890", plain, keys, 0);
        if (dialog->signs) count = board_letters("°₺", plain, keys, count);
        else if (columns > 10) count = board_letters(columns > 11 ? "'-" : "-", plain, keys, count);
    } else if (dialog->signs) {
        count = board_letters(board_signs[row - 1], plain, keys, 0);
        if (row == 3) count = board_letters("€£", plain, keys, count);
    } else count = board_row(dialog->layout, row - 1, keyboard_large(dialog), plain, keys, &columns);
    if (row < 3) {
        const float width = row == 0 ? (float)BOARD_W / (float)count : step, left = (BOARD_W - width * (float)count) / 2;
        for (int i = 0; i < count; ++i) keys[i].x = left + width * (float)i, keys[i].width = width;
        return count;
    }
    /* Shift and Delete at the ends of the last row. The signs need no Shift. */
    const float side = dialog->signs ? step * 2 : (BOARD_W - step * (float)count) / 2, left = dialog->signs ? 0 : side;
    const float width = (BOARD_W - side - left) / (float)count;
    if (!dialog->signs) {
        memmove(keys + 1, keys, (size_t)count++ * sizeof(*keys));
        keys[0] = (BoardKey){.kind = BOARD_SHIFT, .width = side};
    }
    for (int i = dialog->signs ? 0 : 1, at = 0; i < count; ++i, ++at) keys[i].x = left + width * (float)at, keys[i].width = width;
    keys[count++] = (BoardKey){.kind = BOARD_ERASE, .x = BOARD_W - side, .width = side};
    return count;
}

/* Go to the key of a row that is nearest to the place the finger came from. */
static void keyboard_go(Dialog *dialog, int row) {
    BoardKey keys[BOARD_KEYS];
    int count = keyboard_row(dialog, row, keys);
    dialog->row = row;
    dialog->column = count - 1;
    for (int i = 0; i < count; ++i)
        if (dialog->aim < keys[i].x + keys[i].width) {
            dialog->column = i;
            break;
        }
}

static BoardKey keyboard_now(const Dialog *dialog) {
    BoardKey keys[BOARD_KEYS];
    int count = keyboard_row(dialog, dialog->row, keys);
    return keys[SDL_clamp(dialog->column, 0, count - 1)];
}

/* From the middle of the letters every one of them is near. */
static void keyboard_start(Dialog *dialog, int layout) {
    dialog->layout = layout;
    dialog->aim = BOARD_W / 2.0f - 1;
    keyboard_go(dialog, dialog->id == SET_PAIRING || dialog->id == SET_SHARE_ADDRESS || dialog->id == SET_FAR_ADD ? 0 : 2); /* These are mostly digits. */
}

/* The text has come from elsewhere: Enter confirms. */
static void keyboard_ready(Dialog *dialog) {
    dialog->popup = 0;
    dialog->aim = BOARD_W - 1;
    keyboard_go(dialog, BOARD_ROWS - 1);
}

static void keyboard_type(Dialog *dialog, const char *value) {
    size_t length = strlen(dialog->input), at = length - SDL_min((size_t)dialog->behind, length);
    for (size_t size; (size = letter_size(value)); value += size) {
        /* A letter can have several bytes. It goes in whole or not at all. */
        bool plain = *value >= 32 && *value < 127, letter = (unsigned char)*value >= 0xc2;
        if ((plain || (letter && size > 1 && !keyboard_plain(dialog))) && (int)(length + size) <= dialog->limit && length + size < sizeof(dialog->input)) {
            memmove(dialog->input + at + size, dialog->input + at, length - at + 1);
            memcpy(dialog->input + at, value, size);
            length += size;
            at += size;
        }
    }
}

/* Where the letter before the cursor begins. */
static size_t keyboard_before(const Dialog *dialog, size_t at) {
    while (at && ((unsigned char)dialog->input[--at] & 0xc0) == 0x80) {}
    return at;
}

static void keyboard_erase(Dialog *dialog) {
    size_t length = strlen(dialog->input), at = length - SDL_min((size_t)dialog->behind, length), from = keyboard_before(dialog, at);
    memmove(dialog->input + from, dialog->input + at, length - at + 1);
    memset(dialog->input + length - (at - from), 0, at - from); /* Nothing of a password stays behind. */
}

static bool keyboard_step(Dialog *dialog, bool left) {
    size_t length = strlen(dialog->input), at = length - SDL_min((size_t)dialog->behind, length);
    if (left ? !at : at == length) return false;
    at = left ? keyboard_before(dialog, at) : at + letter_size(dialog->input + at);
    dialog->behind = (int)(length - at);
    return true;
}

/* The signs behind a key, counted from 1, or 0. */
static int keyboard_extras(const Dialog *dialog, const BoardKey *key) {
    for (int i = 0; key->kind == BOARD_LETTER && !keyboard_plain(dialog) && i < COUNT_OF(board_extras); ++i)
        if (strcmp(board_extras[i].key, key->label) == 0) return i + 1;
    return 0;
}

static int keyboard_choices(const Dialog *dialog, BoardKey keys[BOARD_KEYS]) {
    return dialog->popup ? board_letters(board_extras[dialog->popup - 1].extras, false, keys, 0) : 0;
}

/* Enter goes down. The letter is typed at once; when the key stays down, other forms of it are offered. Returns whether they exist. */
static bool keyboard_press(Dialog *dialog) {
    BoardKey key = keyboard_now(dialog);
    if (dialog->popup) return false;
    dialog->pressed = keyboard_extras(dialog, &key);
    dialog->pressed_length = (int)strlen(dialog->input);
    return dialog->pressed != 0;
}

static bool keyboard_held(Dialog *dialog) {
    dialog->popup = dialog->pressed;
    dialog->choice = 0;
    return dialog->popup != 0;
}

static void keyboard_shift(Dialog *dialog) {
    /* Once for one letter, twice for all, and off again. */
    if (keyboard_large(dialog) && !dialog->shift) dialog->lower = true;
    else dialog->shift = (dialog->shift + 1) % 3;
}

static bool keyboard_key(Shell *shell, SDL_Keycode key) {
    Dialog *dialog = &shell->dialog;
    BoardKey keys[BOARD_KEYS];
    if (dialog->popup) {
        int count = keyboard_choices(dialog, keys);
        if (key == SDLK_LEFT || key == SDLK_RIGHT) dialog->choice = (dialog->choice + (key == SDLK_LEFT ? count - 1 : 1)) % count;
        else {
            if (is_enter(key)) {
                if ((int)strlen(dialog->input) > dialog->pressed_length) keyboard_erase(dialog);
                keyboard_type(dialog, keys[dialog->choice].label);
            }
            dialog->popup = 0;
        }
        return true;
    }
    if (key == SDLK_BACKSPACE || key == SDLK_AUDIOREWIND) keyboard_erase(dialog);
    else if (key == SDLK_AUDIOPLAY || key == SDLK_PAUSE || key == SDLK_AUDIOFASTFORWARD) keyboard_type(dialog, " ");
    else if (key == SDLK_MENU) keyboard_shift(dialog);
    else if (key == SDLK_UP || key == SDLK_DOWN) keyboard_go(dialog, (dialog->row + (key == SDLK_UP ? BOARD_ROWS - 1 : 1)) % BOARD_ROWS);
    else if (key == SDLK_LEFT || key == SDLK_RIGHT) {
        int count = keyboard_row(dialog, dialog->row, keys);
        dialog->column = (dialog->column + (key == SDLK_LEFT ? count - 1 : 1)) % count;
        dialog->aim = keys[dialog->column].x + keys[dialog->column].width / 2;
    } else if (is_enter(key)) {
        BoardKey now = keyboard_now(dialog);
        switch (now.kind) {
            case BOARD_LETTER:
            case BOARD_WORD:
                keyboard_type(dialog, now.label);
                if (dialog->shift == 1) dialog->shift = 0;
                break;
            case BOARD_SHIFT: keyboard_shift(dialog); break;
            case BOARD_ERASE: keyboard_erase(dialog); break;
            case BOARD_SIGNS: dialog->signs = !dialog->signs; break;
            case BOARD_LEFT:
            case BOARD_RIGHT: return keyboard_step(dialog, now.kind == BOARD_LEFT);
            case BOARD_SPACE: keyboard_type(dialog, " "); break;
            case BOARD_CLEAR:
                if (dialog->secret) dialog->reveal = !dialog->reveal;
                else {
                    memset(dialog->input, 0, sizeof(dialog->input));
                    dialog->behind = 0;
                }
                break;
            default: keyboard_accept(shell); break;
        }
    } else return false;
    return true;
}

/* A part of the text as it is shown: a password as dots. */
static void keyboard_shown(const Dialog *dialog, size_t from, size_t to, char *output, size_t size) {
    size_t used = 0;
    output[0] = '\0';
    while (from < to && used + 5 < size) {
        size_t letter = letter_size(dialog->input + from);
        if (dialog->secret && !dialog->reveal) memcpy(output + used, "•", 3), used += 3;
        else memcpy(output + used, dialog->input + from, letter), used += letter;
        from += letter;
    }
    output[used] = '\0';
}

static void draw_keyboard_field(Shell *shell, float x, float y, int width) {
    const Dialog *dialog = &shell->dialog;
    char shown[256];
    size_t length = strlen(dialog->input), at = length - SDL_min((size_t)dialog->behind, length), from = 0;
    art_shape(&shell->art, SPRITE_PANEL, x, y, width, 54, 14, theme.field, theme.field, 0, 1);
    /* The end before the cursor is what matters. */
    for (size_t left = at; left - from > 80;) from += letter_size(dialog->input + from);
    keyboard_shown(dialog, from, at, shown, sizeof(shown));
    while (from < at && text_width(shell, FONT_HEAD, shown) > (float)width - (at < length ? 160 : 48)) {
        from += letter_size(dialog->input + from);
        keyboard_shown(dialog, from, at, shown, sizeof(shown));
    }
    float end = x + 20 + text(shell, FONT_HEAD, shown, x + 20, y + 27, 0, 0, theme.strong, 1);
    fill(shell->renderer, (int)end + 1, (int)y + 14, 2, 26, theme.amber);
    if (at < length) {
        keyboard_shown(dialog, at, length, shown, sizeof(shown));
        text(shell, FONT_HEAD, shown, end + 4, y + 27, 0, (int)(x + (float)width - 16 - end), theme.strong, 1);
    }
}

static void draw_keyboard_key(Shell *shell, const BoardKey *key, float x, float y, bool current, bool complete) {
    const Dialog *dialog = &shell->dialog;
    const bool letter = key->kind == BOARD_LETTER, large = keyboard_large(dialog);
    const float left = roundf(x + key->x) + 3, middle = left + (roundf(x + key->x + key->width) - 3 - left) / 2;
    const int width = (int)(roundf(x + key->x + key->width) - 3 - left), high = BOARD_STEP - 6;
    const float grow = letter ? 0.1f : 0.03f;
    SDL_Color color = current ? ink : letter ? theme.strong : theme.soft;
    if (current) panel(shell, left, y, width, high, 12, 1, grow, 1);
    else if (key->kind == BOARD_DONE && complete) {
        art_shape(&shell->art, SPRITE_PANEL, left, y, width, high, 12, theme.amber, theme.amber, 0, 1);
        color = theme_light ? white : ink;
    } else if (key->kind == BOARD_SHIFT && large) {
        art_shape(&shell->art, SPRITE_PANEL, left, y, width, high, 12, theme.chosen, theme.chosen, 0, 1);
        color = theme.amber;
    } else if (letter || key->kind == BOARD_SPACE) art_shape(&shell->art, SPRITE_PANEL, left, y, width, high, 12, theme.key, theme.key, 0, 1);
    else art_shape(&shell->art, SPRITE_PANEL, left, y, width, high, 12, theme.key_wide, theme.key_wide, 0, 1);
    const float line = y + (float)high / 2;
    switch (key->kind) {
        case BOARD_SHIFT:
            art_icon(&shell->art, ICON_SHIFT, middle - 13, line - 13, 26, color, 1);
            if (dialog->shift == 2) fill(shell->renderer, (int)middle - 7, (int)line + 15, 14, 2, color);
            break;
        case BOARD_ERASE: art_icon(&shell->art, ICON_ERASE, middle - 14, line - 14, 28, color, 1); break;
        case BOARD_LEFT: text(shell, FONT_TITLE, "‹", middle, line - 4, 0.5f, 0, color, 1); break;
        case BOARD_RIGHT: text(shell, FONT_TITLE, "›", middle, line - 4, 0.5f, 0, color, 1); break;
        case BOARD_SPACE: text(shell, FONT_SMALL, boards[dialog->layout].name, middle, line, 0.5f, width - 12, current ? quiet_ink : theme.muted, 1); break;
        case BOARD_SIGNS: text(shell, FONT_HEAD, dialog->signs ? "abc" : "#+=", middle, line, 0.5f, 0, color, 1); break;
        case BOARD_CLEAR: text(shell, FONT_BODY, !dialog->secret ? T("Temizle") : dialog->reveal ? T("Gizle") : T("Göster"), middle, line, 0.5f, width - 12, color, 1); break;
        case BOARD_DONE: text(shell, FONT_HEAD, T("Tamam"), middle, line, 0.5f, width - 12, current ? ink : complete ? color : theme.muted, 1); break;
        case BOARD_WORD: text(shell, FONT_BODY, key->label, middle, line, 0.5f, 0, color, 1); break;
        default:
            text(shell, FONT_CLOCK, key->label, middle, line, 0.5f, 0, color, 1);
            /* A dot says that a long press offers more. */
            if (keyboard_extras(dialog, key)) art_shape(&shell->art, SPRITE_PANEL, left + (float)width - 12, y + 8, 4, 4, 2, current ? quiet_ink : theme.muted, current ? quiet_ink : theme.muted, 0, 0.8f);
            break;
    }
}

static void draw_keyboard(Shell *shell) {
    const Dialog *dialog = &shell->dialog;
    const bool beside = phone_beside(shell), extras = !keyboard_plain(dialog);
    const int height = 170 + BOARD_H + (extras ? 46 : 26);
    const float x = beside ? 52 : 188, y = (float)((UI_HEIGHT - height) / 2), left = x + 32, top = y + 170;
    const bool complete = (int)strlen(dialog->input) >= dialog->minimum;
    BoardKey keys[BOARD_KEYS], now = {0};
    if (beside) draw_phone_beside(shell, x + 920, y);
    art_shape(&shell->art, SPRITE_PANEL, x, y, 904, height, 28, theme.sheet_top, theme.sheet_bottom, 0, 1);
    text(shell, FONT_CLOCK, dialog->title, left + 3, y + 40, 0, 834, theme.strong, 1);
    text(shell, FONT_SMALL, dialog->text, left + 3, y + 70, 0, 834, theme.soft, 1);
    draw_keyboard_field(shell, left + 3, y + 94, 834);
    for (int row = 0; row < BOARD_ROWS; ++row) {
        int count = keyboard_row(dialog, row, keys);
        for (int i = 0; i < count; ++i)
            if (row == dialog->row && i == dialog->column) now = keys[i];
            else draw_keyboard_key(shell, &keys[i], left, top + (float)(BOARD_STEP * row), false, complete);
    }
    /* The chosen one is larger and lies over its neighbours. */
    const float line = top + (float)(BOARD_STEP * dialog->row);
    if (now.width > 0) draw_keyboard_key(shell, &now, left, line, true, complete);
    if (extras) text(shell, FONT_SMALL, T("Noktalı harfte Tamam'ı basılı tut: diğer biçimleri çıkar"), x + 452, top + BOARD_H + 17, 0.5f, 834, theme.muted, 1);
    if (!dialog->popup) return;
    const int count = keyboard_choices(dialog, keys), width = count * 58 + 14;
    const float at = roundf(SDL_clamp(left + now.x + now.width / 2 - 36, x + 12, x + 892 - (float)width)), above = line - 76;
    art_shape(&shell->art, SPRITE_GLOW, at, above, width, 68, 18, theme.veil, theme.veil, 0, 0.8f);
    art_shape(&shell->art, SPRITE_PANEL, at, above, width, 68, 18, theme.key_popup, theme.key_popup, 0, 1);
    for (int i = 0; i < count; ++i) {
        bool current = i == dialog->choice;
        if (current) panel(shell, at + 9 + 58.0f * (float)i, above + 7, 54, 54, 12, 1, 0, 1);
        text(shell, FONT_CLOCK, keys[i].label, at + 36 + 58.0f * (float)i, above + 34, 0.5f, 0, current ? ink : theme.strong, 1);
    }
}

#endif
