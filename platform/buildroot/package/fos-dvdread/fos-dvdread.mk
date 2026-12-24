# libdvdread for the Player app, in a folder of its own so that nothing else is linked with it.
FOS_DVDREAD_VERSION = 7.0.1
FOS_DVDREAD_SOURCE = libdvdread-$(FOS_DVDREAD_VERSION).tar.xz
FOS_DVDREAD_SITE = https://download.videolan.org/pub/videolan/libdvdread/$(FOS_DVDREAD_VERSION)
FOS_DVDREAD_LICENSE = GPL-2.0+
FOS_DVDREAD_LICENSE_FILES = COPYING
FOS_DVDREAD_INSTALL_STAGING = YES
FOS_DVDREAD_INSTALL_TARGET = NO
FOS_DVDREAD_DEPENDENCIES = host-pkgconf
FOS_DVDREAD_CONF_OPTS = -Dlibdvdcss=disabled --default-library=static \
	--libdir=/usr/lib/fos-dvdread --includedir=/usr/include/fos-dvdread

$(eval $(meson-package))
