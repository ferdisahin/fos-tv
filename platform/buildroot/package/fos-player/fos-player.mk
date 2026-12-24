# The Player app, installed where the store of FOS TV puts it.
FOS_PLAYER_VERSION = 1.0.0
FOS_PLAYER_SITE = $(or $(FOS_PLAYER_PATH),$(BR2_EXTERNAL_FOS_PATH)/../../../fos-app-player)
FOS_PLAYER_SITE_METHOD = local
FOS_PLAYER_LICENSE = GPL-3.0
FOS_PLAYER_LICENSE_FILES = LICENSE
FOS_PLAYER_DEPENDENCIES = ffmpeg libbluray libcdio fos-dvdread host-pkgconf
FOS_PLAYER_MODULES = libavformat libavcodec libavutil libbluray libcdio

define FOS_PLAYER_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) app CC="$(TARGET_CC)" CFLAGS="$(TARGET_CFLAGS) -Wall -Wextra" \
		FLAGS="-std=gnu11 -I$(STAGING_DIR)/usr/include/fos-dvdread $$($(HOST_DIR)/bin/pkg-config --cflags $(FOS_PLAYER_MODULES))" \
		LIBS="$(TARGET_LDFLAGS) $$($(HOST_DIR)/bin/pkg-config --libs $(FOS_PLAYER_MODULES)) $(STAGING_DIR)/usr/lib/fos-dvdread/libdvdread.a -lm"
endef

define FOS_PLAYER_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/app $(TARGET_DIR)/var/lib/fos/apps/player/app
	$(INSTALL) -D -m 0644 $(@D)/app.json $(TARGET_DIR)/var/lib/fos/apps/player/app.json
endef

$(eval $(generic-package))
