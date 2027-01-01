#!/bin/bash
# Installs the ExoCBF mod for Exoracer (Steam) on macOS. In Terminal:  bash install-mac.sh [--server https://address]      bash install-mac.sh --uninstall
set -eu; cd "$(dirname "$0")"
APP=2845120; SERVER=""; UNINSTALL=0; SET="$HOME/Library/Application Support/ExoCBF"
while [ $# -gt 0 ]; do case "$1" in --server) SERVER="${2:?--server needs an address}"; shift;; --uninstall) UNINSTALL=1;; *) echo "usage: bash install-mac.sh [--server URL] [--uninstall]"; exit 1;; esac; shift; done
die() { echo "ERROR: $*" >&2; exit 1; }
[ "$(id -u)" != 0 ] || die "run this as your normal user, not with sudo"
STEAM="$HOME/Library/Application Support/Steam"; LIB=""
[ -f "$STEAM/steamapps/libraryfolders.vdf" ] || die "Steam was not found"
while IFS= read -r l; do if [ -f "$l/steamapps/appmanifest_$APP.acf" ]; then LIB="$l"; break; fi; done < <(sed -n 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"$/\1/p' "$STEAM/steamapps/libraryfolders.vdf")
[ -n "$LIB" ] || die "Exoracer was not found in your Steam libraries"
C="$LIB/steamapps/common/Exoracer/Exoracer.app/Contents"; EXE="$C/MacOS/Exoracer"; MOD="$C/Frameworks/libexocbf.dylib"
[ -f "$EXE" ] || die "no Exoracer.app in $LIB/steamapps/common/Exoracer"
! pgrep -x Exoracer >/dev/null || die "close Exoracer first"
echo "Game: ${C%/Contents}"
ours() { grep -aq exocbf_start "$1"; }              # our start program, not the game's
denied() { die "macOS did not allow changing the game. Allow Terminal in System Settings > Privacy & Security > App Management, then run this again"; }
if [ "$UNINSTALL" = 1 ]; then
  if ours "$EXE"; then [ -f "$EXE.original" ] || die "the original start program is missing: in Steam use Properties > Installed Files > Verify"; mv -f "$EXE.original" "$EXE" || denied; fi
  rm -f "$EXE.original" "$MOD" "$MOD.new" || denied; echo "ExoCBF removed. Your settings stay in $SET/cbf.ini"; exit 0
fi
[ -f mac/Exoracer ] && [ -f mac/libexocbf.dylib ] && [ -f cbf.ini ] || die "files are missing next to this script, unpack the whole zip"
# The mod uses the Intel part of the game. Macs with an Apple chip run it through Apple's Rosetta.
if [ "$(sysctl -n hw.optional.arm64 2>/dev/null || echo 0)" = 1 ] && ! arch -x86_64 /usr/bin/true 2>/dev/null; then
  echo; echo "This Mac needs Apple's Rosetta for the mod. Apple's installer starts now and shows its licence."; softwareupdate --install-rosetta || die "Rosetta was not installed"
  arch -x86_64 /usr/bin/true 2>/dev/null || die "Rosetta does not work yet, restart the Mac and run this again"
fi
ours "$EXE" || cp -p "$EXE" "$EXE.original" || denied     # also after a game update has put a new one there
cp mac/libexocbf.dylib "$MOD" || denied
cp mac/Exoracer "$EXE.new" && chmod 755 "$EXE.new" && mv -f "$EXE.new" "$EXE" || denied
xattr -d com.apple.quarantine "$MOD" 2>/dev/null || true; xattr -d com.apple.quarantine "$EXE" 2>/dev/null || true     # set by the browser on downloaded files
mkdir -p "$SET"; [ -f "$SET/cbf.ini" ] || cp cbf.ini "$SET/cbf.ini"
if [ -n "$SERVER" ]; then S="$SERVER" awk 'BEGIN{s=ENVIRON["S"]} /^server=/{print "server=" s; d=1; next} {print} END{if(!d) print "server=" s}' "$SET/cbf.ini" > "$SET/cbf.ini.new"; mv "$SET/cbf.ini.new" "$SET/cbf.ini"; fi
echo; echo "ExoCBF is installed. Start Exoracer from Steam as usual. F8 (or fn+F8) turns CBF on and off."
