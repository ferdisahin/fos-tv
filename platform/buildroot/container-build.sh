#!/bin/sh
set -eu

id fosbuild >/dev/null 2>&1 || useradd -m -u 1000 fosbuild
mkdir -p /build/src /build/output /build/downloads
chown fosbuild:fosbuild /build /build/src /build/output /build/downloads

# The build consumes several GB. Stop before exhausting the host's storage.
runuser -u fosbuild -- sh -ec '
    if [ ! -d /build/src/buildroot-2026.02.3 ]; then
        tar -xJf /input/buildroot.tar.xz -C /build/src
    fi
    export BR2_DL_DIR=/build/downloads
    /src/platform/buildroot/build.sh /build/src/buildroot-2026.02.3 /build/output "${FOS_DEFCONFIG:-fos_rpi4_defconfig}"
' &
build_pid=$!
trap 'kill "$build_pid" 2>/dev/null || true' INT TERM
while kill -0 "$build_pid" 2>/dev/null; do
    free_kib=$(df -Pk /build | awk 'NR == 2 { print $4 }')
    if [ "$free_kib" -lt 4194304 ]; then
        echo "Stopping FOS image build: less than 4 GiB remains on the build filesystem." >&2
        kill "$build_pid" 2>/dev/null || true
        wait "$build_pid" || true
        exit 75
    fi
    sleep 10
done
wait "$build_pid"
