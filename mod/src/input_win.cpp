#ifdef _WIN32
#include "plat.h"
#include "input_state.h"
namespace input {
static std::atomic<int> evdevs{0}; static DWORD hookThread; static HHOOK hk, hm; constexpr UINT MSG_UPDATE = WM_APP + 1;
bool isWine() { static bool w = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr; return w; }
static bool focused() { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }
void changed() { if (hookThread) PostThreadMessageW(hookThread, MSG_UPDATE, 0, 0); }
void setFocused(bool) {} bool hotkey(int) { return false; } bool keyDown(int) { return false; }

// ---- hooks: Windows, and the fallback under Wine -----------------------------------------------------------
// On Windows the callback runs as soon as the driver delivers the event, so "now" is the event time. Under Wine the
// callback is delayed until the game pumps X11/Wayland events, but the event carries the server's millisecond time.
static int64_t hookTime(DWORD ms) {
  int64_t n = plat::now(); if (!isWine()) return n;
  DWORD age = GetTickCount() - ms; return age < 1000 ? n - (int64_t)age * plat::freq() / 1000 : n;
}
static LRESULT CALLBACK kbProc(int c, WPARAM w, LPARAM l) {
  if (c == HC_ACTION && active && !evdevs) { auto k = (KBDLLHOOKSTRUCT*)l; bool d = w == WM_KEYDOWN || w == WM_SYSKEYDOWN; if (!d || focused()) keyVk(k->vkCode, d, hookTime(k->time)); }
  return CallNextHookEx(nullptr, c, w, l);
}
static LRESULT CALLBACK msProc(int c, WPARAM w, LPARAM l) {
  if (c == HC_ACTION && w != WM_MOUSEMOVE && active && !evdevs) {
    auto m = (MSLLHOOKSTRUCT*)l; int b = -1; bool d = false;
    switch (w) { case WM_LBUTTONDOWN: d = true; [[fallthrough]]; case WM_LBUTTONUP: b = 0; break; case WM_RBUTTONDOWN: d = true; [[fallthrough]]; case WM_RBUTTONUP: b = 1; break;
      case WM_MBUTTONDOWN: d = true; [[fallthrough]]; case WM_MBUTTONUP: b = 2; break;
      case WM_XBUTTONDOWN: d = true; [[fallthrough]]; case WM_XBUTTONUP: b = HIWORD(m->mouseData) == XBUTTON2 ? 3 : 4; break; }
    if (b >= 0 && (!d || focused())) mouseBtn(b, d, hookTime(m->time));
  }
  return CallNextHookEx(nullptr, c, w, l);
}
static void hookLoop() {
  hookThread = GetCurrentThreadId(); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);
  auto update = [] {                                   // hooks exist only while needed, so nothing is slowed down in menus
    bool on = active && !evdevs, mouse = false; { std::lock_guard l(mx); for (auto& b : binds) mouse |= b.type == 2; }
    if (on && !hk) hk = SetWindowsHookExW(WH_KEYBOARD_LL, kbProc, GetModuleHandleW(nullptr), 0);
    if (!on && hk) { UnhookWindowsHookEx(hk); hk = nullptr; }
    if (on && mouse && !hm) hm = SetWindowsHookExW(WH_MOUSE_LL, msProc, GetModuleHandleW(nullptr), 0);
    if ((!on || !mouse) && hm) { UnhookWindowsHookEx(hm); hm = nullptr; }
  };
  update();
  while (GetMessageW(&m, nullptr, 0, 0) > 0) if (m.message == MSG_UPDATE) update();
}

// ---- evdev: Linux kernel timestamps (microseconds), read through Wine's unix path ----------------------------
struct EvTime { int64_t sec, usec; uint16_t type, code; int32_t value; };
static int64_t realToQpc(int64_t us) {                 // CLOCK_REALTIME -> QPC, re-measured every second
  static thread_local int64_t offs = 0, last = 0; int64_t n = plat::now();
  if (!last || n - last > plat::freq()) { FILETIME f; GetSystemTimePreciseAsFileTime(&f); n = plat::now();
    offs = n - (int64_t)((((uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime) - 116444736000000000ull) / 10.0 * (plat::freq() / 1e6)); last = n; }
  return (int64_t)(us * (plat::freq() / 1e6)) + offs;
}
static void evLoop(HANDLE h, int id) {
  EvTime e[64]; DWORD got;
  while (ReadFile(h, e, sizeof e, &got, nullptr) && got) {
    if (!active) continue;
    bool foc = focused();
    for (DWORD i = 0; i < got / sizeof(EvTime); i++) if (e[i].type == 1 && e[i].value != 2 && (foc || !e[i].value)) keyEv(e[i].code, e[i].value == 1, realToQpc(e[i].sec * 1000000 + e[i].usec));
  }
  CloseHandle(h); logf("input device event%d disconnected", id);
}
static void openEvdev() {
  for (int i = 0; i < 64; i++) {
    std::wstring p = L"\\\\?\\unix\\dev\\input\\event" + std::to_wstring(i);
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) continue;
    evdevs++; std::thread(evLoop, h, i).detach();
  }
}

void start() {
  if (isWine()) openEvdev();
  back = evdevs ? "Linux evdev, microsecond timestamps (" + std::to_string(evdevs) + " devices)" : isWine() ? "Wine hook, 1 ms timestamps" : "Windows low-level hook";
  std::thread(hookLoop).detach(); logf("input backend: %s", back.c_str());
}
}
#endif
