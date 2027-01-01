#!/usr/bin/env bash
# Builds everything to hand out. The server address is built into the mod, players do not have to set anything.
#  ./package.sh [https://your-server]   -> dist/ExoCBF-{windows,linux,mac}.zip and ExoCBF-android.apk for players, dist/ExoCBF-server.tar.gz for the VPS, dist/SHA256SUMS.txt
#  The Android app needs KEYSTORE and KEYPASS (see android/build.sh). Without them it is left out.
set -euo pipefail; cd "$(dirname "$0")"; export CBF_SERVER="${1:-}"
./mod/build.sh >/dev/null; ./mod/build-posix.sh >/dev/null
V=$(sed -n 's/^#define MOD_VERSION "\(.*\)"/\1/p' mod/src/main.cpp); IFS=. read -r v1 v2 v3 <<<"$V"
[ -z "${KEYSTORE:-}" ] || { ./mod/build-android.sh >/dev/null; ./android/build.sh "$V" $((v1 * 10000 + v2 * 100 + v3)) >/dev/null; }
rm -rf dist; W=dist/ExoCBF-windows L=dist/ExoCBF-linux M=dist/ExoCBF-mac S=dist/ExoCBF-server; mkdir -p $W $L/linux $M/mac $S
for d in $W $L $M; do cp install/cbf.ini $d/; cp docs/PLAYERS.txt $d/README.txt; cp mod/third_party/minhook/LICENSE.txt $d/MinHook-LICENSE.txt; done
cp mod/build/version.dll install/install-windows.bat $W/
cp mod/build/version.dll install/install-linux.sh $L/; cp mod/build-linux/{libexocbf.so,Exoracer.x86_64} $L/linux/          # version.dll: for the Windows version under Proton
cp install/install-mac.sh $M/; cp mod/build-mac/{libexocbf.dylib,Exoracer} $M/mac/
cp server/cbf_server.py server/builds.txt server/install-vps.sh mod/build/version.dll $S/
! grep -rlaE 'selftest: open' dist || { echo 'a test build got into the package'; exit 1; }
cd dist; for n in windows linux mac; do python3 -c "import shutil; shutil.make_archive('ExoCBF-$n','zip','.','ExoCBF-$n')"; done
tar --owner=0 --group=0 --numeric-owner -czf ExoCBF-server.tar.gz ExoCBF-server; [ -z "${KEYSTORE:-}" ] || cp ../android/build/ExoCBF-android.apk .
sha256sum ExoCBF-*.zip $(ls ExoCBF-android.apk 2>/dev/null) ExoCBF-server.tar.gz > SHA256SUMS.txt; ls -la
