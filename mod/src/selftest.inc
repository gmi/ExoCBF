// Only in test builds (build.sh with SELFTEST=1). Opens built-in levels in the real play screen of a headless game, without
// Steam or login, and plays a prepared list of presses. EXO_CBF_SELFTEST = path of a text file:
//   level <id> <version> / <tick> <frac> <down> ... / end      (several levels can follow each other)
namespace selftest {
#ifdef _WIN32
static int keyState(int vk) { return GetAsyncKeyState(vk); } static HWND win() { return FindWindowW(L"UnityWndClass", nullptr); } static bool inFront() { return GetForegroundWindow() == win(); } static void toFront() { if (HWND w = win(); w && GetForegroundWindow() != w) { SetForegroundWindow(w); SetFocus(w); } }
#else
}
namespace input { int vkToLinux(int vk); }
namespace selftest {
enum { VK_SPACE = 0x20, VK_F9 = 0x78, VK_F10, VK_F11 };
#ifdef __ANDROID__                                       // "keys" are files the PC creates in the test folder
#include <unistd.h>
static int keyState(int vk) { return !access((plat::gameDir() + "key" + std::to_string(vk)).c_str(), F_OK) ? 0x8000 : 0; }
static void openPhoneSettings();
#else
static int keyState(int vk) { return input::keyDown(input::vkToLinux(vk)) ? 0x8000 : 0; }
#endif
 static bool inFront() { return true; } static void toFront() {}
#endif
static bool key(int vk) { return (keyState(vk) & 0x8000) || !plat::read(plat::gameDir() + "key" + std::to_string(vk)).empty(); }     // a real key, or a file the test script made
static bool menuTest();
struct Plan { std::string id; int ver; std::vector<Event> in; };
static std::vector<Plan> plans; static size_t cur = 0, next = 0; static bool on, down; static int wait = 0; static MI loadTut, stockGet, assetsGet; static int clStock; static uint64_t opened;
static void load(const std::string& p) {
  std::istringstream f(plat::read(p)); std::string w; while (f >> w) { if (w == "level") { Plan q; f >> q.id >> q.ver; plans.push_back(q); } else if (w != "end") { Event e{}; int fr, d; e.tick = (uint32_t)atoi(w.c_str()); f >> fr >> d; e.frac = (uint16_t)fr; e.kind = (uint8_t)d; plans.back().in.push_back(e); } }
  on = !plans.empty();
}
// presses that belong to the tick about to run, stamped with the real time they stand for
static void feed(void* in, int64_t a, int64_t b, std::vector<Press>& out) {
  if (!on || cur >= plans.size() || plans[cur].in.empty()) return; auto& v = plans[cur].in;
  while (next < v.size() && v[next].tick <= run.ticks) { down = v[next].kind; out.push_back({a + ((b - a) * v[next].frac + 65535) / 65536, down, false}); next++; }
  at<bool>(in, sim::O.jump) = down; inputSeen = true;
}
static void (*oLoad)(void*, Il2CppString*, int, void*, void*, MI);
static void hLoad(void* s, Il2CppString* id, int ver, void* cb, void* lv, MI m) {     // LoadTutorial asks for a tutorial level: swap in ours
  void* st = nullptr; void* a[] = {il2::str(plans[cur].id), &st}; auto as = il2::invoke(assetsGet, nullptr, nullptr); il2::invoke(stockGet, as, a);
  if (st) il2::setRef(at<void*>(cb, 0x20), clStock, st);   // Delegate.m_target = the closure of LoadTutorial
  else logf("selftest: level %s not built in", plans[cur].id.c_str());
  oLoad(s, il2::str(plans[cur].id), plans[cur].ver, cb, lv, m);
}
static void done(const char* what);
static void (*oReq)(void*, void*, void*, MI);
// Official requests never leave the test. World leaderboards get a made-up answer after a delay, so mixing of the two boards would be visible.
struct Late { uint32_t cb; uint64_t at; }; static std::vector<Late> fakeOfficial; static int fakeDelay = 300;
static void hReq(void*, void* spec, void* cb, MI) {
  static int o = il2::off((Il2CppClass*)((Object*)spec)->klass, "url"); std::string a = il2::utf8(at<Il2CppString*>(spec, o)); if (plans[0].in.empty()) logf("selftest: official request %s kept local", a.c_str());
  if (a.find("run/getBestGlobalWorldRuns") != std::string::npos && plans[0].in.empty()) fakeOfficial.push_back({il2::pin(cb), plat::ms() + fakeDelay});
}
static void answerOfficial() {
  for (size_t i = 0; i < fakeOfficial.size(); i++) if (plat::ms() >= fakeOfficial[i].at) { void* cb = il2::target(fakeOfficial[i].cb); il2::unpin(fakeOfficial[i].cb); fakeOfficial.erase(fakeOfficial.begin() + i--); int ok = 0; std::string r;
    for (int k = 0; k < 3; k++) r += std::string(k ? "," : "") + "{\"id\":\"official-" + std::to_string(k) + "\",\"user\":{\"id\":\"o\",\"displayName\":\"Normal " + std::to_string(k + 1) + "\",\"country\":81,\"playerIcon\":\"default\",\"skin\":\"default\"},\"levelId\":\"x\",\"levelVersion\":1,\"time\":" + std::to_string(9500 + k * 111) + ",\"lapTimes\":[],\"date\":\"2026-12-30T12:00:00Z\",\"platform\":16}";
    void* a[] = {&ok, il2::str("{\"runs\":[" + r + "],\"position\":-2}")}; logf("selftest: official answer arrives"); auto c = il2::newObject(C.cl7); il2::setRef(c, F.rrCallback7, cb); il2::invoke(C.cb7, c, a); }
}
static void press(void* toggle) { static MI sub = il2::method(ui::cToggle, "OnSubmit", 1); void* a[] = {nullptr}; il2::invoke(sub, toggle, a); }
static void dumpTree(void* t, int d, std::string& o) {
  void* g = ui::go(t); o += std::string(d * 2, ' ') + ui::name(g) + (*(bool*)(il2::invoke(ui::activeSelf, g, nullptr) + 1) ? "" : " (off)") + " [";
  bool no = false, yes = true; void* a[] = {il2::typeObject(ui::cComponent), &no, &no, &yes, &no, nullptr}; auto arr = il2::invoke(ui::comps, g, a);
  if (arr) for (int i = 0; i < at<int>(arr, 0x18); i++) if (void* c = at<void*>(arr, 0x20 + 8 * i)) { std::string n = il2::className(c); if (n != "RectTransform" && n != "CanvasRenderer") o += n + " "; if (n == "TextMeshProUGUI") o += "\"" + il2::utf8((Il2CppString*)il2::invoke(ui::getText, c, nullptr)).substr(0, 40) + "\" "; }
  o += "]\n"; int n = ui::integer(ui::childCount, t); for (int i = 0; i < n && d < 9; i++) dumpTree(ui::child(t, i), d + 1, o);
}

static void officialAnswer(void* cb) { fakeOfficial.push_back({il2::pin(cb), plat::ms() + fakeDelay}); }
static void hideLogin() {                                // everything a login would close: Canvas/Loading and spinner popups
  void* cv = ui::parent(ui::parent(ui::transform(ui::go(at<void*>(gs, il2::off(il2::cls(N, "GameScreen"), "runBrowserUI")))))); int n = ui::integer(ui::childCount, cv); static bool told;
  for (int i = 0; i < n; i++) { void* t = ui::child(cv, i); std::string nm = ui::name(ui::go(t)); if (nm == "Loading") ui::active(ui::go(t), false); if (nm != "Popups" && nm != "General") continue;
    int k = ui::integer(ui::childCount, t); for (int j = 0; j < k; j++) { void* g = ui::go(ui::child(t, j)); std::string c = ui::name(g); if (!told && *(bool*)(il2::invoke(ui::activeSelf, g, nullptr) + 1)) logf("selftest: open popup %s", c.c_str()); if (c.find("Spinner") != std::string::npos || c.find("Alert") != std::string::npos) ui::active(g, false); } }
  told = true;
}
static void clockLog() {
  static bool asked; if (!asked && gs && !plat::env("EXO_CBF_FPS").empty()) { asked = true; auto o = il2::invoke(il2::method(il2::cls(N, "ScreenUtils"), "GetMaxRefreshRate", 0), nullptr, nullptr); int hz = o ? *(int*)(o + 1) : -1; if (int f = atoi(plat::env("EXO_CBF_FPS").c_str()); f > 1) hz = f; void* a[] = {&hz}; il2::invoke(C.setFps, nullptr, a); logf("fps: the game asks for %d", hz); }
  if (asked) { static auto co = il2::cls("UnityEngine", "Component"), tr = il2::cls("UnityEngine", "Transform"); static MI t = il2::method(co, "get_transform", 0), po = il2::method(tr, "get_position", 0), nv = nullptr; (void)nv; static float lx; static int n, moved; static uint64_t since; static int eo = il2::off(il2::cls(N, "Entity"), "pos");
    auto at2 = [&](void* comp) { auto tt = comp ? il2::invoke(t, comp, nullptr) : nullptr; auto v = tt ? il2::invoke(po, tt, nullptr) : nullptr; return v ? *(float*)(v + 1) : 0.f; }; float x = at<void*>(gs, F.gsChar) ? at<float>(at<void*>(gs, F.gsChar), eo) : 0; static int cm = il2::off(il2::cls(N, "GameScreen"), "gameCamera"); float cx = at2(at<void*>(gs, cm)); static float lc; static int cmoved; cmoved += cx != lc; lc = cx;
    n++; moved += x != lx; lx = x; if (plat::ms() - since > 2000) { if (since) logf("fps: %.1f frames per second, of %d the character moved in %d and the camera in %d, cbf %d", n * 1000.0 / (plat::ms() - since), n, moved, cmoved, run.cbf); n = moved = cmoved = 0; since = plat::ms(); } }
  { static Il2CppClass* tc = il2::cls("UnityEngine", "Time"); static MI fc = il2::method(tc, "get_frameCount", 0), un = il2::method(tc, "get_unscaledTime", 0), dt = il2::method(tc, "get_unscaledDeltaTime", 0), ts = il2::method(tc, "get_timeScale", 0); static int f0; static float u0, sum; static uint64_t t0; auto fl = [](MI m) { auto o = il2::invoke(m, nullptr, nullptr); return o ? *(float*)(o + 1) : 0.f; };
    sum += fl(dt); if (plat::ms() - t0 > 3000) { auto o = il2::invoke(fc, nullptr, nullptr); int f = o ? *(int*)(o + 1) : 0; float u = fl(un); if (t0) logf("clock: %.1f s real, %.1f s unscaled, sum of deltas %.2f, %d frames, scale %.2f, my frame work %.2f ms avg", (plat::ms() - t0) / 1000.0, u - u0, sum, f - f0, fl(ts), workMs / std::max(1, f - f0)); f0 = f; u0 = u; sum = 0; workMs = 0; t0 = plat::ms(); } }
}
static bool bare() { static bool b = !plat::env("EXO_CBF_BARE").empty(); return b; }
#ifdef __ANDROID__
static void openPhoneSettings() {                         // the file key0 exists: open the advanced settings, wherever they are
  static bool was; bool now = keyState(0); if (now && !was) { auto k = il2::cls(N, "AdvancedSettingsUI"); void* a[] = {il2::typeObject(k)}; auto arr = il2::invoke(il2::method(il2::cls("UnityEngine", "Resources"), "FindObjectsOfTypeAll", 1, "Type"), nullptr, a); int n = arr ? at<int>(arr, 0x18) : 0; logf("selftest: %d advanced settings screens", n);
    for (int i = 0; i < n; i++) { void* w = at<void*>(arr, 0x20 + 8 * i); std::string o; for (void* p = ui::transform(ui::go(w)); p; p = ui::parent(p)) { o += ui::name(ui::go(p)) + " < "; ui::active(ui::go(p), true); } logf("selftest: %s", o.c_str()); auto make = [](void* o, Il2CppClass* oc, const char* f, Il2CppClass* c) { int q = il2::off(oc, f); if (o && !at<void*>(o, q)) { auto x = il2::newObject(c); il2::invoke(il2::method(c, ".ctor", 0), x, nullptr); il2::setRef(o, q, x); } return o ? at<void*>(o, q) : nullptr; };
      void* us = make(il2::invoke(C.dataGet, nullptr, nullptr), il2::cls(N, "DataController"), "<User>k__BackingField", il2::cls(N, "User")); make(us, il2::cls(N, "User"), "notificationSettings", il2::cls(N, "UserNotificationSettings")); il2::missing.clear();
      bool t; il2::invoke(il2::method(k, "Open", 0), w, nullptr, &t); logf("selftest: opened, threw %d", t); o.clear(); dumpTree(ui::transform(ui::go(w)), 0, o); plat::write(plat::gameDir() + "tree" + std::to_string(i) + ".txt", o); } }
  was = now;
}
#endif
static void openMenu() { auto D = il2::cls(N, "DataController"); auto d = il2::invoke(C.dataGet, nullptr, nullptr); for (auto [f, k] : {std::pair{"<User>k__BackingField", "User"}, {"<UserFriendship>k__BackingField", "UserFriendship"}, {"<CurrentSeason>k__BackingField", "Season"}, {"<ServerConstants>k__BackingField", "ServerConstants"}}) { int o = il2::off(D, f); if (d && !at<void*>(d, o)) { auto c = il2::cls(N, k); auto x = il2::newObject(c); il2::invoke(il2::method(c, ".ctor", 0), x, nullptr); il2::setRef(d, o, x); } }
      auto sk = il2::cls(N, "StartController"); auto st = il2::invoke(il2::method(sk, "get_Instance", 0), nullptr, nullptr); if (auto lu = at<void*>(st, il2::off(sk, "loadingUI"))) { void* none[] = {nullptr}; il2::invoke(il2::method((Il2CppClass*)((Object*)lu)->klass, "Close", 1), lu, none); }
      bool t; il2::invoke(il2::method(il2::cls(N, "Screens"), "OpenMenu", 0), il2::invoke(C.screensGet, nullptr, nullptr), nullptr, &t); logf("selftest: menu opened, threw %d", t); }
static void offFrame() { static int n; if (++n == 60) { C.dataGet = il2::method(il2::cls(N, "DataController"), "get_Instance", 0); openMenu(); } auto al = il2::invoke(C.alertGet, nullptr, nullptr); static int seen, k; if (seen != alerts) { seen = alerts; k = 0; } if (al && alerts && ++k > 20) { static auto cg = il2::cls("UnityEngine", "CanvasGroup"), an = il2::cls(N, "AnimController"); void* t = ui::transform(ui::go(at<void*>(al, il2::off((Il2CppClass*)al->klass, "buttonContainer")))); for (int i = 0; i < 2; i++) if (void* q = ui::parent(t)) t = q; for (void* x : ui::all(ui::go(t), an)) il2::invoke(il2::method(an, "Stop", 0), x, nullptr); for (void* c : ui::all(ui::go(t), cg)) { float one = 1; void* a[] = {&one}; il2::invoke(il2::method(cg, "set_alpha", 1), c, a); } } }
static void frame() {
#ifdef __ANDROID__
  openPhoneSettings();
#endif
  clockLog(); if (bare()) return;                                    // from the per-frame pump
  if (!on || cur >= plans.size()) return;
  if (plans[0].in.empty() && wait % 30 == 0) toFront();
  if (opened && plans[0].in.empty() && plat::ms() % 500 < 40) {      // hide the loading spinner that only a login would close
    static MI get = il2::method(il2::cls(N, "SpinnerController"), "get_Instance", 0), go = il2::method(il2::cls("UnityEngine", "Component"), "get_gameObject", 0), act = il2::method(il2::cls("UnityEngine", "GameObject"), "SetActive", 1);
    if (auto sp = il2::invoke(get, nullptr, nullptr)) if (auto g = il2::invoke(go, sp, nullptr)) { bool no = false; void* a[] = {&no}; il2::invoke(act, g, a); } }
  if (plans[0].in.empty() && gs) {                                          // software rendering makes fades take a minute: show open panels at full brightness ("CanvasGroup", "bright")
    static Il2CppClass* cg = il2::cls("UnityEngine", "CanvasGroup"); static MI alpha = il2::method(cg, "set_alpha", 1); auto gc = il2::cls(N, "GameScreen");
    static Il2CppClass* an = il2::cls(N, "AnimController"); static MI stop = il2::method(an, "Stop", 0);
    if (plat::ms() % 300 < 40) { hideLogin(); auto k = il2::cls(N, "StartController"); auto st = il2::invoke(il2::method(k, "get_Instance", 0), nullptr, nullptr); if (auto lu = st ? at<void*>(st, il2::off(k, "loadingUI")) : nullptr) ui::active(ui::go(lu), false); }
    for (auto f : {"settingsLandscapeUI", "runBrowserUI", "gameUI"}) if (auto u = at<void*>(gs, il2::off(gc, f))) if (at<bool>(u, il2::off((Il2CppClass*)((Object*)u)->klass, "<IsOpen>k__BackingField"))) for (void* c : ([&] { static std::map<void*, uint64_t> seen; auto& t0 = seen[u]; if (!t0) t0 = plat::ms(); if (plat::ms() - t0 > 400) for (void* x : ui::all(ui::go(u), an)) il2::invoke(stop, x, nullptr); return ui::all(ui::go(u), cg); }())) if (ui::parent(ui::transform(ui::go(c))) && ui::name(ui::go(c)) != "DisableGhostsNames") { float one = 1; void* a[] = {&one}; il2::invoke(alpha, c, a); static MI br = il2::method(cg, "set_blocksRaycasts", 1); bool yes = true; void* b[] = {&yes}; il2::invoke(br, c, b); } }
  static bool k11; bool d11 = keyState(VK_F11) & 0x8000; if (d11 && !k11 && gs) { std::string o; void* t = ui::transform(ui::go(at<void*>(gs, il2::off(il2::cls(N, "GameScreen"), "runBrowserUI"))));
    for (void* p = ui::parent(t); p; p = ui::parent(p)) { o += "== " + ui::name(p) + "\n"; int n = ui::integer(ui::childCount, p); for (int i = 0; i < n; i++) { void* g = ui::go(ui::child(p, i)); if (*(bool*)(il2::invoke(ui::activeSelf, g, nullptr) + 1)) o += "  " + ui::name(g) + "\n"; } }
    plat::write(plat::gameDir() + "roots.txt", o); } k11 = d11;
  answerOfficial();
  if (gs) for (int d = 1; d <= 7; d++) { static bool was[8]; bool now = keyState('0' + d) & 0x8000; if (now && !was[d]) {
    auto gc = il2::cls(N, "GameScreen"); auto rb = at<void*>(gs, il2::off(gc, "runBrowserUI")); auto R = il2::cls(N, "RunBrowserUI"); auto T = [&](const char* n) { return at<void*>(rb, il2::off(R, n)); };
    logf("selftest: press %d", d);
    if (d == 1) press(T("seasonToggle")); if (d == 2) press(T("globalToggle")); if (d == 3) press(il2::target(tabPin)); if (d == 4) press(T("historyToggle")); if (d == 5) press(il2::target(switchPin)); if (d == 6) fakeDelay = 2500; if (d == 7) press(T("globalRegionToggle")); } was[d] = now; }
  static bool k10; bool d10 = keyState(VK_F10) & 0x8000; if (d10 && !k10 && gs) {
    auto gc = il2::cls(N, "GameScreen"); auto sl = at<void*>(gs, il2::off(gc, "settingsLandscapeUI")); auto k = (Il2CppClass*)((Object*)sl)->klass; at<int>(sl, il2::off(k, "currentTab")) = 3; bool t; il2::invoke(il2::method(k, "Open", 0), sl, nullptr, &t); logf("selftest: settings opened, threw %d", t);
    { void* cv = ui::go(ui::parent(ui::parent(ui::transform(ui::go(at<void*>(gs, il2::off(gc, "runBrowserUI"))))))); logf("selftest: settings windows in the whole UI: %zu, leaderboard windows: %zu", ui::all(cv, k).size(), ui::all(cv, il2::cls(N, "RunBrowserUI")).size()); }
    std::string o; dumpTree(ui::transform(ui::go(at<void*>(sl, il2::off(k, "gameGo")) ? at<void*>(sl, il2::off(k, "gameToggle")) : sl)), 0, o); o += "---- gameGo\n"; dumpTree(ui::transform(at<void*>(sl, il2::off(k, "gameGo"))), 0, o);
    auto rb = at<void*>(gs, il2::off(gc, "runBrowserUI")); o += "---- runbrowser\n"; dumpTree(ui::transform(ui::go(rb)), 0, o); plat::write(plat::gameDir() + "tree.txt", o); } k10 = d10;
  static bool k9; bool d9 = keyState(VK_F9) & 0x8000; if (d9 && !k9 && gs) { auto gc = il2::cls(N, "GameScreen"); auto ui = at<void*>(gs, il2::off(gc, "runBrowserUI")); auto dc = il2::cls(N, "RunBrowserData"); auto data = il2::newObject(dc); bool t;
    auto D = il2::cls(N, "DataController"); auto d = il2::invoke(C.dataGet, nullptr, nullptr);
    for (auto [f, k] : {std::pair{"<User>k__BackingField", "User"}, {"<UserFriendship>k__BackingField", "UserFriendship"}, {"<CurrentSeason>k__BackingField", "Season"}, {"<ServerConstants>k__BackingField", "ServerConstants"}}) { int o = il2::off(D, f); if (d && !at<void*>(d, o)) { auto c = il2::cls(N, k); auto x = il2::newObject(c); il2::invoke(il2::method(c, ".ctor", 0), x, nullptr); il2::setRef(d, o, x); } }
    void* a1[] = {at<void*>(gs, F.gsLevel)}; il2::invoke(il2::method(dc, ".ctor", 1), data, a1); bool pg = false; void* a2[] = {data, &pg, nullptr}; il2::invoke(il2::method(il2::cls(N, "RunBrowserUI"), "Open", 3), ui, a2, &t); logf("selftest: leaderboard opened, threw %d", t); } k9 = d9;
  if (opened) for (auto w : {"rejected", "could not be uploaded", "missing", "not uploaded", "does not know"}) if (lastToast.find(w) != std::string::npos) { std::string t = lastToast; lastToast.clear(); done(t.c_str()); return; }
  if (opened && plat::ms() - opened > (plans[cur].in.empty() ? 600000 : 40000)) { opened = 0; done("TIMEOUT"); return; }
  if (wait == 40) { int en = 0; void* a[] = {&en}; auto lc = il2::cls(N, "Localization"); auto get = il2::method(lc, "get_Instance", 0); il2::invoke(il2::method(lc, "Initialize", 1), get ? il2::invoke(get, nullptr, nullptr) : nullptr, a); il2::missing.clear(); }
  if (menuTest()) {
    if (wait % 30 == 0) toFront();
    if (++wait == 60) openMenu();
    if (wait % 200 == 0) logf("selftest: menu in front %d", menuInFront());
    if (wait > 60) { static Il2CppClass *cg = il2::cls("UnityEngine", "CanvasGroup"), *an = il2::cls(N, "AnimController"); static MI alpha = il2::method(cg, "set_alpha", 1), stop = il2::method(an, "Stop", 0); auto al = il2::invoke(C.alertGet, nullptr, nullptr); static int n; static bool k5; static int seen; if (seen != alerts) { seen = alerts; n = 0; } bool d6 = key('6'), d5 = key('5') || d6;
      if (d5 && !k5 && al) { auto bc = il2::cls("UnityEngine.UI", "Button"); auto bs = ui::all(ui::go(at<void*>(al, il2::off((Il2CppClass*)al->klass, "buttonContainer"))), bc); void* no[] = {nullptr}; size_t w = d6 && bs.size() > 1 ? 1 : 0; if (!bs.empty()) il2::invoke(il2::method(bc, "OnSubmit", 1), bs[w], no); logf("selftest: button %zu of %zu pressed", w + 1, bs.size()); n = -100000; } k5 = d5;
      if (al && cfg.introShown && ++n > 30) { void* t = ui::transform(ui::go(at<void*>(al, il2::off((Il2CppClass*)al->klass, "buttonContainer")))); for (int i = 0; i < 2; i++) if (void* q = ui::parent(t)) t = q;
        for (void* x : ui::all(ui::go(t), an)) il2::invoke(stop, x, nullptr); for (void* c : ui::all(ui::go(t), cg)) { float one = 1; void* a[] = {&one}; il2::invoke(alpha, c, a); } } }
    return; }
  static uint64_t since; if (!wait) since = plat::ms();       // by the clock: without graphics 60 frames can pass in 16 ms
  if (++wait >= 60 && wait < (1 << 29) && plat::ms() - since >= 1500) { wait = 1 << 29; opened = plat::ms(); next = 0; down = false; int i = 0, o = 8; void* a[] = {&i, &o}; bool t; auto s = il2::invoke(il2::method(il2::cls(N, "StartController"), "get_Instance", 0), nullptr, nullptr); logf("selftest: open %s", plans[cur].id.c_str()); { auto k = il2::cls(N, "StartController"); auto ui = at<void*>(s, il2::off(k, "loadingUI")); void* none[] = {nullptr}; if (ui) il2::invoke(il2::method((Il2CppClass*)((Object*)ui)->klass, "Close", 1), ui, none); }
    il2::invoke(loadTut, s, a, &t); if (t) logf("selftest: open threw"); }
}
static std::string ctrace;                               // client side trace in the format of the server's EXO_CBF_TRACE
static bool panelOpen(); static bool menuTest();
static void diag(void* game) {
  static int mc; if (++mc % 60 == 0 && panelOpen()) { static MI ls = il2::method(il2::cls("UnityEngine", "Cursor"), "get_lockState", 0); auto o = il2::invoke(ls, nullptr, nullptr); logf("mouse: lock %d", o ? *(int*)(o + 1) : -1); }
  static int keys, fg, seen, pol, n; keys += (keyState(VK_SPACE) & 0x8000) != 0; fg += inFront(); seen += inputSeen; pol += at<bool>(at<void*>(game, sim::O.inputState), sim::O.jump);
  if (++n % 120 == 0) { logf("diag: of 120 ticks: space down %d, foreground %d, input polled %d, jump %d, cbf %d, enabled %d, state %d", keys, fg, seen, pol, run.cbf, at<bool>(game, sim::O.inputEnabled), at<int>(game, sim::O.logicState)); keys = fg = seen = pol = 0; }
}
static void trace(void* game) { diag(game); if (on && plans[0].in.empty()) for (auto& q : run.ev) if (q.tick + 1 == run.ticks) logf("input: at %.6f s, tick %u +%.2f ms %s (backend sees %d, game %d)", (run.winEnd - (65536 - q.frac) * (plat::freq() / 60) / 65536) / 1e9, q.tick, q.frac / 65536.0 * 16.667, q.kind ? "down" : "up", input::held(true), run.held); struct { double t; float x, y, vx, vy; int jump, logic; } r{}; r.t = at<double>(game, sim::O.time); r.jump = run.held; if (run.ticks == 1) ctrace.clear();
  if (void* c = at<void*>(gs, F.gsChar)) { memcpy(&r.x, (char*)c + sim::O.pos, 8); memcpy(&r.vx, (char*)c + sim::O.velocity, 8); r.logic = at<int>(c, sim::O.chLogic); } ctrace.append((char*)&r, sizeof r);
  if (r.logic == 2 || at<int>(game, sim::O.logicState) >= 2) return; }
static void dump(const std::string& id) { EventHeader h = {{'C','B','F','E'}, EVENT_VERSION, run.ticks, (uint32_t)run.ev.size()}; std::string e((char*)&h, sizeof h); e.append((char*)run.ev.data(), run.ev.size() * sizeof(Event)); plat::write(plat::gameDir() + id + ".cevents", e); plat::write(plat::gameDir() + id + ".ctrace", ctrace); }
static bool diedOnce; static void saveLevel() {                                 // EXO_CBF_SAVE=folder: writes the open level the way the game stores community levels
  std::string d = plat::env("EXO_CBF_SAVE"); static std::string lastId; void* lv = gs ? at<void*>(gs, F.gsLevel) : nullptr; if (d.empty() || !lv) return; std::string id = il2::utf8(at<Il2CppString*>(lv, F.lvId)); if (id == lastId) return; lastId = id;
  void* a[] = {lv, il2::str(d + id + ".level")}; bool t; il2::invoke(il2::method(il2::cls(N, "LevelDataSerializer"), "SaveBinary", 2), nullptr, a, &t); logf("selftest: level %s saved, threw %d", id.c_str(), t);
}
static void onRestart() { saveLevel(); if (on && cur < plans.size() && run.ticks > 100 && !diedOnce) { diedOnce = true; logf("selftest: died or restarted at tick %u", run.ticks); dump(plans[cur].id); } }
static void done(const char* what) { diedOnce = false; logf("selftest: %s %s", plans[cur].id.c_str(), what); cur++; opened = 0; wait = cur < plans.size() ? 0 : 1 << 30; if (cur >= plans.size()) logf("selftest: all done"); }
static bool (*oFoc)(void*, MI); static bool panelOpen() { if (!gs) return false; auto gc = il2::cls(N, "GameScreen"); for (auto f : {"settingsLandscapeUI", "runBrowserUI"}) if (auto u = at<void*>(gs, il2::off(gc, f))) if (at<bool>(u, il2::off((Il2CppClass*)((Object*)u)->klass, "<IsOpen>k__BackingField"))) return true; return false; }
static bool menuTest() { static bool b = plat::env("EXO_CBF_MENU") == "1"; return b; }
static bool hFoc(void* u, MI m) { if (menuTest()) return oFoc(u, m); return panelOpen() ? !strcmp(il2::className(u), "RunBrowserUI") || !strcmp(il2::className(u), "SettingsLandscapeUI") : true; }   // the login overlay never closes without a login
static MI desk; static void (*oPI)(void*, MI); static void hPI(void* gi, MI m) { if (plans[0].in.empty() && !panelOpen()) ((void (*)(void*, MI))desk->methodPointer)(gi, desk); else oPI(gi, m); }
static bool (*oClub)(void*, void*, MI); static bool hClub(void*, void*, MI) { return false; }
static bool (*oStartCo)(void*, MI); static bool hStartCo(void* co, MI) { hStartGame(at<void*>(co, il2::off((Il2CppClass*)((Object*)co)->klass, "<>4__this")), nullptr); return false; }
static bool hookStart() { return hook(il2::method(il2::cls(N, "StartController/<_StartGame>d__16"), "MoveNext", 0), (void*)hStartCo, (void**)&oStartCo, "StartGame"); }
static void dumpMethods(const std::string& file) {       // name and address of every game method, to read the code of a new build
  auto S = [](const char* n) { return plat::symbol(n); }; size_t n = 0; auto as = ((void** (*)(void*, size_t*))S("il2cpp_domain_get_assemblies"))(((void* (*)())S("il2cpp_domain_get"))(), &n); std::string o; char b[1024]; auto base = (char*)S("il2cpp_init") - strtoull(plat::env("EXO_CBF_INITRVA").c_str(), nullptr, 16);
  for (size_t i = 0; i < n; i++) { void* im = ((void* (*)(void*))S("il2cpp_assembly_get_image"))(as[i]); std::string in = ((const char* (*)(void*))S("il2cpp_image_get_name"))(im); size_t c = ((size_t (*)(void*))S("il2cpp_image_get_class_count"))(im);
    for (size_t k = 0; k < c; k++) { void* kl = ((void* (*)(void*, size_t))S("il2cpp_image_get_class"))(im, k); void* it = nullptr; std::string cn = ((const char* (*)(void*))S("il2cpp_class_get_name"))(kl);
      while (auto m = ((MI (*)(void*, void**))S("il2cpp_class_get_methods"))(kl, &it)) if (m->methodPointer) { snprintf(b, sizeof b, "%llx %s::%s/%u\n", (unsigned long long)((char*)m->methodPointer - base), cn.c_str(), ((const char* (*)(MI))S("il2cpp_method_get_name"))(m), ((uint32_t (*)(MI))S("il2cpp_method_get_param_count"))(m)); o += b; }
      it = nullptr; while (auto f = ((void* (*)(void*, void**))S("il2cpp_class_get_fields"))(kl, &it)) { snprintf(b, sizeof b, "F %s.%s +%x\n", cn.c_str(), ((const char* (*)(void*))S("il2cpp_field_get_name"))(f), (unsigned)((size_t (*)(void*))S("il2cpp_field_get_offset"))(f)); o += b; } } }
  plat::write(file, o); logf("methods written: %zu bytes", o.size());
}
static bool setup() {
  std::string p = plat::env("EXO_CBF_SELFTEST"); if (p.empty()) return true; load(p); sv.port = plat::env("EXO_CBF_PORT"); auto sc = il2::cls(N, "StartController"), as = il2::cls(N, "Assets");
  loadTut = il2::method(sc, "LoadTutorial", 2); stockGet = il2::method(as, "TryGetStockLevel", 2); assetsGet = il2::method(as, "get_Instance", 0); clStock = il2::off(il2::cls(N, plat::name() == "Android" ? "StartController/<>c__DisplayClass26_0" : "StartController/<>c__DisplayClass24_0"), "stockLevel");
  return hook(il2::method(il2::cls(N, "LevelLoaderController"), "LoadLevel", 4), (void*)hLoad, (void**)&oLoad, "LoadLevel") && 
#ifdef _WIN32
    hook(il2::method(sc, "StartGame", 0), (void*)hStartGame, (void**)&oStartGame, "StartGame") &&
#else                                                    // StartGame is merged into its caller in these builds: replace the coroutine it starts
    hook(il2::method(il2::cls(N, "StartController/<_StartGame>d__16"), "MoveNext", 0), (void*)hStartCo, (void**)&oStartCo, "StartGame") &&
#endif
   
    hook(il2::method(il2::cls(N, "SteamManager"), "Awake", 0), (void*)hSteam, (void**)&oSteam, "SteamManager.Awake") && hook(il2::method(il2::cls("System.Net", "HttpListenerPrefixCollection"), "Add", 1), (void*)hPrefix, (void**)&oPrefix, "Prefix") &&
    hook(il2::method(il2::cls(N, "RequestController"), "Run", 2, "RequestSpec"), (void*)hReq, (void**)&oReq, "RequestController.Run") &&
    hook(il2::method(il2::cls(N, "BaseUI"), "IsFocused", 0), (void*)hFoc, (void**)&oFoc, "BaseUI.IsFocused") && (desk = il2::method(il2::cls(N, "GameInput"), plat::name() == "Android" ? "ProcessInputMobile" : "ProcessInputDesktop", 0)) &&
    hook(il2::method(il2::cls(N, "GameInput"), "ProcessInput", 0), (void*)hPI, (void**)&oPI, "GameInput.ProcessInput") &&
    hook(il2::method(il2::cls(N, "DataController"), "IsUserParticipatingInClubLeague", 1), (void*)hClub, (void**)&oClub, "Club");
}
}
