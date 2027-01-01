#!/usr/bin/env bash
# Cross-compiles version.dll (the mod) for 64-bit Windows from Linux.
# Needs LLVM with clang-cl and lld-link, and a Windows SDK unpacked with xwin ("xwin splat").
set -euo pipefail; cd "$(dirname "$0")"
LLVM="${LLVM_BIN:-$HOME/.local/opt/llvm21/usr/lib/llvm-21/bin}"; S="${XWIN_DIR:-$HOME/.local/share/Geode/cross-tools/splat}"
B=build; X=""; [ "${SELFTEST:-0}" = 1 ] && { B=build-selftest; X="/DCBF_SELFTEST"; }; mkdir -p "$B"
if [ -n "${CBF_SERVER:-}" ]; then [[ "$CBF_SERVER" =~ ^https?://[A-Za-z0-9.:-]+$ ]] || { echo "bad server address: $CBF_SERVER"; exit 1; }; X="$X /DCBF_DEFAULT_SERVER=\"$CBF_SERVER\""; fi
[ -z "${CBF_UPDATE_REPO:-}" ] || { [[ "$CBF_UPDATE_REPO" =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]] || { echo "bad CBF_UPDATE_REPO"; exit 1; }; X="$X /DCBF_UPDATE_REPO=\"$CBF_UPDATE_REPO\""; }
[ -z "${CBF_TEST_VERSION:-}" ] || X="$X /DMOD_VERSION=\"$CBF_TEST_VERSION\""
CF="--target=x86_64-pc-windows-msvc $X /nologo /O2 /MT /EHsc /fp:precise /GS- /W3 /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS -Wno-unused-command-line-argument -imsvc $S/crt/include -imsvc $S/sdk/include/ucrt -imsvc $S/sdk/include/um -imsvc $S/sdk/include/shared"
pids=(); for f in src/*.cpp third_party/minhook/src/*.c third_party/minhook/src/hde/hde64.c third_party/tweetnacl/tweetnacl.c; do
  std=""; [[ $f == *.cpp ]] && std="/std:c++20"
  "$LLVM/clang-cl" $CF $std /c "$f" /Fo"$B/$(basename "${f%.*}").obj" & pids+=($!); done
for p in "${pids[@]}"; do wait "$p"; done
"$LLVM/lld-link" /nologo /dll /machine:x64 /def:src/version.def /out:$B/version.dll $B/*.obj /libpath:$S/crt/lib/x86_64 /libpath:$S/sdk/lib/um/x86_64 /libpath:$S/sdk/lib/ucrt/x86_64 \
  kernel32.lib user32.lib winhttp.lib
ls -la "$B/version.dll"
