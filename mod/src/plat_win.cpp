#ifdef _WIN32
#include "plat.h"
#include "input.h"
#include "../third_party/minhook/include/MinHook.h"
#include <cstdio>
static std::wstring wide(const std::string& s) { auto u = utf16(s); return std::wstring(u.begin(), u.end()); }
static MH_STATUS last = MH_OK;
namespace plat {
int64_t now() { LARGE_INTEGER l; QueryPerformanceCounter(&l); return l.QuadPart; }
int64_t freq() { static int64_t f = [] { LARGE_INTEGER l; QueryPerformanceFrequency(&l); return l.QuadPart; }(); return f; }
uint64_t ms() { return GetTickCount64(); }
std::string env(const char* n) { char b[2048]; DWORD k = GetEnvironmentVariableA(n, b, sizeof b); return k && k < sizeof b ? std::string(b, k) : ""; }
std::string gameDir() { static std::string d = [] { wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH); std::string s = utf8((char16_t*)p, wcslen(p)); return s.substr(0, s.rfind('\\') + 1); }(); return d; }
std::string assembly() { return gameDir() + "GameAssembly.dll"; }
std::string read(const std::string& p) { std::string r; FILE* f = _wfopen(wide(p).c_str(), L"rb"); if (!f) return r; char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f))) r.append(b, n); fclose(f); return r; }
bool write(const std::string& p, const std::string& d, bool a) { FILE* f = _wfopen(wide(p).c_str(), a ? L"ab" : L"wb"); if (!f) return false; bool ok = fwrite(d.data(), 1, d.size(), f) == d.size(); return fclose(f) == 0 && ok; }
std::string name() { return input::isWine() ? "Wine/Proton" : "Windows"; }
void* symbol(const char* n) { return (void*)GetProcAddress(GetModuleHandleW(L"GameAssembly.dll"), n); }
void* nearAlloc(void* t, size_t n) { for (uint64_t d = 0x4000000; d < 0x70000000; d += 0x10000) if (void* p = VirtualAlloc((void*)(((uint64_t)t - d) & ~0xFFFFull), n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) return p; return nullptr; }
bool patch(void* at, const void* b, size_t n) { DWORD o; if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &o)) return false; memcpy(at, b, n); VirtualProtect(at, n, o, &o); FlushInstructionCache(GetCurrentProcess(), at, n); return true; }
uint8_t* functionEnd(uint8_t* start) {                 // follow chained unwind entries to the real end of the function
  DWORD64 base; auto rf = RtlLookupFunctionEntry((DWORD64)start, &base, nullptr); if (!rf) return nullptr;
  for (;;) { auto nx = rf + 1; if (nx->BeginAddress - rf->EndAddress > 16) break; auto ui = (uint8_t*)(base + nx->UnwindData); if (!((ui[0] >> 3) & UNW_FLAG_CHAININFO)) break; rf = nx; }
  return (uint8_t*)(base + rf->EndAddress);
}
bool hotkey(int f) { static bool was; bool d = GetAsyncKeyState(VK_F1 + f - 1) & 0x8000; DWORD pid; GetWindowThreadProcessId(GetForegroundWindow(), &pid); bool hit = d && !was && pid == GetCurrentProcessId(); was = d; return hit; }
bool hookCreate(void* t, void* d, void** o) { static bool init = MH_Initialize() == MH_OK; (void)init; return (last = MH_CreateHook(t, d, o)) == MH_OK; }
bool hookEnable(void* t) { return (last = MH_EnableHook(t)) == MH_OK; }
bool hookEnableAll() { return (last = MH_EnableHook(MH_ALL_HOOKS)) == MH_OK; }
void hookRemoveAll() { MH_RemoveHook(MH_ALL_HOOKS); }
const char* hookError() { return MH_StatusToString(last); }
}
#endif
