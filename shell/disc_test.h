#ifndef FOS_DISC_TEST_H
#define FOS_DISC_TEST_H

/* Tests of discs without a drive. Included by main.c before core_test. */

#define DISC_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at disc_test.h:%d\n", __LINE__); failed = true; } } while (0)

static bool disc_label_is(const char *label, const char *name, int season) {
    char found[96];
    int number;
    disc_label_name(label, found, sizeof(found), &number);
    return strcmp(found, name) == 0 && number == season;
}

/* A subtitle of 6 x 2: the first line has colour 1, the second one colour 2 and then nothing. */
static bool disc_subtitle_test(void) {
    static const uint8_t packet[] = {
        0x00, 0x26, 0x00, 0x0a, 0x19, 0x00, 0xe0, 0x00, 0x00, 0x00, /* The lines: 6 of 1, then 3 of 2 and the rest of 0. */
        0x00, 0x00, 0x00, 0x20, 0x03, 0x32, 0x10, 0x04, 0xff, 0xf0, 0x05, 0x00, 0xa0, 0x0f, 0x01, 0x40, 0x15, 0x06, 0x00, 0x04, 0x00, 0x06, 0x01, 0xff,
        0x00, 0x5a, 0x00, 0x20,
    };
    uint8_t whole[sizeof(packet) + 2];
    bool failed = false;
    SpuFacts facts;
    uint32_t colours[16] = {0};
    size_t length = 0;
    memcpy(whole, packet, sizeof(packet));
    whole[1] = sizeof(packet) + 2;
    whole[12] = 0;
    whole[13] = 34; /* The second sequence, which hides the picture. */
    whole[34] = 0x00; whole[35] = 0x5a; whole[36] = 0; whole[37] = 34; whole[38] = 0x02; whole[39] = 0xff;
    DISC_CHECK(spu_read(whole, sizeof(whole), &facts) && facts.x == 10 && facts.y == 20 && facts.width == 6 && facts.height == 2);
    DISC_CHECK(facts.start == 0 && fabs(facts.stop - 90 * 1024.0 / 90000) < 1e-9);
    colours[1] = 0x10c0a0;
    uint8_t *data = spu_convert(whole, sizeof(whole), colours, &length, &facts);
    DISC_CHECK(data && length > 60 && data[0] == 0x16 && picture_u16(data + 3) == 720);
    free(data);
    /* Broken packets end quietly. */
    for (size_t size = 0; size < sizeof(whole); ++size) free(spu_convert(whole, size, colours, &length, &facts));
    for (int i = 0; i < 2000; ++i) {
        uint8_t broken[sizeof(whole)];
        memcpy(broken, whole, sizeof(whole));
        broken[2 + (i * 7) % (sizeof(whole) - 2)] = (uint8_t)(i * 31);
        free(spu_convert(broken, sizeof(broken), colours, &length, &facts));
    }
    return failed;
}

static bool disc_test(void) {
    bool failed = disc_subtitle_test();
    static DiscFacts facts;
    static DiscOrder order, back;
    static DiscUi disc;
    char name[64] = " a/b:c?  \"d\" . ";
    DISC_CHECK(disc_label_is("KAYIP_ADA_S02_D1", "Kayip Ada", 2) && disc_label_is("Big Buck Bunny", "Big Buck Bunny", 0) && disc_label_is("SHOW_SEASON_3_DISC_2", "Show", 3));
    DISC_CHECK(disc_label_is("", "", 0) && disc_label_is("DISC_1", "Disc 1", 0) && disc_label_is("DVD_VIDEO", "Dvd Video", 0) && disc_label_is("FILM_2", "Film 2", 0));
    disc_name_clean(name);
    DISC_CHECK(strcmp(name, "a b c d") == 0);
    strcpy(name, "../..");
    disc_name_clean(name);
    DISC_CHECK(!name[0]);
    DISC_CHECK(disc_read("{\"kind\":\"dvd\",\"label\":\"ADA\",\"protected\":\"\",\"megabytes\":4300,\"mark\":\"0123456789abcdef\",\"series\":true,\"main\":1,\"titles\":["
        "{\"number\":1,\"name\":\"\",\"seconds\":60,\"megabytes\":9,\"chapters\":1,\"chosen\":false,\"width\":720,\"height\":576,\"sounds\":[],\"subtitles\":[]},"
        "{\"number\":2,\"name\":\"\",\"seconds\":2600,\"megabytes\":1400,\"chapters\":6,\"chosen\":true,\"width\":720,\"height\":576,\"sounds\":[\"tur\",\"eng\"],\"subtitles\":[\"deu\"]},"
        "{\"number\":4,\"name\":\"\",\"seconds\":2700,\"megabytes\":1500,\"chapters\":6,\"chosen\":true,\"width\":720,\"height\":576,\"sounds\":[\"tur\"],\"subtitles\":[]}]}", &facts));
    DISC_CHECK(facts.kind == DISC_DVD && facts.count == 3 && facts.main == 1 && facts.series && facts.titles[1].sound_count == 2 && strcmp(facts.titles[1].sounds[1], "eng") == 0 && !facts.titles[0].chosen);
    DISC_CHECK(!disc_read("", &facts) && !disc_read("{\"kind\":\"dvd\"", &facts));
    /* An order of three episodes goes to the process and comes back. */
    disc.facts = (DiscFacts){.kind = DISC_DVD, .count = 3, .titles = {{.number = 1, .megabytes = 5}, {.number = 2, .megabytes = 1400, .chosen = true}, {.number = 4, .megabytes = 1500, .chosen = true}}};
    disc.as = DISC_AS_SERIES;
    disc.season = 2;
    disc.episode = 5;
    disc.place_count = 1;
    strcpy(disc.name, "Kayıp Ada");
    strcpy(disc.source, "/dev/sr0");
    disc_pick(&disc);
    DISC_CHECK(disc_order_make(&disc, "player", &order) && order.count == 2 && order.items[1].number == 4 && strcmp(order.items[1].file, "Kayıp Ada S02E06") == 0 && strcmp(order.items[0].folder, "Diziler/Kayıp Ada") == 0);
    int file = memfd_create("order", MFD_CLOEXEC);
    DISC_CHECK(disc_order_write(file, &order));
    FILE *stream = fdopen(file, "r");
    DISC_CHECK(stream && disc_order_read(stream, &back) && memcmp(&order, &back, sizeof(order)) == 0);
    if (stream) fclose(stream);
    /* A folder outside of the target is refused. */
    strcpy(order.items[0].folder, "../x");
    file = memfd_create("order", MFD_CLOEXEC);
    DISC_CHECK(disc_order_write(file, &order) && (stream = fdopen(file, "r")) && !disc_order_read(stream, &back));
    if (stream) fclose(stream);
    /* The progress of everything together. */
    DiscJob job = {.total = 2900};
    disc_job_line(&job, &order, "F 1");
    disc_job_line(&job, &order, "P 0.5000 1000");
    DISC_CHECK(fabs(disc_job_share(&job, &order) - 2150.0 / 2900) < 0.001 && job.file == 1);
    disc_job_line(&job, &order, "E full 1");
    DISC_CHECK(strcmp(job.error, "full") == 0 && job.done == 1);
    DISC_CHECK(fabs(player_feed_length("disc:film:3:12500:/a:b.iso") - 12.5) < 0.001 && player_feed_length("disc:film:3") == 0);
    return failed;
}

#endif
