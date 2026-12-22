#!/bin/sh
# Collect the BlueZ runtime from an ARM64 Debian system into a staging root.
# Needs: bluez bluez-alsa-utils libasound2-plugin-bluez dbus-daemon bluez-firmware
# An optional list of library names that the device already has keeps the copy small.
set -eu
[ "$#" -ge 1 ] || { echo 'Usage: collect-bluetooth.sh staging-directory [present-libraries.txt]' >&2; exit 2; }
target=$1/usr/lib/fos/bluetooth
present=${2:-/dev/null}
libraries=/usr/lib/aarch64-linux-gnu
mkdir -p "$target" "$1/usr/lib/firmware/brcm"
player=$(command -v bluealsad || command -v bluealsa)
cp -L /usr/libexec/bluetooth/bluetoothd "$target/bluetoothd"
cp -L "$(command -v dbus-daemon)" "$target/dbus-daemon"
cp -L "$player" "$target/bluealsad"
cp -L "$libraries/alsa-lib/libasound_module_pcm_bluealsa.so" "$target/"
cp -L /usr/lib/firmware/brcm/BCM4345C0.hcd "$1/usr/lib/firmware/brcm/"
for binary in bluetoothd dbus-daemon bluealsad libasound_module_pcm_bluealsa.so; do ldd "$target/$binary"; done |
    awk '$2 == "=>" {print $1, $3}' | sort -u |
    while read -r name path; do
        grep -Fxq "$name" "$present" || cp -L "$path" "$target/$name"
    done
chmod 755 "$target"/*
