#!/usr/bin/env bash
# Builds the mod for the Android version of the game (64-bit ARM), from Linux, with Google's NDK.   ./build-android.sh -> build-android/libexocbf.so
set -euo pipefail; cd "$(dirname "$0")"; NDK="${NDK:-$(ls -d "${ANDROID_HOME:-$HOME/Android/Sdk}"/ndk/* | tail -1)}"; CC=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android26-clang++; X=(); S=""
[ "${SELFTEST:-0}" = 1 ] && { X+=(-DCBF_SELFTEST); S=-selftest; }
if [ -n "${CBF_SERVER:-}" ]; then [[ "$CBF_SERVER" =~ ^https?://[A-Za-z0-9.:-]+$ ]] || { echo "bad server address: $CBF_SERVER"; exit 1; }; X+=("-DCBF_DEFAULT_SERVER=\"$CBF_SERVER\""); fi
# -ffp-contract=off: ARM compilers like to merge a multiply and an add into one step that rounds differently. The server would then see another result.
F=(-std=c++20 -O2 -g0 -fPIC -fno-exceptions -fno-rtti -funwind-tables -fasynchronous-unwind-tables -ffp-contract=off -fvisibility=hidden -DNDEBUG -Isrc -Wno-nullability-completeness)
o=build-android$S; mkdir -p "$o"; obj=(); pids=()
for f in plat_common plat_android input input_android net il2cpp sim main; do "$CC" "${F[@]}" ${X[@]+"${X[@]}"} -c src/$f.cpp -o "$o/$f.o" & pids+=($!); obj+=("$o/$f.o"); done
for p in "${pids[@]}"; do wait "$p"; done
"$CC" -shared -s -static-libstdc++ -Wl,-z,max-page-size=16384 -Wl,-soname,libmain.so "${obj[@]}" -o "$o/libexocbf.so" -llog; rm -f "${o:?}"/*.o; ls -la "$o"
