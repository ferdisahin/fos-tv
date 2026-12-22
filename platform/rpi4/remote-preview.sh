#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test -x ./fos-shell
test -s "$HOME/.config/fos-tv/vnc.pass"
mkdir -p "$HOME/.cache/fos-tv"
exec 9>"$HOME/.cache/fos-tv/preview.lock"
if ! flock -n 9; then
    echo "FOS preview is already running."
    exit 0
fi
exec xvfb-run -a -s '-screen 0 1280x720x24 -nolisten tcp' sh -c '
    shell_pid=
    x11vnc -display "$DISPLAY" -auth "$XAUTHORITY" -localhost -rfbauth "$HOME/.config/fos-tv/vnc.pass" -forever -shared -rfbport 5901 &
    vnc_pid=$!
    cleanup() {
        [ -z "$shell_pid" ] || kill "$shell_pid" 2>/dev/null || true
        kill "$vnc_pid" 2>/dev/null || true
    }
    trap cleanup EXIT
    trap "exit 0" INT TERM
    while kill -0 "$vnc_pid" 2>/dev/null; do
        SDL_VIDEODRIVER=x11 FOS_FORCE_SOFTWARE=1 ./fos-shell &
        shell_pid=$!
        wait "$shell_pid" || true
        shell_pid=
        sleep 1
    done
'
