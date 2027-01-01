#!/usr/bin/env bash
# Builds the mod for the native Linux and macOS versions of the game, from Linux, with Zig (https://ziglang.org).
#   ./build-posix.sh        -> build-linux/{libexocbf.so,Exoracer.x86_64}  build-mac/{libexocbf.dylib,Exoracer}
# macOS: x86-64 only, on purpose. Apple Silicon runs it through Rosetta: the physics then use the same instructions as the server.
set -euo pipefail; cd "$(dirname "$0")"; ZIG="${ZIG:-$HOME/.local/opt/zig/zig}"; X=(); S=""
[ "${SELFTEST:-0}" = 1 ] && { X+=(-DCBF_SELFTEST); S=-selftest; }
if [ -n "${CBF_SERVER:-}" ]; then [[ "$CBF_SERVER" =~ ^https?://[A-Za-z0-9.:-]+$ ]] || { echo "bad server address: $CBF_SERVER"; exit 1; }; X+=("-DCBF_DEFAULT_SERVER=\"$CBF_SERVER\""); fi
[ -z "${CBF_UPDATE_REPO:-}" ] || { [[ "$CBF_UPDATE_REPO" =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]] || { echo "bad CBF_UPDATE_REPO"; exit 1; }; X+=("-DCBF_UPDATE_REPO=\"$CBF_UPDATE_REPO\""); }
[ -z "${CBF_TEST_VERSION:-}" ] || X+=("-DMOD_VERSION=\"$CBF_TEST_VERSION\"")
# No C++ exceptions in the mod: errors thrown by the game pass through its hooks, and need only the unwind tables for that.
F=(-O2 -g0 -fPIC -fno-exceptions -fno-rtti -funwind-tables -fasynchronous-unwind-tables -ffp-contract=off -fvisibility=hidden -DNDEBUG -Isrc/shim -Wno-nullability-completeness -fno-sanitize=all)
C=(src/plat_common.cpp src/plat_posix.cpp src/input.cpp src/input_posix.cpp src/net.cpp src/update.cpp src/il2cpp.cpp src/sim.cpp src/main.cpp)
H=(third_party/tweetnacl/tweetnacl.c third_party/minhook/src/trampoline.c third_party/minhook/src/hde/hde64.c)
one() { # target, out dir, library, launcher, link flags...
  local t=$1 o=$2$S lib=$3 exe=$4; shift 4; mkdir -p "$o"; local n=0 obj=() pids=()
  for f in "${C[@]}" "${H[@]}"; do n=$((n+1)); local cc=c++ std=-std=c++20; [[ $f == *.c ]] && { cc=cc; std=-std=c11; }; "$ZIG" $cc -target "$t" "$std" "${F[@]}" ${X[@]+"${X[@]}"} -c "$f" -o "$o/$n.o" & pids+=($!); obj+=("$o/$n.o"); done
  for p in "${pids[@]}"; do wait "$p"; done
  "$ZIG" c++ -target "$t" -shared -s "${obj[@]}" -o "$o/$lib" "$@"; "$ZIG" cc -target "$t" -O2 -s src/launcher.c -o "$o/$exe" "$@"; rm -f "$o"/*.o "$o"/*.pdb; ls -la "$o"
}
[ "${ONLY:-}" = mac ] || one x86_64-linux-gnu.2.28 build-linux libexocbf.so Exoracer.x86_64 -ldl -lpthread
[ "${ONLY:-}" = linux ] || one x86_64-macos.12.0 build-mac libexocbf.dylib Exoracer
