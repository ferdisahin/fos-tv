# Developing FOS TV

- [How it fits together](#how-it-fits-together)
- [Build and run the shell](#build-and-run-the-shell)
- [Headless development](#headless-development)
- [Build an image](#build-an-image)
- [Texts, wallpaper and fonts](#texts-wallpaper-and-fonts)
- [Speed](#speed)
- [Publish a release](#publish-a-release)

To write an app, see [apps.md](apps.md).

## How it fits together

```text
Linux
  |
  +-- BusyBox init
      |
      +-- FOS shell (C / SDL2)
      |   +-- DRM/KMS display
      |   +-- GStreamer media playback
      |   +-- Shared framebuffer (headless mode)
      |
      +-- FOS remote server
      |   +-- VNC on loopback, accessed through SSH
      |
      +-- Network and SSH services (development image)
      +-- Wi-Fi (wpa_supplicant) and Bluetooth (BlueZ, BlueALSA)
```

The repository contains two image-building approaches.

- **Development boot image:** Uses the Raspberry Pi's Linux kernel and firmware with a custom BusyBox root filesystem, FOS, media libraries, and key-only SSH. The 0.4 device has passed physical boot, HDMI, keyboard, SSH, VNC, H.264 and HEVC decoder tests. The device received several runtime fixes remotely; rebuild the generic image before distribution.
- **Buildroot:** The source-built system going forward. A 385 MiB baseline image has been generated and its boot and root filesystems checked. The media-enabled configuration is also included.

## Build and run the shell

On Raspberry Pi OS Lite or Debian on ARM64:

```sh
sudo apt-get update
sudo apt-get install build-essential pkg-config \
  libsdl2-dev libsdl2-ttf-dev fonts-dejavu-core \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
  gstreamer1.0-plugins-bad gstreamer1.0-libav gstreamer1.0-alsa \
  glib-networking ca-certificates zlib1g-dev libvncserver-dev libdbus-1-dev libasound2-dev

make
make test
make fos-remote-server
```

Use `make -B WITH_MEDIA=0` to build the shell without GStreamer.

With a supported Linux display available, run `./fos-shell`. The development build also supports a headless display, so an HDMI cable is optional.

## Headless development

- A native remote display that sends frames directly from FOS over VNC through an SSH tunnel. With a TV connected it shows a copy of the TV.
- Physical HDMI output, USB keyboard navigation and safe power controls.

The headless display uses a shared framebuffer. The renderer and the remote display server are separate processes, which means I can restart the shell after changing the code without closing the Mac's live connection.

Create a private VNC password file using a compatible password utility. For example, install the optional `x11vnc` package and run `x11vnc -storepasswd` to create one interactively. The native FOS display does not require an X11 server or the x11vnc process at runtime.

On the Pi:

```sh
FOS_VNC_PASSWORD_FILE="$HOME/.vnc/passwd" \
  ./platform/rpi4/native-preview.sh
```

On a Mac with key-based SSH access to the Pi:

```sh
./tools/connect-mac.sh your-user@your-pi-address
```

The script opens macOS Screen Sharing through an SSH tunnel. The native VNC server listens on the Pi's loopback interface, and accepts keyboard input over the tunnel. An explicitly provisioned administrator key allows the device to receive runtime updates using `tools/update-pi.sh`. Wi-Fi is set up on the screen, or over the same authenticated connection using `tools/configure-wifi.py`.

## Build an image

The experimental boot image procedure is documented in [platform/boot-dev](../platform/boot-dev/README.md). It requires your own developer public key and a private VNC password file. Generic releases will not contain these credentials.

For the source-built image, use the [Buildroot](https://buildroot.org/) 2026.02.3 source tree on an x86-64 Linux build host.

```sh
./platform/buildroot/build.sh /path/to/buildroot-2026.02.3 /path/to/output
```

The resulting image is `/path/to/output/images/sdcard.img`. A separate media-enabled defconfig is available as the third argument to the build script. It includes the Player app, whose source is expected in `fos-app-player` beside this folder. The package `fos-dvdread` builds libdvdread without libdvdcss, because the libdvdread of Buildroot always brings it along.

## Texts, wallpaper and fonts

The texts are in `shell/languages.h`, with the Turkish text as the key. `tools/check-languages.py` finds texts without a translation, and the self-test checks that every translation takes the same values.

The wallpaper and the fonts are embedded in the shell, so an update or rollback always includes them. The wallpaper is rendered by `tools/make-wallpaper.py` from procedural noise, and `tools/make-assets.py` packs it with a subset of [Inter](https://rsms.me/inter/) (SIL Open Font License, see `shell/assets/Inter-LICENSE.txt`). Chinese characters come from [Noto Sans SC](https://github.com/notofonts/noto-cjk) Medium (SIL Open Font License, see `shell/assets/Noto-LICENSE.txt`), embedded unchanged.

## Speed

The shell draws when something changes. It uses cached text and shape textures and disables transitions automatically on lower-memory devices. The headless display also animates, at around 60 frames per second on a Raspberry Pi 4. The automatic profile reacts when frame times get too high.

In a headless Raspberry Pi 4 development session, the shell logged an 18 ms first frame and settled at around 18 MiB of RSS (version 0.4; version 0.5 uses around 27 MiB with an empty library). The separate remote display server used around 13 MiB. These are measurements of the application processes. After the boot fixes, a headless FOS session reached its first usable frame around 2.6 seconds after Linux started on the Pi. The complete power-on time and full-resolution HDMI playback still need measurement.

## Publish a release

For a release `v<version>`, attach the package that `tools/make-update.sh` makes from a staging directory. It must contain every runtime file that changed since 0.9.4. From 0.9.6 on these are `usr/bin/fos-shell`, `usr/bin/fos-storage`, `usr/lib/fos/streaming/fos-grow`, `usr/lib/fos/streaming/fos-splash`, `usr/bin/fos-session`, `usr/bin/fos-network`, `usr/lib/fos/bluetooth/bluetoothd.conf`, `etc/init.d/rcS`, `usr/bin/fos-remote-server` and `usr/lib/fos/streaming/gstreamer/libgsticydemux.so`, and from 0.9.17 on also `usr/lib/fos/streaming/channels.m3u`, `usr/bin/fos-usb-media` and `usr/lib/fos/streaming/gstreamer/libgstdeinterlace.so`. Sign it with `tools/sign-update.sh` and attach the `.sig` file too. Keep the private key out of the repository.
