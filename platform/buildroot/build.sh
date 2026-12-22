#!/bin/sh
set -eu
if [ "$(uname -s)" != Linux ] || [ "$(uname -m)" != x86_64 ]; then
    echo "Buildroot FOS image expects an x86_64 Linux build host (Bootlin AArch64 toolchain)." >&2
    exit 1
fi
if [ "$#" -lt 2 ] || [ "$#" -gt 3 ]; then
    echo "Usage: $0 /path/to/buildroot-2026.02.3 /path/to/output [fos_rpi4_defconfig|fos_rpi4_media_defconfig]" >&2
    exit 2
fi
defconfig=${3:-fos_rpi4_defconfig}
case "$defconfig" in
    fos_rpi4_defconfig|fos_rpi4_media_defconfig) ;;
    *) echo "Unknown FOS image configuration: $defconfig" >&2; exit 2 ;;
esac
external=$(cd "$(dirname "$0")" && pwd)
source=$(cd "$1" && pwd)
mkdir -p "$2"
output=$(cd "$2" && pwd)
make -C "$source" O="$output" BR2_EXTERNAL="$external" "$defconfig"
make -C "$source" O="$output" BR2_EXTERNAL="$external" all
test -s "$output/images/sdcard.img"
printf 'FOS TV image: %s\n' "$output/images/sdcard.img"
