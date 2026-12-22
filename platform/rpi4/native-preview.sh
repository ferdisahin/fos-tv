#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
port=${1:-5902}
password_file=${FOS_VNC_PASSWORD_FILE:-"$HOME/.config/fos-tv/vnc.pass"}
export FOS_RUNTIME_DIR=${FOS_RUNTIME_DIR:-"/dev/shm/fos-native-$(id -u)-$port"}
test -x ./fos-shell
test -x ./fos-remote-server
test -s "$password_file"

shell_pid=
./fos-remote-server "$port" "$password_file" &
server_pid=$!
cleanup() {
    [ -z "$shell_pid" ] || kill "$shell_pid" 2>/dev/null || true
    kill "$server_pid" 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 0' INT TERM
while kill -0 "$server_pid" 2>/dev/null; do
    if [ -z "$shell_pid" ] || ! kill -0 "$shell_pid" 2>/dev/null; then
        [ -z "$shell_pid" ] || wait "$shell_pid" 2>/dev/null || true
        ./fos-shell --remote &
        shell_pid=$!
    fi
    sleep 1
done
wait "$server_pid"
