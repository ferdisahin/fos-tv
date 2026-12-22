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
test -x "$root/bin/busybox"
test -x "$root/usr/bin/fos-shell"
test -x "$root/usr/bin/fos-remote-server"
test -s "$boot/kernel8.img"
# Apply current boot-time configuration after the runtime staging step.
if [[ -d /overlay/rootfs ]]; then cp -a /overlay/rootfs/. "$root/"; fi
if [[ -d /overlay/boot ]]; then cp -a /overlay/boot/. "$boot/"; fi
if [[ -x /runtime/fos-shell ]]; then install -m 0755 /runtime/fos-shell "$root/usr/bin/fos-shell"; fi
if [[ -x /runtime/fos-remote-server ]]; then install -m 0755 /runtime/fos-remote-server "$root/usr/bin/fos-remote-server"; fi
chown -hR 0:0 "$root"
find "$root" -type d -exec chmod go-w {} +
find "$root" -type f -exec chmod go-w {} +
chmod 1777 "$root/tmp"
chown -hR 1000:1000 "$root/home/fosdev" "$root/var/lib/fos/media"
chmod 700 "$root/home/fosdev" "$root/home/fosdev/.ssh"
chmod 600 "$root/home/fosdev/.ssh/authorized_keys" "$root/etc/shadow" "$root/var/lib/fos/vnc.pass"

# Verify the real target runtime from the assembled rootfs, without host library lookup.
chroot "$root" /bin/sh -ec '
    export PATH=/bin:/sbin:/usr/bin:/usr/sbin HOME=/root
    export LD_LIBRARY_PATH=/usr/lib/aarch64-linux-gnu:/usr/lib
    export GST_PLUGIN_SYSTEM_PATH_1_0=/usr/lib/aarch64-linux-gnu/gstreamer-1.0
    export GST_PLUGIN_SCANNER=/usr/lib/aarch64-linux-gnu/gstreamer1.0/gstreamer-1.0/gst-plugin-scanner
    export GST_REGISTRY=/tmp/fos-image-test-registry.bin
    /usr/bin/fos-shell --self-test
    if [ -f /var/lib/fos/media/FOS-native-test.mp4 ]; then
        /usr/bin/fos-shell --media-test /var/lib/fos/media/FOS-native-test.mp4
    else
        echo "Playback validation skipped (no test video supplied)."
    fi
    /usr/sbin/dropbear -h 2>&1 | head -1
'
rm -f "$root/tmp/fos-image-test-registry.bin"

boot_image="$temp/boot.img"
root_image="$temp/root.img"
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

python3 - "$boot_image" "$root_image" "$output" <<'PY'
import os
import shutil
import struct
import sys

boot, root, output = sys.argv[1:]
sector = 512
boot_start = 2048
boot_sectors = os.path.getsize(boot) // sector
root_start = boot_start + boot_sectors
root_sectors = os.path.getsize(root) // sector
mbr = bytearray(512)
mbr[440:444] = struct.pack("<I", 0x464F5302)
def partition(active, kind, start, count):
    return struct.pack("<B3sB3sII", active, b"\xfe\xff\xff", kind, b"\xfe\xff\xff", start, count)
mbr[446:462] = partition(0x80, 0x0C, boot_start, boot_sectors)
mbr[462:478] = partition(0, 0x83, root_start, root_sectors)
mbr[510:512] = b"\x55\xaa"
with open(output, "xb") as file:
    file.write(mbr)
    for path, start in ((boot, boot_start), (root, root_start)):
        file.seek(start * sector)
        with open(path, "rb") as source:
            shutil.copyfileobj(source, file, length=1024 * 1024)
    file.truncate((root_start + root_sectors) * sector)
print(f"FOS image: {os.path.getsize(output) / 1048576:.0f} MiB; MBR signature 464f5302; root PARTUUID 464f5302-02")
PY
chmod 600 "$output"
sha256sum "$output" > "$output.sha256"
