#!/bin/sh
# Sign an update package. The result goes to the GitHub release beside the package.
# Devices from 0.9.8 on install nothing without it. The private key never belongs into a repository.
set -eu
if [ "$#" -ne 3 ]; then
    echo 'Usage: sign-update.sh version fos-tv-<version>-update.tar private-key.pem' >&2
    exit 2
fi
version=$1
package=$2
key=$3
[ "$(basename "$package")" = "fos-tv-$version-update.tar" ] || { echo 'The package belongs to another version.' >&2; exit 2; }
openssl=${OPENSSL:-openssl}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
printf 'fos-tv update %s %s\n' "$version" "$(shasum -a 256 "$package" | cut -d ' ' -f 1)" > "$work/message"
"$openssl" pkeyutl -sign -rawin -inkey "$key" -in "$work/message" -out "$work/signature"
"$openssl" pkeyutl -verify -rawin -inkey "$key" -in "$work/message" -sigfile "$work/signature" >/dev/null
output="${package%.tar}.sig"
od -An -v -tx1 "$work/signature" | tr -d ' \n' > "$output"
echo >> "$output"
[ "$(wc -c < "$output" | tr -d ' ')" -eq 129 ] || { rm -f "$output"; echo 'Unexpected signature.' >&2; exit 1; }
chmod 644 "$output"
echo "$output"
