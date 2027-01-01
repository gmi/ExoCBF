#!/usr/bin/env bash
# Installs the ExoCBF mod for Exoracer (Steam) on Linux: the native Linux version, and the Windows version under Proton.
#   ./install-linux.sh [--server https://address] [--precise | --no-precise]      ./install-linux.sh --uninstall
set -euo pipefail; cd "$(dirname "$(readlink -f "$0")")"
APP=2845120 SERVER="" PRECISE=ask UNINSTALL=0 RULE=/etc/udev/rules.d/70-exocbf-input.rules
while [ $# -gt 0 ]; do case "$1" in --server) SERVER="${2:?--server needs an address}"; shift;; --precise) PRECISE=yes;; --no-precise) PRECISE=no;; --uninstall) UNINSTALL=1;;
  *) echo "usage: $0 [--server URL] [--precise|--no-precise] [--uninstall]"; exit 1;; esac; shift; done
die() { echo "ERROR: $*" >&2; exit 1; }
[ "$(id -u)" != 0 ] || die "run this as your normal user, not with sudo"

LIB=""
for s in "$HOME/.steam/steam" "$HOME/.local/share/Steam" "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam" "$HOME/snap/steam/common/.local/share/Steam"; do
  [ -f "$s/steamapps/libraryfolders.vdf" ] || continue
  while IFS= read -r l; do [ -f "$l/steamapps/appmanifest_$APP.acf" ] && { LIB="$l"; break 2; }; done < <(sed -n 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"$/\1/p' "$s/steamapps/libraryfolders.vdf")
done
[ -n "$LIB" ] || die "Exoracer was not found in your Steam libraries"
GAME="$LIB/steamapps/common/Exoracer" REG="$LIB/steamapps/compatdata/$APP/pfx/user.reg"
EXE="$GAME/Exoracer.x86_64" NATIVE=0 PROTON=0; [ ! -f "$EXE" ] || NATIVE=1; [ ! -f "$GAME/Exoracer.exe" ] || PROTON=1
[ $((NATIVE + PROTON)) != 0 ] || die "no game program in $GAME"
! pgrep -x 'Exoracer.exe|Exoracer.x86_64' >/dev/null || die "close Exoracer first"
echo "Game: $GAME"; [ $NATIVE = 0 ] || echo "Version: Linux"; [ $PROTON = 0 ] || echo "Version: Windows (Proton)"
ours() { grep -aq exocbf_start "$1"; }              # our start program, not the game's

# Wine only loads a version.dll from the game folder if it is told to. This removes/sets that switch for Exoracer.exe only.
KEY='[Software\\Wine\\AppDefaults\\Exoracer.exe\\DllOverrides]'
edit_reg() { # $1 = 1 to add the override, 0 to remove it
  local t; t="$(mktemp "$REG.XXXXXX")"
  KEY="$KEY" ADD="$1" awk 'BEGIN{k=ENVIRON["KEY"]} index($0,k)==1{skip=1; next} skip&&/^\[/{skip=0} !skip{print} END{if(ENVIRON["ADD"]=="1") printf "\n%s\n\"version\"=\"native,builtin\"\n", k}' "$REG" > "$t"
  chmod --reference="$REG" "$t"; [ -f "$REG.before-exocbf" ] || cp -p "$REG" "$REG.before-exocbf"; mv "$t" "$REG"
}
wait_wine() { # the prefix must be idle, or Wine overwrites the file when it exits
  for _ in $(seq 20); do pgrep -f "compatdata/$APP" >/dev/null || return 0; sleep 0.5; done; die "Proton is still running for Exoracer, wait a moment and try again"; }

if [ "$UNINSTALL" = 1 ]; then
  if [ $NATIVE = 1 ] && ours "$EXE"; then [ -f "$EXE.original" ] || die "the original start program is missing: in Steam use Properties > Installed Files > Verify"; mv -f "$EXE.original" "$EXE"; fi
  rm -f "$EXE.original" "$GAME"/libexocbf.so{,.new} "$GAME"/version.dll{,.old,.new} "$GAME/cbf.log"; [ ! -f "$REG" ] || { wait_wine; edit_reg 0; }
  [ ! -f "$RULE" ] || { echo "Removing $RULE (needs sudo)"; sudo rm -f "$RULE"; sudo udevadm control --reload; }
  echo "ExoCBF removed. Your settings stay in $GAME/cbf.ini"; exit 0
fi
[ -f version.dll ] && [ -f linux/libexocbf.so ] && [ -f linux/Exoracer.x86_64 ] || die "files are missing next to this script, unpack the whole zip"
if [ $NATIVE = 1 ]; then                            # the game's start program only loads Unity; ours loads the mod first
  ours "$EXE" || cp -p "$EXE" "$EXE.original"       # also after a game update has put a new one there
  cp linux/libexocbf.so "$GAME/libexocbf.so"; cp linux/Exoracer.x86_64 "$EXE.new"; chmod 755 "$EXE.new"; mv -f "$EXE.new" "$EXE"
fi
if [ $PROTON = 1 ]; then
  [ -f "$REG" ] || die "start Exoracer once from Steam, close it, then run this again (its Proton folder does not exist yet)"
  if [ -f "$GAME/version.dll" ] && ! grep -aq ExoCBF "$GAME/version.dll"; then die "another mod already uses version.dll in the game folder"; fi
  wait_wine; edit_reg 1; cp version.dll "$GAME/version.dll"
fi
[ -f "$GAME/cbf.ini" ] || cp cbf.ini "$GAME/cbf.ini"
if [ -n "$SERVER" ]; then S="$SERVER" awk 'BEGIN{s=ENVIRON["S"]} /^server=/{print "server=" s; d=1; next} {print} END{if(!d) print "server=" s}' "$GAME/cbf.ini" > "$GAME/cbf.ini.new"; mv "$GAME/cbf.ini.new" "$GAME/cbf.ini"; fi

can_read() { local e; for e in /dev/input/event*; do [ -r "$e" ] && return 0; done; return 1; }
if ! can_read; then
  if [ "$PRECISE" = ask ]; then
    cat <<'T'

Precise input (optional)
  Without it, CBF gets key times from the desktop, under Proton in steps of 1 ms.
  With it, the mod reads the kernel's own timestamps. CBF rounds to 2.1 ms (480 per second) in both cases,
  so the difference is small.
  Trade-off: a system rule lets programs of the logged-in user read keyboards and mice directly. Any program you
  run could then see key presses, including in other windows. This needs sudo once.
T
    read -r -p "Turn on precise input? [y/N] " a </dev/tty || a=n; [[ "$a" =~ ^[Yy] ]] && PRECISE=yes || PRECISE=no
  fi
  if [ "$PRECISE" = yes ]; then
    printf '%s\n' '# ExoCBF: the user at the screen may read keyboards and mice' 'SUBSYSTEM=="input", KERNEL=="event*", ENV{ID_INPUT_KEYBOARD}=="1", TAG+="uaccess"' 'SUBSYSTEM=="input", KERNEL=="event*", ENV{ID_INPUT_MOUSE}=="1", TAG+="uaccess"' | sudo tee "$RULE" >/dev/null
    sudo udevadm control --reload; sudo udevadm trigger --subsystem-match=input --action=change; sleep 1
    can_read && echo "Precise input is on." || echo "The rule is installed. Log out and in again to activate it."
  fi
fi
echo; echo "ExoCBF is installed. Start Exoracer from Steam as usual. F8 turns CBF on and off."
