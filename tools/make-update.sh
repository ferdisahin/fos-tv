#!/bin/sh
# Pack runtime files as the update that devices install from the settings.
# Attach the result to the GitHub release v<version>, with the signature that sign-update.sh makes.
# Devices from 0.9.4 on find it there, and from 0.9.8 on they want the signature.
set -eu
if [ "$#" -lt 4 ]; then
    echo 'Usage: make-update.sh version staging-directory output-directory usr/bin/fos-shell [other-path ...]' >&2
    exit 2
fi
version=$1
source=$2
output=$3
shift 3
case "$version" in ''|*[!0-9.]*) echo 'The version is made of numbers, as 0.9.4.' >&2; exit 2 ;; esac
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
for path do
    case "$path" in /*|*..*|*[!a-zA-Z0-9_./-]*) exit 2 ;; esac
    [ -f "$source/$path" ] || { echo "Missing: $path" >&2; exit 2; }
    mkdir -p "$work/$(dirname "$path")"
    cp "$source/$path" "$work/$path"
    (cd "$work" && shasum -a 256 "$path") >> "$work/manifest.sha256"
done
COPYFILE_DISABLE=1 tar --format=ustar --uid 0 --gid 0 -cf "$output/fos-tv-$version-update.tar" -C "$work" manifest.sha256 "$@"
echo "$output/fos-tv-$version-update.tar"
