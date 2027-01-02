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
static void openBoard() { auto gc = il2::cls(N, "GameScreen"); auto ui = at<void*>(gs, il2::off(gc, "runBrowserUI")); auto dc = il2::cls(N, "RunBrowserData"); auto data = il2::newObject(dc); bool t;
    auto D = il2::cls(N, "DataController"); auto d = il2::invoke(C.dataGet, nullptr, nullptr);
    for (auto [f, k] : {std::pair{"<User>k__BackingField", "User"}, {"<UserFriendship>k__BackingField", "UserFriendship"}, {"<CurrentSeason>k__BackingField", "Season"}, {"<ServerConstants>k__BackingField", "ServerConstants"}}) { int o = il2::off(D, f); if (d && !at<void*>(d, o)) { auto c = il2::cls(N, k); auto x = il2::newObject(c); il2::invoke(il2::method(c, ".ctor", 0), x, nullptr); il2::setRef(d, o, x); } }
    void* a1[] = {at<void*>(gs, F.gsLevel)}; il2::invoke(il2::method(dc, ".ctor", 1), data, a1); bool pg = false; void* a2[] = {data, &pg, nullptr}; il2::invoke(il2::method(il2::cls(N, "RunBrowserUI"), "Open", 3), ui, a2, &t); logf("selftest: leaderboard opened, threw %d", t); }
