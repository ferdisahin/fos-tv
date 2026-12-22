#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
repo=$(pwd -P)
user=${FOS_DEV_USER:-${SUDO_USER:-}}
if [ -z "$user" ] || [ "$user" = root ]; then
    echo 'Run with sudo from the development user, or set FOS_DEV_USER.' >&2
    exit 2
fi
case "$user" in
    *[!a-zA-Z0-9_-]*) echo 'Invalid development user.' >&2; exit 2 ;;
esac
case "$repo" in
    *'|'*|*'&'*|*'%'*|*'"'*|*'\'*) echo 'The repository path contains unsupported service characters.' >&2; exit 2 ;;
esac
id "$user" >/dev/null
test -x fos-shell
test -x platform/rpi4/start-direct.sh
unit=$(mktemp)
trap 'rm -f "$unit"' EXIT
sed -e "s|@FOS_USER@|$user|g" -e "s|@FOS_ROOT@|$repo|g" platform/rpi4/fos-shell.service > "$unit"
install -m 0644 "$unit" /etc/systemd/system/fos-shell.service
systemctl daemon-reload
systemctl enable fos-shell.service
loginctl enable-linger "$user"
