#ifndef FOS_JSON_H
#define FOS_JSON_H

/* Reading JSON and tidying text. Used by the shell and by apps. */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* JSON. Every function accepts NULL, so lookups can be chained. */

static const char *json_space(const char *at) {
    while (*at && isspace((unsigned char)*at)) ++at;
    return at;
}

static const char *json_string_end(const char *at) {
    for (++at; *at && *at != '"'; ++at) if (*at == '\\' && at[1]) ++at;
    return *at ? at + 1 : NULL;
}

/* The first character after a value, or NULL when it is damaged. */
static const char *json_skip(const char *at) {
    int depth = 0;
    at = json_space(at);
    do {
        if (*at == '"') {
            at = json_string_end(at);
            if (!at) return NULL;
        } else if (*at == '{' || *at == '[') ++depth, ++at;
        else if (*at == '}' || *at == ']') --depth, ++at;
        else if (!*at) return NULL;
        else if (depth) ++at;
        else while (*at && !strchr(",}] \t\r\n", *at)) ++at;
    } while (depth > 0);
    return at;
}

static const char *json_member(const char *object, const char *name) {
    if (!object || *(object = json_space(object)) != '{') return NULL;
    size_t length = strlen(name);
    for (const char *at = json_space(object + 1); *at == '"';) {
        const char *key = at + 1, *end = json_string_end(at);
        if (!end || *(at = json_space(end)) != ':') return NULL;
        at = json_space(at + 1);
        if ((size_t)(end - 1 - key) == length && memcmp(key, name, length) == 0) return at;
        at = json_skip(at);
        if (!at || *(at = json_space(at)) != ',') return NULL;
        at = json_space(at + 1);
    }
    return NULL;
}

/* Step through an array: pass the array first, then the previous element. */
static const char *json_first(const char *array) {
    if (!array || *(array = json_space(array)) != '[') return NULL;
    array = json_space(array + 1);
    return *array && *array != ']' ? array : NULL;
}

static const char *json_next(const char *element) {
    element = json_skip(element);
    if (!element || *(element = json_space(element)) != ',') return NULL;
    return json_space(element + 1);
}

static size_t text_code(char *output, unsigned code) {
    if (code < 0x80) { output[0] = (char)code; return 1; }
    if (code < 0x800) { output[0] = (char)(0xc0 | code >> 6); output[1] = (char)(0x80 | (code & 63)); return 2; }
    if (code < 0x10000) {
        output[0] = (char)(0xe0 | code >> 12); output[1] = (char)(0x80 | (code >> 6 & 63)); output[2] = (char)(0x80 | (code & 63));
        return 3;
    }
    output[0] = (char)(0xf0 | (code >> 18 & 7)); output[1] = (char)(0x80 | (code >> 12 & 63));
    output[2] = (char)(0x80 | (code >> 6 & 63)); output[3] = (char)(0x80 | (code & 63));
    return 4;
}

/* Do not leave half a character at the end of shortened text. */
static void text_trim(char *value) {
    size_t length = strlen(value), start = length;
    while (start && ((unsigned char)value[start - 1] & 0xc0) == 0x80) --start;
    if (start) {
        unsigned char lead = (unsigned char)value[start - 1];
        size_t need = lead >= 0xf0 ? 3 : lead >= 0xe0 ? 2 : lead >= 0xc0 ? 1 : 0;
        if (length - start < need) value[start - 1] = '\0';
    }
}

static bool json_decode(const char *value, char *output, size_t size, bool lines) {
    size_t used = 0;
    output[0] = '\0';
    if (!value || *value != '"') return false;
    for (++value; *value && *value != '"' && used + 5 < size; ++value) {
        if (*value != '\\') {
            output[used++] = *value;
            continue;
        }
        unsigned code = 0, low = 0;
        switch (*++value) {
            case 'n': case 't': case 'r': output[used++] = !lines ? ' ' : *value == 'n' ? '\n' : *value == 't' ? '\t' : '\r'; break;
            case 'b': case 'f': break;
            case 'u':
                if (sscanf(value + 1, "%4x", &code) != 1 || strnlen(value, 5) < 5) return false;
                value += 4;
                if (code >= 0xd800 && code < 0xdc00 && value[1] == '\\' && value[2] == 'u' && strnlen(value, 7) == 7 &&
                    sscanf(value + 3, "%4x", &low) == 1 && low >= 0xdc00 && low < 0xe000) {
                    code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                    value += 6;
                } else if (code >= 0xd800 && code < 0xe000) code = '?';
                if (code >= 32 || (lines && code)) used += text_code(output + used, code);
                break;
            case '\0': --value; break;
            default: output[used++] = *value;
        }
    }
    output[used] = '\0';
    text_trim(output);
    return used > 0;
}

/* A text for one line. */
static bool json_text(const char *value, char *output, size_t size) {
    return json_decode(value, output, size, false);
}

/* A long text with its line breaks, to be freed. */
static char *json_copy(const char *value) {
    const char *end = value && *value == '"' ? json_string_end(value) : NULL;
    size_t size = end ? (size_t)(end - value) + 8 : 0;
    char *output = end ? malloc(size) : NULL;
    if (output) json_decode(value, output, size, true);
    return output;
}

static bool json_true(const char *value) {
    return value && strncmp(value, "true", 4) == 0;
}

static int json_number(const char *value) {
    return value ? atoi(value) : 0;
}

/* Remove tags and entities, and close up white space. Works in place. */
static void text_plain(char *value) {
    char *output = value;
    bool space = true;
    for (char *at = value; *at;) {
        char c = *at;
        if (c == '<') {
            char *end = strchr(at, '>');
            if (end) {
                at = end + 1;
                c = ' ';
                if (space) continue;
                *output++ = c;
                space = true;
                continue;
            }
        }
        if (c == '&') {
            static const struct { const char *name; const char *value; } names[] = {
                {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&nbsp;", " "}};
            char *end = NULL;
            unsigned long code = 0;
            if (at[1] == '#') code = at[2] == 'x' || at[2] == 'X' ? strtoul(at + 3, &end, 16) : strtoul(at + 2, &end, 10);
            if (end && *end == ';' && code >= 32 && code < 0x110000 && end - at >= 4) {
                output += text_code(output, (unsigned)code);
                at = end + 1;
                space = false;
                continue;
            }
            bool found = false;
            for (size_t i = 0; i < sizeof(names) / sizeof(names[0]) && !found; ++i)
                if (strncmp(at, names[i].name, strlen(names[i].name)) == 0) {
                    *output++ = names[i].value[0];
                    at += strlen(names[i].name);
                    found = true;
                }
            if (found) {
                space = output[-1] == ' ';
                continue;
            }
        }
        ++at;
        if (isspace((unsigned char)c)) {
            if (!space) *output++ = ' ';
            space = true;
        } else {
            *output++ = c;
            space = false;
        }
    }
    while (output > value && output[-1] == ' ') --output;
    *output = '\0';
}

#endif
