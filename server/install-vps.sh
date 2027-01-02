#!/usr/bin/env bash
# Installs or updates the ExoCBF server on an Ubuntu or Debian VPS (x86-64). Run as root from the unpacked server folder.
#   ./install-vps.sh --game /root/Exoracer --domain cbf.example.com     HTTPS through Caddy (recommended)
#   ./install-vps.sh --game /root/Exoracer                              plain HTTP on port 8787
#   --panel panel.example.com    also a web page with a password that shows how the server is doing (needs --domain). Set the password with cbf-panel-password
# Discord: put your webhooks in /etc/exo-cbf/discord.json (see cbf_discord.py) and run this again. Runs that reach the top 10 are posted there, first places with a
#   video. --no-video switches the videos off (they need 2 GB for a second copy of Wine's files, and 1.5 GB of memory for about 20 seconds each)
# --game is your copy of the Windows version of Exoracer. It is needed for the replays and must be the version the players have.
# Advanced levels (own levels with network scripts) need the program room/exoroom next to this file, and --domain.
# Run it again with a new --game folder after a game update. Data in /var/lib/exo-cbf is kept.
set -euo pipefail; cd "$(dirname "$(readlink -f "$0")")"; ROOMS=/var/lib/exo-cbf-rooms
APP=/opt/exo-cbf DATA=/var/lib/exo-cbf GAME="" VIDEO=1 DOMAIN="" PANEL="" PORT=8787 U=exocbf
while [ $# -gt 0 ]; do case "$1" in --game) GAME="${2:?}"; shift;; --domain) DOMAIN="${2:?}"; shift;; --panel) PANEL="${2:?}"; shift;; --port) PORT="${2:?}"; shift;; --no-video) VIDEO="";; *) sed -n '2,12p' "$0"; exit 1;; esac; shift; done
die() { echo "ERROR: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run this with sudo"
[ "$(uname -m)" = x86_64 ] || die "the game needs an x86-64 server, this one is $(uname -m)"
[ -n "$GAME" ] || [ -f $APP/game/Exoracer.exe ] || die "pass your copy of the game with --game FOLDER"
[ -z "$GAME" ] || { [ -f "$GAME/Exoracer.exe" ] && [ -f "$GAME/GameAssembly.dll" ]; } || die "$GAME is not the Exoracer folder"
[[ -z "$DOMAIN" || "$DOMAIN" =~ ^[A-Za-z0-9.-]+$ ]] || die "bad domain"
[[ -z "$PANEL" || "$PANEL" =~ ^[A-Za-z0-9.-]+$ ]] || die "bad panel domain"; [ -z "$PANEL" ] || [ -n "$DOMAIN" ] || die "--panel needs --domain"
grep -qw fma /proc/cpuinfo || rm -rf sim                 # without these instructions the simulator can not give the same results
grep -qw fma /proc/cpuinfo || echo "WARNING: this CPU has no FMA instructions. Physics could differ in the last digit from the players' PCs."

export DEBIAN_FRONTEND=noninteractive; apt-get update -q
# --no-upgrade: never touch the version of something this server already uses
[ -f /etc/exo-cbf/discord.json ] || VIDEO=""
apt-get install -y -q --no-upgrade --no-install-recommends wine wine64 xvfb xauth python3 curl ca-certificates $([ -z "$DOMAIN" ] || echo caddy) $([ -z "$VIDEO" ] || echo ffmpeg libgl1 libgl1-mesa-dri)
V=$(wine --version 2>/dev/null | sed 's/wine-\([0-9]*\).*/\1/'); [ "${V:-0}" -ge 9 ] || echo "WARNING: Wine ${V:-?} is old. This was tested with Wine 10; Ubuntu 24.04 or newer is recommended."

id $U >/dev/null 2>&1 || useradd --system --home-dir $DATA --shell /usr/sbin/nologin $U
systemctl stop exo-cbf 2>/dev/null || true
install -d -m 755 $APP; install -d -m 700 -o $U -g $U $DATA
if [ -n "$GAME" ] && [ "$(readlink -f "$GAME")" != "$(readlink -f $APP/game 2>/dev/null)" ]; then rm -rf $APP/game.new; cp -r "$GAME" $APP/game.new; rm -rf $APP/game; mv $APP/game.new $APP/game; fi
ROOM=""; [ -z "$DOMAIN" ] || [ ! -f room/exoroom ] || ROOM=1
install -m 644 cbf_server.py cbf_rooms.py words.txt cbf_panel.py panel.html cbf_discord.py cbf_video.py cbf_marks.py marks.json discord.png builds.txt $APP/; rm -rf $APP/video; [ ! -d video ] || cp -r video $APP/video; rm -rf $APP/room; [ -z "$ROOM" ] || install -D -m 755 room/exoroom $APP/room/exoroom; rm -rf $APP/sim; [ ! -d sim ] || { install -d $APP/sim; install -m 755 sim/sim-* $APP/sim/; install -m 644 sim/GAME $APP/sim/; }      # checks most runs without the game
install -m 644 version.dll $APP/game/version.dll; rm -f $APP/game/cbf.ini $APP/game/cbf_runs.txt
chown -R root:root $APP; chmod -R u=rwX,go=rX $APP; : > $APP/game/cbf.log; chown $U $APP/game/cbf.log
SOCK=/run/exo-cbf/http.sock HEALTH=(http://127.0.0.1:$PORT/healthz)
if [ -n "$DOMAIN" ]; then                                # no network at all: Caddy reaches the server through a socket file, and the game engine reaches nothing, not even other services on this machine
  LISTEN="CBF_SOCKET=$SOCK CBF_TRUST_PROXY=1 CBF_ADMIN_SOCKET=/run/exo-cbf-admin/admin.sock CBF_ROOMS_DATA=$ROOMS" HEALTH=(--unix-socket $SOCK http://localhost/healthz)
  NET=$'ReadWritePaths=/run/exo-cbf /run/exo-cbf-admin -/var/lib/exo-cbf-rooms\nPrivateNetwork=yes\nIPAddressDeny=any\nIPAddressAllow=localhost'
  printf 'd /run/exo-cbf 0750 %s caddy -\nd /run/exo-cbf-admin 0700 %s %s -\n' $U $U $U > /etc/tmpfiles.d/exo-cbf.conf; systemd-tmpfiles --create /etc/tmpfiles.d/exo-cbf.conf      # only the server and Caddy get in, and into the second one only the server and the panel; made again at every boot
else LISTEN="CBF_HOST=0.0.0.0 CBF_PORT=$PORT CBF_TRUST_PROXY=0" NET=""; fi

cat > /etc/systemd/system/exo-cbf.service <<S
[Unit]
Description=ExoCBF server (Exoracer click between frames leaderboard)
After=network.target
[Service]
User=$U
Environment=CBF_DATA=$DATA CBF_GAME=$APP/game CBF_MARKS=/var/lib/exo-cbf-marks/marks.json $LISTEN
ExecStart=/usr/bin/python3 -u $APP/cbf_server.py serve
Restart=always
RestartSec=3
TimeoutStopSec=30
MemoryMax=1500M
TasksMax=400
# when the game runs out of memory only the game is closed, not the server
OOMPolicy=continue
# other services on this machine come first
CPUWeight=30
Nice=5
OOMScoreAdjust=600
NoNewPrivileges=yes
ProtectSystem=strict
ReadWritePaths=$DATA $APP/game/cbf.log
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectControlGroups=yes
ProtectKernelLogs=yes
ProtectClock=yes
ProtectHostname=yes
ProtectProc=invisible
RestrictSUIDSGID=yes
RestrictNamespaces=yes
RestrictRealtime=yes
RestrictAddressFamilies=AF_UNIX AF_INET AF_INET6 AF_NETLINK
SystemCallFilter=~@mount @module @raw-io @reboot @swap @obsolete @clock bpf perf_event_open userfaultfd keyctl add_key request_key
SystemCallErrorNumber=EPERM
CapabilityBoundingSet=
UMask=0077
$NET
[Install]
WantedBy=multi-user.target
S
if [ -n "$PANEL" ]; then
  echo "d /run/exo-cbf-panel 0750 $U caddy -" > /etc/tmpfiles.d/exo-cbf-panel.conf; systemd-tmpfiles --create /etc/tmpfiles.d/exo-cbf-panel.conf; install -d -m 755 /etc/exo-cbf
  # its own process, so that it can be locked up further: it can read the data, but write nothing. What it changes, it asks the server to change
  cat > /etc/systemd/system/exo-cbf-panel.service <<S
[Unit]
Description=ExoCBF panel (web page that shows how the ExoCBF server is doing)
After=network.target exo-cbf.service
[Service]
User=$U
Environment=CBF_DATA=$DATA CBF_GAME=$APP/game CBF_TRUST_PROXY=1 CBF_PANEL_SOCKET=/run/exo-cbf-panel/http.sock CBF_PANEL_SERVER=$SOCK CBF_PANEL_ADMIN=/run/exo-cbf-admin/admin.sock CBF_ROOMS_DATA=$ROOMS PYTHONDONTWRITEBYTECODE=1
ExecStart=/usr/bin/python3 -u $APP/cbf_panel.py serve
Restart=always
RestartSec=5
MemoryMax=200M
TasksMax=150
CPUWeight=20
Nice=5
NoNewPrivileges=yes
ProtectSystem=strict
ReadWritePaths=/run/exo-cbf-panel
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
PrivateNetwork=yes
IPAddressDeny=any
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectKernelLogs=yes
ProtectControlGroups=yes
ProtectClock=yes
ProtectHostname=yes
ProtectProc=invisible
RestrictSUIDSGID=yes
RestrictNamespaces=yes
RestrictRealtime=yes
LockPersonality=yes
MemoryDenyWriteExecute=yes
RestrictAddressFamilies=AF_UNIX
SystemCallArchitectures=native
SystemCallFilter=@system-service
SystemCallFilter=~@privileged @resources
SystemCallErrorNumber=EPERM
CapabilityBoundingSet=
UMask=0077
[Install]
WantedBy=multi-user.target
S
  printf '#!/bin/sh\n# sets the password of the web panel\nexec env CBF_DATA=%s CBF_GAME=%s/game CBF_USER=%s PYTHONDONTWRITEBYTECODE=1 python3 %s/cbf_panel.py password\n' $DATA $APP $U $APP > /usr/local/bin/cbf-panel-password; chmod 755 /usr/local/bin/cbf-panel-password
fi
systemctl disable --now exo-cbf-rooms 2>/dev/null || true
if [ -z "$ROOM" ]; then rm -f /etc/systemd/system/exo-cbf-rooms.service; else
  install -d -m 700 -o $U -g $U $ROOMS
  # the live part of the advanced levels: its own process without a network, and the scripts of each level run in one more process that locks itself up
  cat > /etc/systemd/system/exo-cbf-rooms.service <<S
[Unit]
Description=ExoCBF rooms (players of advanced levels who play together, and the server scripts of these levels)
After=exo-cbf.service
[Service]
User=$U
Environment=CBF_DATA=$DATA CBF_ROOMS_DATA=$ROOMS CBF_ROOMS_SOCKET=/run/exo-cbf/rooms.sock CBF_TRUST_PROXY=1 PYTHONDONTWRITEBYTECODE=1
ExecStart=/usr/bin/python3 -u $APP/cbf_rooms.py
Restart=always
RestartSec=3
TimeoutStopSec=15
MemoryMax=1500M
TasksMax=500
OOMPolicy=continue
CPUQuota=200%
CPUWeight=15
Nice=8
OOMScoreAdjust=700
LimitNOFILE=8192
NoNewPrivileges=yes
ProtectSystem=strict
ReadWritePaths=$ROOMS /run/exo-cbf
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
PrivateNetwork=yes
IPAddressDeny=any
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectKernelLogs=yes
ProtectControlGroups=yes
ProtectClock=yes
ProtectHostname=yes
ProtectProc=invisible
RestrictSUIDSGID=yes
RestrictNamespaces=yes
RestrictRealtime=yes
LockPersonality=yes
MemoryDenyWriteExecute=yes
RestrictAddressFamilies=AF_UNIX
SystemCallArchitectures=native
SystemCallFilter=@system-service seccomp
SystemCallFilter=~@privileged
SystemCallErrorNumber=EPERM
CapabilityBoundingSet=
UMask=0077
[Install]
WantedBy=multi-user.target
S
fi
systemctl disable --now exo-cbf-video 2>/dev/null || true
if [ -z "$VIDEO" ]; then rm -rf $DATA/videos /etc/systemd/system/exo-cbf-video.service /var/lib/exo-cbf-video; else
  install -d -m 700 -o $U -g $U $DATA/videos                # this folder tells the server to leave jobs
  # its own process with a second game: it has no network, and everything else on this machine comes first
  cat > /etc/systemd/system/exo-cbf-video.service <<S
[Unit]
Description=ExoCBF video maker (films runs that took first place, for the Discord tracker)
After=exo-cbf.service
[Service]
User=$U
StateDirectory=exo-cbf-video
StateDirectoryMode=0700
Environment=CBF_DATA=/var/lib/exo-cbf-video CBF_VIDEOS=$DATA/videos CBF_GAME=$APP/game CBF_IDLE_SECONDS=45 PYTHONDONTWRITEBYTECODE=1
ExecStart=/usr/bin/python3 -u $APP/cbf_video.py serve
Restart=always
RestartSec=15
TimeoutStopSec=30
MemoryMax=2500M
TasksMax=400
OOMPolicy=continue
CPUQuota=400%
CPUWeight=10
Nice=15
OOMScoreAdjust=800
NoNewPrivileges=yes
ProtectSystem=strict
ReadWritePaths=$DATA/videos $APP/game/cbf.log
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
PrivateNetwork=yes
IPAddressDeny=any
IPAddressAllow=localhost
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectControlGroups=yes
ProtectKernelLogs=yes
ProtectClock=yes
ProtectHostname=yes
ProtectProc=invisible
RestrictSUIDSGID=yes
RestrictNamespaces=yes
RestrictRealtime=yes
RestrictAddressFamilies=AF_UNIX AF_INET AF_INET6 AF_NETLINK
SystemCallFilter=~@mount @module @raw-io @reboot @swap @obsolete @clock bpf perf_event_open userfaultfd keyctl add_key request_key
SystemCallErrorNumber=EPERM
CapabilityBoundingSet=
UMask=0077
[Install]
WantedBy=multi-user.target
S
fi
if [ -f /etc/exo-cbf/discord.json ]; then
  chown root:root /etc/exo-cbf/discord.json; chmod 600 /etc/exo-cbf/discord.json      # whoever has the webhooks can post in the channels
  # its own process, because it needs the internet and the server must not have it. It can read the data, but write only its own note of what was posted
  cat > /etc/systemd/system/exo-cbf-discord.service <<S
[Unit]
Description=ExoCBF Discord tracker (posts runs that reach the top 10)
After=network-online.target exo-cbf.service
Wants=network-online.target
[Service]
User=$U
LoadCredential=discord.json:/etc/exo-cbf/discord.json
StateDirectory=exo-cbf-discord
StateDirectoryMode=0700
Environment=CBF_DATA=$DATA CBF_GAME=$APP/game CBF_DISCORD=%d/discord.json CBF_DISCORD_STATE=/var/lib/exo-cbf-discord/last CBF_VIDEOS=$DATA/videos PYTHONDONTWRITEBYTECODE=1
# to delete the videos it has sent
ReadWritePaths=$([ -z "$VIDEO" ] || echo $DATA/videos)
ExecStart=/usr/bin/python3 -u $APP/cbf_discord.py serve
Restart=always
RestartSec=15
MemoryMax=150M
TasksMax=20
CPUWeight=20
Nice=5
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectKernelLogs=yes
ProtectControlGroups=yes
ProtectClock=yes
ProtectHostname=yes
ProtectProc=invisible
RestrictSUIDSGID=yes
RestrictNamespaces=yes
RestrictRealtime=yes
LockPersonality=yes
MemoryDenyWriteExecute=yes
RestrictAddressFamilies=AF_UNIX AF_INET AF_INET6
SystemCallArchitectures=native
SystemCallFilter=@system-service
SystemCallFilter=~@privileged @resources
SystemCallErrorNumber=EPERM
CapabilityBoundingSet=
UMask=0077
[Install]
WantedBy=multi-user.target
S
fi
# the playerscore needs the times of the normal leaderboard. Its own process, because it needs the internet and the server must not have it
cat > /etc/systemd/system/exo-cbf-marks.service <<S
[Unit]
Description=ExoCBF playerscore times (reads records and place 150 of the official levels from exostats.nl)
After=network-online.target
Wants=network-online.target
[Service]
Type=oneshot
User=$U
StateDirectory=exo-cbf-marks
StateDirectoryMode=0700
Environment=PYTHONDONTWRITEBYTECODE=1
ExecStart=/usr/bin/python3 -u $APP/cbf_marks.py /var/lib/exo-cbf-marks/marks.json
TimeoutStartSec=30min
MemoryMax=150M
TasksMax=20
CPUWeight=20
Nice=10
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectKernelLogs=yes
ProtectControlGroups=yes
ProtectClock=yes
ProtectHostname=yes
ProtectProc=invisible
InaccessiblePaths=$DATA
RestrictSUIDSGID=yes
RestrictNamespaces=yes
RestrictRealtime=yes
LockPersonality=yes
MemoryDenyWriteExecute=yes
RestrictAddressFamilies=AF_UNIX AF_INET AF_INET6
SystemCallArchitectures=native
SystemCallFilter=@system-service
SystemCallFilter=~@privileged @resources
SystemCallErrorNumber=EPERM
CapabilityBoundingSet=
UMask=0077
S
cat > /etc/systemd/system/exo-cbf-marks.timer <<S
[Unit]
Description=ExoCBF playerscore times, once a day
[Timer]
OnCalendar=daily
RandomizedDelaySec=6h
Persistent=true
[Install]
WantedBy=timers.target
S
if [ -n "$DOMAIN" ]; then
  # own file plus one import line, so an existing Caddy setup is left alone
  install -d /etc/caddy/exo-cbf.d; printf '%s {\n\trequest_body {\n\t\tmax_size 27MB\n\t}\n%s\treverse_proxy unix/%s\n}\n' "$DOMAIN" "$([ -z "$ROOM" ] || printf '\thandle /v1/rooms/* {\n\t\treverse_proxy unix//run/exo-cbf/rooms.sock\n\t}\n ')" "$SOCK" > /etc/caddy/exo-cbf.d/site.caddy
  [ -z "$PANEL" ] || printf '%s {\n\trequest_body {\n\t\tmax_size 16KB\n\t}\n\treverse_proxy unix//run/exo-cbf-panel/http.sock\n}\n' "$PANEL" > /etc/caddy/exo-cbf.d/panel.caddy
  C=/etc/caddy/Caddyfile; touch $C; N=$(mktemp /etc/caddy/.exocbf.XXXXXX); cat $C > "$N"
  if grep -q '^:80 {' $C && grep -q 'root \* /usr/share/caddy' $C; then : > "$N"; fi       # only the untouched default page is replaced
  grep -q 'exo-cbf.d' "$N" || printf '\nimport /etc/caddy/exo-cbf.d/*.caddy\n' >> "$N"
  if ! R=$(caddy validate --config "$N" --adapter caddyfile 2>&1); then tail -3 <<<"$R"; rm -f "$N"; die "Caddy does not accept the new configuration. /etc/caddy/Caddyfile was not changed"; fi
  if ! cmp -s "$N" $C; then [ -e $C.before-exocbf ] || cp -p $C $C.before-exocbf; cat "$N" > $C; fi; rm -f "$N"
  systemctl enable -q --now caddy; systemctl reload caddy
fi
cat > /usr/local/bin/cbf-admin <<S
#!/bin/sh
# e.g. cbf-admin runs | players | scores | delete-run ID | ban ID | requests | allow CODE | deny CODE | logout ID
exec runuser -u $U -- env CBF_DATA=$DATA CBF_GAME=$APP/game CBF_MARKS=/var/lib/exo-cbf-marks/marks.json python3 $APP/cbf_server.py "\$@"
S
chmod 755 /usr/local/bin/cbf-admin
systemctl daemon-reload; systemctl enable -q exo-cbf; systemctl restart exo-cbf; systemctl enable -q --now exo-cbf-marks.timer
[ -z "$PANEL" ] || { systemctl enable -q exo-cbf-panel; systemctl restart exo-cbf-panel; }; [ -n "$PANEL" ] || ! systemctl is-enabled -q exo-cbf-panel 2>/dev/null || systemctl restart exo-cbf-panel
[ -z "$ROOM" ] || { systemctl enable -q exo-cbf-rooms; systemctl restart exo-cbf-rooms; }
[ -z "$VIDEO" ] || { systemctl enable -q exo-cbf-video; systemctl restart exo-cbf-video; }
[ ! -f /etc/exo-cbf/discord.json ] || { systemctl enable -q exo-cbf-discord; systemctl restart exo-cbf-discord; }
for _ in $(seq 20); do curl -fsS -m 2 "${HEALTH[@]}" >/dev/null 2>&1 && break; sleep 0.5; done
curl -fsS -m 3 "${HEALTH[@]}" || { journalctl -u exo-cbf -n 20 --no-pager; die "the server did not start"; }
echo; echo "Testing the replay engine (the first start takes a little longer)..."
runuser -u $U -- env -C $DATA CBF_DATA=$DATA CBF_GAME=$APP/game CBF_VALIDATOR_PORT=18788 python3 -c "import sys; sys.path.insert(0,'$APP'); sys.dont_write_bytecode=True; import cbf_server as s; v=s.Validator(); v.start(); v.stop()" || die "the replay engine does not run here, see $DATA/unity.log and $APP/game/cbf.log"
if [ -n "$DOMAIN" ]; then A="https://$DOMAIN"; else A="http://$(curl -4fsS -m 4 https://api.ipify.org || echo YOUR-VPS-IP):$PORT"; echo "NOTE: plain HTTP. Player accounts and runs travel unencrypted; use --domain for HTTPS."; fi
command -v ufw >/dev/null && ufw status | grep -q 'Status: active' && echo "NOTE: the firewall is on. Allow the port: ufw allow $([ -n "$DOMAIN" ] && echo '80,443/tcp' || echo "$PORT/tcp")"
[ -z "$PANEL" ] || { echo; echo "Panel: https://$PANEL"; [ -f /etc/exo-cbf/panel.hash ] || echo "Set its password now:  cbf-panel-password"; }
echo; echo "Done. Server address for the mod:  $A"; echo "Logs: journalctl -u exo-cbf -f     Admin: cbf-admin runs"
