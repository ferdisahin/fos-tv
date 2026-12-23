#ifndef FOS_PHONE_UI_H
#define FOS_PHONE_UI_H

/* The code on the TV, and what the phone types. */

#define PHONE_TV_MODULES (QR_SIDE + 8) /* With the light edge that readers need. */

/* The address for the phone. False without a network, or when the viewer has switched it off. */
static bool phone_address(Shell *shell, char *address, size_t size) {
    char code[PHONE_CODE + 1];
    if (!shell->options.phone || !shell->system.interface_name[0] || !phone_start(&shell->phone, true)) return false;
    phone_code(shell->phone.key, code); /* Only this thread changes the key. */
    snprintf(address, size, "http://%s:%d/#%s", shell->system.address, PHONE_PORT, code);
    return true;
}

static void draw_code(Shell *shell, const QrCode *code, int x, int y, int module) {
    const SDL_Color light = {255, 255, 255, 255}, dark = {0, 0, 0, 255};
    const int side = PHONE_TV_MODULES * module;
    art_shape(&shell->art, SPRITE_PANEL, (float)x - 6, (float)y - 6, side + 12, side + 12, 14, light, light, 0, 1);
    for (int r = 0; r < QR_SIDE; ++r)
        for (int c = 0; c < QR_SIDE; ++c) {
            int first = c;
            while (c < QR_SIDE && code->dark[r][c]) ++c;
            if (c > first) fill(shell->renderer, x + (first + 4) * module, y + (r + 4) * module, (c - first) * module, module, dark);
        }
}

static bool draw_phone_code(Shell *shell, int x, int y, int module) {
    char address[QR_BYTES + 1];
    if (!phone_address(shell, address, sizeof(address))) return false;
    if (strcmp(address, shell->phone_shown) != 0) {
        if (!qr_make(&shell->phone_qr, address)) return false;
        strcpy(shell->phone_shown, address);
    }
    draw_code(shell, &shell->phone_qr, x, y, module);
    return true;
}

static bool phone_beside(Shell *shell) {
    return shell->options.phone && shell->system.interface_name[0] && shell->dialog.id != SET_PAIRING;
}

/* Beside the keyboard on the screen. */
static void draw_phone_beside(Shell *shell, float x, float y) {
    const int module = 5, side = PHONE_TV_MODULES * module;
    art_shape(&shell->art, SPRITE_PANEL, x, y, side + 36, side + 102, 24, theme.sheet_top, theme.sheet_bottom, 0, 1);
    text(shell, FONT_HEAD, T("Telefonla yaz"), x + 18 + side / 2.0f, y + 32, 0.5f, side, theme.strong, 1);
    if (!draw_phone_code(shell, (int)x + 18, (int)y + 60, module)) return;
    text(shell, FONT_SMALL, phone_recent(&shell->phone, 10) ? T("Telefon bağlı") : T("Kodu kamerayla okut"), x + 18 + side / 2.0f, y + side + 82, 0.5f, side + 20,
         phone_recent(&shell->phone, 10) ? theme.amber : theme.soft, 1);
}

static void phone_page_open(Shell *shell) {
    char address[QR_BYTES + 1];
    if (!shell->system.interface_name[0]) {
        notice(shell, T("Önce bir ağa bağlan."));
        return;
    }
    if (!shell->options.phone) {
        shell->options.phone = 1;
        option_save(shell, "phone", 1);
    }
    if (!phone_address(shell, address, sizeof(address))) {
        notice(shell, T("Telefon kumandası açılamadı."));
        return;
    }
    Dialog *dialog = dialog_open(shell, DIALOG_LIST, SET_PHONE, T("Telefonla Kumanda"), T("Kodu telefonunla okut. İkisi de aynı ağda olmalı."));
    dialog->picture = 7 * PHONE_TV_MODULES + 18;
    dialog_option(dialog, T("Tamam"));
    dialog_option(dialog, T("Bağlı Telefonları Unut"));
    dialog_option(dialog, T("Kapat"));
}

static void phone_forget(Shell *shell) {
    phone_stop(&shell->phone);
    setting_forget("phone_key");
    memset(shell->phone_shown, 0, sizeof(shell->phone_shown));
}

