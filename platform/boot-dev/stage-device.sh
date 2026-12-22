#!/bin/bash
# Make a generic staging archive from the system partition of a running device. The data partition, with all
# settings, networks, passwords and keys, is never read. Runs in the image tools container:
#   stage-device.sh VERSION < system.tar.gz > stage.tar.gz
# system.tar.gz comes from the device: tar -C / -cf - bin etc home lib root sbin usr boot/kernel8.img boot/start4.elf
#   boot/fixup4.dat boot/bcm2711-rpi-4-b.dtb boot/LICENCE.broadcom boot/overlays | gzip -1
set -euo pipefail
version=$1
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/rootfs" "$stage/boot"
tar -xzf - -C "$stage/rootfs"
root="$stage/rootfs"
mv "$root"/boot/* "$stage/boot/"
mkdir -p "$root"/{proc,sys,dev,run,tmp,boot,var/log,var/lib/fos,var/lib/bluetooth,var/lib/bluealsa}
ln -sfn ../run "$root/var/run"
mkdir -p "$stage"/data/{settings,media,cache,developer/.ssh,dev/dropbear,diagnostics}
find "$stage" \( -name '._*' -o -name .DS_Store \) -delete
# Both accounts are locked. SSH accepts keys only, and stays off until a key is supplied.
printf 'root:!:19000:0:99999:7:::\nfosdev:!:19000:0:99999:7:::\n' > "$root/etc/shadow"
printf 'NAME="FOS TV"\nID=fos\nVERSION="%s"\nVERSION_ID="%s"\n' "$version" "$version" > "$root/etc/os-release"
tar -czf - -C "$stage" boot rootfs data
