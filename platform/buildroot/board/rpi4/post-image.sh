#!/bin/bash
set -euo pipefail
board_dir="$(dirname "$0")"
rootpath="$(mktemp -d)"
tmpdir="$(mktemp -d)"
trap 'rmdir "$rootpath" 2>/dev/null || true; rm -rf "$tmpdir"' EXIT
files=()
for file in "$BINARIES_DIR"/*.dtb "$BINARIES_DIR"/rpi-firmware/*; do
    files+=("${file#"$BINARIES_DIR"/}")
done
files+=("Image")
boot_files=$(printf '\\t\\t\\t"%s",\\n' "${files[@]}")
sed "s|#BOOT_FILES#|${boot_files}|" "$board_dir/genimage.cfg.in" > "$BINARIES_DIR/genimage.cfg"
genimage --rootpath "$rootpath" --tmppath "$tmpdir" \
    --inputpath "$BINARIES_DIR" --outputpath "$BINARIES_DIR" \
    --config "$BINARIES_DIR/genimage.cfg"
