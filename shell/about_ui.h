#ifndef FOS_ABOUT_UI_H
#define FOS_ABOUT_UI_H

/* Ayarlar > Hakkında: what FOS TV is, where its source is, and whose work is in it. */

#define ABOUT_SOURCE "https://github.com/ferdisahin/fos-tv"

static const struct { const char *title; const char *address; Icon icon; } about_links[] = {
    {"Kaynak Kodu", ABOUT_SOURCE, ICON_GLOBE}, {"Sorun veya Öneri Bildir", ABOUT_SOURCE "/issues", ICON_INFO}, {"Tüm Parçalar ve Lisansları", ABOUT_SOURCE "/releases", ICON_DISK},
};

static void about_link(Shell *shell, int index) {
    item_add(shell, ITEM_ACTION, SET_ABOUT, about_links[index].icon, T(about_links[index].title), NULL)->key = index;
}

static void build_about(Shell *shell) {
    static const struct { const char *name; const char *licence; } software[] = {
        {"Linux", "GPL-2.0"}, {"Debian", "debian.org"}, {"BusyBox", "GPL-2.0"}, {"GStreamer", "LGPL-2.1"}, {"FFmpeg", "GPL"}, {"SDL2", "zlib"},
        {"Mesa", "MIT"}, {"BlueZ", "GPL-2.0"}, {"libass", "ISC"}, {"Inter", "OFL-1.1"}, {"Noto Sans SC", "OFL-1.1"},
    }, sources[] = {
        {"Wikipedia", "CC BY-SA 4.0"}, {"TVmaze", "CC BY-SA 4.0"}, {"Open-Meteo", "CC BY 4.0"}, {"GeoJS", "geojs.io"}, {"iptv-org", "Unlicense"},
    };
    item_add(shell, ITEM_SECTION, 0, 0, T("Hakkında"), NULL);
    item_add(shell, ITEM_INFO, 0, ICON_INFO, "FOS TV", FOS_VERSION);
    item_add(shell, ITEM_NOTE, 0, 0, T("Raspberry Pi 4 için sıfırdan yazılmış bir televizyon sistemi. Arayüzü C ve SDL2 ile çizilir, filmleri GStreamer oynatır."), NULL);
    item_add(shell, ITEM_INFO, 0, ICON_PERSON, T("Geliştiren"), "Ferdi Sahin");
    item_add(shell, ITEM_INFO, 0, ICON_CHECK, T("Lisans"), "MIT");
    about_link(shell, 0);
    about_link(shell, 1);
    item_add(shell, ITEM_NOTE, 0, 0, T("Hesap istemez ve kullanım verisi toplamaz. Film bilgileri, hava durumu ve yeni sürüm haberi internete sorulur, hepsi ayarlardan kapatılabilir."), NULL);
    item_add(shell, ITEM_SECTION, 0, 0, T("Açık Kaynak Yazılımlar"), NULL);
    for (int i = 0; i < COUNT_OF(software); ++i) if (software[i].name) item_add(shell, ITEM_INFO, 0, ICON_CHIP, software[i].name, software[i].licence);
    about_link(shell, 2);
    item_add(shell, ITEM_SECTION, 0, 0, T("Bilgi Kaynakları"), NULL);
    for (int i = 0; i < COUNT_OF(sources); ++i) if (sources[i].name) item_add(shell, ITEM_INFO, 0, ICON_GLOBE, sources[i].name, sources[i].licence);
    item_add(shell, ITEM_NOTE, 0, 0, T("Adı geçen markalar sahiplerinindir."), NULL);
}

/* In place of the picture on the left: the address under the focus, for a phone. */
static bool draw_about_code(Shell *shell, float middle) {
    if (shell->settings_tab != SETTINGS_TAB_ABOUT || !shell->item_focus || shell->item >= shell->item_count) return false;
    const Item *item = &shell->items[shell->item];
    const char *address = about_links[item->id == SET_ABOUT ? item->key : 0].address;
    static QrCode code;
    static const char *made;
    if (made != address) {
        if (!qr_make(&code, address)) return false;
        made = address;
    }
    draw_code(shell, &code, (int)middle - PHONE_TV_MODULES * 3, 213, 6);
    text(shell, FONT_BODY, address + 8, middle, 520, 0.5f, 500, theme.strong, 1);
    text(shell, FONT_SMALL, T("Kodu kamerayla okut"), middle, 552, 0.5f, 500, theme.muted, 1);
    return true;
}

#endif
