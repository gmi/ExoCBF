#!/usr/bin/env bash
# Writes update.txt for a release: what the mod reads to find a new version. See mod/src/update.h.
#   UPDATE_KEY=key.pem ./sign-update.sh VERSION "short note" FOLDER     FOLDER holds update-windows.dll, update-linux.so, update-mac.dylib and ExoCBF-android.apk
# Set INSTALLER="linux mac" for systems where the new version also needs the installer: players there are sent to the download page.
set -euo pipefail; V="${1:?version}" N="${2?note}" D="${3:?folder}"; : "${UPDATE_KEY:?path of the Ed25519 key}"
[[ "$V" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "bad version"; exit 1; }; [[ "$N" != *$'\n'* && ${#N} -le 200 ]] || { echo "the note must be one line of at most 200 characters"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "${T:?}"' EXIT
{ echo "exocbf-update 1"; echo "version $V"; echo "notes $N"
  for s in windows:update-windows.dll linux:update-linux.so mac:update-mac.dylib android:ExoCBF-android.apk; do n=${s%%:*} f=${s#*:}; [ -f "$D/$f" ] || continue
    if [[ " ${INSTALLER:-} " == *" $n "* ]]; then echo "$n installer"; else echo "$n $f $(sha256sum < "$D/$f" | cut -c1-64) $(stat -c %s "$D/$f")"; fi; done; } > "$T/body"
openssl pkeyutl -sign -rawin -inkey "$UPDATE_KEY" -in "$T/body" -out "$T/sig"; { cat "$T/body"; echo "sig $(od -An -v -tx1 "$T/sig" | tr -d ' \n')"; } > "$D/update.txt"; echo "signed $D/update.txt"
