#!/usr/bin/env bash
# Builds the files to hand out. The server address is built into the mod, players do not have to set anything.
#  ./package.sh [https://your-server]   -> dist/ExoCBF-<version>.zip (players), dist/ExoCBF-server.tar.gz (VPS)
set -euo pipefail; cd "$(dirname "$0")"; V=$(sed -n 's/^#define MOD_VERSION "\(.*\)"/\1/p' mod/src/main.cpp); export CBF_SERVER="${1:-}"
./mod/build.sh >/dev/null; ./mod/build-posix.sh >/dev/null
rm -rf dist; P="dist/ExoCBF-$V"; mkdir -p "$P/linux" "$P/mac" dist/ExoCBF-server
cp mod/build/version.dll install/install-linux.sh install/install-windows.bat install/install-mac.sh install/cbf.ini "$P/"; cp mod/build-linux/{libexocbf.so,Exoracer.x86_64} "$P/linux/"; cp mod/build-mac/{libexocbf.dylib,Exoracer} "$P/mac/"; cp docs/PLAYERS.txt "$P/README.txt"; cp mod/third_party/minhook/LICENSE.txt "$P/MinHook-LICENSE.txt"
cp server/cbf_server.py server/builds.txt server/install-vps.sh mod/build/version.dll dist/ExoCBF-server/
! grep -rlaE 'selftest: open' dist || { echo 'a test build got into the package'; exit 1; }
(cd dist && python3 -c "import shutil,sys; shutil.make_archive('ExoCBF-$V','zip','.','ExoCBF-$V')" && tar czf ExoCBF-server.tar.gz ExoCBF-server); ls -la dist
