#if !defined(_WIN32) && !defined(__ANDROID__)
#include "plat.h"
#include "input_state.h"
#include <cstdio>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#ifdef __APPLE__
#else
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#endif
namespace input {
static std::atomic<bool> focus{true}; static std::atomic<bool> keys[768]; static std::atomic<int> pressed{0};   // pressed: last F key that went down
void setFocused(bool on) { focus = on; } bool isWine() { return false; } void changed() {}
bool keyDown(int c) { return c >= 0 && c < 768 && keys[c]; }
static int fKey(int f) { return f <= 10 ? 58 + f : 76 + f; }   // F1..F10 = 59..68, F11 = 87, F12 = 88
bool hotkey(int f) { int c = fKey(f); return pressed.compare_exchange_strong(c, 0); }
static void key(int code, bool d, int64_t t) {
  if (code < 0 || code >= 768 || (d && !focus)) return; if (keys[code] == d) return; keys[code] = d;
  if (d && ((code >= 59 && code <= 68) || code == 87 || code == 88)) pressed = code;
  if (active) keyEv(code, d, t);
}

#ifdef __APPLE__
// macOS: every event the app receives carries the time the hardware event happened, even if the app gets to it later.
// Watching the app's own events needs no special permission.
typedef void* id; typedef void* SEL; static void *msgSend; static SEL (*selName)(const char*);
struct Desc { unsigned long reserved, size; }; struct Block { void* isa; int flags, reserved; id (*invoke)(Block*, id); Desc* desc; };
extern "C" void* _NSConcreteGlobalBlock[32];
template <class R> static R send(id o, const char* s) { return ((R (*)(id, SEL))msgSend)(o, selName(s)); }
static id onEvent(Block*, id e) {
  auto type = send<unsigned long>(e, "type"); int64_t t = (int64_t)(send<double>(e, "timestamp") * 1e9), n = plat::now(); if (t > n || n - t > 1000000000ll) t = n;
  auto btn = [&](bool d) { long b = send<long>(e, "buttonNumber"); if (b < 5 && (!d || focus) && active) mouseBtn((int)b, d, t); };
  switch (type) {
    case 10: if (!send<signed char>(e, "isARepeat")) key(macToLinux(send<unsigned short>(e, "keyCode")), true, t); break;
    case 11: key(macToLinux(send<unsigned short>(e, "keyCode")), false, t); break;
    case 12: { int k = send<unsigned short>(e, "keyCode"); auto f = send<unsigned long>(e, "modifierFlags"); static const int M[][2] = {{56, 2}, {60, 4}, {59, 1}, {62, 0x2000}, {58, 0x20}, {61, 0x40}, {55, 8}, {54, 0x10}, {57, 0x10000}}; for (auto& m : M) if (m[0] == k) key(macToLinux(k), f & m[1], t); break; }
    case 1: case 3: case 25: btn(true); break; case 2: case 4: case 26: btn(false); break;
  }
  return e;
}
void start() {
  static Desc d = {0, sizeof(Block)}; static Block b = {_NSConcreteGlobalBlock, 1 << 28, 0, onEvent, &d}; void* lib = dlopen("/usr/lib/libobjc.A.dylib", RTLD_NOW); msgSend = lib ? dlsym(lib, "objc_msgSend") : nullptr; selName = lib ? (SEL (*)(const char*))dlsym(lib, "sel_registerName") : nullptr; auto cls = lib ? (id (*)(const char*))dlsym(lib, "objc_getClass") : nullptr;
  id c = msgSend && selName && cls ? cls("NSEvent") : nullptr, m = c ? ((id (*)(id, SEL, unsigned long long, void*))msgSend)(c, selName("addLocalMonitorForEventsMatchingMask:handler:"), 0x6001C1Eull, &b) : nullptr;
  back = m ? "macOS events with hardware times" : "none"; logf("input backend: %s", back.c_str());
}
#else
// Linux, precise: the kernel's own timestamps, on the clock the mod uses.
static int evLoop(int fd, int id) {
  input_event e[64]; ssize_t n; while ((n = read(fd, e, sizeof e)) > 0) for (int i = 0; i < n / (ssize_t)sizeof e[0]; i++) if (e[i].type == EV_KEY && e[i].value != 2) key(e[i].code, e[i].value == 1, e[i].input_event_sec * 1000000000ll + e[i].input_event_usec * 1000ll);
  close(fd); logf("input device event%d disconnected", id); return 0;
}
static int openEvdev() {
  int found = 0; for (int i = 0; i < 64; i++) { char p[32]; snprintf(p, 32, "/dev/input/event%d", i); int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) continue; unsigned long bits[KEY_MAX / 64 + 1] = {}; int clk = CLOCK_MONOTONIC;
    auto has = [&](int c) { return bits[c / 64] >> (c % 64) & 1; };
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof bits), bits) < 0 || !(has(KEY_SPACE) || has(KEY_A) || has(BTN_LEFT)) || ioctl(fd, EVIOCSCLOCKID, &clk) < 0) { close(fd); continue; }
    found++; std::thread(evLoop, fd, i).detach(); }
  return found;
}
// Linux, without access to the devices: raw X11 events on a connection of our own, timed when they arrive.
struct Cookie { int type; unsigned long serial; int send; void* dpy; int ext, evtype; unsigned cookie; void* data; }; struct Raw { int type; unsigned long serial; int send; void* dpy; int ext, evtype; unsigned long time; int dev, src, detail, flags; }; struct Mask { int dev, len; unsigned char* mask; };
static bool x11() {
  auto X = dlopen("libX11.so.6", RTLD_NOW), I = dlopen("libXi.so.6", RTLD_NOW); if (!X || !I) return false;
#define S(l, r, n, a) auto n = (r(*) a)dlsym(l, #n); if (!n) return false;
  S(X, void*, XOpenDisplay, (const char*)) S(X, unsigned long, XDefaultRootWindow, (void*)) S(X, int, XQueryExtension, (void*, const char*, int*, int*, int*)) S(X, int, XNextEvent, (void*, void*)) S(X, int, XGetEventData, (void*, void*)) S(X, void, XFreeEventData, (void*, void*)) S(X, int, XSync, (void*, int))
  S(I, int, XIQueryVersion, (void*, int*, int*)) S(I, int, XISelectEvents, (void*, unsigned long, Mask*, int))
#undef S
  void* d = XOpenDisplay(nullptr); int op, ev, er, ma = 2, mi = 2; if (!d || !XQueryExtension(d, "XInputExtension", &op, &ev, &er) || XIQueryVersion(d, &ma, &mi)) return false;
  static unsigned char bits[4]; for (int e : {13, 14, 15, 16}) bits[e >> 3] |= 1 << (e & 7); Mask m = {1, sizeof bits, bits}; XISelectEvents(d, XDefaultRootWindow(d), &m, 1); XSync(d, 0);
  std::thread([=] { union { Cookie c; long pad[24]; } e; static const int BTN[] = {0, 0, 2, 1, -1, -1, -1, -1, 4, 3};
    for (;;) { XNextEvent(d, &e); int64_t t = plat::now(); if (e.c.type != 35 || e.c.ext != op || !XGetEventData(d, &e.c)) continue; auto r = (Raw*)e.c.data; bool down = e.c.evtype == 13 || e.c.evtype == 15;
      if (e.c.evtype <= 14) { if (!(r->flags & 1 << 16)) key(r->detail - 8, down, t); } else if (r->detail < 10 && BTN[r->detail] >= 0 && active && (!down || focus)) mouseBtn(BTN[r->detail], down, t);
      XFreeEventData(d, &e.c); } }).detach();
  return true;
}
void start() {
  int n = openEvdev(); back = n ? "Linux devices, microsecond timestamps (" + std::to_string(n) + " devices)" : x11() ? "X11 raw events" : "none, the game's own input is used"; logf("input backend: %s", back.c_str());
}
#endif
}
#endif
