#ifndef FOS_TEXT_H
#define FOS_TEXT_H

/* Comparing titles and preparing texts for addresses. Used by the shell and by apps. */

#include "json.h"

/* Text without case and Turkish marks, so the plain screen keyboard finds every name. */
static void text_fold(const char *value, char *output, size_t size) {
    static const struct { const char *from; char to; } marks[] = {
        {"ç", 'c'}, {"Ç", 'c'}, {"ğ", 'g'}, {"Ğ", 'g'}, {"ı", 'i'}, {"İ", 'i'},
        {"ö", 'o'}, {"Ö", 'o'}, {"ş", 's'}, {"Ş", 's'}, {"ü", 'u'}, {"Ü", 'u'},
    };
    size_t used = 0;
    while (*value && used + 1 < size) {
        char c = (char)tolower((unsigned char)*value);
        int width = 1;
        for (int i = 0; (*value & 0x80) && i < (int)(sizeof(marks) / sizeof(marks[0])); ++i)
            if (strncmp(value, marks[i].from, 2) == 0) {
                c = marks[i].to;
                width = 2;
                break;
            }
        output[used++] = c;
        value += width;
    }
    output[used] = '\0';
}

static void web_escape(const char *value, char *output, size_t size) {
    size_t used = 0;
    for (; *value && used + 4 < size; ++value) {
        if (isalnum((unsigned char)*value) || strchr("-_.~", *value)) output[used++] = *value;
        else used += (size_t)snprintf(output + used, size - used, "%%%02X", (unsigned char)*value);
    }
    output[used] = '\0';
}

/* Only the words of a title. File names have no colons, hyphens or accents: "Spider Man" is "Spider-Man:". */
static void web_words(const char *value, char *output, size_t size) {
    static const struct { const char *from, *to; } marks[] = {
        {"\u2019", ""}, {"'", ""}, {"&", " and "}, {"\u00e9", "e"}, {"\u00c9", "e"}, {"\u00e8", "e"}, {"\u00ea", "e"}, {"\u00eb", "e"}, {"\u00e0", "a"},
        {"\u00e1", "a"}, {"\u00e2", "a"}, {"\u00e4", "a"}, {"\u00c4", "a"}, {"\u00e3", "a"}, {"\u00e5", "a"}, {"\u00c5", "a"}, {"\u00ed", "i"}, {"\u00ee", "i"},
        {"\u00ef", "i"}, {"\u00f1", "n"}, {"\u00f3", "o"}, {"\u00f4", "o"}, {"\u00f8", "o"}, {"\u00fa", "u"}, {"\u00fb", "u"}, {"\u00f9", "u"}, {"\u2013", " "},
        {"\u2014", " "}, {"\u00b7", " "}, {"\u2026", " "},
    };
    char folded[700];
    size_t used = 0;
    text_fold(value, folded, sizeof(folded));
    for (const char *at = folded; *at && used + 8 < size;) {
        const char *put = NULL;
        for (int i = 0; i < (int)(sizeof(marks) / sizeof(marks[0])) && !put; ++i)
            if (strncmp(at, marks[i].from, strlen(marks[i].from)) == 0) {
                put = marks[i].to;
                at += strlen(marks[i].from);
            }
        char one[2] = {0};
        if (!put) {
            one[0] = isalnum((unsigned char)*at) || *at & 0x80 ? *at : ' ';
            put = one;
            ++at;
        }
        for (; *put; ++put) if (*put != ' ' || (used && output[used - 1] != ' ')) output[used++] = *put;
    }
    while (used && output[used - 1] == ' ') --used;
    output[used] = '\0';
}

/* Whether the words are somewhere in a text. A suffix may follow, as in "Matrix'in". */
static bool web_contains(const char *text, const char *words) {
    for (const char *at = text; *words && (at = strstr(at, words)); ++at)
        if (at == text || at[-1] == ' ') return true;
    return false;
}

/* Cut an article after a sentence, so that it reads as a summary. */
static void web_summary(char *value, size_t limit) {
    text_plain(value);
    if (strlen(value) <= limit) return;
    size_t end = 0;
    for (size_t i = 0; i < limit; ++i) {
        if (value[i] == '.' && value[i + 1] == ' ' && i > 120) end = i + 1;
        if (i > 120 && strncmp(value + i, "。", 3) == 0 && i + 3 <= limit) end = i + 3;
    }
    if (end) value[end] = '\0';
    else {
        while (limit && (value[limit] & 0xc0) == 0x80) --limit;
        value[limit] = '\0';
        text_trim(value);
    }
}

#endif
