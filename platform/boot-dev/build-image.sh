#!/bin/bash
set -euo pipefail
if [[ $# -ne 2 ]]; then
    echo "Usage: $0 staging.tar.gz output.img" >&2
    exit 2
fi
archive=$1
output=$2
[[ ! -e "$output" ]] || { echo "Output already exists: $output" >&2; exit 2; }
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
tar -xzf "$archive" -C "$temp"
root="$temp/rootfs"
boot="$temp/boot"
data="$temp/data"
test -x "$root/bin/busybox"
test -x "$root/usr/bin/fos-shell"
test -x "$root/usr/bin/fos-remote-server"
test -x "$root/usr/lib/fos/streaming/fos-grow" -o -x /runtime/fos-grow
test -s "$boot/kernel8.img"
test -d "$data/developer/.ssh"
if [[ -d /overlay/rootfs ]]; then cp -a /overlay/rootfs/. "$root/"; fi
if [[ -d /overlay/boot ]]; then cp -a /overlay/boot/. "$boot/"; fi
if [[ -x /runtime/fos-grow ]]; then install -m 0755 /runtime/fos-grow "$root/usr/lib/fos/streaming/fos-grow"; fi
if [[ -x /runtime/fos-splash ]]; then install -m 0755 /runtime/fos-splash "$root/usr/lib/fos/streaming/fos-splash"; fi
if [[ -x /runtime/fos-shell ]]; then install -m 0755 /runtime/fos-shell "$root/usr/bin/fos-shell"; fi
if [[ -x /runtime/fos-remote-server ]]; then install -m 0755 /runtime/fos-remote-server "$root/usr/bin/fos-remote-server"; fi
chown -hR 0:0 "$root" "$data"
find "$root" "$data" -type d -exec chmod go-w {} +
find "$root" "$data" -type f -exec chmod go-w {} +
chmod 1777 "$root/tmp"
chown -hR 1000:1000 "$data/developer" "$data/media"
chmod 700 "$data/developer" "$data/developer/.ssh" "$data/dev" "$data/dev/dropbear" "$data/settings"
chmod 600 "$root/etc/shadow"
if [[ -f "$data/developer/.ssh/authorized_keys" ]]; then chmod 600 "$data/developer/.ssh/authorized_keys"; fi
if [[ -f "$data/dev/vnc.pass" ]]; then chmod 600 "$data/dev/vnc.pass"; fi

# Test the packaged ARM64 runtime. Fixtures are kept outside the final image.
if [[ -f /fixtures/video.mp4 ]]; then cp /fixtures/video.mp4 "$root/tmp/fos-test-video.mp4"; fi
if [[ -f /fixtures/audio.wav ]]; then
    cp /fixtures/audio.wav "$root/tmp/fos-test-audio.wav"
    # ALSA null PCM needs a real null device before devtmpfs is mounted.
    mknod -m 666 "$root/dev/null" c 1 3
fi
chroot "$root" /bin/sh -ec '
    export PATH=/bin:/sbin:/usr/bin:/usr/sbin HOME=/tmp/home
    mkdir -p /tmp/home
    export LD_LIBRARY_PATH=/usr/lib/aarch64-linux-gnu:/usr/lib
    export GST_PLUGIN_SYSTEM_PATH_1_0=/usr/lib/aarch64-linux-gnu/gstreamer-1.0
    export GST_PLUGIN_SCANNER=/usr/lib/aarch64-linux-gnu/gstreamer1.0/gstreamer-1.0/gst-plugin-scanner
    export GST_REGISTRY=/tmp/fos-image-test-registry.bin
    FOS_VIDEO_DECODER=software /usr/bin/fos-shell --self-test
    if [ -f /tmp/fos-test-video.mp4 ]; then
        FOS_VIDEO_DECODER=software /usr/bin/fos-shell --media-test /tmp/fos-test-video.mp4
    else
        echo "Playback validation skipped (no test video supplied)."
    fi
    if [ -f /tmp/fos-test-audio.wav ]; then
        FOS_ALSA_DEVICE=null /usr/bin/fos-shell --audio-test /tmp/fos-test-audio.wav
    fi
    /usr/sbin/dropbear -h 2>&1 | head -1
'
rm -rf "$root/tmp/home"
rm -f "$root/dev/null" "$root/tmp/fos-image-test-registry.bin" "$root/tmp/fos-test-video.mp4" "$root/tmp/fos-test-audio.wav"

boot_image="$temp/boot.img"
root_image="$temp/root.img"
data_image="$temp/data.img"
truncate -s 64M "$boot_image"
mkfs.vfat -F 32 -n FOSBOOT "$boot_image" >/dev/null
mcopy -s -i "$boot_image" "$boot"/* ::/
mdir -i "$boot_image" ::/

root_bytes=$(du -sb "$root" | cut -f1)
megabytes=$(((root_bytes + 1048575) / 1048576 + 96))
megabytes=$(((megabytes + 63) / 64 * 64))
if [[ "$megabytes" -lt 256 ]]; then megabytes=256; fi
truncate -s "${megabytes}M" "$root_image"
mke2fs -q -t ext4 -F -m 0 -L FOSROOT -d "$root" "$root_image"
e2fsck -fn "$root_image"
truncate -s 256M "$data_image"
# fos-grow makes this as large as the card on the first start, so choose what fits a large partition.
mke2fs -q -t ext4 -F -m 0 -b 4096 -i 16384 -J size=16 -L FOSDATA -d "$data" "$data_image"
e2fsck -fn "$data_image"

python3 - "$boot_image" "$root_image" "$data_image" "$output" <<'PY'
import os
import shutil
import struct
import sys

boot, root, data, output = sys.argv[1:]
sector = 512
alignment = 2048
positions = []
start = alignment
for path in (boot, root, data):
    count = os.path.getsize(path) // sector
    positions.append((path, start, count))
    start = ((start + count + alignment - 1) // alignment) * alignment
mbr = bytearray(512)
mbr[440:444] = struct.pack("<I", 0x464F5303)
for index, (_, start, count) in enumerate(positions):
    mbr[446 + index * 16:462 + index * 16] = struct.pack(
        "<B3sB3sII", 0x80 if index == 0 else 0,
        b"\xfe\xff\xff", 0x0C if index == 0 else 0x83,
        b"\xfe\xff\xff", start, count)
mbr[510:512] = b"\x55\xaa"
with open(output, "xb") as file:
    file.write(mbr)
    for path, start, count in positions:
        file.seek(start * sector)
        with open(path, "rb") as source:
            shutil.copyfileobj(source, file, length=1024 * 1024)
    _, start, count = positions[-1]
    file.truncate((start + count) * sector)
print(f"FOS image: {os.path.getsize(output) / 1048576:.0f} MiB; root PARTUUID 464f5303-02; data PARTUUID 464f5303-03")
PY
chmod 600 "$output"
sha256sum "$output" > "$output.sha256"
