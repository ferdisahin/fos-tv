FOS_SHELL_VERSION = 0.1.0
FOS_SHELL_SITE = $(BR2_EXTERNAL_FOS_PATH)/../../shell
FOS_SHELL_SITE_METHOD = local
FOS_SHELL_DEPENDENCIES = sdl2 sdl2_ttf dbus zlib alsa-lib dejavu host-pkgconf
FOS_SHELL_PKG_MODULES = sdl2 SDL2_ttf dbus-1 zlib alsa

ifeq ($(BR2_PACKAGE_FOS_SHELL_MEDIA),y)
FOS_SHELL_DEPENDENCIES += gstreamer1 gst1-plugins-base gst1-plugins-good gst1-plugins-bad gst1-libav
FOS_SHELL_PKG_MODULES += gstreamer-1.0 gstreamer-app-1.0 gstreamer-video-1.0 gstreamer-allocators-1.0 libdrm
FOS_SHELL_CPPFLAGS = -DFOS_HAVE_GSTREAMER
endif

define FOS_SHELL_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(TARGET_CC) $(TARGET_CFLAGS) $(FOS_SHELL_CPPFLAGS) -Wall -Wextra -Wa,-I$(@D) \
		$$($(HOST_DIR)/bin/pkg-config --cflags $(FOS_SHELL_PKG_MODULES)) \
		$(@D)/main.c -o $(@D)/fos-shell \
		$(TARGET_LDFLAGS) $$($(HOST_DIR)/bin/pkg-config --libs $(FOS_SHELL_PKG_MODULES)) -lm
endef

define FOS_SHELL_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/fos-shell $(TARGET_DIR)/usr/bin/fos-shell
	$(INSTALL) -D -m 0755 $(BR2_EXTERNAL_FOS_PATH)/board/rpi4/fos-display \
		$(TARGET_DIR)/usr/libexec/fos-display
endef

define FOS_SHELL_INSTALL_INIT_SYSV
	$(INSTALL) -D -m 0755 $(BR2_EXTERNAL_FOS_PATH)/board/rpi4/S25fos-shell \
		$(TARGET_DIR)/etc/init.d/S25fos-shell
endef

$(eval $(generic-package))