static void phone_choice(Shell *shell, int choice) {
    if (!choice) return;
    phone_forget(shell);
    if (choice == 1) {
        phone_page_open(shell);
        notice(shell, T("Telefonlar unutuldu. Yeni kodu okut."));
        return;
    }
    shell->options.phone = 0;
    option_save(shell, "phone", 0);
}

/* What the phone can type into now. */
static void phone_view(Shell *shell, PhoneField *view) {
    static const char *names[] = {"Bilgisayar", "Klasör", "Kullanıcı Adı", "Parola"};
    const Dialog *dialog = &shell->dialog;
    memset(view, 0, sizeof(*view));
    if (dialog->kind == DIALOG_KEYBOARD) {
        view->field = dialog->serial * 8;
        view->secret = dialog->secret;
        SDL_strlcpy(view->title, dialog->title, sizeof(view->title));
        SDL_strlcpy(view->hint, dialog->text, sizeof(view->hint));
        SDL_strlcpy(view->text, dialog->input, sizeof(view->text));
    } else if (find_typing(shell)) {
        view->field = 7; /* Dialogs count from 8. */
        SDL_strlcpy(view->title, T("Ara"), sizeof(view->title));
        SDL_strlcpy(view->hint, T("Film, dizi, kanal, uygulama ya da ayar ara"), sizeof(view->hint));
        SDL_strlcpy(view->text, shell->find.text, sizeof(view->text));
    } else if (dialog->kind == DIALOG_FORM && shell->share_form.field < 4 && !shell->share_form.waiting) {
        ShareForm *form = &shell->share_form;
        view->field = dialog->serial * 8 + 1 + (unsigned)form->field;
        view->secret = form->field == 3;
        SDL_strlcpy(view->title, T(names[form->field]), sizeof(view->title));
        SDL_strlcpy(view->hint, form->message, sizeof(view->hint));
        SDL_strlcpy(view->text, share_field(&form->share, form->field, NULL), sizeof(view->text));
    }
}

static void phone_type(Shell *shell, const char *value, bool done) {
    Dialog *dialog = &shell->dialog;
    ShareForm *form = &shell->share_form;
    if (dialog->kind == DIALOG_KEYBOARD) {
        memset(dialog->input, 0, sizeof(dialog->input));
        keyboard_type(dialog, value);
        dialog->row = keyboard_rows(dialog);
        dialog->column = KEYBOARD_ACTIONS - 1;
        if (done) keyboard_accept(shell);
        return;
    }
    if (find_typing(shell)) {
        shell->find.text[0] = '\0';
        find_type(shell, value);
        if (done && shell->row_count > 3) focus_move(shell, 3, 0);
        return;
    }
    share_field(&form->share, form->field, NULL)[0] = '\0';
    share_form_type(shell, value);
    if (!done) return;
    form->typed = false;
    if (form->field < 3) ++form->field;
    else share_form_connect(shell);
}

/* Tell the thread what is on the screen, and take over what the phone has typed. */
static bool phone_tick(Shell *shell) {
    static PhoneField view;
    Phone *phone = &shell->phone;
    if (!phone->thread) return false;
    char typing[sizeof(phone->typing)];
    bool typed = false, done = false;
    phone_view(shell, &view);
    SDL_LockMutex(phone->mutex);
    if (phone->typed) {
        typed = phone->typed_field == view.field;
        done = phone->done;
        SDL_strlcpy(typing, phone->typing, sizeof(typing));
        memset(phone->typing, 0, sizeof(phone->typing));
        phone->typed = false;
    }
    if (typed) {
        phone_type(shell, typing, done);
        phone_view(shell, &view);
    }
    phone->view = view;
    SDL_strlcpy(phone->language, interface_languages[SDL_AtomicGet(&language_now)].code, sizeof(phone->language));
    SDL_strlcpy(phone->name, shell->options.name, sizeof(phone->name));
    SDL_UnlockMutex(phone->mutex);
    memset(&view, 0, sizeof(view));
    if (typed) {
        memset(typing, 0, sizeof(typing));
        shell->last_input = SDL_GetTicks64();
        shell->saver = false;
    }
    /* The line below the code says whether a phone is there. */
    bool here = phone_recent(phone, 10), changed = here != shell->phone_here;
    shell->phone_here = here;
    return typed || (changed && (shell->dialog.kind == DIALOG_KEYBOARD || shell->page == PAGE_SEARCH));
}

#endif
