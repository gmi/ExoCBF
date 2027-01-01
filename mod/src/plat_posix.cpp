#if !defined(_WIN32) && !defined(__ANDROID__)
#include "plat.h"
#include "input.h"
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <map>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach-o/dyld.h>
#endif
#include "shim/windows.h"
extern "C" {
#include "../third_party/minhook/src/trampoline.h"
#include "../third_party/minhook/src/buffer.h"
BOOL IsExecutableAddress(LPVOID) { return TRUE; }
}
#include "../third_party/minhook/src/hde/hde64.h"
static void* ga; static std::string dir, assemblyPath; static const char* err = "";
void platStart(void* gameAssembly, const std::string& assembly, const std::string& settings) { ga = gameAssembly; assemblyPath = assembly; dir = settings; }

namespace plat {
int64_t now() { timespec t;
#ifdef __APPLE__
  clock_gettime(CLOCK_UPTIME_RAW, &t);                   // the clock of event timestamps on macOS
#else
  clock_gettime(CLOCK_MONOTONIC, &t);
#endif
  return t.tv_sec * 1000000000ll + t.tv_nsec; }
int64_t freq() { return 1000000000ll; }
uint64_t ms() { return now() / 1000000; }
std::string env(const char* n) { auto v = getenv(n); return v ? v : ""; }
std::string gameDir() { return dir; }
std::string assembly() { return assemblyPath; }
std::string read(const std::string& p) { std::string r; FILE* f = fopen(p.c_str(), "rb"); if (!f) return r; char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f))) r.append(b, n); fclose(f); return r; }
bool write(const std::string& p, const std::string& d, bool a) { FILE* f = fopen(p.c_str(), a ? "ab" : "wb"); if (!f) return false; bool ok = fwrite(d.data(), 1, d.size(), f) == d.size(); return fclose(f) == 0 && ok; }
std::string name() {
#ifdef __APPLE__
  return "macOS";
#else
  return "Linux";
#endif
}
void* symbol(const char* n) { return dlsym(ga, n); }
static void* map(void* hint, size_t n, int prot) { void* p = mmap(hint, n, prot, MAP_PRIVATE | MAP_ANON, -1, 0); return p == MAP_FAILED ? nullptr : p; }
static bool close_(void* a, void* b) { int64_t d = (char*)a - (char*)b; return d > -0x70000000ll && d < 0x70000000ll; }
static void* near_(void* t, size_t n, int prot) {      // the kernel treats the address as a hint, so try many and keep the first that is close enough
  for (int64_t d = 0x1000000; d < 0x70000000; d += 0x1000000) for (int s : {-1, 1}) if (void* p = map((void*)(((uint64_t)t + s * d) & ~0xFFFFull), n, prot)) { if (close_(p, t)) return p; munmap(p, n); }
  return nullptr;
}
void* nearAlloc(void* t, size_t n) { return near_(t, n, PROT_READ | PROT_WRITE); }
bool patch(void* at, const void* b, size_t n) {
  uintptr_t ps = sysconf(_SC_PAGESIZE), a = (uintptr_t)at & ~(ps - 1), e = ((uintptr_t)at + n + ps - 1) & ~(ps - 1);
#ifdef __APPLE__
  if (vm_protect(mach_task_self(), a, e - a, FALSE, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY) != KERN_SUCCESS) return false;
  memcpy(at, b, n); return vm_protect(mach_task_self(), a, e - a, FALSE, VM_PROT_READ | VM_PROT_EXECUTE) == KERN_SUCCESS;
#else
  if (mprotect((void*)a, e - a, PROT_READ | PROT_WRITE | PROT_EXEC)) return false; memcpy(at, b, n); mprotect((void*)a, e - a, PROT_READ | PROT_EXEC); return true;
#endif
}
uint8_t* functionEnd(uint8_t* p) {                      // follow the code to the last return that no jump goes past
  uint8_t *far_ = p, *limit = p + 65536;
  while (p < limit) {
    hde64s h; unsigned n = hde64_disasm(p, &h); if ((h.flags & F_ERROR) || !n) return nullptr; uint8_t* nx = p + n; bool jcc = (h.opcode & 0xF0) == 0x70 || (h.opcode == 0x0F && (h.opcode2 & 0xF0) == 0x80), jmp = h.opcode == 0xE9 || h.opcode == 0xEB;
    if (jcc || jmp) { int64_t d = h.flags & F_IMM8 ? (int8_t)h.imm.imm8 : (int32_t)h.imm.imm32; uint8_t* t = nx + d; if (t > far_ && t < limit && (jcc || t - nx < 4096)) far_ = t; }
    bool stop = h.opcode == 0xC3 || h.opcode == 0xC2 || jmp || h.opcode == 0xCC || (h.opcode == 0x0F && h.opcode2 == 0x0B) || (h.opcode == 0xFF && h.modrm_reg == 4);
    p = nx; if (stop && p > far_) return p;
  }
  return nullptr;
}
struct H { uint8_t patch[5]; void* at; bool above, on; }; static std::map<void*, H> hooks; static uint8_t* pool; static size_t used, cap;
bool hookCreate(void* t, void* d, void** o) {
  if (hooks.count(t)) { err = "already hooked"; return false; }
  if (used + MEMORY_SLOT_SIZE > cap || !close_(pool, t)) { cap = 65536; used = 0; pool = (uint8_t*)near_(t, cap, PROT_READ | PROT_WRITE | PROT_EXEC); if (!pool) { cap = 0; err = "no memory near the game code"; return false; } }
  TRAMPOLINE c = {}; c.pTarget = t; c.pDetour = d; c.pTrampoline = pool + used;
  if (!CreateTrampolineFunction(&c)) { err = "unsupported function start"; return false; }
  used += MEMORY_SLOT_SIZE; H h = {}; h.above = c.patchAbove; h.at = h.above ? (uint8_t*)t - 5 : t; int32_t rel = (int32_t)((uint8_t*)c.pRelay - ((uint8_t*)h.at + 5)); h.patch[0] = 0xE9; memcpy(h.patch + 1, &rel, 4); hooks[t] = h; if (o) *o = c.pTrampoline; return true;
}
bool hookEnable(void* t) { auto i = hooks.find(t); if (i == hooks.end()) return false; if (i->second.on) return true; auto& h = i->second; bool ok = patch(h.at, h.patch, 5); if (ok && h.above) { uint8_t s[2] = {0xEB, 0xF9}; ok = patch(t, s, 2); } h.on = ok; if (!ok) err = "the system does not allow changing the game code"; return ok; }
bool hookEnableAll() { for (auto& [t, h] : hooks) if (!hookEnable(t)) return false; return true; }
void hookRemoveAll() { for (auto i = hooks.begin(); i != hooks.end();) i = i->second.on ? std::next(i) : hooks.erase(i); }
const char* hookError() { return err; }
static std::string self() { Dl_info i = {}; return dladdr((void*)self, &i) && i.dli_fname ? i.dli_fname : ""; }
bool replaceSelf(const std::string& d) {                // the running game keeps the old file until it closes
  std::string p = self(), n = p + ".new"; if (p.empty()) return false; if (!write(n, d) || read(n) != d || chmod(n.c_str(), 0755) || rename(n.c_str(), p.c_str())) { unlink(n.c_str()); return false; } return true;
}
void cleanOld() {}
bool hotkey(int f) { return input::hotkey(f); }
}
#endif
