#ifdef _WIN32
#include "plat.h"
#include "input_state.h"
namespace input {
static std::atomic<int> evdevs{0}; static DWORD hookThread; static HHOOK hk, hm; constexpr UINT MSG_UPDATE = WM_APP + 1;
bool isWine() { static bool w = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr; return w; }
static bool focused() { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }
static HANDLE wake;
void changed() { if (hookThread) PostThreadMessageW(hookThread, MSG_UPDATE, 0, 0); if (wake) SetEvent(wake); }
void setFocused(bool) {} bool hotkey(int) { return false; } bool keyDown(int) { return false; }

// ---- hooks: the fallback under Wine ---------------------------------------------------------------------------
// Only under Wine. Real Windows often does not call a hook for a program that also reads the keyboard as raw input, and Unity does that. There the
// keys are checked instead, see below. The callback is delayed until the game pumps X11/Wayland events, but the event carries the server's millisecond time.
static int64_t hookTime(DWORD ms) {
  int64_t n = plat::now();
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

// ---- Windows: ask for the state of the keys 1000 to 2000 times per second, more often than the 480 Hz grid ---
// The state is the one Windows keeps for all programs. It changes as soon as the driver reports the key, whatever the game is doing.
static std::atomic<HKL> layout{nullptr};
static bool keyIsDown(const Binding& b) {
  int vk = 0;
  if (b.type == 1) {                                     // Unity's keys are places on the keyboard: on a French one its "Q" is the key that types an A
    int sc = unityToPs2(b.code); vk = sc > 0 ? (int)MapVirtualKeyExW(sc, MAPVK_VSC_TO_VK_EX, layout) : 0; if (!vk) vk = unityToVk(b.code);
  } else if (b.type == 2 && b.code >= 0 && b.code < 5) { bool swap = GetSystemMetrics(SM_SWAPBUTTON) != 0; vk = b.code == 0 ? (swap ? VK_RBUTTON : VK_LBUTTON) : b.code == 1 ? (swap ? VK_LBUTTON : VK_RBUTTON) : b.code == 2 ? VK_MBUTTON : b.code == 3 ? VK_XBUTTON2 : VK_XBUTTON1; }
  return vk && (GetAsyncKeyState(vk) & 0x8000);
}
static void pollLoop() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); HANDLE t = CreateWaitableTimerExW(nullptr, nullptr, 2 /* high resolution, Windows 10 1803 */, TIMER_ALL_ACCESS);
  for (;;) {
    if (!active) { WaitForSingleObject(wake, 200); layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr)); continue; }
    poll(focused(), keyIsDown);
    LARGE_INTEGER d; d.QuadPart = -5000; if (t && SetWaitableTimer(t, &d, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(t, 20); else Sleep(1);      // 0.5 ms. Unity has already set the system's timer to 1 ms
  }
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
  bool check = !isWine();
#ifdef CBF_SELFTEST
  check |= plat::env("EXO_CBF_INPUT") == "check";
#endif
  if (!check) openEvdev();
  back = evdevs ? "Linux evdev, microsecond timestamps (" + std::to_string(evdevs) + " devices)" : check ? "Windows key state" : "Wine hook, 1 ms timestamps";
  if (check) { wake = CreateEventW(nullptr, FALSE, FALSE, nullptr); std::thread(pollLoop).detach(); } else std::thread(hookLoop).detach(); logf("input backend: %s", back.c_str());
}
}
#endif
