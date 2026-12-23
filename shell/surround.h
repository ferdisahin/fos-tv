#ifndef FOS_SURROUND_H
#define FOS_SURROUND_H

/*
 * Sound for several speakers. HDMI carries it as Dolby Digital in the shape of ordinary stereo samples
 * (IEC 61937), which the TV passes on to a sound system. Every film is brought into this form, whatever its
 * own sound is, so that the volume and all formats work the same. The driver writes down what the TV said
 * about itself, so it is only offered where it is understood.
 */

typedef struct {
    int dolby; /* Channels of Dolby Digital that the TV takes, or 0. */
    int plain; /* Channels of sound that is not packed. */
} SurroundSink;

/* What "/proc/asound/…/eld#…" says. */
static void surround_parse(const char *text, SurroundSink *sink) {
    int kinds[16] = {0};
    memset(sink, 0, sizeof(*sink));
    for (const char *line = text; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        unsigned index = 0, value = 0;
        if (sscanf(line, "sad%u_coding_type [0x%x]", &index, &value) == 2 && index < 16) kinds[index] = (int)value;
        else if (sscanf(line, "sad%u_channels %u", &index, &value) == 2 && index < 16 && value <= 8) {
            if (kinds[index] == 1 && (int)value > sink->plain) sink->plain = (int)value;
            if (kinds[index] == 2 && (int)value > sink->dolby) sink->dolby = (int)value;
        }
    }
}

/* The card in the name of the sound output, such as "plughw:CARD=vc4hdmi0,DEV=0". */
static bool surround_card(char *card, size_t size) {
    const char *device = getenv("FOS_ALSA_DEVICE"), *at = device ? strstr(device, "CARD=") : NULL;
    if (!at) return false;
    snprintf(card, size, "%.*s", (int)strcspn(at + 5, ",;}"), at + 5);
    return card[0] && !strpbrk(card, "/\"$ .\\");
}

static bool surround_read(SurroundSink *sink) {
    char card[48], path[PATH_MAX], text[4096];
    const char *given = getenv("FOS_ELD");
    memset(sink, 0, sizeof(*sink));
    if (given) snprintf(path, sizeof(path), "%s", given);
    else if (!surround_card(card, sizeof(card)) || snprintf(path, sizeof(path), "/proc/asound/%s/eld#0", card) >= (int)sizeof(path)) return false;
    FILE *file = fopen(path, "r");
    if (!file) return false;
    size_t length = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[length] = '\0';
    surround_parse(text, sink);
    return sink->plain > 0 || sink->dolby > 0;
}

/*
 * ALSA only knows the output for packed sound with the mark "not audio" in its name, and GStreamer adds
 * that mark in a way that needs an output with these places. So one is described here, before ALSA starts.
 */
static bool surround_ready;

static void surround_prepare(void) {
    char card[48], path[PATH_MAX], list[PATH_MAX * 2];
    const char *runtime = getenv("FOS_RUNTIME_DIR"), *known = getenv("ALSA_CONFIG_PATH");
    if (getenv("FOS_SURROUND_DEVICE")) {
        surround_ready = true;
        return;
    }
    if (!runtime || !*runtime || !surround_card(card, sizeof(card)) || snprintf(path, sizeof(path), "%s/surround.conf", runtime) >= (int)sizeof(path)) return;
    FILE *file = fopen(path, "w");
    if (!file) return;
    fputs("pcm.fos_surround {\n\t@args [ AES0 AES1 AES2 AES3 ]\n", file);
    /* GStreamer first opens it without any marks. These say: data, 48 kHz. */
    static const int marks[4] = {0x06, 0x82, 0x00, 0x02};
    for (int i = 0; i < 4; ++i) fprintf(file, "\t@args.AES%d {\n\t\ttype integer\n\t\tdefault %d\n\t}\n", i, marks[i]);
    fprintf(file, "\ttype empty\n\tslave.pcm {\n\t\t@func concat\n\t\tstrings [ \"hdmi:CARD=%s,DEV=0,AES0=\" $AES0 \",AES1=\" $AES1 \",AES2=\" $AES2 \",AES3=\" $AES3 ]\n\t}\n}\n", card);
    /* The apps read the same list of files. */
    bool readable = fchmod(fileno(file), 0644) == 0;
    if (fclose(file) != 0 || !readable) return;
    snprintf(list, sizeof(list), "%s:%s", known && *known ? known : "/usr/share/alsa/alsa.conf", path);
    surround_ready = setenv("ALSA_CONFIG_PATH", list, 1) == 0;
}

static const char *surround_device(void) {
    const char *given = getenv("FOS_SURROUND_DEVICE");
    return given ? given : "fos_surround";
}

#endif
