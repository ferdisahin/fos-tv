#ifndef FOS_FILM_NAMES_H
#define FOS_FILM_NAMES_H

#include <ctype.h>
#include "catalog.h"

/* What a file name says about a film or an episode, and small readers for JSON and XML. */

typedef struct {
    char name[160];
    char episode_name[160];
    int year;
    int season;
    int episode; /* 0 for a film. */
    bool release; /* A year or a quality mark shows that this is not a home video. */
} FilmName;

static bool name_word(const char *word, const char *const *list, int count) {
    for (int i = 0; i < count; ++i) if (strcmp(word, list[i]) == 0) return true;
    return false;
}

static bool name_number(const char *word, int *value) {
    char *end;
    if (!isdigit((unsigned char)*word)) return false;
    long number = strtol(word, &end, 10);
    if (*end == '.') ++end;
    if (*end || number > 9999) return false;
    *value = (int)number;
    return true;
}

static int name_year(const char *word) {
    char digits[8];
    size_t length = strlen(word);
    if (length == 6 && word[0] == '(' && word[5] == ')') snprintf(digits, sizeof(digits), "%.4s", word + 1);
    else if (length == 4) snprintf(digits, sizeof(digits), "%s", word);
    else return 0;
    for (int i = 0; i < 4; ++i) if (!isdigit((unsigned char)digits[i])) return 0;
    int year = atoi(digits);
    return year >= 1900 && year <= 2039 ? year : 0;
}

/* Join words into a title without loose dashes and brackets at its ends. */
static void name_join(char *output, size_t size, char words[][96], int from, int to) {
    size_t used = 0;
    output[0] = '\0';
    while (from < to && !strpbrk(words[from], "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") &&
           !(words[from][0] & 0x80)) ++from;
    for (int i = from; i < to; ++i) {
        int length = snprintf(output + used, size - used, "%s%s", used ? " " : "", words[i]);
        if (length < 0 || used + (size_t)length >= size) break;
        used += (size_t)length;
    }
    while (used && strchr(" -([,", output[used - 1])) output[--used] = '\0';
}

#define NAME_WORDS 48

static void name_parse(const char *file, bool folder, FilmName *result) {
    static const char *const quality[] = {
        "480p", "576p", "720p", "1080p", "1080i", "2160p", "4k", "uhd", "bluray", "blu-ray", "brrip", "bdrip", "webrip", "web-dl",
        "webdl", "hdtv", "dvdrip", "dvd", "hdrip", "x264", "x265", "h264", "h265", "hevc", "avc", "xvid", "divx", "remux", "hdr",
        "10bit", "aac", "ac3", "dts", "proper", "repack", "unrated", "altyazili", "dublaj"};
    static const char *const seasons[] = {"sezon", "season"}, *const episodes[] = {"bolum", "episode", "ep"};
    char text[512], words[NAME_WORDS][96], folded[NAME_WORDS][96];
    int count = 0, first = -1, last = -1, cut = -1;
    memset(result, 0, sizeof(*result));
    snprintf(text, sizeof(text), "%.500s", file);
    char *extension = strrchr(text, '.');
    if (!folder && extension && extension != text) *extension = '\0';
    bool spaced = strchr(text, ' ') != NULL, inside = false;
    for (char *c = text; *c; ++c) {
        if (*c == '[') inside = true;
        bool closing = *c == ']';
        /* With real spaces, a full stop ends an abbreviation or a number. */
        if (inside || *c == '_' || (*c == '.' && !(spaced && (c[1] == ' ' || !c[1])))) *c = ' ';
        if (closing) inside = false, *c = ' ';
    }
    for (char *word = strtok_r(text, " ", &extension); word && count < NAME_WORDS; word = strtok_r(NULL, " ", &extension)) {
        snprintf(words[count], sizeof(words[0]), "%.95s", word);
        text_fold(words[count], folded[count], sizeof(folded[0]));
        ++count;
    }
    for (int i = 0; i < count; ++i) {
        int season = 0, episode = 0, used = 0, value = 0, width = 0;
        const char *word = folded[i];
        if (sscanf(word, "s%2d%n", &season, &used) == 1 && isdigit((unsigned char)word[1])) {
            const char *rest = word + used;
            if (sscanf(rest, "e%3d", &episode) == 1 || sscanf(rest, "-e%3d", &episode) == 1) width = 1;
            else if (!*rest && i + 1 < count && sscanf(folded[i + 1], "e%3d", &episode) == 1) width = 2;
        } else if (sscanf(word, "%dx%3d%n", &value, &episode, &used) == 2 && !word[used] && value > 0 && value < 60 && episode < 400) season = value, width = 1;
        else if (name_number(word, &value) && i + 1 < count && name_word(folded[i + 1], seasons, 2)) season = value, width = 2;
        else if (name_word(word, seasons, 2) && i + 1 < count && name_number(folded[i + 1], &value)) season = value, width = 2;
        else if (name_number(word, &value) && i + 1 < count && name_word(folded[i + 1], episodes, 1)) episode = value, width = 2;
        else if (name_word(word, episodes, 3) && i + 1 < count && name_number(folded[i + 1], &value)) episode = value, width = 2;
        if (width) {
            if (season) result->season = season;
            if (episode) result->episode = episode;
            if (first < 0) first = i;
            last = i + width;
            i += width - 1;
            continue;
        }
        if (cut < 0 && name_word(word, quality, (int)(sizeof(quality) / sizeof(quality[0]))) && i > 0) cut = i;
        int year = cut < 0 ? name_year(word) : 0;
        if (year && i > 0 && first < 0) result->year = year;
    }
    if (result->episode && !result->season) result->season = 1;
    int end = cut < 0 ? count : cut;
    if (first >= 0) {
        name_join(result->episode_name, sizeof(result->episode_name), words, last, end < last ? last : end);
        if (end > first) end = first;
    }
    if (result->year)
        for (int i = end - 1; i > 0; --i)
            if (name_year(folded[i]) == result->year) {
                end = i;
                break;
            }
    name_join(result->name, sizeof(result->name), words, 0, end);
    result->release = result->year || cut >= 0 || result->episode;
}

