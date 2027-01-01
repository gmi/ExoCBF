#!/usr/bin/env bash
# Builds the mod for the Android version of the game (64-bit ARM), from Linux, with Google's NDK.   ./build-android.sh -> build-android/libexocbf.so
set -euo pipefail; cd "$(dirname "$0")"; NDK="${NDK:-$(ls -d "${ANDROID_HOME:-$HOME/Android/Sdk}"/ndk/* | tail -1)}"; CC=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android26-clang++; X=(); S=""
[ "${SELFTEST:-0}" = 1 ] && { X+=(-DCBF_SELFTEST); S=-selftest; }
if [ -n "${CBF_SERVER:-}" ]; then [[ "$CBF_SERVER" =~ ^https?://[A-Za-z0-9.:-]+$ ]] || { echo "bad server address: $CBF_SERVER"; exit 1; }; X+=("-DCBF_DEFAULT_SERVER=\"$CBF_SERVER\""); fi
[ -z "${CBF_UPDATE_REPO:-}" ] || { [[ "$CBF_UPDATE_REPO" =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]] || { echo "bad CBF_UPDATE_REPO"; exit 1; }; X+=("-DCBF_UPDATE_REPO=\"$CBF_UPDATE_REPO\""); }
[ -z "${CBF_TEST_VERSION:-}" ] || X+=("-DMOD_VERSION=\"$CBF_TEST_VERSION\"")
# -ffp-contract=off: ARM compilers like to merge a multiply and an add into one step that rounds differently. The server would then see another result.
F=(-std=c++20 -O2 -g0 -fPIC -fno-exceptions -fno-rtti -funwind-tables -fasynchronous-unwind-tables -ffp-contract=off -fvisibility=hidden -DNDEBUG -Isrc -Wno-nullability-completeness)
o=build-android$S; mkdir -p "$o"; obj=(); pids=()
for f in plat_common plat_android input input_android net update il2cpp sim main; do "$CC" "${F[@]}" ${X[@]+"${X[@]}"} -c src/$f.cpp -o "$o/$f.o" & pids+=($!); obj+=("$o/$f.o"); done
"${CC/clang++/clang}" -O2 -fPIC -fvisibility=hidden -w -c third_party/tweetnacl/tweetnacl.c -o "$o/tweetnacl.o" & pids+=($!); obj+=("$o/tweetnacl.o")
for p in "${pids[@]}"; do wait "$p"; done
"$CC" -shared -s -static-libstdc++ -Wl,-z,max-page-size=16384 -Wl,-soname,libmain.so "${obj[@]}" -o "$o/libexocbf.so" -llog -landroid; rm -f "${o:?}"/*.o; ls -la "$o"
