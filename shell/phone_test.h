#ifndef FOS_PHONE_TEST_H
#define FOS_PHONE_TEST_H

#define PHONE_TEST(condition) do { if (!(condition)) { fprintf(stderr, "FOS_PHONE_TEST line %d: %s\n", __LINE__, #condition); failed = true; } } while (0)

static int phone_say(Phone *phone, const char *form, unsigned long long count, char id[40]) {
    char message[700];
    snprintf(message, sizeof(message), form, phone->session, count);
    return phone_order(phone, message, id);
}

static bool phone_test(Shell *shell) {
    bool failed = false;
    uint8_t key[PHONE_KEY], again[PHONE_KEY], nonce[PHONE_NONCE] = {1, 2, 3}, tag[PHONE_TAG], sealed[64], opened[64];
    char code[PHONE_CODE + 1], id[40], quoted[64];
    QrCode qr;
    for (int i = 0; i < PHONE_KEY; ++i) key[i] = (uint8_t)(i * 37 + 200);
    phone_code(key, code);
    PHONE_TEST(strlen(code) == PHONE_CODE && phone_decode(code, again) && memcmp(key, again, sizeof(key)) == 0);
    PHONE_TEST(!phone_decode("short", again) && !phone_decode("AAAAAAAAAAAAAAAAAAAAA!", again));
#ifdef FOS_HAVE_GSTREAMER
    const char *words = "Parola: \u015feker";
    PHONE_TEST(phone_crypt(key, true, true, nonce, strlen(words), sealed, (const uint8_t *)words, tag));
    PHONE_TEST(phone_crypt(key, true, false, nonce, strlen(words), opened, sealed, tag) && memcmp(opened, words, strlen(words)) == 0);
    PHONE_TEST(!phone_crypt(key, false, false, nonce, strlen(words), opened, sealed, tag)); /* Not in the other direction. */
    sealed[3] ^= 1;
    PHONE_TEST(!phone_crypt(key, true, false, nonce, strlen(words), opened, sealed, tag) && opened[0] == 0);
#endif
    phone_quote(quoted, sizeof(quoted), 0, "a\"\\\n\u00fc");
    PHONE_TEST(strcmp(quoted, "\"a\\u0022\\u005c\\u000a\u00fc\"") == 0);
    PHONE_TEST(!qr_make(&qr, "123456789012345678901234567890123456789012345678901234567890123"));
    PHONE_TEST(qr_make(&qr, "http://255.255.255.255:8035/#AAAAAAAAAAAAAAAAAAAAAA") && qr.dark[0][0] && !qr.dark[1][1] && qr.dark[QR_SIDE - 8][8]);

    /* A message works once, and only in its session. */
    Phone *phone = &shell->phone;
    SDL_FlushEvents(SDL_KEYDOWN, SDL_KEYDOWN);
    phone_session(phone);
    PHONE_TEST(phone_say(phone, "%s 0000000a %llu key left", 5, id) == 200 && strcmp(id, "0000000a.5") == 0);
    PHONE_TEST(phone_say(phone, "%s 0000000a %llu key left", 5, id) == 409 && phone_say(phone, "%s 0000000a %llu key left", 4, id) == 409);
    PHONE_TEST(phone_say(phone, "%s 0000000a %llu key reboot", 6, id) == 400 && phone_say(phone, "0%s 0000000a %llu key left", 7, id) == 400);
    PHONE_TEST(phone_say(phone, "%s 0000000a %llu key left more", 8, id) == 400);
    SDL_Event event;
    PHONE_TEST(SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_KEYDOWN, SDL_KEYDOWN) == 1 && event.key.keysym.sym == SDLK_LEFT);
    PHONE_TEST(SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_KEYDOWN, SDL_KEYDOWN) == 0);
    char session[17], form[60];
    strcpy(session, phone->session);
    for (int i = 0; i < PHONE_CLIENTS; ++i) {
        snprintf(form, sizeof(form), "%%s %08x %%llu look 0", i + 100);
        phone_say(phone, form, 9, id);
    }
    PHONE_TEST(strcmp(session, phone->session) != 0);

    /* Text goes to the field it was meant for, not to the next one. */
    phone->mutex = SDL_CreateMutex();
    phone->thread = (SDL_Thread *)phone; /* Not a real one, see below. */
    Dialog *dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_SECRET, "Test", "");
    dialog->limit = 63;
    dialog->secret = true;
    phone_tick(shell);
    snprintf(form, sizeof(form), "%%s 0000000b %%llu text %u\ngizli-parola", phone->view.field);
    PHONE_TEST(phone->view.field && phone_say(phone, form, 1, id) == 200 && phone_tick(shell) && strcmp(dialog->input, "gizli-parola") == 0);
    char *state = SDL_malloc(4096);
    phone_state(phone, id, state, 4096);
    PHONE_TEST(!strstr(state, "gizli") && strstr(state, "\"secret\":true"));
    SDL_free(state);
    dialog = dialog_open(shell, DIALOG_KEYBOARD, SET_SECRET, "Test", "");
    dialog->limit = 63;
    PHONE_TEST(phone_say(phone, form, 2, id) == 200);
    phone_tick(shell);
    PHONE_TEST(!dialog->input[0]);
    /* The window for a folder, one field after the other. */
    share_form_open(shell, NULL);
    phone_tick(shell);
    snprintf(form, sizeof(form), "%%s 0000000b %%llu done %u\n192.0.2.4", phone->view.field);
    PHONE_TEST(phone_say(phone, form, 3, id) == 200 && phone_tick(shell) && strcmp(shell->share_form.share.host, "192.0.2.4") == 0 && shell->share_form.field == 1);
    dialog_close(shell);
    phone_tick(shell);
    PHONE_TEST(!phone->view.field);
    SDL_DestroyMutex(phone->mutex);
    SDL_FlushEvents(SDL_USEREVENT, SDL_USEREVENT);
    memset(phone, 0, sizeof(*phone));
    memset(&shell->share_form, 0, sizeof(shell->share_form));

    /* The pages with the code. */
    char kept[32];
    SDL_strlcpy(kept, shell->system.interface_name, sizeof(kept));
    if (!kept[0]) strcpy(shell->system.interface_name, "test0");
    setenv("FOS_TEST_PHONE_PORT", "0", 1);
#ifdef FOS_HAVE_GSTREAMER
    phone_page_open(shell);
    PHONE_TEST(shell->dialog.kind == DIALOG_LIST && phone->thread && settings_text("phone_key", form, sizeof(form)));
    draw(shell, NULL);
    phone_choice(shell, 2);
    PHONE_TEST(!phone->thread && !shell->options.phone && !settings_text("phone_key", form, sizeof(form)) && !phone_start(phone, false));
#endif
    dialog_close(shell);
    shell->options.phone = 1;
    setting_forget("phone");
    strcpy(shell->system.interface_name, kept);
    return failed;
}

#endif