// EXO_CBF_BOARD=NAME: opens the leaderboard when a level starts, as player NAME, and logs what the window holds whenever that changes. EXO_CBF_LEVELNAME: what the game would call a community level
static void watchBoard() {
  static std::string who = plat::env("EXO_CBF_BOARD"), lastText; static size_t openedFor = (size_t)-1; if (who.empty() || !gs) return;
  auto gc = il2::cls(N, "GameScreen"); auto rb = at<void*>(gs, il2::off(gc, "runBrowserUI")); auto R = il2::cls(N, "RunBrowserUI"), K = il2::cls(N, "Run"), UK = il2::cls(N, "RunUser"), IK = il2::cls(N, "UserRunItem");
  static std::string again; if (!own.empty() && own.back().id != again && !at<bool>(rb, F.rbOpen)) { again = own.back().id; logf("selftest: BOARD opened again after the finish"); openBoard(); }
  if (opened && openedFor != cur && plat::ms() - opened > 700) { openedFor = cur; openBoard(); if (auto u = user()) il2::setRef(u, F.uName, il2::str(who)); if (auto n = plat::env("EXO_CBF_LEVELNAME"); !n.empty()) { void* lv = at<void*>(gs, F.gsLevel); il2::setRef(lv, il2::off((Il2CppClass*)((Object*)lv)->klass, "levelName"), il2::str(n)); il2::setRef(lv, il2::off((Il2CppClass*)((Object*)lv)->klass, "authorDisplayName"), il2::str("Test Author")); } }
  static const int oT = il2::off(K, "time"), oP = il2::off(K, "platform"), oU = il2::off(K, "user"), oN = il2::off(UK, "displayName"), oG = il2::off(R, "globalRuns"), oI = il2::off(R, "globalUserRunItem"), oR = il2::off(IK, "<Run>k__BackingField"), oPos = il2::off(IK, "position");
  auto row = [&](void* r) { void* u = at<void*>(r, oU); return (u ? il2::utf8(at<Il2CppString*>(u, oN)) : "?") + " " + std::to_string(at<int64_t>(r, oT)) + " platform " + (at<bool>(r, oP) ? std::to_string(at<int>(r, oP + 4)) : "none"); };
  std::string o = std::string(at<bool>(rb, F.rbOpen) ? "open" : "closed") + (cbfBoard ? " CBF" : " official"); void* cv = at<void*>(rb, oG); static const int oV = il2::off((Il2CppClass*)((Object*)cv)->klass, "value"); void* v = at<void*>(cv, oV);
  if (v) { void* l = at<void*>(v, il2::off((Il2CppClass*)((Object*)v)->klass, "runs")); if (l) { int n = at<int>(l, 0x18); void* arr = at<void*>(l, 0x10); o += " [" + std::to_string(n) + "]"; for (int i = 0; i < n && i < 6; i++) o += " | " + row(at<void*>(arr, 0x20 + 8 * i)); } } else o += " loading";
  void* it = at<void*>(rb, oI); void* mr = at<void*>(it, oR); o += mr ? " || own row: " + row(mr) + " position " + std::to_string(at<int>(it, oPos)) : " || no own row";
  if (o != lastText) { lastText = o; logf("selftest: BOARD %s", o.c_str()); }
}
// EXO_CBF_SCORE=1 (with EXO_CBF_MENU=1): goes through the leaderboard window of the main menu and writes down what it shows. =2: stays on the playerscores, =3: and clicks a row, =4: and opens the list, =5: back from the levels of a player
static void scoreTest() {
  static const std::string want = plat::env("EXO_CBF_SCORE"); static int step; static uint64_t next_; static bool over; static uint32_t keep; if (want.empty() || over || plat::ms() < next_) return; next_ = plat::ms() + 1500; auto K = il2::cls(N, "LeaderboardUI"); bool t = false;
  void* w = il2::target(keep); if (!w) { auto sc = il2::invoke(C.screensGet, nullptr, nullptr); auto cur_ = sc ? il2::invoke(C.screenNow, sc, nullptr) : nullptr; if (!cur_) return; void* x = ui::transform(ui::go(cur_)); for (void* q; (q = ui::parent(x));) x = q; auto l = ui::all(ui::go(x), K); logf("selftest: SCORE %zu leaderboard windows", l.size());
    if (l.empty()) { static Il2CppClass *ms = il2::cls(N, "MenuScreen"), *mk = il2::cls(N, "MenuLandscapeUI"), *hp = il2::cls(N, "HomePanel"); void* m = at<void*>(cur_, il2::off(ms, "menuLandscapeUI")); void* p = at<void*>(cur_, il2::off(ms, "menuUI")); bool phone = plat::env("EXO_CBF_SCORE_PHONE") == "1";
      if (phone && ui::alive(p)) { for (void* h : ui::all(ui::go(p), hp)) if (void* y = at<void*>(h, il2::off(hp, "leaderboardUI"))) { l = {y}; break; } } else if (ui::alive(m)) if (void* y = at<void*>(m, il2::off(mk, "leaderboardUI"))) l = {y}; }
    if (l.empty()) { if (++step > 8) over = true; return; } w = l[0]; keep = il2::pin(w); step = 0; }
  auto T = [&](const char* n) { return at<void*>(w, il2::off(K, n)); }; auto activeGo = [](void* g) { auto o = g ? il2::invoke(ui::activeSelf, g, nullptr) : nullptr; return o && *(bool*)(o + 1); }; auto txt = [](void* l) { auto x = il2::utf8((Il2CppString*)il2::invoke(ui::getText, l, nullptr)); return x; };
  auto texts = [&](void* item) { std::string o; for (void* l : ui::all(ui::go(item), ui::cText)) if (activeGo(ui::go(l))) o += (o.empty() ? "" : " ; ") + txt(l); return o; }; auto D = il2::cls("TMPro", "TMP_Dropdown"), B = il2::cls("UnityEngine.UI", "Button");
  auto show = [&](const char* what) { std::string o = std::string(what) + ": [" + txt(at<void*>(T("usersModeDropdown"), il2::off(D, "m_CaptionText"))) + "]"; for (auto n : {"usersTrophiesGo", "usersCompetitive1v1Go", "usersCompetitive2v2Go", "usersRankedGo", "usersDailyCompetitionGo"}) if (activeGo(T(n))) o += std::string(" page ") + (n + 5);
    if (activeGo(T("usersSeasonInfoGo"))) { o += ", bar '" + txt(T("usersInfoLabel")) + "' "; for (auto n : {"usersFirstSeasonButton", "usersPrevSeasonButton", "usersNextSeasonButton", "usersLastSeasonButton"}) o += at<bool>(T(n), il2::off(il2::cls("UnityEngine.UI", "Selectable"), "m_Interactable")) ? "1" : "0"; }
    if (activeGo(T("usersRankedGo"))) { o += std::string(activeGo(T("usersRankedSpinnerGo")) ? " loading" : "") + " || own: " + texts(T("usersRankedLocalUserItem")); int k = 0; for (void* i : ui::all(ui::go(T("usersRankedScrollRect")), il2::cls(N, "RankedLeaderboardUserItem"))) if (activeGo(ui::go(i)) && k++ < 4) o += " | " + texts(i); } logf("selftest: SCORE %s", o.c_str()); };
  auto pick = [&](int v) { void* a[] = {&v}; il2::invoke(il2::method(D, "set_value", 1), T("usersModeDropdown"), a, &t); if (t) logf("selftest: SCORE choosing %d threw", v); }; auto push = [&](const char* b) { void* no[] = {nullptr}; il2::invoke(il2::method(B, "OnSubmit", 1), T(b), no, &t); if (t) logf("selftest: SCORE button threw"); };
  auto open = [&] { auto m = il2::method(K, "Open", 2); ((void (*)(void*, int, uint64_t, MI))m->methodPointer)(w, 0, 0, m); logf("selftest: SCORE opened"); };
  auto click = [&] { for (void* i : ui::all(ui::go(T("usersRankedScrollRect")), il2::cls(N, "RankedLeaderboardUserItem"))) if (activeGo(ui::go(i))) { int a = alerts; il2::invoke(il2::method(il2::cls(N, "RankedLeaderboardUserItem"), "OnClickSelect", 0), i, nullptr, &t); logf("selftest: SCORE row clicked, threw %d, messages %d", t, alerts - a); return; } };
  switch (step++) {
    case 0: open(); break; case 1: { void* l = at<void*>(at<void*>(T("usersModeDropdown"), il2::off(D, "m_Options")), il2::off(il2::cls("TMPro", "TMP_Dropdown/OptionDataList"), "m_Options")); std::string o; for (int i = 0; i < at<int>(l, 0x18); i++) o += (i ? ", " : "") + il2::utf8(at<Il2CppString*>(at<void*>(at<void*>(l, 0x10), 0x20 + 8 * i), 0x10)); logf("selftest: SCORE list: %s", o.c_str()); show("opened"); pick(5); show("just chosen"); break; }
    case 2: show("scores"); logf("selftest: SCORE badge %d", activeGo(ui::go(ui::all(ui::go(at<void*>(T("usersRankedLocalUserItem"), score::oOwnPoints)), score::cImage)[0]))); if (want == "3") click(); if (want == "4") il2::invoke(il2::method(D, "Show", 0), T("usersModeDropdown"), nullptr, &t); if (want >= "2" && want != "5") over = true; else push("usersNextSeasonButton"); break; case 3: show("next"); push("usersLastSeasonButton"); break; case 4: show("last"); push("usersFirstSeasonButton"); break; case 5: show("first"); click(); show("player pressed"); break; case 6: show("levels"); click(); push("usersPrevSeasonButton"); break; case 7: show("back"); if (want == "1") click(); else over = true; break; case 8: show("levels again"); pick(3); break; case 9: show("ranked levels"); logf("selftest: SCORE badge %d", activeGo(ui::go(ui::all(ui::go(at<void*>(T("usersRankedLocalUserItem"), score::oOwnPoints)), score::cImage)[0]))); pick(5); pick(1); pick(5); break;
    case 10: show("fast changes"); il2::invoke(il2::method(il2::cls(N, "BaseUI"), "Close", 0), w, nullptr, &t); break; case 11: open(); break; case 12: show("opened again"); pick(0); break; case 13: show("trophies"); over = true; logf("selftest: SCORE done"); }
}
// EXO_CBF_USER=ID: who is logged in to the game. "none": nobody. Without it, a new made-up user at every start, because a user can only have one account. The file user.txt in the
// game folder changes it while the game runs.
static void beUser() {
  static std::string id = plat::env("EXO_CBF_USER"); static uint64_t next; if (id.empty()) id = "test" + plat::sha256(std::to_string(plat::now()) + std::to_string(std::time(nullptr)) + plat::gameDir()).substr(0, 24);
  if (plat::ms() < next) return; next = plat::ms() + 200; std::istringstream f(plat::read(plat::gameDir() + "user.txt")); if (std::string w; f >> w) id = w;
  auto d = il2::invoke(C.dataGet, nullptr, nullptr); if (!d) return; bool none = id == "none"; if (none) return il2::setRef(d, F.dcUser, nullptr);
  if (!at<void*>(d, F.dcUser)) { auto c = il2::cls(N, "User"); auto x = il2::newObject(c); il2::invoke(il2::method(c, ".ctor", 0), x, nullptr); il2::setRef(d, F.dcUser, x); }
  if (userId() != id) { il2::setRef(user(), F.uId, il2::str(id)); il2::setRef(user(), F.uName, il2::str("Tester " + id.substr(0, 8))); }
}
// EXO_CBF_AUTORUN=1: after the first level is finished, makes an autorun from that run, plays it, changes it in the editor, reads it from the file again, and plays it once more without CBF
static bool finalNew; static int64_t finalMs; static std::string finalId; static uint32_t finalLr; static void finalized(void* lr) { if (!lr) return; finalNew = true; finalMs = at<int64_t>(lr, F.lrTime); finalId = il2::utf8(at<Il2CppString*>(lr, F.lrId)); if (!finalLr) finalLr = il2::pin(lr); }
static bool autorunTest() {
  static const bool want = !plat::env("EXO_CBF_AUTORUN").empty(); static int stage, n; static uint64_t since; static int64_t first; static std::string firstId; static uint32_t keepA; static bool over, told; if (over && !told) { told = true; logf("selftest: all done"); } if (!want || over) return false; auto N_ = "NyanStudio";
  auto show = [](void* a) { std::string o; auto v = autorun::read(a); for (size_t i = 0; i < v.size(); i++) o += (i ? " " : "") + std::string(v[i].jump ? "J" : "-") + autorun::text(v[i].end - autorun::start(v, i)); return o; };
  auto play = [&](void* a) { finalNew = false; since = plat::ms(); void* x[] = {a}; bool t; il2::invoke(il2::method(il2::cls(N_, "GameScreen"), "LoadAutorun", 1), gs, x, &t); logf("selftest: AUTORUN loaded, threw %d", t); il2::invoke(il2::method(il2::cls(N_, "GameScreen"), "Restart", 0), gs, nullptr, &t); };
  if (stage == 0) { if (!finalNew) return false; if (++n < 60) return true; first = finalMs; firstId = finalId; auto k = il2::cls(N_, "RunData"); auto rd = il2::newObject(k); void* lr = il2::target(finalLr); void* x[] = {lr, il2::invoke(C.getReplayPath, lr, nullptr)}; bool t;
    il2::invoke(il2::method(k, ".ctor", 2, "LocalRun"), rd, x, &t); void* y[] = {rd}; auto a = il2::invoke(il2::method(il2::cls(N_, "GameScreen"), "CreateAutorunFromRun", 1), gs, y, &t); logf("selftest: AUTORUN from run %s of %lld ms, threw %d: %s", firstId.c_str(), (long long)first, t, a ? show(a).c_str() : "none"); if (!a) { over = true; return false; } keepA = il2::pin(a); play(a); stage = 1; return true; }
  void* a = il2::target(keepA);
  if (stage == 4) { static MI alpha = il2::method(il2::cls("UnityEngine", "CanvasGroup"), "set_alpha", 1), stop = il2::method(il2::cls(N_, "AnimController"), "Stop", 0); hideLogin(); void* ta[] = {il2::typeObject(il2::cls(N_, "AutorunUI"))}; auto arr = il2::invoke(il2::method(il2::cls("UnityEngine", "Resources"), "FindObjectsOfTypeAll", 1, "Type"), nullptr, ta);
    for (int i = 0, c = arr ? at<int>(arr, 0x18) : 0; i < c; i++) { void* q = at<void*>(arr, 0x20 + 8 * i); if (at<void*>(q, autorun::O.uiScreen) != gs) continue; if (plat::ms() - since > 1500) for (void* x : ui::all(ui::go(q), il2::cls(N_, "AnimController"))) il2::invoke(stop, x, nullptr); for (void* x : ui::all(ui::go(q), il2::cls("UnityEngine", "CanvasGroup"))) { float one = 1; void* y[] = {&one}; il2::invoke(alpha, x, y); } }
    if (plat::ms() - since > 15000) { over = true; } return true; }
  if (stage == 1 || stage == 3) { if (!finalNew && plat::ms() - since < 25000) return true; std::vector<Event> p, q; autorun::inputs(firstId, p); autorun::inputs(finalId, q); bool same = p.size() == q.size() && (p.empty() || !memcmp(p.data(), q.data(), p.size() * sizeof(Event)));
    logf("selftest: AUTORUN %s: %s, time %lld -> %lld ms, %zu and %zu inputs, %s", stage == 1 ? "with CBF" : "without CBF", finalNew ? "finished" : "NOT finished", (long long)first, (long long)(finalNew ? finalMs : -1), p.size(), q.size(), finalId == firstId ? "same run" : same ? "all the same" : "DIFFERENT"); if (stage == 3) { over = true; setEnabled(true); return false; } stage = 2; n = 0; return true; }
  if (++n < 30) return true; auto wc = il2::cls(N_, "AutorunUI"), ic = il2::cls(N_, "AutorunStepItem"); void* ta[] = {il2::typeObject(wc)}; auto arr = il2::invoke(il2::method(il2::cls("UnityEngine", "Resources"), "FindObjectsOfTypeAll", 1, "Type"), nullptr, ta); void* w = nullptr;
  for (int i = 0, c = arr ? at<int>(arr, 0x18) : 0; i < c; i++) { void* q = at<void*>(arr, 0x20 + 8 * i); if (at<void*>(q, autorun::O.uiScreen) == gs) w = q; } if (!w) { logf("selftest: AUTORUN no editor"); over = true; return false; }
  auto call = [&](void* o, Il2CppClass* k, const char* name, std::vector<void*> x = {}) { bool t; il2::invoke(il2::method(k, name, (int)x.size()), o, x.data(), &t); if (t) logf("selftest: AUTORUN %s threw", name); };
  auto item = [&](int i) { void* r = nullptr; for (void* c : ui::all(ui::go(w), ic)) if (void* d = at<void*>(c, autorun::O.itemData); d && at<void*>(d, autorun::O.dStep) && at<int>(d, autorun::O.dIndex) == i) r = c; if (!r) logf("selftest: AUTORUN no row %d", i); return r; };
  auto rows = [&] { std::string o; static MI tx = il2::method(il2::cls("TMPro", "TMP_InputField"), "get_text", 0); for (int i = 0; i < 4; i++) if (void* c = item(i)) o += " [" + il2::utf8((Il2CppString*)il2::invoke(ui::getText, at<void*>(c, autorun::O.itemPlace), nullptr)) + ": " + il2::utf8((Il2CppString*)il2::invoke(tx, at<void*>(c, autorun::O.itemText), nullptr)) + "]"; return o; };
  auto now = [&] { return at<void*>(w, autorun::O.uiAutorun); }; auto step = [&](const char* what) { logf("selftest: AUTORUN %s: %s | rows%s", what, show(now()).substr(0, 110).c_str(), rows().c_str()); };
  auto disk = [&] { void* ex = nullptr; void* x[] = {at<void*>(at<void*>(gs, F.gsLevel), F.lvId), &ex}; auto l = il2::invoke(il2::method(il2::cls(N_, "LocalAutorunListSerializer"), "LoadLocalAutorunList", 2), nullptr, x); if (!l) return std::string("NO FILE"); auto v = autorun::items(at<void*>(l, il2::off(il2::cls(N_, "LocalAutorunList"), "autoruns"))); return v.empty() ? std::string("EMPTY") : show(v.back()); };
  std::string before = show(a); void* oa[] = {a}; call(w, wc, "Open", {oa[0]}); step("editor"); logf("selftest: AUTORUN file %s", disk() == before ? "same" : "DIFFERENT");
  if (auto c = item(1)) { call(c, ic, "OnChangeFrames", {il2::str("12.375")}); step("row 1 = 12.375"); logf("selftest: AUTORUN file %s", disk() == show(now()) ? "same" : "DIFFERENT"); }
  if (auto c = item(1)) { call(c, ic, "OnClickAddBefore"); step("new before 1"); logf("selftest: AUTORUN file %s", disk() == show(now()) ? "same" : "DIFFERENT"); }
  if (plat::env("EXO_CBF_AUTORUN") == "2") { if (auto c = item(0)) call(c, ic, "OnClickFrameIncrease"); if (auto c = item(3)) call(c, ic, "OnClickFrameDecrease"); step("row 0 +, row 3 -"); stage = 4; since = plat::ms(); logf("selftest: AUTORUN editor stays open"); return true; }      // for a picture
  call(w, wc, "OnClickUndo"); step("undo"); logf("selftest: AUTORUN file after undo %s", disk() == show(now()) ? "same" : "DIFFERENT"); call(w, wc, "OnClickRedo"); step("redo"); logf("selftest: AUTORUN file after redo %s, the level plays %s", disk() == show(now()) ? "same" : "DIFFERENT", at<void*>(gs, F.gsAutorun) == now() ? "the same one" : "ANOTHER one"); if (auto c = item(1)) { call(c, ic, "OnClickDelete"); step("deleted 1"); } if (auto c = item(0)) { call(c, ic, "OnClickFrameIncrease"); step("row 0 +"); logf("selftest: AUTORUN file %s: %s", disk() == show(now()) ? "same" : "DIFFERENT", disk().substr(0, 60).c_str()); } if (auto c = item(0)) { call(c, ic, "OnChangeFrames", {il2::str("x")}); step("row 0 = x"); } if (auto c = item(0)) { call(c, ic, "OnChangeFrames", {il2::str("0.5")}); step("row 0 = 0.5"); }
  for (int k = 0; k < 5; k++) if (auto c = item(0)) call(c, ic, "OnClickFrameDecrease"); step("row 0 - 5 times"); setEnabled(false); if (auto c = item(1)) { call(c, ic, "OnClickFrameIncrease"); step("CBF off, row 1 +"); logf("selftest: AUTORUN file %s", disk() == show(now()) ? "same" : "DIFFERENT"); }
  call(w, wc, "OnClickUndo"); if (auto c = item(1)) { call(c, ic, "OnClickFrameIncrease"); logf("selftest: AUTORUN CBF off, undo and a change: file %s", disk() == show(now()) ? "same" : "DIFFERENT"); } setEnabled(true);
  for (int k = 0; k < 9; k++) call(w, wc, "OnClickUndo"); step("undone"); logf("selftest: AUTORUN after undo %s, file %s", show(now()) == before ? "same as at the start" : "DIFFERENT", disk() == before ? "same" : "DIFFERENT");
  call(w, wc, "OnClickAddLast"); { auto v = autorun::read(now()); logf("selftest: AUTORUN new last step is %s long, %zu steps", autorun::text(v.back().end - autorun::start(v, v.size() - 1)).c_str(), v.size()); } call(w, wc, "OnClickPlayLast"); { auto v = autorun::read(now()); logf("selftest: AUTORUN play to the end: frame %d of %s", at<int>(at<void*>(gs, F.gsGame), il2::off(il2::cls(N_, "Game"), "frame")), autorun::text(v.back().end).c_str()); } call(w, wc, "OnClickUndo");
  auto frameNow = [&] { return at<int>(at<void*>(gs, F.gsGame), il2::off(il2::cls(N_, "Game"), "frame")); }; auto gc = il2::cls(N_, "GameScreen");
  { auto D = il2::cls(N_, "DataController"); auto d = il2::invoke(C.dataGet, nullptr, nullptr); int o = il2::off(D, "<ServerConstants>k__BackingField"); auto c = il2::cls(N_, "ServerConstants"); if (!at<void*>(d, o)) { auto x = il2::newObject(c); il2::invoke(il2::method(c, ".ctor", 0), x, nullptr); il2::setRef(d, o, x); } void* x = at<void*>(d, o); for (int k = 0x10; k < 0x20; k += 8) if (!at<int64_t>(x, k)) at<int64_t>(x, k) = 1 << 20; }      // without a login the game does not know how long a replay may be
  for (int k = 0; k < 2; k++) { int f = 100; void* la[] = {now()}; bool t; il2::invoke(il2::method(gc, "LoadAutorun", 1), gs, la, &t); call(gs, gc, "AutorunSeek", {&f}); int f1 = frameNow(); auto x1 = at<float>(at<void*>(gs, F.gsChar), sim::O.pos); call(gs, gc, "AutorunNextFrame"); int f2 = frameNow(); call(gs, gc, "AutorunPrevFrame"); int f3 = frameNow(); auto x3 = at<float>(at<void*>(gs, F.gsChar), sim::O.pos);
    logf("selftest: AUTORUN %s: seek to frame %d, next %d, back %d, place %s, cbf %d", k ? "CBF off" : "CBF on", f1, f2, f3, x1 == x3 ? "the same" : "DIFFERENT", run.cbf); call(w, wc, "OnClickPlayLast"); logf("selftest: AUTORUN %s: play to the end: frame %d", k ? "CBF off" : "CBF on", frameNow()); setEnabled(false); }
  play(now()); stage = 3; return true;
}
static void frame() {
#ifdef __ANDROID__
  openPhoneSettings();
#endif
  clockLog(); if (bare()) return;                                    // from the per-frame pump
  if (on) beUser(); if (on && autorunTest()) return; if (!on || cur >= plans.size()) return;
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
  static bool k9; bool d9 = keyState(VK_F9) & 0x8000; if (d9 && !k9 && gs) openBoard(); k9 = d9; watchBoard();
  if (opened) for (auto w : {"rejected", "could not be uploaded", "missing", "not uploaded", "does not know"}) if (lastToast.find(w) != std::string::npos) { std::string t = lastToast; lastToast.clear(); done(t.c_str()); return; }
  if (opened && plat::ms() - opened > (plans[cur].in.empty() ? 600000 : 40000)) { opened = 0; done("TIMEOUT"); return; }
  if (wait == 40) { int en = 0; void* a[] = {&en}; auto lc = il2::cls(N, "Localization"); auto get = il2::method(lc, "get_Instance", 0); il2::invoke(il2::method(lc, "Initialize", 1), get ? il2::invoke(get, nullptr, nullptr) : nullptr, a); il2::missing.clear(); }
  if (menuTest()) {
    if (wait % 30 == 0) toFront();
    if (++wait == 60) openMenu();
    if (wait % 200 == 0) logf("selftest: menu in front %d", menuInFront());
    if (wait > 200) scoreTest();
    if (wait > 60) { static Il2CppClass *cg = il2::cls("UnityEngine", "CanvasGroup"), *an = il2::cls(N, "AnimController"); static MI alpha = il2::method(cg, "set_alpha", 1), stop = il2::method(an, "Stop", 0); auto al = il2::invoke(C.alertGet, nullptr, nullptr); static int n; static bool k5; static int seen; if (seen != alerts) { seen = alerts; n = 0; } bool d6 = key('6'), d5 = key('5') || d6;
      if (d5 && !k5 && al) { auto bc = il2::cls("UnityEngine.UI", "Button"); auto bs = ui::all(ui::go(at<void*>(al, il2::off((Il2CppClass*)al->klass, "buttonContainer"))), bc); void* no[] = {nullptr}; size_t w = d6 && bs.size() > 1 ? 1 : 0; if (!bs.empty()) il2::invoke(il2::method(bc, "OnSubmit", 1), bs[w], no); logf("selftest: button %zu of %zu pressed", w + 1, bs.size()); n = -100000; } k5 = d5;
      if (al && cfg.introShown && ++n > 30) { void* t = ui::transform(ui::go(at<void*>(al, il2::off((Il2CppClass*)al->klass, "buttonContainer")))); for (int i = 0; i < 2; i++) if (void* q = ui::parent(t)) t = q;
        for (void* x : ui::all(ui::go(t), an)) il2::invoke(stop, x, nullptr); for (void* c : ui::all(ui::go(t), cg)) { float one = 1; void* a[] = {&one}; il2::invoke(alpha, c, a); } } }
    return; }
  static uint64_t since; if (!wait) since = plat::ms();       // by the clock: without graphics 60 frames can pass in 16 ms
  if (++wait >= 60 && wait < (1 << 29) && plat::ms() - since >= 1500) { wait = 1 << 29; opened = plat::ms(); next = 0; down = false; int i = 0, o = 8; void* a[] = {&i, &o}; bool t; auto s = il2::invoke(il2::method(il2::cls(N, "StartController"), "get_Instance", 0), nullptr, nullptr); logf("selftest: open %s", plans[cur].id.c_str()); { auto k = il2::cls(N, "StartController"); auto ui = at<void*>(s, il2::off(k, "loadingUI")); void* none[] = {nullptr}; if (ui) il2::invoke(il2::method((Il2CppClass*)((Object*)ui)->klass, "Close", 1), ui, none); }
    il2::invoke(loadTut, s, a, &t); if (t) logf("selftest: open threw"); }
}
// EXO_CBF_TRACE=2 in server mode: the complete state after every tick as text, to compare the C++ port (sim/) with. Windows build only, the offsets are those of its engine
static std::string dumpText; static uint64_t dumpShapes;
static std::string hx(float f) { char b[40]; snprintf(b, 40, "%a", f); return b; }
static void dumpTick(void* game, void* ch, uint32_t tick) {
#ifdef _WIN32
  static const bool on = plat::env("EXO_CBF_TRACE") == "2"; if (!on) return; auto& o = dumpText; char b[256]; auto raw = [&](void* p, int from, int to) { static const char* H = "0123456789abcdef"; for (int i = from; i < to; i++) { uint8_t v = at<uint8_t>(p, i); o += H[v >> 4]; o += H[v & 15]; } };
  if (tick <= 1) { o.clear(); dumpShapes = 0; }
  snprintf(b, 256, "T %u %a %d %a %d\n", tick, at<double>(game, sim::O.time), at<int>(game, sim::O.logicState), at<float>(game, sim::O.logicStateDuration), (int)at<bool>(at<void*>(game, sim::O.inputState), sim::O.jump)); o += b;
  static const auto isize = (int32_t (*)(void*))plat::symbol("il2cpp_class_instance_size"); auto size = [](void* p) { return isize(((Object*)p)->klass); };
  if (ch) { o += "C "; raw(ch, 0x20, size(ch)); o += "\n"; }
  void* list = at<void*>(game, sim::O.entities); for (int i = 0; i < at<int>(list, 0x18); i++) { void* e = at<void*>(at<void*>(list, 0x10), 0x20 + 8 * i); if (!e) continue; snprintf(b, 256, "E %d %s %d ", i, il2::className(e), at<int>(e, 0x20)); o += b; for (int k : {0x24, 0x28, 0x2C, 0x30, 0x34}) o += hx(at<float>(e, k)) + " "; raw(e, 0xA0, size(e)); o += "\n"; }
  // the world of the physics engine, found through the character's Rigidbody2D
  static const int bo = ch ? il2::off((Il2CppClass*)((Object*)ch)->klass, "body") : 0; void* rb = ch && bo ? at<void*>(ch, bo) : nullptr; void* nb = rb ? at<void*>(rb, 0x10) : nullptr; void* body = nb ? at<void*>(nb, 0x70) : nullptr; void* w = body ? at<void*>(body, 0x58) : nullptr;
  if (w) { std::string sh; int bi = 0; uint64_t h = 14695981039346656037ull; for (void* q = at<void*>(w, 0x19370); q; q = at<void*>(q, 0x68), bi++) {
      if (at<int>(q, 0)) { snprintf(b, 256, "B %d %d%s ", bi, at<int>(q, 0), q == body ? " *" : " -"); o += b; for (int k : {0xC, 0x10, 0x14, 0x18, 0x40, 0x44, 0x48}) o += hx(at<float>(q, k)) + " "; snprintf(b, 256, "%x\n", at<uint16_t>(q, 4)); o += b; }
      for (void* f = at<void*>(q, 0x70); f; f = at<void*>(f, 0x18)) { void* s = at<void*>(f, 0x28); int t = at<int>(s, 8); snprintf(b, 256, "F %d body%d col%d type%d sensor%d ", bi, at<int>(q, 0), at<int>(at<void*>(f, 0x68), 8), t, at<uint8_t>(f, 0x62)); sh += b; sh += "r" + hx(at<float>(s, 12)) + " f" + hx(at<float>(f, 0x30)) + " at " + (at<int>(q, 0) ? std::string("- -") : hx(at<float>(q, 0xC)) + " " + hx(at<float>(q, 0x10))) + " :"; int n = t == 0 ? 1 : t == 1 ? 2 : t == 2 ? at<int>(s, 0x98) : at<int>(s, 0x18); char* v = t == 0 || t == 1 ? (char*)s + 0x10 : t == 2 ? (char*)s + 0x18 : at<char*>(s, 0x10); for (int k = 0; k < n; k++) sh += " " + hx(at<float>(v, 8 * k)) + "," + hx(at<float>(v, 8 * k + 4)); sh += "\n"; } }
    for (char c : sh) h = (h ^ (uint8_t)c) * 1099511628211ull; if (h != dumpShapes) { dumpShapes = h; o += "S " + std::to_string(std::count(sh.begin(), sh.end(), '\n')) + "\n" + sh; } }
  static const int vo = il2::off(il2::cls(N, "Game"), "variables"), ro = il2::off(il2::cls(N, "Game"), "runningScripts"); if (void* d = at<void*>(game, vo)) if (void* en = at<void*>(d, 0x18)) for (int i = 0; i < at<int>(d, 0x20); i++) { char* e = (char*)en + 0x20 + 24 * i; if (at<int>(e, 0) < 0) continue; if (void* v = at<void*>(e, 16)) { o += "V " + std::to_string(at<int>(e, 8)) + " "; raw(v, 0x10, size(v)); o += "\n"; } }
  if (void* r = at<void*>(game, ro)) o += "R " + std::to_string(at<int>(r, 0x18)) + "\n";
#endif
}
// For these dumps any replay will do: only its first frame is read, and the run is as long as the input file says
static bool (*oReadFrame)(void*, void*, MI); static bool (*oEnded)(void*, MI);
static bool hReadFrame(void* v, void* snap, MI m) { return sv.loaded && sv.tick > 0 ? true : oReadFrame(v, snap, m); }
static bool hEnded(void* r, MI m) { return sv.loaded ? sv.tick >= sv.ticks : oEnded(r, m); }
static bool hookDump() { return plat::env("EXO_CBF_TRACE") != "2" || (hook(il2::method(il2::cls(N, "ReplayValidatorScreen"), "ReadReplayFrame", 1), (void*)hReadFrame, (void**)&oReadFrame, "ReadReplayFrame") && hook(il2::method(il2::cls(N, "Replay"), "IsEnded", 0), (void*)hEnded, (void**)&oEnded, "Replay.IsEnded")); }
static void writeDump(const std::string& p) { if (!dumpText.empty()) plat::write(p, dumpText); dumpText.clear(); }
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
static void done(const char* what) { diedOnce = false; logf("selftest: %s %s", plans[cur].id.c_str(), what); cur++; opened = 0; wait = cur < plans.size() ? 0 : 1 << 30; if (cur >= plans.size() && plat::env("EXO_CBF_AUTORUN").empty()) logf("selftest: all done"); }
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
