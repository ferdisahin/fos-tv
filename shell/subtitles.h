#ifndef FOS_SUBTITLES_H
#define FOS_SUBTITLES_H

#include "film_names.h"
#include "live.h"

/* Subtitle files beside a video: SubRip, WebVTT and the text of SubStation files. */

#define SUBTITLE_FILES 12

typedef struct {
    double start;
    double end;
    const char *text;
} SubtitleCue;

typedef struct {
    SubtitleCue *cues;
    int count;
    char *data;
} Subtitles;

typedef struct {
    char path[PATH_MAX];
    char language[8];
} SubtitleFile;

static void subtitles_free(Subtitles *subtitles) {
    free(subtitles->cues);
    free(subtitles->data);
    memset(subtitles, 0, sizeof(*subtitles));
}

/* Remove markup in place: <i>, {\an8}, entities and carriage returns. Lines are kept. */
static void subtitle_clean(char *value) {
    char *output = value;
    for (char *at = value; *at;) {
        if (*at == '<' || (*at == '{' && (at[1] == '\\' || at[1] == 'Y' || at[1] == 'y'))) {
            char *end = strchr(at, *at == '<' ? '>' : '}');
            if (end) {
                at = end + 1;
                continue;
            }
        }
        if (*at == '\\' && (at[1] == 'N' || at[1] == 'n')) {
            *output++ = '\n';
            at += 2;
        } else if (*at == '\\' && at[1] == 'h') {
            *output++ = ' ';
            at += 2;
        } else if (*at == '&') {
            static const struct { const char *name; char value; } names[] = {
                {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&#39;", '\''}, {"&nbsp;", ' '}};
            size_t length = 1;
            char c = '&';
            for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
                if (strncmp(at, names[i].name, strlen(names[i].name)) == 0) c = names[i].value, length = strlen(names[i].name);
            *output++ = c;
            at += length;
        } else if (*at == '\r') ++at;
        else *output++ = *at++;
    }
    while (output > value && isspace((unsigned char)output[-1])) --output;
    *output = '\0';
}

static bool subtitle_time(const char *value, double *seconds) {
    int a, b, used = 0;
    double c;
    char number[16];
    if (sscanf(value, " %d:%d:%15[0-9.,]", &a, &b, number) == 3) {
        char *comma = strchr(number, ',');
        if (comma) *comma = '.';
        c = strtod(number, NULL);
        *seconds = a * 3600.0 + b * 60.0 + c;
        return true;
    }
    if (sscanf(value, " %d:%15[0-9.,]%n", &a, number, &used) == 2) {
        char *comma = strchr(number, ',');
        if (comma) *comma = '.';
        *seconds = a * 60.0 + strtod(number, NULL);
        return true;
    }
    return false;
}

static int subtitle_compare(const void *left, const void *right) {
    const SubtitleCue *a = left, *b = right;
    return a->start < b->start ? -1 : a->start > b->start;
}

static bool subtitle_add(Subtitles *subtitles, double start, double end, char *text) {
    subtitle_clean(text);
    if (!text[0] || end <= start || subtitles->count >= 40000) return true;
    if (subtitles->count % 512 == 0) {
        SubtitleCue *grown = realloc(subtitles->cues, sizeof(*grown) * (size_t)(subtitles->count + 512));
        if (!grown) return false;
        subtitles->cues = grown;
    }
    subtitles->cues[subtitles->count++] = (SubtitleCue){start, end, text};
    return true;
}

/* UTF-16 files start with a mark. Others are UTF-8 or Windows-1254. */
static char *subtitle_decode(char *data, size_t length) {
    const unsigned char *bytes = (const unsigned char *)data;
    if (length < 2 || !((bytes[0] == 0xff && bytes[1] == 0xfe) || (bytes[0] == 0xfe && bytes[1] == 0xff))) return live_utf8(data, length);
    int low = bytes[0] == 0xff ? 0 : 1;
    char *text = malloc(length * 2 + 4);
    size_t used = 0;
    for (size_t i = 2; text && i + 1 < length; i += 2) {
        unsigned code = bytes[i + (size_t)low] | (unsigned)bytes[i + 1 - (size_t)low] << 8;
        if (code >= 0xd800 && code < 0xdc00 && i + 3 < length) {
            unsigned next = bytes[i + 2 + (size_t)low] | (unsigned)bytes[i + 3 - (size_t)low] << 8;
            code = 0x10000 + ((code - 0xd800) << 10) + ((next - 0xdc00) & 0x3ff);
            i += 2;
        }
        if (code) used += text_code(text + used, code);
    }
    if (text) text[used] = '\0';
    free(data);
    return text;
}

static char *subtitle_file_read(const char *path, size_t *length) {
    FILE *file = fopen(path, "rb");
    char *data = file ? malloc((8u << 20) + 1) : NULL;
    *length = data ? fread(data, 1, 8u << 20, file) : 0;
    if (file) fclose(file);
    if (!*length) {
        free(data);
        return NULL;
    }
    data[*length] = '\0';
    char *smaller = realloc(data, *length + 1);
    return smaller ? smaller : data;
}

static bool subtitles_load(const char *path, Subtitles *subtitles) {
    size_t length;
    memset(subtitles, 0, sizeof(*subtitles));
    char *data = subtitle_file_read(path, &length);
    if (data) data = subtitle_decode(data, length);
    if (!data) return false;
    subtitles->data = data;
    if (strstr(data, "[Events]")) {
        for (char *line = strstr(data, "[Events]"); line && *line;) {
            char *end = line + strcspn(line, "\n"), *next = *end ? end + 1 : end, *field = line;
            *end = '\0';
            if (strncmp(line, "Dialogue:", 9) == 0) {
                double start, finish;
                char *fields[10];
                int count = 0;
                field = line + 9;
                while (count < 9 && field) {
                    fields[count++] = field;
                    field = strchr(field, ',');
                    if (field) ++field;
                }
                if (field && subtitle_time(fields[1], &start) && subtitle_time(fields[2], &finish)) subtitle_add(subtitles, start, finish, field);
            }
            line = next;
        }
    } else {
        for (char *arrow = strstr(data, "-->"); arrow;) {
            char *line = arrow, *text = arrow + strcspn(arrow, "\n"), *end;
            while (line > data && line[-1] != '\n') --line;
            double start, finish;
            bool valid = subtitle_time(line, &start) && subtitle_time(arrow + 3, &finish);
            if (*text) ++text;
            /* The text ends at an empty line. */
            for (end = text; *end; ++end)
                if (*end == '\n' && (end[1] == '\n' || end[1] == '\r' || !end[1])) break;
            if (*text == '\r' || *text == '\n') end = text;
            arrow = strstr(end, "-->");
            if (*end) *end = '\0';
            if (valid && !subtitle_add(subtitles, start, finish, text)) break;
        }
    }
    if (subtitles->count) qsort(subtitles->cues, (size_t)subtitles->count, sizeof(*subtitles->cues), subtitle_compare);
    else subtitles_free(subtitles);
    return subtitles->count > 0;
}

/* The text at a moment. Overlapping cues are joined. */
static void subtitles_at(const Subtitles *subtitles, double moment, char *output, size_t size) {
    int low = 0, high = subtitles->count;
    output[0] = '\0';
    while (low < high) {
        int middle = (low + high) / 2;
        if (subtitles->cues[middle].start <= moment) low = middle + 1;
        else high = middle;
    }
    size_t used = 0;
    for (int i = low > 8 ? low - 8 : 0; i < low; ++i) {
        const SubtitleCue *cue = &subtitles->cues[i];
        if (cue->end <= moment || used + 2 >= size) continue;
        int length = snprintf(output + used, size - used, "%s%s", used ? "\n" : "", cue->text);
        used = length < 0 || used + (size_t)length >= size ? size - 1 : used + (size_t)length;
    }
    text_trim(output);
}

/* Two and three letter codes and common words, as one two letter code. */
static const struct { const char *code; const char *aliases; const char *name; } languages[] = {
    {"tr", " tr tur turkish turkce ", "Türkçe"}, {"en", " en eng english ingilizce ", "İngilizce"}, {"de", " de ger deu german almanca ", "Almanca"},
    {"fr", " fr fre fra french fransizca ", "Fransızca"}, {"es", " es spa spanish ispanyolca ", "İspanyolca"}, {"it", " it ita italian italyanca ", "İtalyanca"},
    {"ru", " ru rus russian rusca ", "Rusça"}, {"ar", " ar ara arabic arapca ", "Arapça"}, {"ja", " ja jpn japanese japonca ", "Japonca"},
    {"ko", " ko kor korean korece ", "Korece"}, {"zh", " zh chi zho chinese cince ", "Çince"}, {"pt", " pt por portuguese portekizce ", "Portekizce"},
    {"nl", " nl dut nld dutch felemenkce ", "Felemenkçe"}, {"el", " el gre ell greek yunanca ", "Yunanca"}, {"pl", " pl pol polish lehce ", "Lehçe"},
    {"sv", " sv swe swedish isvecce ", "İsveççe"}, {"hi", " hi hin hindi hintce ", "Hintçe"}, {"az", " az aze azerbaijani azerice ", "Azerice"},
    {"ku", " ku kur kurdish kurtce ", "Kürtçe"}, {"fa", " fa per fas persian farsca ", "Farsça"},
};

static const char *language_code(const char *value) {
    char folded[24], wanted[28];
    text_fold(value, folded, sizeof(folded));
    folded[strcspn(folded, "-_")] = '\0';
    if (!folded[0]) return "";
    snprintf(wanted, sizeof(wanted), " %s ", folded);
    for (size_t i = 0; i < sizeof(languages) / sizeof(languages[0]); ++i)
        if (strstr(languages[i].aliases, wanted)) return languages[i].code;
    return "";
}

static const char *language_name(const char *code) {
    for (size_t i = 0; i < sizeof(languages) / sizeof(languages[0]); ++i)
        if (strcmp(languages[i].code, code) == 0) return languages[i].name;
    return "";
}

static bool subtitle_extension(const char *name) {
    const char *end = strrchr(name, '.');
    return end && (strcasecmp(end, ".srt") == 0 || strcasecmp(end, ".vtt") == 0 || strcasecmp(end, ".ass") == 0 || strcasecmp(end, ".ssa") == 0);
}

static int subtitle_file_compare(const void *left, const void *right) {
    const SubtitleFile *a = left, *b = right;
    bool first = strcmp(a->language, language_code_now()) == 0, second = strcmp(b->language, language_code_now()) == 0;
    return first != second ? (first ? -1 : 1) : strcasecmp(a->path, b->path);
}

/* "Film.srt", "Film.tr.srt" and files in a "Subs" folder. A single file in the folder of a single video belongs to it too. */
static int subtitles_find(const char *video, SubtitleFile *files) {
    char directory[PATH_MAX - 300], base[300];
    snprintf(directory, sizeof(directory), "%.*s", (int)sizeof(directory) - 1, video);
    char *slash = strrchr(directory, '/');
    if (!slash) return 0;
    snprintf(base, sizeof(base), "%.255s", slash + 1);
    *slash = '\0';
    char *extension = strrchr(base, '.');
    if (extension) *extension = '\0';
    size_t length = strlen(base), folder = strlen(directory);
    int count = 0, videos = 0, others = 0;
    char other[PATH_MAX] = "";
    static const char *const places[] = {"", "/Subs", "/subs", "/Subtitles", "/Altyazı", "/Altyazi"};
    for (int place = 0; place < 6; ++place) {
        if (folder + strlen(places[place]) >= sizeof(directory)) break;
        strcpy(directory + folder, places[place]);
        DIR *handle = opendir(directory);
        struct dirent *entry;
        for (int visited = 0; handle && visited < 5000 && (entry = readdir(handle)); ++visited) {
            if (!place && library_matches(entry->d_name, LIBRARY_VIDEO)) ++videos;
            if (entry->d_name[0] == '.' || !subtitle_extension(entry->d_name)) continue;
            bool own = strncasecmp(entry->d_name, base, length) == 0 && !isalnum((unsigned char)entry->d_name[length]);
            char path[PATH_MAX];
            snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
            if (!own) {
                ++others;
                strcpy(other, path);
                continue;
            }
            if (count == SUBTITLE_FILES) continue;
            SubtitleFile *file = &files[count++];
            strcpy(file->path, path);
            /* The language stands between the name and the extension. */
            char middle[64];
            snprintf(middle, sizeof(middle), "%.60s", entry->d_name + length);
            char *end = strrchr(middle, '.');
            if (end) *end = '\0';
            file->language[0] = '\0';
            for (char *state = NULL, *word = strtok_r(middle, " ._-()[]", &state); word; word = strtok_r(NULL, " ._-()[]", &state))
                if (language_code(word)[0]) strcpy(file->language, language_code(word));
        }
        if (handle) closedir(handle);
    }
    if (!count && others == 1 && videos == 1) {
        strcpy(files[0].path, other);
        files[0].language[0] = '\0';
        count = 1;
    }
    qsort(files, (size_t)count, sizeof(*files), subtitle_file_compare);
    return count;
}

#endif
