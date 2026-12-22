# FOS TV

> **Archived version 0.4.** This branch was assembled afterwards from the preserved 0.4 sources. The text and screenshots below were written for 0.3. The current version is on the [main branch](https://github.com/ferdisahin/fos-tv).

I started FOS because I wanted a TV system that could run on inexpensive hardware and still feel responsive. I wanted to spend as little time as possible waiting for the device to turn on, move through menus, or start playing a video.

FOS TV is an experimental Linux TV operating system, starting with the Raspberry Pi 4. The shell is written in C with SDL2, and GStreamer handles media playback.

![FOS TV home screen running on a Raspberry Pi 4](docs/screenshots/home.png)

## Where things stand

The project is at version **0.3**, an early development milestone. There is a small BusyBox-based boot image, a native launcher, and a working local media player. The interface is currently in Turkish.

Here is what I have running on the Pi so far.

- A full-screen launcher with keyboard and remote-style navigation.
- Automatic, light, and standard performance modes with persistent settings.
- Real system, memory, temperature, network, and storage information.
- A local file browser and video playback with pause and seek controls.
- A native remote display that sends frames directly from FOS over VNC through an SSH tunnel.

The headless display uses a shared framebuffer. The renderer and the remote display server are separate processes, which means I can restart the shell after changing the code without closing the Mac's live connection.

<table>
  <tr>
    <td><img src="docs/screenshots/performance.png" alt="Performance settings on FOS TV"><br><sub>Performance settings</sub></td>
    <td><img src="docs/screenshots/system.png" alt="Hardware and Linux kernel information on a Raspberry Pi 4"><br><sub>System information</sub></td>
  </tr>
</table>

![A local H.264 test video playing in FOS TV](docs/screenshots/playback.png)

All four screenshots were captured from the native FOS application running on the Raspberry Pi.

## Fast on modest hardware

The shell draws when something changes. It uses cached text textures and disables transitions automatically on lower-memory devices or software renderers. The automatic profile also reacts when frame times get too high.

In a headless Raspberry Pi 4 development session, the shell logged an 18 ms first frame and settled at around 18 MiB of RSS. The separate remote display server used around 13 MiB. These are measurements of the application processes. Cold-boot time, total system memory, and physical HDMI performance still need to be measured on hardware.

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
```

The repository contains two image-building approaches.

- **Development boot image:** Uses the Raspberry Pi's Linux kernel and firmware with a custom BusyBox root filesystem, FOS, media libraries, and key-only SSH. The current 641 MiB image has passed ARM64 root filesystem, SSH, VNC, and H.264 playback tests. It still needs its first physical boot test.
- **Buildroot:** The source-built system going forward. A 385 MiB baseline image has been generated and its boot and root filesystems checked. The media-enabled configuration is also included.

## Build and run the shell

On Raspberry Pi OS Lite or Debian on ARM64:

```sh
sudo apt-get update
sudo apt-get install build-essential pkg-config \
  libsdl2-dev libsdl2-ttf-dev fonts-dejavu-core \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
  gstreamer1.0-libav gstreamer1.0-alsa libvncserver-dev

make
make test
make fos-remote-server
```

Use `make -B WITH_MEDIA=0` to build the shell without GStreamer.

With a supported Linux display available, run `./fos-shell`. The development build also supports a headless display, so an HDMI cable is optional.

### Headless development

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

The script opens macOS Screen Sharing through an SSH tunnel. The native VNC server listens on the Pi's loopback interface, and accepts keyboard input over the tunnel.

| Input | Action |
| --- | --- |
| Arrow keys | Navigate |
| Enter | Select or play/pause |
| Escape | Back |
| Left/right during playback | Seek by 10 seconds |

Put local videos or music in `~/fos-media`, or set `FOS_MEDIA_DIR` to use a different directory.

## Build an image

The experimental boot image procedure is documented in [platform/boot-dev](platform/boot-dev/README.md). It requires your own developer public key and a private VNC password file. Generic releases will not contain these credentials.

For the source-built image, use the [Buildroot](https://buildroot.org/) 2026.02.3 source tree on an x86-64 Linux build host.

```sh
./platform/buildroot/build.sh /path/to/buildroot-2026.02.3 /path/to/output
```

The resulting image is `/path/to/output/images/sdcard.img`. A separate media-enabled defconfig is available as the third argument to the build script.

## Next on the list

- Boot the independent image on the Raspberry Pi 4 and measure time to the first usable frame.
- Validate HDMI, CEC input, hardware decoding, and audio output on a physical TV.
- Add Wi-Fi configuration, a proper media library, and playback resumption.
- Refine storage, recovery, update, and application isolation.

FOS is still in development. The focus right now is getting the fundamentals right on the Pi before expanding to more hardware.
