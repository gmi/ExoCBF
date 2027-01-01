// Tests how the mod times key presses on Windows, without the game. Opens a small window that reads the keyboard as raw input like Unity does, presses
// keys at random moments and compares the times.   keytest.exe   (build: tests/win/build.sh, needs no installation; do not touch the keyboard for 20 seconds)
#define _CRT_SECURE_NO_WARNINGS
#include <atomic>
#include <functional>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cmath>
#include <random>
#include <algorithm>
#include "../../mod/src/plat.h"
#include "../../mod/src/input.h"
void logf(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); puts(""); }
static std::atomic<int> hookCalls{0}, rawCount{0}; static std::atomic<bool> stop{false};
static LRESULT CALLBACK wnd(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_INPUT) rawCount++; return DefWindowProcW(h, m, w, l); }
static LRESULT CALLBACK hookProc(int c, WPARAM w, LPARAM l) { if (c == HC_ACTION) hookCalls++; return CallNextHookEx(nullptr, c, w, l); }
static void key(WORD sc, bool down) { INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wScan = sc; i.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0 : KEYEVENTF_KEYUP); SendInput(1, &i, sizeof i); }
int main() {
  WNDCLASSW c{}; c.lpfnWndProc = wnd; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"cbfinput"; RegisterClassW(&c);
  HWND h = CreateWindowExW(WS_EX_TOPMOST, L"cbfinput", L"ExoCBF input test, please wait", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 500, 200, nullptr, nullptr, c.hInstance, nullptr); SetForegroundWindow(h); SetFocus(h);
  RAWINPUTDEVICE r[2] = {{1, 6, 0, h}, {1, 2, 0, h}}; printf("raw input: %s, Wine: %s\n", RegisterRawInputDevices(r, 2, sizeof *r) ? "on" : "FAILED", input::isWine() ? "yes" : "no");
  std::thread([] { SetWindowsHookExW(WH_KEYBOARD_LL, hookProc, GetModuleHandleW(nullptr), 0); MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) {} }).detach();      // the old way, to see whether it works here
  input::start(); input::setBindings({{1, 1}, {1, 17}}); input::setActive(true); struct Sent { int64_t t; bool down; }; std::vector<Sent> sent; std::vector<Press> got; const int N = 400;
  std::thread([&] { Sleep(1500); std::mt19937 g(1); double f = (double)plat::freq(); auto until = [&](int64_t t) { while (plat::now() < t) if (t - plat::now() > f / 250) Sleep(1); };
    for (int i = 0; i < N; i++) { until(plat::now() + (int64_t)(f * (4 + g() % 36000 / 1000.0) / 1000)); WORD sc = i / 2 % 3 == 2 ? 0x2E : 0x39; bool d = i % 2 == 0; sent.push_back({plat::now(), d}); key(sc, d); } Sleep(200); stop = true; }).detach();
  while (!stop) { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(16); auto p = input::take(plat::now()); got.insert(got.end(), p.begin(), p.end()); }      // 60 pictures per second, like the game
  printf("window in front: %s\nraw input messages: %d, hook calls: %d of %d\n", GetForegroundWindow() == h ? "yes" : "NO", (int)rawCount, (int)hookCalls, N);
  printf("changes seen by the mod: %zu of %zu%s\n", got.size(), sent.size(), input::rate().c_str()); if (got.size() != sent.size()) return puts("FAILED"), 1;
  double sum = 0, worst = 0; int slots[8] = {}, wrong = 0; for (size_t i = 0; i < got.size(); i++) { double ms = (got[i].qpc - sent[i].t) * 1000.0 / plat::freq(); sum += ms; worst = std::max(worst, std::fabs(ms)); wrong += got[i].down != sent[i].down; slots[(int)std::fmod(got[i].qpc * 480.0 / plat::freq(), 8)]++; }
  printf("delay: average %.2f ms, worst %.2f ms, wrong direction %d\nmoments of a 60 Hz step:", sum / got.size(), worst, wrong); for (int s : slots) printf(" %d", s); bool ok = !wrong && sum / got.size() < 2.1; puts(ok ? "\nall good" : "\nFAILED"); return !ok;
}
