# FOS TV development boot image

The development image uses Raspberry Pi 4 firmware and the installed Raspberry Pi Linux kernel with a FOS-specific BusyBox root filesystem. The native display starts independently of the network.

It is a temporary bridge to the source-built Buildroot system and is intended for testing the real boot sequence on hardware.

## Prepare the runtime on the Pi

Build the FOS shell with media support and the remote display server using the instructions in the [main README](../../README.md). On a Raspberry Pi OS Lite development system, collect the small init and SSH binaries separately.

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

Then, from the FOS repository, assemble the root filesystem. Supply your own Ed25519 public key and VNC password file. The developer account in newly assembled images is `fosdev`; password authentication and root SSH login are disabled. Host keys are generated on the device.

```sh
python3 platform/boot-dev/stage.py /dev/shm/fos-stage \
  --public-key /path/to/developer.pub \
  --vnc-password-file /path/to/vnc.pass \
  --sample-video /path/to/optional-test-video.mp4
tar -czf fos-stage.tar.gz -C /dev/shm/fos-stage boot rootfs
```

The sample video is optional; leave out that argument if you do not have a test fixture. The VNC password file must have private permissions (mode 0600).

The staging archive and resulting device image contain local authentication configuration. Keep them private and outside the Git repository.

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

## Boot and connect

Write the image to a spare microSD card or USB drive. On the first physical test, connect the Pi by Ethernet and leave the HDMI cable disconnected if desired.

The default boot argument is `fos.display=remote`. FOS renders to a shared framebuffer and its remote server listens on port 5902 on IPv4 loopback. Ethernet DHCP and key-only Dropbear SSH start separately. Once DHCP assigns an IP address, connect as `fosdev` and use the Mac connection utility described in the main README.

Change the boot argument to `fos.display=hdmi` to try the direct KMS display path. The kernel and HDMI path still need physical Raspberry Pi verification. Wi-Fi provisioning, persistent data partitions, and update/recovery layouts are future work.
