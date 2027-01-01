#ifdef __ANDROID__
#include "android.h"
#include "arm64.h"
#include "input.h"
#include "plat.h"
#include <android/log.h>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <map>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static void* ga; static std::string dir, libs, assemblyPath; static const char* err = ""; static JavaVM* jvm;
void platStart(void* gameAssembly, const std::string& assembly) { ga = gameAssembly; assemblyPath = assembly; }

namespace android {
void start(JavaVM* vm) {
  jvm = vm; Dl_info i = {}; dladdr((void*)start, &i); libs = i.dli_fname ? i.dli_fname : ""; libs = libs.substr(0, libs.rfind('/') + 1);
  std::string pkg = plat::read("/proc/self/cmdline"); pkg = pkg.substr(0, pkg.find('\0')); pkg = pkg.substr(0, pkg.find(':'));
#ifdef CBF_SELFTEST                                     // test builds: a folder the PC can read, and settings from a file there
  dir = "/sdcard/Android/data/" + pkg + "/files"; mkdir(dir.c_str(), 0770); dir += "/exocbf/"; mkdir(dir.c_str(), 0770); std::string f = plat::read(dir + "env.txt"), l; for (char c : f + "\n") if (c != '\n') l += c; else { size_t q = l.find('='); if (q != std::string::npos) setenv(l.substr(0, q).c_str(), l.substr(q + 1).c_str(), 1); l.clear(); } return;
#endif
  dir = "/data/user/" + std::to_string(getuid() / 100000) + "/" + pkg + "/files"; mkdir(dir.c_str(), 0771); dir += "/exocbf"; mkdir(dir.c_str(), 0700); dir += "/";
}
std::string libDir() { return libs; }
bool openInstaller() {
  JNIEnv* e = env(); if (!e || e->PushLocalFrame(16)) return false; bool ok = false;
  [&] { auto AT = e->FindClass("android/app/ActivityThread"); if (!AT) return; auto app = e->CallStaticObjectMethod(AT, e->GetStaticMethodID(AT, "currentApplication", "()Landroid/app/Application;")); if (!app || e->ExceptionCheck()) return;
    auto I = e->FindClass("android/content/Intent"); auto in = e->NewObject(I, e->GetMethodID(I, "<init>", "()V")); e->CallObjectMethod(in, e->GetMethodID(I, "setClassName", "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;"), e->NewStringUTF("exocbf.installer"), e->NewStringUTF("exocbf.installer.Main")); e->CallObjectMethod(in, e->GetMethodID(I, "addFlags", "(I)Landroid/content/Intent;"), 0x10000000);
    auto C = e->FindClass("android/content/Context"); e->CallVoidMethod(app, e->GetMethodID(C, "startActivity", "(Landroid/content/Intent;)V"), in); ok = !e->ExceptionCheck(); }();
  if (e->ExceptionCheck()) e->ExceptionClear(); e->PopLocalFrame(nullptr); return ok;
}
JNIEnv* env() { JNIEnv* e = nullptr; if (jvm->GetEnv((void**)&e, JNI_VERSION_1_6) != JNI_OK) jvm->AttachCurrentThread(&e, nullptr); return e; }
}

namespace plat {
int64_t now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }   // the clock of Android's input events
int64_t freq() { return 1000000000ll; }
uint64_t ms() { return now() / 1000000; }
std::string env(const char* n) { auto v = getenv(n); return v ? v : ""; }
std::string gameDir() { return dir; }
std::string assembly() { return assemblyPath; }
std::string read(const std::string& p) { std::string r; FILE* f = fopen(p.c_str(), "rb"); if (!f) return r; char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f))) r.append(b, n); fclose(f); return r; }
bool write(const std::string& p, const std::string& d, bool a) {
  if (p.size() > 7 && !p.compare(p.size() - 7, 7, "cbf.log")) __android_log_write(ANDROID_LOG_INFO, "ExoCBF", d.c_str());
  FILE* f = fopen(p.c_str(), a ? "ab" : "wb"); if (!f) return false; bool ok = fwrite(d.data(), 1, d.size(), f) == d.size(); return fclose(f) == 0 && ok; }
std::string name() { return "Android"; }
void* symbol(const char* n) { return dlsym(ga, n); }

