#ifndef FOS_PHOTO_TEST_H
#define FOS_PHOTO_TEST_H

/* Checks for the photos. Included by main.c. */

#define PHOTO_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at photo_test.h:%d\n", __LINE__); failed = true; } } while (0)

static Gallery *photo_test_gallery(int count) {
    Gallery *gallery = calloc(1, sizeof(*gallery));
    char path[PATH_MAX], root[PATH_MAX];
    library_root(root, sizeof(root));
    for (int i = 0; i < count; ++i) {
        snprintf(path, sizeof(path), "%.3000s/%s/IMG_%d.jpg", root, i % 3 ? "Deniz" : "Orman", i);
        gallery_add(gallery, path, 1000 + (i % 3 ? 500 : 0), catalog_key(path, 0));
    }
    gallery_build(gallery);
    return gallery;
}

/* A box around what was written since `start`. */
static size_t heic_test_box(unsigned char *data, size_t start, size_t end, const char *kind) {
    memmove(data + start + 8, data + start, end - start);
    size_t size = end - start + 8;
    for (int i = 0; i < 4; ++i) data[start + (size_t)i] = (unsigned char)(size >> (24 - 8 * i));
    memcpy(data + start + 4, kind, 4);
    return start + size;
}

/* A photo of 700x500 out of two tiles, turned to the right. Its second tile is in two pieces. */
static size_t heic_test_file(unsigned char *data) {
    #define PUT(...) do { static const unsigned char bytes[] = {__VA_ARGS__}; memcpy(data + at, bytes, sizeof(bytes)); at += sizeof(bytes); } while (0)
    size_t at = 0, meta, part, box;
    PUT('h', 'e', 'i', 'c', 0, 0, 0, 0, 'm', 'i', 'f', '1');
    at = heic_test_box(data, 0, at, "ftyp"); /* 20 bytes */
    PUT(0, 0, 0, 8, 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'); /* The tiles, from byte 28 on */
    memcpy(data + 24, "mdatABCDEFGH", 12);
    data[23] = 16;
    at = 36;
    meta = at;
    PUT(0, 0, 0, 0);
    part = at; PUT(0, 0, 0, 0, 0, 3); at = heic_test_box(data, part, at, "pitm");
    part = at; PUT(0, 0, 0, 0, 0, 3);
    box = at; PUT(2, 0, 0, 0, 0, 1, 0, 0, 'h', 'v', 'c', '1', 0); at = heic_test_box(data, box, at, "infe");
    box = at; PUT(2, 0, 0, 0, 0, 2, 0, 0, 'h', 'v', 'c', '1', 0); at = heic_test_box(data, box, at, "infe");
    box = at; PUT(2, 0, 0, 0, 0, 3, 0, 0, 'g', 'r', 'i', 'd', 0); at = heic_test_box(data, box, at, "infe");
    at = heic_test_box(data, part, at, "iinf");
    part = at; PUT(0, 0, 0, 0);
    box = at; PUT(0, 3, 0, 2, 0, 1, 0, 2); at = heic_test_box(data, box, at, "dimg");
    at = heic_test_box(data, part, at, "iref");
    part = at;
    box = at; PUT(0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 2, 0); at = heic_test_box(data, box, at, "ispe");
    box = at; PUT(9, 8, 7); at = heic_test_box(data, box, at, "hvcC");
    box = at; PUT(0, 0, 0, 0, 0, 0, 2, 188, 0, 0, 1, 244); at = heic_test_box(data, box, at, "ispe");
    box = at; PUT(3); at = heic_test_box(data, box, at, "irot");
    at = heic_test_box(data, part, at, "ipco");
    box = at; PUT(0, 0, 0, 0, 0, 0, 0, 3, 0, 1, 2, 1, 0x82, 0, 2, 2, 1, 0x82, 0, 3, 2, 3, 0x84); at = heic_test_box(data, box, at, "ipma");
    at = heic_test_box(data, part, at, "iprp");
    part = at; PUT(0, 0, 0, 1, 2, 188, 1, 244); at = heic_test_box(data, part, at, "idat");
    part = at; PUT(1, 0, 0, 0, 0x44, 0, 0, 3, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 28, 0, 0, 0, 3,
                   0, 2, 0, 0, 0, 0, 0, 2, 0, 0, 0, 34, 0, 0, 0, 2, 0, 0, 0, 31, 0, 0, 0, 2, 0, 3, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 8);
    at = heic_test_box(data, part, at, "iloc");
    return heic_test_box(data, meta, at, "meta");
    #undef PUT
}

static bool heic_test(void) {
    bool failed = false;
    unsigned char data[1024];
    size_t size = heic_test_file(data);
    Heic *heic = heic_open(data, size);
    PHOTO_CHECK(heic && heic->width == 700 && heic->height == 500 && heic->columns == 2 && heic->rows == 1 && heic->tile_w == 512 && heic->count == 2 && heic->turn == 6);
    PHOTO_CHECK(heic && heic->setup.size == 3 && heic->setup.data[0] == 9 && heic->tiles[0].size == 3 && memcmp(heic->tiles[0].data, "ABC", 3) == 0);
    PHOTO_CHECK(heic && heic->tiles[1].size == 4 && memcmp(heic->tiles[1].data, "GHDE", 4) == 0);
    heic_free(heic);
    /* Cut off anywhere, or with any byte changed, it is refused or stays within its memory. */
    for (size_t i = 0; i < size; ++i) {
        unsigned char *part = malloc(i + 1);
        memcpy(part, data, i);
        heic = heic_open(part, i);
        PHOTO_CHECK(!heic);
        heic_free(heic);
        free(part);
        part = malloc(size);
        for (int value = 0; value < 256; value += 51) {
            memcpy(part, data, size);
            part[i] = (unsigned char)value;
            heic_free(heic_open(part, size));
        }
        free(part);
    }
    /* A turn to the left and a flip make the fifth way of Exif, three turns to the left one to the right. */
    PHOTO_CHECK(heic_turned(heic_turned(1, 0, 1, -1, 0), 1, 0, 0, -1) == 5 && heic_turned(1, -1, 0, 0, 1) == 2 && heic_turned(8, 0, 1, -1, 0) == 3);
    return failed;
}

static bool photo_test(Shell *shell) {
    bool failed = heic_test();
    PHOTO_CHECK(photo_file("a.JPG") && photo_file("b.jpeg") && photo_file("c.png") && photo_file("d.HEIC") && photo_apple("e.heif") && !photo_apple("a.jpg") && !photo_file("d.avif") && !photo_file("jpg"));
    PHOTO_CHECK(photo_artwork("Folder.jpg") && photo_artwork("Film-poster.jpg") && photo_artwork("AlbumArt_{1}_Large.jpg") && photo_artwork("season01-poster.jpg"));
    PHOTO_CHECK(!photo_artwork("Folderol.jpg") && !photo_artwork("IMG_0001.jpg") && !photo_artwork("-poster.jpg"));
    PHOTO_CHECK(folder_ignored("@eaDir") && !folder_ignored("DCIM"));

    Gallery *gallery = photo_test_gallery(12);
    PHOTO_CHECK(gallery->count == 12 && gallery->album_count == 2 && gallery->albums[0].count == 8 && gallery->albums[1].first == 8);
    PHOTO_CHECK(strstr(gallery->photos[0].path, "Deniz/IMG_1.jpg") && strstr(gallery->photos[1].path, "IMG_2.jpg") && strstr(gallery->photos[7].path, "IMG_11.jpg"));
    char name[64];
    album_name(&gallery->albums[1], name, sizeof(name));
    PHOTO_CHECK(strcmp(name, "Orman") == 0);

    /* The camera says which way it was held, in either byte order. Damaged files say nothing. */
    static const unsigned char little[] = {0xff, 0xd8, 0xff, 0xe0, 0, 4, 0, 0, 0xff, 0xe1, 0, 34, 'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0, 0x12, 1, 3, 0, 1, 0, 0, 0, 6, 0, 0, 0, 0, 0};
    static const unsigned char big[] = {0xff, 0xd8, 0xff, 0xe1, 0, 34, 'E', 'x', 'i', 'f', 0, 0, 'M', 'M', 0, 42, 0, 0, 0, 8, 0, 1, 1, 0x12, 0, 3, 0, 0, 0, 1, 0, 8, 0, 0, 0, 0};
    PHOTO_CHECK(photo_orientation(little, sizeof(little)) == 6 && photo_orientation(big, sizeof(big)) == 8);
    unsigned char broken[sizeof(little)];
    for (size_t size = 0; size < sizeof(little); ++size) {
        unsigned char *part = malloc(size + 1); /* Of its own, so that reading too far is noticed. */
        memcpy(part, little, size);
        int turn = photo_orientation(part, size);
        PHOTO_CHECK(turn == 1 || turn == 6);
        free(part);
        for (int value = 0; value < 256; value += 51) {
            memcpy(broken, little, sizeof(broken));
            broken[size] = (unsigned char)value;
            turn = photo_orientation(broken, sizeof(broken));
            PHOTO_CHECK(turn >= 1 && turn <= 8);
        }
    }

    /* The page without photos, then through the albums into a photo and back. */
    PhotoUi *photo = &shell->photo;
    page_open(shell, PAGE_PHOTOS, 1);
    draw(shell, NULL);
    PHOTO_CHECK(shell->rows[1].kind == ROW_NO_PHOTOS && !handle_key(shell, SDLK_RETURN));
    photos_take(shell, gallery);
    draw(shell, NULL);
    PHOTO_CHECK(shell->rows[2].kind == ROW_ALBUMS && shell->rows[2].count == 3);
    handle_key(shell, SDLK_DOWN);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    PHOTO_CHECK(photo->inside && photo->album == 1 && photo->first == 8 && photo->count == 4 && shell->row == 2);
    draw(shell, NULL);
    handle_key(shell, SDLK_RIGHT);
    handle_key(shell, SDLK_RETURN);
    PHOTO_CHECK(photo->open && photo->wanted == 9 && !photo->playing);
    /* These files do not exist, so the page says that it cannot show them. */
    photo_ask(shell, 9)->done = true;
    photo_tick(shell);
    PHOTO_CHECK(photo->at == 9 && photo->wanted == -1 && photo->next == 10);
    draw(shell, NULL);
    handle_key(shell, SDLK_LEFT);
    handle_key(shell, SDLK_LEFT);
    PHOTO_CHECK(photo->wanted == 11);
    photos_take(shell, photo_test_gallery(9)); /* One of them is gone. */
    draw(shell, NULL);
    PHOTO_CHECK(photo->open && photo->at == 7 && photo->count == 3);
    handle_key(shell, SDLK_ESCAPE);
    PHOTO_CHECK(!photo->open && shell->page == PAGE_PHOTOS && shell->row == 2 && shell->columns[2] == 1);
    handle_key(shell, SDLK_ESCAPE);
    PHOTO_CHECK(!photo->inside && shell->row == 2 && shell->columns[2] == 2 && shell->page == PAGE_PHOTOS);

    /* The screen saver returns to the photo that was open. */
    int look = shell->options.saver_look;
    photo_open(shell, 3, false);
    shell->options.saver_look = SAVER_PHOTOS;
    shell->saver = true;
    photo_saver_start(shell);
    PHOTO_CHECK(photo->saving && photo->wanted >= 0);
    draw(shell, NULL);
    shell->saver = false;
    photo_tick(shell);
    PHOTO_CHECK(!photo->saving && photo->open && photo->wanted == 3);
    photo_close(shell);
    shell->options.saver_look = SAVER_CLOCK;
    photo_saver_start(shell);
    PHOTO_CHECK(!photo->saving);
    shell->options.saver_look = look;

    /* An album is found by its name. */
    find_open(shell);
    find_type(shell, "orm");
    PHOTO_CHECK(shell->find.place_count == 1 && shell->find.places[0].kind == FIND_ALBUM);
    draw(shell, NULL);
    focus_move(shell, FIND_FIRST, 0);
    handle_key(shell, SDLK_RETURN);
    PHOTO_CHECK(shell->page == PAGE_PHOTOS && photo->inside && photo->album == 1);
    photos_take(shell, calloc(1, sizeof(Gallery)));
    PHOTO_CHECK(!photo->inside && shell->rows[1].kind == ROW_NO_PHOTOS);
    draw(shell, NULL);
    shell->find.text[0] = '\0';
    shell->find.past_count = 0;
    page_open(shell, PAGE_HOME, 1);
    return failed;
}

#endif
