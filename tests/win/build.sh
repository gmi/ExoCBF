#!/usr/bin/env bash
# Builds keytest.exe from Linux, with the same tools as the mod (see mod/build.sh)
set -euo pipefail; cd "$(dirname "$0")"; LLVM="${LLVM_BIN:-$HOME/.local/opt/llvm21/usr/lib/llvm-21/bin}"; S="${XWIN_DIR:-$HOME/.local/share/Geode/cross-tools/splat}"; mkdir -p build
"$LLVM/clang-cl" --target=x86_64-pc-windows-msvc /nologo /O2 /MT /EHsc /std:c++20 /GS- /DCBF_SELFTEST /DUNICODE /D_UNICODE /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS -Wno-unused-command-line-argument -fuse-ld=lld -imsvc $S/crt/include -imsvc $S/sdk/include/ucrt -imsvc $S/sdk/include/um -imsvc $S/sdk/include/shared \
  keytest.cpp ../../mod/src/input.cpp ../../mod/src/input_win.cpp ../../mod/src/plat_win.cpp ../../mod/src/plat_common.cpp ../../mod/third_party/minhook/src/*.c ../../mod/third_party/minhook/src/hde/hde64.c /Fobuild/ /Febuild/keytest.exe /link /subsystem:console /libpath:$S/crt/lib/x86_64 /libpath:$S/sdk/lib/um/x86_64 /libpath:$S/sdk/lib/ucrt/x86_64 user32.lib kernel32.lib
ls -la build/keytest.exe
