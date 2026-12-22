#!/bin/sh
# Send selected runtime files to a provisioned FOS development device.
set -eu
if [ "$#" -lt 3 ]; then
    echo 'Usage: update-pi.sh root@pi staging-directory usr/bin/fos-shell [other-path ...]' >&2
    exit 2
fi
host=$1
source=$2
shift 2
case "$host" in root@*) ;; *) echo 'Use the authorized root SSH account.' >&2; exit 2 ;; esac
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
for path do
    case "$path" in /*|*..*|*[!a-zA-Z0-9_./-]*) exit 2 ;; esac
    [ -f "$source/$path" ] || exit 2
    mkdir -p "$work/$(dirname "$path")"
    cp "$source/$path" "$work/$path"
    (cd "$work" && shasum -a 256 "$path") >> "$work/manifest.sha256"
done
COPYFILE_DISABLE=1 tar --format=ustar -cf "$work/package.tar" -C "$work" manifest.sha256 "$@"
if [ -n "${FOS_KNOWN_HOSTS:-}" ]; then
    set -- -o "UserKnownHostsFile=$FOS_KNOWN_HOSTS"
else
    set --
fi
ssh -o BatchMode=yes -o StrictHostKeyChecking=yes "$@" "$host" /usr/bin/fos-update apply < "$work/package.tar"
