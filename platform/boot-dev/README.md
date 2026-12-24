# FOS TV development boot image

The development image uses Raspberry Pi 4 firmware and the installed Raspberry Pi Linux kernel with a FOS-specific BusyBox root filesystem. The native display starts independently of the network.

It is a temporary bridge to the source-built Buildroot system and is intended for testing the real boot sequence on hardware.

## Prepare the runtime on the Pi

Build the FOS shell with media support and the remote display server using the instructions in the [development document](../../docs/development.md#build-and-run-the-shell). On a Raspberry Pi OS Lite development system, install the matching Mesa, udev, Chrony and util-linux runtime packages. Collect the small init and SSH binaries separately.

```sh
mkdir -p /dev/shm/fos-boot-debs
cd /dev/shm/fos-boot-debs
apt-get download busybox-static dropbear-bin libtomcrypt1 libtommath1
mkdir -p busybox dropbear extra
dpkg-deb -x busybox-static_*.deb busybox
dpkg-deb -x dropbear-bin_*.deb dropbear
dpkg-deb -x libtomcrypt1_*.deb extra
dpkg-deb -x libtommath1_*.deb extra
```

Then, from the FOS repository, assemble the root filesystem. For a generic image, omit the optional Ed25519 public key and VNC password arguments. The developer account in newly assembled images is `fosdev`; password authentication is disabled. Administrator SSH access is separately opt-in using a public key on the boot partition. Host keys are generated on the device.

```sh
python3 platform/boot-dev/stage.py /dev/shm/fos-stage \
  --sample-video /path/to/optional-test-video.mp4
tar -czf fos-stage.tar.gz -C /dev/shm/fos-stage boot rootfs data
```

The sample video is optional; leave out that argument if you do not have a test fixture. The VNC password file must have private permissions (mode 0600).

If you supply authentication options, keep the staging archive and resulting image private. The default image contains no developer credentials.

## Assemble the disk image

Transfer the staging archive to the ARM64 Linux image-building host. The development Dockerfile includes the FAT and ext4 image tools.

```sh
docker build -t fos-image-tools platform/boot-dev
mkdir -p out
docker run --rm --network none \
  -v "$PWD/fos-stage.tar.gz:/input/stage.tar.gz:ro" \
  -v "$PWD/platform/boot-dev:/overlay:ro" \
  -v "$PWD/platform/boot-dev/build-image.sh:/build-image.sh:ro" \
  -v "$PWD/out:/output" \
  fos-image-tools /bin/bash /build-image.sh \
  /input/stage.tar.gz /output/fos-rpi4-dev.img
```

The build script tests the native shell and, if supplied, the video fixture within the assembled ARM64 root filesystem. It then produces the partitioned image and a SHA-256 checksum.

To make a generic image from the system partition of an updated device instead, use `stage-device.sh`; the commands are in its first lines. It never reads the data partition, which holds all settings, passwords and keys.

## Boot and connect

Write the image to a spare microSD card or USB drive. Connect an HDMI display and Ethernet for the first physical test. Raspberry Pi 4 USB boot requires compatible EEPROM boot configuration.

The default `fos.display=auto` waits for HDMI and starts the native KMS shell. `fos-splash` shows the logo until then, and `tools/make-logo.py` draws that logo. The session restarts the shell after failures with bounded backoff. The system partition is mounted read-only, while a separate data partition holds settings, media and caches. On the first start `fos-grow` extends the data partition to the end of the card, so the image can stay small. If the data partition cannot be mounted, a temporary filesystem allows the session to continue.

For first-time Wi-Fi or opt-in remote development, follow the instructions in `fos/README.txt` on the boot partition. Developer SSH and remote display remain disabled until provisioned. The VNC server binds to loopback and can be reached via SSH forwarding.

Add `fos.recovery=1` to `cmdline.txt` to open the local recovery menu. The experimental `fos.kms_video=1` path tries direct KMS video presentation; physical HDMI testing is required before enabling it by default.

The same runtime has booted on a physical Raspberry Pi 4 with HDMI and a USB keyboard. An existing development device can receive checksum-verified runtime updates over SSH, with recovery of interrupted updates. The data partition stores settings, the last synchronized clock and local media. Removable USB media is mounted read-only; `fos-usb-media` makes a drive writable while a disc is copied to it, and shows the files of data discs.

From version 0.9.8 on, updates from the settings are installed only with a valid Ed25519 signature. `tools/make-update.sh` packs the update and `tools/sign-update.sh` writes the signature, which goes into the release beside the package. The public keys, one in use and one spare, are in `shell/update.h`. The private keys stay outside the repository. A build of your own needs your own keys there.

With an explicitly provisioned administrator key, use the tools in the repository to connect a Mac, update runtime files, and provision Wi-Fi without storing a passphrase on the Mac command line.

Physical USB insertion/removal, HDMI audio, CEC key reception and Wi-Fi association still need end-to-end verification. Rebuild the generic image from the updated runtime before distributing it.

## Live TV and films

Network streams need the GStreamer soup and HLS plugins, glib-networking for TLS and the certificate authorities. Subtitles and posters need the subparse, JPEG and PNG plugins, and interlaced DVDs the deinterlace plugin. Install `gstreamer1.0-plugins-base`, `gstreamer1.0-plugins-good`, `gstreamer1.0-plugins-bad`, `glib-networking` and `ca-certificates` on the build system and `stage.py` includes them. `tools/collect-streaming.sh` collects the same files for an update of an existing device. They are placed in `/usr/lib/fos/streaming`, and `fos-session` adds that directory when it exists. An updater from before version 0.7 refuses these paths, so replace `usr/bin/fos-update` first.

Shared network folders are mounted by the kernel's `cifs` module, so no mount helper is needed.

## Bluetooth

`fos-bluetooth` runs a private D-Bus, BlueZ and BlueALSA while Bluetooth is switched on in the settings. Install `bluez`, `bluez-alsa-utils`, `libasound2-plugin-bluez`, `dbus-daemon` and `bluez-firmware` on the build system and `stage.py` includes them. `tools/collect-bluetooth.sh` collects the same files for an update of an existing device. The binaries and the adapter firmware come from Debian and are not part of this repository.

Pairings are kept on the data partition. Wi-Fi and the cable stay connected at the same time, and the cable is preferred.
