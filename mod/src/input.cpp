#include "input.h"
#include "plat.h"
#include "input_state.h"
#include <algorithm>

namespace input {
std::mutex mx; std::vector<Binding> binds; std::atomic<bool> active{false}; std::string back = "none";
static std::deque<Press> q; static std::vector<char> down_; static std::atomic<int64_t> last{0};

// Unity InputSystem.Key -> {Windows virtual key, Linux evdev code, macOS key code}
// (numbers instead of names, so the table works on every system)
struct K { int unity, vk, ev, mac; };
static const K KEYS[] = {
  {1,0x20,57,49}, {2,0x0D,28,36}, {3,0x09,15,48}, {4,0xC0,41,50}, {5,0xDE,40,39}, {6,0xBA,39,41}, {7,0xBC,51,43}, {8,0xBE,52,47},
  {9,0xBF,53,44}, {10,0xDC,43,42}, {11,0xDB,26,33}, {12,0xDD,27,30}, {13,0xBD,12,27}, {14,0xBB,13,24}, {15,0x41,30,0}, {16,0x42,48,11},
  {17,0x43,46,8}, {18,0x44,32,2}, {19,0x45,18,14}, {20,0x46,33,3}, {21,0x47,34,5}, {22,0x48,35,4}, {23,0x49,23,34}, {24,0x4A,36,38},
  {25,0x4B,37,40}, {26,0x4C,38,37}, {27,0x4D,50,46}, {28,0x4E,49,45}, {29,0x4F,24,31}, {30,0x50,25,35}, {31,0x51,16,12}, {32,0x52,19,15},
  {33,0x53,31,1}, {34,0x54,20,17}, {35,0x55,22,32}, {36,0x56,47,9}, {37,0x57,17,13}, {38,0x58,45,7}, {39,0x59,21,16}, {40,0x5A,44,6},
  {41,0x31,2,18}, {42,0x32,3,19}, {43,0x33,4,20}, {44,0x34,5,21}, {45,0x35,6,23}, {46,0x36,7,22}, {47,0x37,8,26}, {48,0x38,9,28},
  {49,0x39,10,25}, {50,0x30,11,29}, {51,0xA0,42,56}, {52,0xA1,54,60}, {53,0xA4,56,58}, {54,0xA5,100,61}, {55,0xA2,29,59}, {56,0xA3,97,62},
  {57,0x5B,125,55}, {58,0x5C,126,54}, {59,0x5D,127,110}, {60,0x1B,1,53}, {61,0x25,105,123}, {62,0x27,106,124}, {63,0x26,103,126}, {64,0x28,108,125},
  {65,0x08,14,51}, {66,0x22,109,121}, {67,0x21,104,116}, {68,0x24,102,115}, {69,0x23,107,119}, {70,0x2D,110,114}, {71,0x2E,111,117}, {72,0x14,58,57},
  {73,0x90,69,71}, {74,0x2C,99,-1}, {75,0x91,70,-1}, {76,0x13,119,-1}, {78,0x6F,98,75}, {79,0x6A,55,67}, {80,0x6B,78,69}, {81,0x6D,74,78},
  {82,0x6E,83,65}, {84,0x60,82,82}, {85,0x61,79,83}, {86,0x62,80,84}, {87,0x63,81,85}, {88,0x64,75,86}, {89,0x65,76,87}, {90,0x66,77,88},
  {91,0x67,71,89}, {92,0x68,72,91}, {93,0x69,73,92}, {94,0x70,59,122}, {95,0x71,60,120}, {96,0x72,61,99}, {97,0x73,62,118}, {98,0x74,63,96},
  {99,0x75,64,97}, {100,0x76,65,98}, {101,0x77,66,100}, {102,0x78,67,101}, {103,0x79,68,109}, {104,0x7A,87,103}, {105,0x7B,88,111}, {106,0xE2,86,10}};
static const int MOUSE_EV[5] = {0x110, 0x111, 0x112, 0x115, 0x116};     // left right middle forward(side order below) back
static const int MOUSE_EV_ALT[5] = {-1, -1, -1, 0x114, 0x113};          // most mice report side buttons as BTN_EXTRA / BTN_SIDE

static bool anyDown(bool mouse) { for (size_t i = 0; i < binds.size(); i++) if (down_[i] && (mouse || binds[i].type != 2)) return true; return false; }
// caller holds mx. One jump state from all bindings, exactly like the game's own "jump or jumpAlt" check.
static void change(size_t i, bool d, int64_t t) {
  if (down_[i] == (char)d) return;
  bool before = anyDown(true); down_[i] = d; bool after = anyDown(true);
  if (before != after && active) { q.push_back({t, after, binds[i].type == 2}); if (q.size() > 4096) q.pop_front(); last = t; }
}
void keyVk(int vk, bool d, int64_t t) {
  std::lock_guard l(mx);
  for (size_t i = 0; i < binds.size(); i++) if (binds[i].type == 1) for (auto& k : KEYS) if (k.unity == binds[i].code && k.vk == vk) change(i, d, t);
}
void keyEv(int code, bool d, int64_t t) {
  std::lock_guard l(mx);
  for (size_t i = 0; i < binds.size(); i++) {
    if (binds[i].type == 1) { for (auto& k : KEYS) if (k.unity == binds[i].code && (k.ev == code || (k.unity == 2 && code == 28))) change(i, d, t); }
    else if (binds[i].type == 2 && binds[i].code < 5 && (MOUSE_EV[binds[i].code] == code || MOUSE_EV_ALT[binds[i].code] == code)) change(i, d, t);
  }
}
void mouseBtn(int b, bool d, int64_t t) {
  std::lock_guard l(mx); for (size_t i = 0; i < binds.size(); i++) if (binds[i].type == 2 && binds[i].code == b) change(i, d, t);
}

void poll(bool foc, bool (*down)(const Binding&)) {
  std::lock_guard l(mx); checks++;
  for (size_t i = 0; i < binds.size(); i++) { bool d = down(binds[i]); if (d != (bool)down_[i] && (!d || foc)) change(i, d, plat::now()); }
}
std::atomic<unsigned> checks{0};
std::string rate() {
  static unsigned n0; static int64_t t0; unsigned n = checks; int64_t t = plat::now(); std::string r = t0 && n != n0 ? ", keys checked " + std::to_string((int64_t)(n - n0) * plat::freq() / std::max<int64_t>(1, t - t0)) + " times per second" : ""; n0 = n; t0 = t; return r;
}
int unityToPs2(int u) { for (auto& k : KEYS) if (k.unity == u) return k.ev <= 53 || k.ev == 57 || k.ev == 58 || k.ev == 86 ? k.ev : -1; return -1; }
int unityToVk(int u) { for (auto& k : KEYS) if (k.unity == u) return k.vk; return 0; }
std::string backend() { return back; }
void setBindings(const std::vector<Binding>& b) {
  std::lock_guard l(mx);
  bool same = b.size() == binds.size() && std::equal(b.begin(), b.end(), binds.begin(), [](auto& x, auto& y) { return x.type == y.type && x.code == y.code; });
  if (!same) { binds = b; down_.assign(b.size(), 0); q.clear(); changed(); }
}
void setActive(bool on) {
  if (active == on) return;
  active = on; { std::lock_guard l(mx); q.clear(); std::fill(down_.begin(), down_.end(), 0); }
  changed();
}
std::vector<Press> take(int64_t t) { std::lock_guard l(mx); std::vector<Press> r; while (!q.empty() && q.front().qpc <= t) { r.push_back(q.front()); q.pop_front(); } return r; }
bool held(bool m) { std::lock_guard l(mx); return anyDown(m); }
int64_t lastEvent() { return last; }
int macToLinux(int code) { for (auto& k : KEYS) if (k.mac == code) return k.ev; return -1; }
int vkToLinux(int vk) { for (auto& k : KEYS) if (k.vk == vk) return k.ev; return -1; }
}