/* The name of a file, completed by its folders: "Show/Season 2/03.mkv" and "Film (2010)/film.mkv". */
static void name_from_path(const char *path, const char *root, FilmName *result) {
    char folder[PATH_MAX];
    snprintf(folder, sizeof(folder), "%s", path);
    char *slash = strrchr(folder, '/');
    name_parse(slash ? slash + 1 : folder, false, result);
    size_t top = strlen(root);
    int season = 0;
    for (int level = 0; level < 2 && slash; ++level) {
        *slash = '\0';
        slash = strrchr(folder, '/');
        if (!slash || (size_t)(slash - folder) < top) break;
        FilmName above;
        name_parse(slash + 1, true, &above);
        bool series = result->episode || result->season;
        if (above.season && !above.episode) {
            season = above.season;
            /* A bare number in a season folder is an episode. */
            int number;
            const char *base = strrchr(path, '/') + 1;
            if (!result->episode && isdigit((unsigned char)*base) && (number = atoi(base)) > 0 && number < 400) {
                result->episode = number;
                result->season = season;
                snprintf(result->episode_name, sizeof(result->episode_name), "%s", "");
                result->name[0] = '\0';
                result->release = true;
            } else if (result->episode && !strcasestr(base, "s0") && result->season == 1) result->season = season;
            if (above.name[0] && !result->name[0]) snprintf(result->name, sizeof(result->name), "%s", above.name);
            if (above.name[0]) break;
            continue;
        }
        if (series || season) {
            if (!result->name[0]) {
                snprintf(result->name, sizeof(result->name), "%s", above.name);
                if (above.year) result->year = above.year;
            }
        } else if (above.year && !result->year) {
            snprintf(result->name, sizeof(result->name), "%s", above.name);
            result->year = above.year;
            result->release = true;
        }
        break;
    }
    if (!result->name[0]) catalog_title(result->name, sizeof(result->name), strrchr(path, '/') ? strrchr(path, '/') + 1 : path);
}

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

static bool json_text(const char *value, char *output, size_t size) {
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
            case 'n': case 't': case 'r': output[used++] = ' '; break;
            case 'b': case 'f': break;
            case 'u':
                if (sscanf(value + 1, "%4x", &code) != 1 || strnlen(value, 5) < 5) return false;
                value += 4;
                if (code >= 0xd800 && code < 0xdc00 && value[1] == '\\' && value[2] == 'u' && strnlen(value, 7) == 7 &&
                    sscanf(value + 3, "%4x", &low) == 1 && low >= 0xdc00 && low < 0xe000) {
                    code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                    value += 6;
                } else if (code >= 0xd800 && code < 0xe000) code = '?';
                if (code >= 32) used += text_code(output + used, code);
                break;
            case '\0': --value; break;
            default: output[used++] = *value;
        }
    }
    output[used] = '\0';
    text_trim(output);
    return used > 0;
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

/* Text of the first <name> element at or after a place in an XML file. */
static bool xml_text(const char *data, const char *name, char *output, size_t size) {
    char open[40], close[40];
    snprintf(open, sizeof(open), "<%s>", name);
    snprintf(close, sizeof(close), "</%s>", name);
    const char *from = strstr(data, open), *to = from ? strstr(from, close) : NULL;
    output[0] = '\0';
    if (!to) return false;
    from += strlen(open);
    if (strncmp(from, "<![CDATA[", 9) == 0) {
        from += 9;
        const char *end = strstr(from, "]]>");
        if (end && end < to) to = end;
    }
    snprintf(output, size, "%.*s", (int)(to - from), from);
    text_trim(output);
    text_plain(output);
    return output[0] != '\0';
}

#endif
