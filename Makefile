CC ?= cc
CFLAGS ?= -O3 -Wall -Wextra -Werror
CPPFLAGS += $(shell pkg-config --cflags sdl2 SDL2_ttf dbus-1 zlib alsa)
LDLIBS += $(shell pkg-config --libs sdl2 SDL2_ttf dbus-1 zlib alsa)
GST_PACKAGES = gio-2.0 gstreamer-1.0 gstreamer-app-1.0 gstreamer-video-1.0 gstreamer-allocators-1.0 libdrm hogweed nettle
WITH_MEDIA ?= $(shell pkg-config --exists $(GST_PACKAGES) && echo 1 || echo 0)
ifeq ($(WITH_MEDIA),1)
CPPFLAGS += -DFOS_HAVE_GSTREAMER $(shell pkg-config --cflags $(GST_PACKAGES))
LDLIBS += $(shell pkg-config --libs $(GST_PACKAGES))
endif

fos-shell: shell/main.c $(wildcard shell/*.h) $(wildcard sdk/*.h) $(wildcard shell/assets/*)
	$(CC) $(CPPFLAGS) $(CFLAGS) -Wa,-Ishell $< -o $@.new $(LDLIBS) -lm
	mv $@.new $@

VNC_CPPFLAGS ?= $(shell pkg-config --cflags libvncserver 2>/dev/null)
VNC_LIBS ?= $(shell pkg-config --libs libvncserver 2>/dev/null)

fos-remote-server: shell/remote_server.c shell/remote_protocol.h
	$(CC) $(VNC_CPPFLAGS) $(CFLAGS) $< -o $@.new $(VNC_LIBS)
	mv $@.new $@

# Goes to usr/lib/fos/streaming/fos-grow, a path that the updater of older versions accepts.
fos-grow: platform/boot-dev/fos-grow.c
	$(CC) -std=gnu11 -Os -Wall -Wextra -Werror -static -s $< -o $@.new
	mv $@.new $@

fos-splash: platform/boot-dev/fos-splash.c shell/assets/logo.qoi
	$(CC) -std=gnu11 -O2 -Wall -Wextra -Werror -static -s -Wa,-Ishell/assets $< -o $@.new
	mv $@.new $@

test: fos-shell
	./fos-shell --self-test

.PHONY: test
