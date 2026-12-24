#!/bin/sh
# Collect what network streams, subtitles and posters need from an ARM64 Debian system into a staging
# root: the HTTP source, the HLS reader, the subtitle reader, the
# JPEG and PNG readers, TLS and the certificate authorities.
# Needs: gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad glib-networking ca-certificates
# An optional list of library names that the device already has keeps the copy small.
set -eu
[ "$#" -ge 1 ] || { echo 'Usage: collect-streaming.sh staging-directory [present-libraries.txt]' >&2; exit 2; }
target=$1/usr/lib/fos/streaming
present=${2:-/dev/null}
libraries=/usr/lib/aarch64-linux-gnu
mkdir -p "$target/gstreamer" "$target/gio" "$1/etc/ssl/certs"
for name in soup hls subparse jpeg png deinterlace; do cp -L "$libraries/gstreamer-1.0/libgst$name.so" "$target/gstreamer/"; done
cp -L "$libraries/gio/modules/libgiognutls.so" "$target/gio/"
cp -L /etc/ssl/certs/ca-certificates.crt "$1/etc/ssl/certs/"
# libsoup is loaded by the plugin at run time, so ldd does not list it.
soup=$(readlink -f "$libraries/libsoup-3.0.so.0")
grep -Fxq libsoup-3.0.so.0 "$present" || cp -L "$soup" "$target/libsoup-3.0.so.0"
for binary in "$target"/gstreamer/*.so "$target"/gio/*.so "$soup"; do ldd "$binary"; done |
    awk '$2 == "=>" {print $1, $3}' | sort -u |
    while read -r name path; do
        grep -Fxq "$name" "$present" || cp -L "$path" "$target/$name"
    done
find "$target" -type f -exec chmod 644 {} +
chmod 644 "$1/etc/ssl/certs/ca-certificates.crt"
