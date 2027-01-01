#!/usr/bin/env bash
# Signs a made-up release with throwaway keys and checks that only the untouched file is accepted. Needs openssl and a C++20 compiler (CXX, CC).
set -euo pipefail; cd "$(dirname "$0")/.."; T=$(mktemp -d); trap 'rm -rf "${T:?}"' EXIT; pub() { openssl pkey -in "$1" -pubout -outform DER | tail -c 32 | od -An -v -tx1 | tr -d ' \n'; }
for k in a b; do openssl genpkey -algorithm ed25519 -out "$T/$k.pem"; done; mkdir "$T/d"; printf hello > "$T/d/update-windows.dll"; printf x > "$T/d/update-linux.so"; printf apk > "$T/d/ExoCBF-android.apk"
INSTALLER=linux UPDATE_KEY="$T/a.pem" ./sign-update.sh 9.8.7 'A note, with <b>signs</b>.' "$T/d" >/dev/null
${CC:-cc} -O1 -w -c mod/third_party/tweetnacl/tweetnacl.c -o "$T/n.o"; ${CXX:-c++} -std=c++20 -O1 -include cstring tests/test_update.cpp mod/src/update.cpp "$T/n.o" -o "$T/t"; "$T/t" "$T/d/update.txt" "$(pub "$T/a.pem")" "$(pub "$T/b.pem")"
