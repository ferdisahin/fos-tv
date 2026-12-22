#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
export SDL_VIDEODRIVER=kmsdrm
export FOS_SETTINGS_DIR="$HOME/.config/fos-tv"
export FOS_MEDIA_DIR="$HOME/fos-media"
mkdir -p "$FOS_SETTINGS_DIR" "$FOS_MEDIA_DIR"
while :; do
    for status in /sys/class/drm/card*-HDMI-A-*/status; do
        [ -r "$status" ] || continue
        [ "$(cat "$status")" = connected ] || continue
        connector=$(basename "$(dirname "$status")")
        card=${connector%%-*}
        export SDL_KMSDRM_DEVICE_INDEX=${card#card}
        exec ./fos-shell
    done
    sleep 1
done
