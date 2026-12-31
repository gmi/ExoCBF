// version.dll proxy: Unity loads version.dll from the game folder, we forward every export to the real one.
#include <windows.h>
#define FNS(X) X(GetFileVersionInfoA) X(GetFileVersionInfoByHandle) X(GetFileVersionInfoExA) X(GetFileVersionInfoExW) \
  X(GetFileVersionInfoSizeA) X(GetFileVersionInfoSizeExA) X(GetFileVersionInfoSizeExW) X(GetFileVersionInfoSizeW) \
  X(GetFileVersionInfoW) X(VerFindFileA) X(VerFindFileW) X(VerInstallFileA) X(VerInstallFileW) X(VerLanguageNameA) \
  X(VerLanguageNameW) X(VerQueryValueA) X(VerQueryValueW)
#define DEF(n) extern "C" { void* real_##n = nullptr; __attribute__((naked)) void proxy_##n() { __asm__ volatile("jmp *real_" #n "(%rip)"); } }
FNS(DEF)
bool loadRealVersionDll() {
  wchar_t p[MAX_PATH]; GetSystemDirectoryW(p, MAX_PATH); lstrcatW(p, L"\\version.dll");
  HMODULE m = LoadLibraryW(p); if (!m) return false;
#define GET(n) real_##n = (void*)GetProcAddress(m, #n);
  FNS(GET)
  return true;
}
