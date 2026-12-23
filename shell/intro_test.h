#ifndef FOS_INTRO_TEST_H
#define FOS_INTRO_TEST_H

/* Tests of the search for openings with made sounds. Included by main.c before core_test. */

#define INTRO_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at intro_test.h:%d\n", __LINE__); failed = true; } } while (0)

/* Changing chords, a melody of its own for every seed, with some noise. */
static void intro_music(int16_t *out, int from, int length, unsigned seed, unsigned noise) {
    double phase[3] = {0, 0, 0}, step[3] = {0, 0, 0};
    for (int i = 0; i < length; ++i) {
        if (i % 1500 == 0) for (int k = 0; k < 3; ++k) step[k] = 2 * M_PI * (320 + (seed = seed * 1103515245u + 12345u) / 65536 % 1500) / INTRO_RATE;
        double value = 0;
        for (int k = 0; k < 3; ++k) value += sin(phase[k] += step[k]);
        noise = noise * 1664525u + 1013904223u;
        out[from + i] = (int16_t)(value * 5000 + (double)(noise >> 21) - 1024);
    }
}

static bool intro_test(void) {
    bool failed = false;
    static IntroPrint a, b, c, d;
    const int second = INTRO_RATE, total = 300 * second;
    int16_t *sound = calloc((size_t)total, sizeof(int16_t));
    IntroSpan span = {0, 0};
    if (!sound) return true;
    /* The opening lasts from 50 to 90 in one and from 121.3 to 161.3 in the other. */
    intro_music(sound, 0, total, 1, 1);
    intro_music(sound, 50 * second, 40 * second, 99, 2);
    intro_listen(sound, total, &a);
    intro_music(sound, 0, total, 2, 3);
    intro_music(sound, 121 * second + 1654, 40 * second, 99, 4);
    intro_listen(sound, total, &b);
    intro_music(sound, 0, total, 3, 5);
    intro_listen(sound, total, &c);
    /* Only ten seconds are shared, and silence is. */
    intro_music(sound, 0, total, 4, 6);
    intro_music(sound, 20 * second, 10 * second, 99, 7);
    memset(sound + 60 * second, 0, sizeof(int16_t) * (size_t)(60 * second));
    intro_listen(sound, total, &d);
    INTRO_CHECK(a.count > 4600 && intro_match(&a, &b, &span) && fabsf(span.from - 50) < 1 && fabsf(span.to - 90) < 1);
    INTRO_CHECK(intro_match(&b, &a, &span) && fabsf(span.from - 121.3f) < 1 && fabsf(span.to - 161.3f) < 1);
    INTRO_CHECK(!intro_match(&a, &c, &span) && !intro_match(&c, &b, &span));
    INTRO_CHECK(!intro_match(&a, &d, &span) && !intro_match(&d, &a, &span));
    INTRO_CHECK(!intro_match(&d, &d, &span) && !intro_match(&a, &a, &span)); /* Twice the same episode. */
    memset(sound, 0, sizeof(int16_t) * (size_t)total);
    intro_listen(sound, total, &c);
    INTRO_CHECK(!intro_match(&c, &c, &span));
    intro_listen(sound, 100, &c);
    INTRO_CHECK(c.count == 0 && !intro_match(&c, &a, &span) && !intro_match(&a, &c, &span));
    IntroSpan spans[] = {{10, 90}, {50, 90}, {50.4f, 89.5f}};
    INTRO_CHECK(intro_choose(spans, 3, &span) && span.from >= 50 && !intro_choose(spans, 0, &span) && intro_choose(spans, 1, &span) && span.from < 11);
    char path[PATH_MAX];
    INTRO_CHECK(intro_path(path, sizeof(path), 77) && intro_store(path, &a) && intro_load(path, &c) && c.count == a.count && memcmp(c.prints, a.prints, sizeof(uint32_t) * (size_t)a.count) == 0);
    INTRO_CHECK(truncate(path, 500) == 0 && !intro_load(path, &c) && c.count == 0);
    unlink(path);
    INTRO_CHECK(!intro_load(path, &c));
#ifdef FOS_HAVE_GSTREAMER
    INTRO_CHECK(player_opening_name("Intro") && player_opening_name("opening credits") && player_opening_name("OP") && !player_opening_name("Chapter 1") && !player_opening_name("Operation"));
#endif
    free(sound);
    /* What two TVs say about their sound. */
    SurroundSink sink;
    surround_parse("monitor_name\t\tTV\nspeakers\t\t[0x1] FL/FR\nsad_count\t\t2\nsad0_coding_type\t[0x1] LPCM\nsad0_channels\t\t2\nsad1_coding_type\t[0x2] AC-3\nsad1_channels\t\t6\n", &sink);
    INTRO_CHECK(sink.dolby == 6 && sink.plain == 2);
    surround_parse("sad0_coding_type\t[0x1] LPCM\nsad0_channels\t\t8\nsad1_coding_type\t[0xa] E-AC-3\nsad1_channels\t\t8\nsad99_channels 6", &sink);
    INTRO_CHECK(sink.dolby == 0 && sink.plain == 8);
    surround_parse("", &sink);
    INTRO_CHECK(!sink.dolby && !sink.plain);
    return failed;
}

#endif
