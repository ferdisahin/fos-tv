#ifndef FOS_DEVICE_TEST_H
#define FOS_DEVICE_TEST_H

/* Tests of the device settings, without a network or a TV. Included by main.c before core_test. */

#define DEVICE_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at device_test.h:%d\n", __LINE__); failed = true; } } while (0)

static bool device_test(void) {
    bool failed = false;
    DEVICE_CHECK(update_number("v0.9.10") > update_number("0.9.9") && update_number("1.0") > update_number("0.99.0") && update_number("1") == update_number("1.0.0"));
    DEVICE_CHECK(!update_number("") && !update_number("v0.9.4-rc1") && !update_number("0.9.") && !update_number("0.9.4.1") && !update_number("9999999.1.1"));
#define UPDATE_ASSET(version, url, digest) "{\"name\":\"fos-tv-" version "-update.tar\",\"size\":12,\"browser_download_url\":\"" url "\",\"digest\":\"" digest "\"}"
#define UPDATE_HASH "sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
    UpdateOffer offer;
    long current = update_number("0.9.4");
    const char *files = "https://github.com/a/b/";
    DEVICE_CHECK(update_read("[{\"tag_name\":\"v0.9.5\",\"assets\":[" UPDATE_ASSET("0.9.5", "https://github.com/a/b/x", UPDATE_HASH) "]},{\"tag_name\":\"v0.9.7\",\"draft\":true},"
        "{\"tag_name\":\"v0.9.6\",\"draft\":false,\"assets\":[{\"name\":\"x\"}," UPDATE_ASSET("0.9.6", "https://github.com/a/b/y", UPDATE_HASH) "]}]", current, files, &offer));
    DEVICE_CHECK(strcmp(offer.version, "0.9.6") == 0 && strcmp(offer.url, "https://github.com/a/b/y") == 0 && offer.size == 12 && strlen(offer.digest) == 64);
    DEVICE_CHECK(update_read("[{\"tag_name\":\"v0.9.4\"},{\"tag_name\":\"v0.9\"}]", current, files, &offer) && !offer.version[0]);
    DEVICE_CHECK(update_read("[{\"tag_name\":\"v0.9.5\",\"assets\":[{\"name\":\"fos-tv-0.9.5-update.sig\",\"browser_download_url\":\"https://github.com/a/b/s\"}," UPDATE_ASSET("0.9.5", "https://github.com/a/b/x", UPDATE_HASH) "]}]", current, files, &offer) &&
        strcmp(offer.signature, "https://github.com/a/b/s") == 0 && strcmp(offer.url, "https://github.com/a/b/x") == 0);
    DEVICE_CHECK(update_read("[{\"tag_name\":\"v0.9.5\",\"assets\":[{\"name\":\"fos-tv-0.9.5-update.sig\",\"browser_download_url\":\"https://evil/s\"}]}]", current, files, &offer) && !offer.signature[0]);
    /* A package from elsewhere, or one without a digest, is never offered. */
    DEVICE_CHECK(update_read("[{\"tag_name\":\"v0.9.5\",\"assets\":[" UPDATE_ASSET("0.9.5", "https://github.com.evil/a/b/x", UPDATE_HASH) "]}]", current, files, &offer) && offer.version[0] && !offer.url[0]);
    DEVICE_CHECK(update_read("[{\"tag_name\":\"v0.9.5\",\"assets\":[" UPDATE_ASSET("0.9.5", "https://github.com/a/b/x", "") "]}]", current, files, &offer) && !offer.url[0]);
    DEVICE_CHECK(!update_read("{\"message\":\"API rate limit exceeded\"}", current, files, &offer) && !update_read("", current, files, &offer));
#undef UPDATE_ASSET
#undef UPDATE_HASH
#ifdef FOS_HAVE_GSTREAMER
    DEVICE_CHECK(update_digest("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") && !update_digest("abd", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    /* Signatures of the real keys for a version that is older than any device. */
    const char *digest = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    const char *proofs[] = {
        "68e32860dc0da0b72ec067b799b2fd41850d8092fef423b1ba741af2169380798c386cefefb29cd5697e072c2a15749646c8c99660e72798629750c04a2c1602\n",
        "12fbf7162ce233837cfd425eddd022076b0c9a88491cf035654adfce06145bf5ede4390243ee071bcc4e38377f6f6c0179c069d8423d1c6809b78b8653da8d00",
    };
    for (int i = 0; i < 2; ++i) {
        char changed[132];
        DEVICE_CHECK(update_signed(proofs[i], strlen(proofs[i]), "0.0.1", digest));
        DEVICE_CHECK(!update_signed(proofs[i], strlen(proofs[i]), "0.9.9", digest) && !update_signed(proofs[i], 127, "0.0.1", digest));
        DEVICE_CHECK(!update_signed(proofs[i], strlen(proofs[i]), "0.0.1", "ca7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        strcpy(changed, proofs[i]);
        changed[9] = changed[9] == '0' ? '1' : '0';
        DEVICE_CHECK(!update_signed(changed, strlen(changed), "0.0.1", digest));
        changed[9] = 'x';
        DEVICE_CHECK(!update_signed(changed, strlen(changed), "0.0.1", digest));
    }
    DEVICE_CHECK(!update_signed("", 0, "0.0.1", digest));
#endif
    int height, rate;
    DEVICE_CHECK(display_parse("1080p50", &height, &rate) && height == 1080 && rate == 50);
    DEVICE_CHECK(!display_parse("", &height, &rate) && !display_parse("auto", &height, &rate) && !display_parse("1080p600", &height, &rate) && !display_parse("2160p60", &height, &rate));
    return failed;
}

#endif
