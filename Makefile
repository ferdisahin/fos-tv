CC ?= cc
CFLAGS ?= -O3 -Wall -Wextra -Werror
CPPFLAGS += $(shell pkg-config --cflags sdl2 SDL2_ttf dbus-1 zlib alsa)
LDLIBS += $(shell pkg-config --libs sdl2 SDL2_ttf dbus-1 zlib alsa)
GST_PACKAGES = gstreamer-1.0 gstreamer-app-1.0 gstreamer-video-1.0 gstreamer-allocators-1.0 libdrm
WITH_MEDIA ?= $(shell pkg-config --exists $(GST_PACKAGES) && echo 1 || echo 0)
ifeq ($(WITH_MEDIA),1)
CPPFLAGS += -DFOS_HAVE_GSTREAMER $(shell pkg-config --cflags $(GST_PACKAGES))
LDLIBS += $(shell pkg-config --libs $(GST_PACKAGES))
endif

fos-shell: shell/main.c shell/system.h shell/library.h shell/player.h shell/gpu_video.h shell/screen_video.h shell/picture_subtitles.h shell/remote_client.h shell/remote_protocol.h shell/cec_input.h shell/remote_keys.h shell/sounds.h shell/art.h shell/catalog.h shell/ui.h shell/wifi.h shell/bluetooth.h shell/settings.h shell/live.h shell/live_ui.h shell/live_test.h shell/archive.h shell/film_names.h shell/film_ui.h shell/subtitles.h shell/shares.h shell/film_test.h $(wildcard shell/assets/*)
	$(CC) $(CPPFLAGS) $(CFLAGS) -Wa,-Ishell $< -o $@.new $(LDLIBS) -lm
	mv $@.new $@

VNC_CPPFLAGS ?= $(shell pkg-config --cflags libvncserver 2>/dev/null)
VNC_LIBS ?= $(shell pkg-config --libs libvncserver 2>/dev/null)

fos-remote-server: shell/remote_server.c shell/remote_protocol.h
	$(CC) $(VNC_CPPFLAGS) $(CFLAGS) $< -o $@.new $(VNC_LIBS)
	mv $@.new $@

test: fos-shell
	./fos-shell --self-test

.PHONY: test
