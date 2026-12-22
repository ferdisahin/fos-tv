#!/bin/sh
set -eu

host=${1:-${FOS_PI_HOST:-}}
if [ -z "$host" ]; then
    echo 'Usage: connect-mac.sh user@raspberry-pi (or set FOS_PI_HOST)' >&2
    exit 2
fi
case "$host" in -*) echo 'Invalid SSH destination.' >&2; exit 2 ;; esac
port=${FOS_LOCAL_VNC_PORT:-5902}
tag=$(printf '%s' "$host:$port" | shasum -a 256 | cut -c 1-12)
socket="/tmp/fos-native-$(id -u)-$tag.sock"

if ! ssh -S "$socket" -O check "$host" >/dev/null 2>&1; then
    if [ -n "${FOS_KNOWN_HOSTS:-}" ]; then
        set -- -o "UserKnownHostsFile=$FOS_KNOWN_HOSTS"
    else
        set --
    fi
    ssh -fNT -M -S "$socket" -o ExitOnForwardFailure=yes \
        -o BatchMode=yes -o StrictHostKeyChecking=yes \
        "$@" -L "127.0.0.1:$port:127.0.0.1:5902" "$host"
fi
open "vnc://127.0.0.1:$port"