// A jump instruction reaches 128 MB. Everything that is called from patched code lives in memory that close to it.
constexpr int64_t REACH = 0x7000000;
static bool close_(void* a, void* b) { int64_t d = (char*)a - (char*)b; return d > -REACH && d < REACH; }
static void* near_(void* t, size_t n, int prot) {
  for (int64_t d = 0x100000; d < REACH; d += 0x100000) for (int s : {-1, 1}) { void* p = mmap((void*)(((uint64_t)t + s * d) & ~0xFFFFull), n, prot, MAP_PRIVATE | MAP_ANON, -1, 0); if (p == MAP_FAILED) return nullptr; if (close_(p, t) && close_((char*)p + n, t)) return p; munmap(p, n); }
  return nullptr;
}
static uint32_t* pool; static size_t used, cap;        // 32-bit words
static uint32_t* room(void* t, size_t words) {
  if (used + words > cap || !close_(pool, t)) { pool = (uint32_t*)near_(t, 65536, PROT_READ | PROT_WRITE | PROT_EXEC); used = 0; cap = pool ? 16384 : 0; if (!pool) { err = "no memory near the game code"; return nullptr; } }
  auto p = pool + used; used += words; return p;
}
void* nearAlloc(void* t, size_t n) { return room(t, (n + 3) / 4); }          // next to the code that reads it
bool patch(void* at, const void* b, size_t n) {
  uintptr_t ps = sysconf(_SC_PAGESIZE), a = (uintptr_t)at & ~(ps - 1), e = ((uintptr_t)at + n + ps - 1) & ~(ps - 1);
  if (mprotect((void*)a, e - a, PROT_READ | PROT_WRITE | PROT_EXEC) && mprotect((void*)a, e - a, PROT_READ | PROT_WRITE)) return false;
  memcpy(at, b, n); bool ok = !mprotect((void*)a, e - a, PROT_READ | PROT_EXEC); __builtin___clear_cache((char*)at, (char*)at + n); return ok;
}
bool write64(void* at, void* v) { uintptr_t ps = sysconf(_SC_PAGESIZE), a = (uintptr_t)at & ~(ps - 1); if (mprotect((void*)a, ps, PROT_READ | PROT_WRITE)) return false; *(void**)at = v; return true; }
static uint32_t branch(const void* from, const void* to) { return 0x14000000 | (uint32_t)(((const char*)to - (const char*)from) >> 2 & 0x3FFFFFF); }
// Replaces one instruction that loads a constant with a load of our own copy of it: jump to a stub, load into the same register, jump back.
bool loadFrom(uint32_t* at, const void* value, int bytes) {
  auto s = room(at, 2); if (!s) return false; int64_t d = (const char*)value - (char*)s; if (d < -0xFFFFC || d > 0xFFFFC || d & 3) { err = "constant too far away"; return false; }
  s[0] = (bytes == 8 ? 0x5C000000 : 0x1C000000) | (uint32_t)(d >> 2 & 0x7FFFF) << 5 | (*at & 31); s[1] = branch(s + 1, at + 1); __builtin___clear_cache((char*)s, (char*)(s + 2));
  uint32_t b = branch(at, s); return patch(at, &b, 4);
}
struct H { uint32_t jump; bool on; }; static std::map<void*, H> hooks;
bool hookCreate(void* t, void* d, void** o) {
  if (hooks.count(t)) { err = "already hooked"; return false; }
  auto p = room(t, 16); if (!p) return false; arm64::jump(p, (uint64_t)d); auto tr = p + 4, e = arm64::move((uint32_t*)t, tr); if (!e) { err = "unsupported function start"; return false; }
  arm64::jump(e, (uint64_t)t + 4); __builtin___clear_cache((char*)p, (char*)(p + 16)); hooks[t] = {branch(t, p), false}; if (o) *o = tr; return true;
}
bool hookEnable(void* t) { auto i = hooks.find(t); if (i == hooks.end()) return false; if (!i->second.on) { i->second.on = patch(t, &i->second.jump, 4); if (!i->second.on) err = "the system does not allow changing the game code"; } return i->second.on; }
bool hookEnableAll() { for (auto& [t, h] : hooks) if (!hookEnable(t)) return false; return true; }
void hookRemoveAll() { for (auto i = hooks.begin(); i != hooks.end();) i = i->second.on ? std::next(i) : hooks.erase(i); }
const char* hookError() { return err; }
bool replaceSelf(const std::string&) { return false; } void cleanOld() {}            // phones: the ExoCBF app does this
bool hotkey(int) { return false; }                     // phones use the switch in the settings
}
#endif
