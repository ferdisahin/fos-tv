#ifndef FOS_FILM_NAMES_H
#define FOS_FILM_NAMES_H

#include <ctype.h>
#include "../sdk/json.h"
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
