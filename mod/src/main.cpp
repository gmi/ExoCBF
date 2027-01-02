// ExoCBF: click between frames for Exoracer.
// Client: captures presses with their real time, splits the physics tick at that moment, keeps those runs away from the
//         official servers and sends them to the CBF server.
// Server: the same DLL inside a headless game replays a run from its inputs (EXO_CBF_SERVER=1).
#include "il2cpp.h"
#include "input.h"
#include "net.h"
#include "sim.h"
#include "update.h"
#ifdef __ANDROID__
#include "android.h"
#endif
#include <deque>
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

#ifndef MOD_VERSION
#define MOD_VERSION "2.0.0"
#endif
#ifdef _WIN32
#define SYSTEM "windows"
#elif defined(__ANDROID__)
#define SYSTEM "android"
#elif defined(__APPLE__)
#define SYSTEM "mac"
#else
#define SYSTEM "linux"
#endif
using MI = const MethodInfo*;

// ---- small helpers -------------------------------------------------------------------------------------------
void logf(const char* f, ...) {
  static std::mutex mx; static bool first = true; std::lock_guard l(mx); char b[4096]; auto w = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); time_t t = (time_t)(w / 1000); int n = (int)strftime(b, 32, "%H:%M:%S", localtime(&t)); n += snprintf(b + n, 16, ".%03d ", (int)(w % 1000));
  va_list a; va_start(a, f); int k = vsnprintf(b + n, sizeof b - n - 2, f, a); va_end(a); n = std::min(n + std::max(k, 0), (int)sizeof b - 2); b[n++] = '\n'; plat::write(plat::gameDir() + "cbf.log", std::string(b, n), !first); first = false;
}
static bool safeId(const std::string& s) { return !s.empty() && s.size() <= 64 && s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == std::string::npos; }
static std::string gameHash;                             // SHA-256 of the GameAssembly library: the server checks that it knows this build

#ifndef CBF_DEFAULT_SERVER
#define CBF_DEFAULT_SERVER ""                            // set by package.sh: the server players use without any setup
#endif

// ---- settings ------------------------------------------------------------------------------------------------
// The accounts on the leaderboard server belong to users of the game, so there is one token for each user who plays here. The user id itself is public and opens nothing.
// ticket: this device waits until the owner of the server allows it to use the account. Then the ticket is its token. oldToken: from before 1.5.7, for the first user it fits.
struct Login { std::string token, ticket, code; uint64_t at = 0; int tries = 0; bool joined = false; };      // at: not asked again before this time. joined: the server has seen the old token in this session
static struct { std::string server, oldToken; std::map<std::string, Login> users; bool enabled = true, introShown = false, updates = true, advanced = false; int hotkey = 8; } cfg;
static void loadCfg() {
  std::istringstream f(plat::read(plat::gameDir() + "cbf.ini")); std::string l;
  while (std::getline(f, l)) {
    while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back(); size_t e = l.find('='); if (l.empty() || l[0] == '#' || e == std::string::npos) continue;
    std::string k = l.substr(0, e), v = l.substr(e + 1);
    if (k == "server") cfg.server = v; else if (k == "token") cfg.oldToken = v; else if (!k.compare(0, 6, "token.") && !v.empty()) cfg.users[k.substr(6)].token = v; else if (!k.compare(0, 7, "ticket.") && !v.empty()) cfg.users[k.substr(7)].ticket = v; else if (k == "enabled") cfg.enabled = v != "0"; else if (k == "intro_shown") cfg.introShown = v == "1"; else if (k == "updates") cfg.updates = v != "0"; else if (k == "advanced_editor") cfg.advanced = v == "1";
    else if (k == "hotkey" && v.size() >= 2 && (v[0] == 'F' || v[0] == 'f')) { int n = atoi(v.c_str() + 1); if (n >= 1 && n <= 12) cfg.hotkey = n; }
  }
  while (!cfg.server.empty() && cfg.server.back() == '/') cfg.server.pop_back();
  if (cfg.server.empty()) cfg.server = CBF_DEFAULT_SERVER;
}
static void saveCfg() {
  std::string s = "# ExoCBF settings\n# server: only to use another CBF leaderboard server, e.g. https://cbf.example.com. Empty = the built-in one\nserver=" + (cfg.server == CBF_DEFAULT_SERVER ? "" : cfg.server) +
    "\n# hotkey: turns CBF on and off (F1-F12)\nhotkey=F" + std::to_string(cfg.hotkey) + "\nenabled=" + (cfg.enabled ? "1" : "0") +
    "\n# updates: set to 0 to stop looking for new versions of the mod at the start of the game\nupdates=" + (cfg.updates ? "1" : "0") +
    "\n# advanced_editor: 1 = levels are uploaded to the CBF server, with network scripts\nadvanced_editor=" + (cfg.advanced ? "1" : "0") +
    "\n# intro_shown: set to 0 to see the welcome message again\nintro_shown=" + (cfg.introShown ? "1" : "0") +
    "\n# token: the secret of this device for the leaderboard server, one for each user of the game who plays here. Do not share it.\n# ticket: this device waits until the owner of the server allows it\n" + (cfg.oldToken.empty() ? "" : "token=" + cfg.oldToken + "\n");
  for (auto& [id, l] : cfg.users) if (!l.token.empty()) s += "token." + id + "=" + l.token + "\n"; else if (!l.ticket.empty()) s += "ticket." + id + "=" + l.ticket + "\n";
  plat::write(plat::gameDir() + "cbf.ini", s);
}

// ---- resolved names ------------------------------------------------------------------------------------------
static struct {
  int gsGame, gsChar, gsLevel, gsLocalRun, gsRunId, gsAutorun, gsAutorunActive, lvId, lvVer, ctxOrigin, ctxParams, ctxSpect, ctxSocket, gpMode;
  int lrId, lrVer, lrLevel, lrTime, lrUpload, lrAutorun, ldSettings, lsControl, cJump, cAlt, cLeft, cRight, aT1, aC1, aT2, aC2, lvDir;
  int dcUser, uId, uName, uCountry, uSkin, uGlider, uHook, uTrail, uTrail2, uIcon;
  int vsRunData, vsChar, vsGame, rdId, rrCallback7, rrCallback3, rrCallback1, rbTab, rbScope, rbOpen, rbGlobalToggle, rbGlobalDivider, rbFriendsToggle, rbWorld, rbRegion, rbFriends, setModel, menuWide, menuTall, phoneModel;
} F;
static struct { Il2CppClass *context, *localData, *cl7, *cl3, *cl1; MI getReplayPath, persistent, toastGet, toastShow, dataGet, cb7, cb3, cb1, timeScale, setFps, isOnline, updateBoard, startValidator, loadLocal, levelPath, openUrl, alertGet, alertOk, alertOpen, screensGet, screenNow, uiFocused, screenFocused, focused; uint32_t boardPin; } C;

static std::string lastToast;
static void toast(const std::string& s) {
  lastToast = s;
  logf("toast: %s", s.c_str()); if (!C.toastGet || !C.toastShow) return;
  if (auto t = il2::invoke(C.toastGet, nullptr, nullptr)) { void* a[] = {il2::str(s)}; il2::invoke(C.toastShow, t, a); }
}

#include "ui.inc"

// ---- client: one run -----------------------------------------------------------------------------------------
struct Run { bool cbf = false, upload = false, wasOk = false, held = false; std::string id, why; uint32_t ticks = 0, timed = 0, followed = 0;      // timed: changes of the jump button the mod saw itself. followed: only the game saw them, 60 times per second
  int mismatch = 0; std::vector<char> late;
  int64_t winEnd = 0, minLag = INT64_MAX; int lagN = 0; std::vector<Event> ev; };
static Run run; static std::map<std::string, Run> finished; static void* gs; static uint32_t splitTicks;
static bool inGsStep, inputSeen, overUi;
namespace autorun { static bool ready, playing; static std::vector<Event> plan; }      // playing: this tick's presses are in "plan", they come from the steps of an autorun
struct Flag { bool& f; Flag(bool& x) : f(x) { f = true; } ~Flag() { f = false; } };

static const char* blocked(void* g) {                    // reason why this level can not use CBF, or null
  auto ctx = il2::staticRef(C.context, "<Instance>k__BackingField"); if (!ctx) return "no game context";
  auto gp = at<void*>(ctx, F.ctxParams); if (!gp || at<int>(gp, F.gpMode) != 0) return "online races use normal input";
  if (at<bool>(ctx, F.ctxSpect)) return "spectating";
  int o = at<int>(ctx, F.ctxOrigin); if (o == 5 || at<void*>(ctx, F.ctxSocket)) return "online lobbies use normal input";
  bool threw = false; auto on = il2::invoke(C.isOnline, g, nullptr, &threw); if (threw || !on || *(bool*)(on + 1)) return "online games use normal input";
  if (at<void*>(g, F.gsAutorun) && !autorun::ready) return "autorun";
  return nullptr;
}
static void readBindings(void* level) {
  auto ld = il2::staticRef(C.localData, "<Instance>k__BackingField"); if (!ld) return;
  auto s = at<void*>(ld, F.ldSettings); auto c = s ? at<void*>(s, F.lsControl) : nullptr; if (!c) return;
  std::vector<Binding> b; auto add = [&](int f) { auto a = at<void*>(c, f); if (!a) return;
    for (auto [t, k] : {std::pair{F.aT1, F.aC1}, std::pair{F.aT2, F.aC2}}) if (int ty = at<int>(a, t); ty == 1 || ty == 2) b.push_back({ty, at<int>(a, k)}); };
  add(F.cJump); add(F.cAlt); if (level && at<bool>(level, F.lvDir)) { add(F.cLeft); add(F.cRight); }
  input::setBindings(b);
}

#ifdef CBF_SELFTEST
namespace selftest { static void feed(void*, int64_t, int64_t, std::vector<Press>&); static void done(const char*); static void frame(); static bool setup(); static void trace(void*); static void onRestart(); static void finalized(void*); static void officialAnswer(void*); static bool request(void*, void*); static void netAction(int, size_t); static void dumpTick(void*, void*, uint32_t); static void writeDump(const std::string&); static bool hookDump(); static double workMs; }
#define SELFTEST(x) selftest::x
#else
#define SELFTEST(x) (void)0
#endif
#ifdef __ANDROID__
// The game's own rule for touches: any finger that did not land on a button holds the jump, and fingers that overlap are one press.
static void* gameInput; static std::vector<int> fingers, onButtons; struct V3 { float x, y, z; }; static MI screenW, screenH, miOverUi;
static float screenSize(MI m) { auto o = il2::invoke(m, nullptr, nullptr); return o ? (float)*(int*)(o + 1) : 1; }
static std::vector<Press> touchPresses(int64_t until) {
  std::vector<Press> r; auto drop = [](std::vector<int>& v, int id) { v.erase(std::remove(v.begin(), v.end(), id), v.end()); };
  for (auto& t : input::takeTouches(until)) {
    bool before = !fingers.empty(); drop(fingers, t.id); drop(onButtons, t.id);
    if (t.down) { V3 p = {t.x * screenSize(screenW), (1 - t.y) * screenSize(screenH), 0}; bool ui = gameInput && ((bool (*)(void*, V3, MI))miOverUi->methodPointer)(gameInput, p, miOverUi); (ui ? onButtons : fingers).push_back(t.id); }
    if (before != !fingers.empty()) r.push_back({t.t, !before, false}); }
  return r;
}
static void fingersFollow(bool held) { if (!held) { onButtons.insert(onButtons.end(), fingers.begin(), fingers.end()); fingers.clear(); } else if (fingers.empty()) fingers.swap(onButtons); }   // the game saw it differently, e.g. a finger that slid off a button
#endif
static void (*oRestart)(void*, MI);
static void netStop();
static void hRestart(void* g, MI m) {
  netStop(); gs = g; SELFTEST(onRestart()); oRestart(g, m); run = Run(); run.id = il2::utf8(at<Il2CppString*>(g, F.gsRunId));
  auto level = at<void*>(g, F.gsLevel); const char* no = blocked(g);
  run.cbf = cfg.enabled && !no; run.upload = run.cbf;
  if (run.cbf && level) {
    readBindings(level); auto ctx = il2::staticRef(C.context, "<Instance>k__BackingField");
    if (at<int>(ctx, F.ctxOrigin) == 17) { run.upload = false; run.why = "editor"; }
    auto p = il2::invoke(C.persistent, level, nullptr); if (p && *(bool*)(p + 1)) { run.upload = false; run.why = "this level uses saved variables, the server can not replay it"; }
  }
  if (at<void*>(g, F.gsAutorun)) { run.upload = false; run.why = "autorun"; }
  input::setActive(run.cbf); input::rate();
  if (cfg.enabled && no) logf("CBF off for this run: %s", no);
}

static int64_t windowEnd(int64_t start, int64_t period, int64_t now) {
  // The tick simulates real time [start, end]. It advances by one period per tick, never past "now", and slowly closes
  // any extra delay left behind by a stutter, so the input delay is constant and small.
  int64_t end = start + period; if (end > now) end = now;
  if (now - end > plat::freq() / 2) end = now;
  run.minLag = std::min(run.minLag, now - end);
  if (++run.lagN >= 30) { if (run.minLag > plat::freq() / 700) end += run.minLag - plat::freq() / 2000; run.lagN = 0; run.minLag = INT64_MAX; }
  return end;
}
#ifdef __ANDROID__
#define FOLLOW(x) fingersFollow(x)
#else
#define FOLLOW(x) (void)0
#endif
static void clientTick(sim::StepFn orig, void* game, float dt, bool partial, MI m) {
  void* in = at<void*>(game, sim::O.inputState); int64_t now = plat::now();
  float ts = 1; if (auto o = il2::invoke(C.timeScale, nullptr, nullptr)) ts = std::max(0.05f, *(float*)(o + 1));
  auto period = (int64_t)(dt * plat::freq() / ts); if (!run.winEnd) run.winEnd = now - period;
  int64_t start = run.winEnd, end = windowEnd(start, period, now); run.winEnd = end;
#ifdef __ANDROID__
  auto presses = touchPresses(end); int64_t lastEvent = input::lastTouchTime();
#else
  auto presses = input::take(end); int64_t lastEvent = input::lastEvent();
#endif
  if (autorun::playing) {                                                   // what the player presses meanwhile is thrown away. Afterwards the player can go on
    autorun::playing = false; std::vector<Event> ev; bool cur = run.held; for (auto& e : autorun::plan) if ((e.kind == EV_DOWN) != cur) { cur = !cur; ev.push_back(e); }
    run.wasOk = false; run.late.clear(); run.mismatch = 0; run.ev.insert(run.ev.end(), ev.begin(), ev.end()); if (std::any_of(ev.begin(), ev.end(), [](Event& e) { return e.frac; })) splitTicks++;
    sim::tick(orig, game, dt, partial, m, ev.data(), (int)ev.size(), run.held); run.ticks++; SELFTEST(trace(game)); return; }
#ifdef CBF_SELFTEST
  selftest::feed(in, start, end, presses);
#endif
  bool polled = at<bool>(in, sim::O.jump); Event ev[MAX_EVENTS_PER_TICK]; int n = 0; bool cur = run.held;
  auto late = std::move(run.late); run.late.clear();
  auto put = [&](uint32_t f, bool d) {                                     // f: when in this tick. Rounded down to the grid; changes in one slot move to the next free one, if needed in the next tick
    if (d == cur) return; f = f / SLOT * SLOT; if (n && f <= ev[n - 1].frac) f = ev[n - 1].frac + SLOT; cur = d;
    if (run.late.empty() && f < 65536 && n < MAX_EVENTS_PER_TICK) ev[n++] = {run.ticks, (uint16_t)f, (uint8_t)(d ? EV_DOWN : EV_UP), 0};
    else if (run.late.size() < 4) run.late.push_back(d); else run.late.pop_back();          // faster than the grid for long: leave out a press and its release
  };
  bool ok = inputSeen && at<bool>(game, sim::O.inputEnabled);
  if (!ok) put(0, false);                                                  // menu open or input disabled by the level
  else if (!run.wasOk) { put(0, polled); FOLLOW(polled); }
  else {
    for (char d : late) put(0, d);
    // A change the capture did not see comes from a device it does not know (gamepad): follow the game's own input at once. Shortly after
    // a captured change the two may differ for a moment, so wait a few ticks then.
    if (polled != cur && presses.empty() && (run.mismatch >= 3 || now - lastEvent > plat::freq() / 5)) { put(0, polled); run.mismatch = 0; run.followed++; FOLLOW(polled); }
    for (auto& p : presses) if (!(p.down && p.mouse && overUi)) run.timed++, put(end > start && p.qpc > start ? (uint32_t)std::min<int64_t>(65535, (p.qpc - start) * 65536 / (end - start)) : 0, p.down);
    run.mismatch = cur != polled ? run.mismatch + 1 : 0;
  }
  run.wasOk = ok;
  if (std::any_of(ev, ev + n, [](Event& e) { return e.frac; })) splitTicks++;
  run.ev.insert(run.ev.end(), ev, ev + n);
  sim::tick(orig, game, dt, partial, m, ev, n, run.held);
  run.ticks++; SELFTEST(trace(game));
}

static void (*oGsStep)(void*, float, MI);
static void hGsStep(void* g, float dt, MI m) { sim::recover(); Flag f(inGsStep); inputSeen = false; gs = g; oGsStep(g, dt, m); }
static void (*oInput)(void*, MI);
#ifdef __ANDROID__
static void hInput(void* s, MI m) { inputSeen = true; gameInput = s; oInput(s, m); }
#else
static void hInput(void* s, MI m) { inputSeen = true; overUi = false; oInput(s, m); }
struct V3 { float x, y, z; };
static bool (*oOverUi)(void*, V3, MI);
static bool hOverUi(void* s, V3 p, MI m) { return overUi = oOverUi(s, p, m); }
#endif
static void (*oScripts)(void*, float, MI);
namespace network { static void tick(void* g); static void stop(const std::string& why, bool tell); static bool advanced(const std::string& level); }      // network.inc
static void hScripts(void* g, float dt, MI m) { network::tick(g); sim::scriptsDt(g, dt); oScripts(g, dt, m); }
static void (*oActivations)(void*, float, MI);
static void hActivations(void* g, float dt, MI m) { sim::scriptsDt(g, dt); oActivations(g, dt, m); }
static void (*oEndFlag)(void*, void*, MI); static void* flagCollider;
static void hEndFlag(void* c, void* collider, MI m) { flagCollider = collider; oEndFlag(c, collider, m); flagCollider = nullptr; }
static void (*oFinishLevel)(void*, void*, MI);
static void hFinishLevel(void* c, void* flag, MI m) { sim::touchedFlag(c, flag, flagCollider); oFinishLevel(c, flag, m); }
static void (*oReviveCp)(void*, MI);
static void hReviveCp(void* c, MI m) {
  if (run.cbf && gs && at<void*>(gs, F.gsChar) == c) run.ev.push_back({run.ticks, 0, EV_REVIVE, 0});
  oReviveCp(c, m);
}
static bool (*oRevive)(void*, MI);
static bool hRevive(void* c, MI m) { if (run.cbf) { run.upload = false; run.why = "revive or teleport was used"; } return oRevive(c, m); }

// ---- keeping CBF runs away from the official servers -----------------------------------------------------------
// While the game creates the record of a CBF run, its own "autorun" flag is set. The game then marks the run as
// not uploadable and gives no medals or achievements. The upload calls are blocked as well.
static std::set<std::string> cbfIds; namespace autorun { static void keep(const Run& r); }
static bool isCbf(const std::string& id) { return cbfIds.count(id) || (run.cbf && run.id == id); }
static void rememberCbf(const std::string& id) { if (cbfIds.insert(id).second) plat::write(plat::gameDir() + "cbf_runs.txt", id + "\n", true); }
static void (*oEnding)(void*, MI);
static void hEnding(void* g, MI m) {
  if (!run.cbf) return oEnding(g, m);
  rememberCbf(run.id); { Flag f(at<bool>(g, F.gsAutorunActive)); oEnding(g, m); }
  if (auto lr = at<void*>(g, F.gsLocalRun)) { at<bool>(lr, F.lrAutorun) = true; at<int>(lr, F.lrUpload) = 2; }
  logf("CBF run finished: %u ticks, %zu inputs (%u timed by the mod, %u only seen by the game), %u split ticks%s", run.ticks, run.ev.size(), run.timed, run.followed, splitTicks, input::rate().c_str()); splitTicks = 0;
  static bool told; if (!told && run.followed >= 6 && run.followed > run.timed) { told = true; toast("CBF could not time your presses in this run. That is normal for a gamepad, otherwise please report it"); }
  autorun::keep(run); finished[run.id] = run;
}
static void (*oUpload)(void*, void*, void*, bool, void*, MI);
static void hUpload(void* s, void* ctx, void* lr, bool force, void* cb, MI m) {
  if (lr && isCbf(il2::utf8(at<Il2CppString*>(lr, F.lrId)))) { logf("official upload skipped for a CBF run"); return; }
  static int oL = lr ? il2::off((Il2CppClass*)((Object*)lr)->klass, "levelId") : 0; if (lr && network::advanced(il2::utf8(at<Il2CppString*>(lr, oL)))) { toast("Turn CBF on to get on the leaderboard of an advanced level"); return; }
  oUpload(s, ctx, lr, force, cb, m);
}
static void (*oUploadTeam)(void*, void*, void*, MI);
static void hUploadTeam(void* s, void* lr, void* cb, MI m) { if (lr && isCbf(il2::utf8(at<Il2CppString*>(lr, F.lrId)))) return; oUploadTeam(s, lr, cb, m); }
static void (*oRewards)(Il2CppString*, int, int, void*, MI);
static void hRewards(Il2CppString* l, int v, int medal, void* cb, MI m) { if (run.cbf) return; oRewards(l, v, medal, cb, m); }

// ---- CBF server: account, upload, leaderboard -------------------------------------------------------------------
static void* user() { auto d = il2::invoke(C.dataGet, nullptr, nullptr); return d ? at<void*>(d, F.dcUser) : nullptr; }
static std::string userId() {                             // empty: nobody is logged in
  auto u = user(); std::string s = u ? il2::utf8(at<Il2CppString*>(u, F.uId)) : ""; return s.size() <= 128 && s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.:-") == std::string::npos ? s : "";
}
static std::string userJson() {
  auto u = user(); auto s = [&](int o) { return jsonStr(u ? il2::utf8(at<Il2CppString*>(u, o)) : ""); };
  return "\"name\":" + s(F.uName) + ",\"country\":" + std::to_string(u ? at<int>(u, F.uCountry) : 0) + ",\"playerIcon\":" + s(F.uIcon) + ",\"skin\":" + s(F.uSkin) +
    ",\"gliderSkin\":" + s(F.uGlider) + ",\"hookSkin\":" + s(F.uHook) + ",\"trail\":" + s(F.uTrail) + ",\"secondaryTrail\":" + s(F.uTrail2);
}
// Runs that the server has not verified yet. The leaderboard shows them at once, so the player does not have to wait for the server (see withOwn below).
struct Own { std::string id, level, row, replay; int64_t ms; int country; std::string who; }; static std::string nowUser; static std::vector<Own> own; static bool boardOld;      // who: the user who played it. nowUser: who is logged in
static void forgetOwn(const std::string& id) { std::erase_if(own, [&](Own& o) { return o.id == id; }); boardOld = true; }
#ifdef __ANDROID__
static const int PLATFORM = 1;                            // NyanStudio.Platform: 1 Android, 16 Steam. The leaderboard shows a phone or a computer
#else
static const int PLATFORM = 16;
#endif
static void addOwn(const std::string& id, const std::string& level, int ver, int64_t ms, const std::string& replay) {
  auto u = user(); auto s = [&](int o) { std::string t = u ? il2::utf8(at<Il2CppString*>(u, o)) : ""; return jsonStr(t.empty() ? "default" : t); };      // as the server does it
  int country = u ? at<int>(u, F.uCountry) : 0; std::string t = std::to_string(ms), name = u ? il2::utf8(at<Il2CppString*>(u, F.uName)) : "";
  char date[40]; time_t now = std::time(nullptr); std::strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&now));
  own.push_back({id, "?levelId=" + level + "&levelVersion=" + std::to_string(ver), "{\"id\": " + jsonStr(id) + ", \"user\": {\"id\": \"cbf-own\", \"displayName\": " + jsonStr(name + " (checking)") + ", \"clubName\": null, \"playerIcon\": " + s(F.uIcon) + ", \"skin\": " + s(F.uSkin) +
    ", \"gliderSkin\": " + s(F.uGlider) + ", \"hookSkin\": " + s(F.uHook) + ", \"trail\": " + s(F.uTrail) + ", \"secondaryTrail\": " + s(F.uTrail2) + ", \"country\": " + std::to_string(country) + "}, \"levelId\": " + jsonStr(level) + ", \"levelVersion\": " + std::to_string(ver) +
    ", \"country\": " + std::to_string(country) + ", \"time\": " + t + ", \"serverTime\": " + t + ", \"lapTimes\": [], \"date\": \"" + date + "\", \"platform\": " + std::to_string(PLATFORM) + ", \"global\": true}", replay, ms, country, userId()}); boardOld = true;
}
// level: as a query. best: the server confirmed that the run is faster than the player's best there.
// A run is kept and sent again when the server is unreachable or busy (status 0, 429, 5xx).
// who, info: the user who played it and the public parts of the profile, both from the moment of the finish. Empty: nobody was logged in, so the run is for whoever logs in next.
struct Pending { std::string id, head, files, level, who, info; int64_t ms; int tries; uint64_t at; bool best; }; static std::vector<Pending> outbox; static bool sending;
static bool again(Pending p, int status, const std::string& why) {
  if (status != 0 && status != 429 && status < 500) return false;
  if (++p.tries >= 12) { forgetOwn(p.id); toast("CBF run could not be uploaded: " + why); return true; }
  if (p.tries == 1) toast("CBF: " + why + ", trying again soon"); p.at = plat::ms() + 5000ull * p.tries; outbox.push_back(std::move(p)); return true;
}
struct Checking { std::string level, who; uint64_t until; }; static std::map<std::string, Checking> pendingRuns; static uint64_t nextPoll;
static std::string msText(const std::string& ms) { long long t = atoll(ms.c_str()); char b[32]; snprintf(b, 32, "%lld.%03lld", t / 1000, t % 1000); return b; }
static void result(const std::string& id, const std::string& j) {
  std::string st = jsonGet(j, "status"); if (st == "queued" || st == "running") return;
  pendingRuns.erase(id); forgetOwn(id);
  if (st == "accepted") { std::string rk = jsonGet(j, "rank"); toast("CBF run verified: " + msText(jsonGet(j, "timeMs")) + "s" + (rk == "0" ? " (your copy of this level is not the common one, so it is not ranked)" : ", rank #" + rk)); }
  else toast("CBF run rejected: " + jsonGet(j, "error"));
#ifdef CBF_SELFTEST
  if (st == "accepted") selftest::done(j.c_str());
#endif
}
static std::string part(const std::string& s) { uint32_t n = (uint32_t)s.size(); return std::string((char*)&n, 4) + s; }
static void upload(const Run& r, const std::string& replay, const std::string& levelFile, const std::string& level, int ver, int64_t ms, const std::string& levelName) {
  EventHeader h = {{'C', 'B', 'F', 'E'}, EVENT_VERSION, r.ticks, (uint32_t)r.ev.size()};
  std::string ev((char*)&h, sizeof h); ev.append((char*)r.ev.data(), r.ev.size() * sizeof(Event));
  std::string j = "{\"runId\":" + jsonStr(r.id) + ",\"levelId\":" + jsonStr(level) + ",\"levelVersion\":" + std::to_string(ver) + ",\"timeMs\":" + std::to_string(ms) +
    ",\"mod\":\"" MOD_VERSION "\",\"gameHash\":\"" + gameHash + "\"," + (levelName.empty() ? "" : "\"levelName\":" + jsonStr(levelName) + ",");
  std::string who = userId(), query = "?levelId=" + level + "&levelVersion=" + std::to_string(ver); Login none, &l = who.empty() ? none : cfg.users[who];
  if (l.token.empty()) {                                  // the runs have to wait, maybe for long: only the best one of each level
    for (auto& p : outbox) if (p.who == who && p.level == query && p.ms <= ms) { forgetOwn(r.id); toast("CBF: " + msText(std::to_string(ms)) + "s, your best is " + msText(std::to_string(p.ms)) + "s"); return; }
    std::erase_if(outbox, [&](Pending& p) { bool x = p.who == who && p.level == query; if (x) forgetOwn(p.id); return x; });
    if (who.empty()) { static bool told; if (!told) { told = true; toast("CBF: log in to the game, then your run is sent to the leaderboard"); } }
    else if (!l.code.empty()) toast("CBF: your run waits until the server's owner allows this device. Code: " + l.code); else l.at = 0; }
  outbox.push_back({r.id, j, part(ev) + part(replay) + part(levelFile), query, who, who.empty() ? "" : userJson(), ms, 0, 0, false});
}
static std::string errorOf(const net::Reply& r) { std::string e = jsonGet(r.body, "error"); return !e.empty() ? e : r.status ? "server error " + std::to_string(r.status) : "the server could not be reached"; }
static struct { std::string say, detail; } note;         // a message that waits for the main menu
static void showToken() { auto it = cfg.users.find(nowUser); net::setToken(it == cfg.users.end() ? "" : it->second.token); boardOld = true; }      // the leaderboard shows the position of whoever is logged in
static void watchUser() {
  static bool first = true; std::string id = userId(); if (id == nowUser && !first) return; first = false; nowUser = id; showToken(); logf("user of the game: %s", id.empty() ? "nobody is logged in" : (id.substr(0, 6) + "...").c_str());
}
// Gets this device's token for a user of the game: a new account, the account from an older version of the mod, or a place in the list of devices that the owner of the server has to allow.
static void join(const std::string& who, const std::string& info) {
  sending = true; Login& l = cfg.users[who]; const std::string& t = l.token.empty() ? l.ticket : l.token;
  net::requestAs(cfg.oldToken, "POST", "/v1/register", "{\"userId\":" + jsonStr(who) + (t.empty() ? "" : ",\"ticket\":" + jsonStr(t)) + ",\"mod\":\"" MOD_VERSION "\",\"system\":\"" SYSTEM "\"," + info + "}", [who](net::Reply r) {
    sending = false; Login& l = cfg.users[who]; std::string t = jsonGet(r.body, "token"), code = jsonGet(r.body, "code"), ticket = jsonGet(r.body, "ticket"); bool waited = !l.code.empty();
    if (r.status == 200 && !t.empty()) {
      std::string keep = jsonGet(r.body, "keepOld"); if (keep.empty() && !cfg.oldToken.empty()) t = cfg.oldToken;      // a server from before 1.5.7 does not look at the old token and made a new account: stay with the old one
      if (keep != "true") cfg.oldToken.clear(); l = Login(); l.token = t; l.joined = true; saveCfg(); showToken(); logf("leaderboard account: number %s", jsonGet(r.body, "playerId").c_str());
      if (waited) toast("CBF: the server's owner has allowed this device"); return; }
    if (r.status == 202 && !code.empty() && !ticket.empty() && l.token.empty()) {
      l.ticket = ticket; l.at = plat::ms() + 20000; l.tries = 0; if (code == l.code) return; l.code = code; saveCfg();
      toast("CBF: you already have an account. Code for the server's owner: " + code);
      note.say = "You already have a CBF account.\n\n<size=80%>To use it on this device too, tell the owner\nof the leaderboard server this code: <b>" + code + "</b></size>"; note.detail = "Your runs wait until the owner has allowed it. They are lost if you close the game first."; return; }
    bool later = r.status == 0 || r.status == 429 || r.status >= 500, runs = std::any_of(outbox.begin(), outbox.end(), [&](Pending& p) { return p.who == who; }); l.tries++; l.at = plat::ms() + 5000ull * std::min(l.tries, 12); std::string why = errorOf(r);
    if (later && l.tries == 1 && runs && l.token.empty()) toast("CBF: " + why + ", trying again soon");
    if (later && (l.tries < 12 || waited || !runs)) return;
    logf("no leaderboard account: %s", why.c_str()); l.code.clear(); l.tries = 0; l.at = plat::ms() + 600000; l.joined = true; if (!l.token.empty()) return;      // the next run asks at once
    std::erase_if(outbox, [&](Pending& p) { bool x = p.who == who; if (x) forgetOwn(p.id); return x; }); if (runs || waited) toast("CBF: could not register with the server: " + why); });
}
static void sendNext() {                                  // one upload at a time; gets a token first if this device has none for the user
  if (sending) return; uint64_t now = plat::ms();
  if (!nowUser.empty() && net::configured()) {            // an old token is tied to the user as soon as somebody is logged in, and a device that waits asks from time to time
    auto it = cfg.users.find(nowUser); bool known = it != cfg.users.end(); if ((!cfg.oldToken.empty() && !(known && it->second.joined)) || (known && it->second.token.empty() && !it->second.ticket.empty())) if (!known || now >= it->second.at) return join(nowUser, userJson()); }
  auto it = std::find_if(outbox.begin(), outbox.end(), [&](Pending& p) {
    if (p.who.empty() && !nowUser.empty()) { p.who = nowUser; p.info = userJson(); for (auto& o : own) if (o.id == p.id) o.who = nowUser; }
    if (p.who.empty() || now < p.at) return false; Login& l = cfg.users[p.who]; return !l.token.empty() || now >= l.at; });
  if (it == outbox.end()) return; if (cfg.users[it->who].token.empty()) return join(it->who, it->info);
  Pending p = std::move(*it); outbox.erase(it); sending = true; const std::string token = cfg.users[p.who].token;
  if (!p.best) {                                          // only a new personal best is uploaded
    for (auto& [id, c] : pendingRuns) if (c.level == p.level && c.who == p.who) { sending = false; p.at = plat::ms() + 1000; outbox.push_back(p); return; }   // an earlier run here is still being checked
    return net::requestAs(token, "GET", "/v1/me" + p.level, "", [p](net::Reply r) {
      sending = false; if (r.status != 200 && again(p, r.status, errorOf(r))) return;
      std::string b = r.status == 200 ? jsonGet(r.body, "time") : ""; Pending q = p; q.best = true;
      if (b.empty() || p.ms < atoll(b.c_str())) { outbox.insert(outbox.begin(), q); return; }
      forgetOwn(p.id); logf("not uploaded: %lld ms, best %s ms", (long long)p.ms, b.c_str()); toast("CBF: " + msText(std::to_string(p.ms)) + "s, your best is " + msText(b) + "s"); SELFTEST(done("not a best")); });
  }
  net::requestAs(token, "POST", "/v1/runs", "CBF1" + part(p.head + "\"userId\":" + jsonStr(p.who) + "," + p.info + "}") + p.files, [p](net::Reply r) {
    sending = false;
    if (r.status == 401 || r.status == 409) { cfg.users[p.who] = Login(); showToken(); Pending q = p; if (q.tries++ < 2) outbox.push_back(q); else { forgetOwn(p.id); toast("CBF run could not be uploaded: the server does not accept this account"); } return; }
    if (r.status == 200) { pendingRuns[p.id] = {p.level, p.who, plat::ms() + 180000}; nextPoll = plat::ms() + 400; return result(p.id, r.body); }
    if (!again(p, r.status, errorOf(r))) { forgetOwn(p.id); toast("CBF run rejected: " + errorOf(r)); } });
}
static std::string levelTitle(void* level) {              // community levels only: their name is not in the level file, and the server shows it on Discord
  auto c = ((Object*)level)->klass; auto get = [&](const char* f) { auto s = at<Il2CppString*>(level, il2::off((Il2CppClass*)c, f)); return s ? il2::utf8(s) : std::string(); };
  std::string n = get("levelName"), a = get("authorDisplayName"); return n.empty() || a.empty() ? n : n + " by " + a;
}
static void (*oFinalize)(void*, void*, void*, void*, void*, void*, bool, MI);
static void hFinalize(void* g, void* ctx, void* level, void* lr, void* fin, void* bot, bool race, MI m) {
  std::string id = lr ? il2::utf8(at<Il2CppString*>(lr, F.lrId)) : ""; auto it = finished.find(id);
  if (it != finished.end()) {
    Run r = it->second; finished.erase(it);
    if (!r.upload) { if (r.why != "autorun") toast("CBF run not uploaded: " + r.why); }      // nobody expects an autorun on a leaderboard
    else if (!net::configured()) toast("CBF run saved locally (no server set in cbf.ini)");
    else {
      auto p = il2::invoke(C.getReplayPath, lr, nullptr); std::string replay = p ? plat::read(il2::utf8((Il2CppString*)p)) : "";
      if (replay.empty()) toast("CBF: replay file missing, run not uploaded");
      else {                                                 // community levels: send the file the game downloaded; built-in levels have none
        auto lid = at<Il2CppString*>(lr, F.lrLevel); int ver = at<int>(lr, F.lrVer); void* a[] = {lid, &ver}; auto lp = il2::invoke(C.levelPath, nullptr, a);
        addOwn(r.id, il2::utf8(lid), ver, at<int64_t>(lr, F.lrTime), replay);
        upload(r, replay, lp ? plat::read(il2::utf8((Il2CppString*)lp)) : "", il2::utf8(lid), ver, at<int64_t>(lr, F.lrTime), lp && level ? levelTitle(level) : "");
      }
    }
  }
  oFinalize(g, ctx, level, lr, fin, bot, race, m); SELFTEST(finalized(lr));
}

// ---- leaderboard window: a CBF tab next to the normal boards ------------------------------------------------------
// The tab is a copy of the "Global" tab and reuses its page. While it is selected, the page's requests go to the CBF server,
// which answers in the format of the official API, so the game's own parser and list are used. Season and Global stay official.
static uint32_t tabPin; static bool cbfBoard, boardOpen, feeding; static int openOn = -1; static std::set<std::string> boardIds;   // boardIds: runs whose replay is on the CBF server
static bool toCbf() { return boardOpen && cbfBoard; }
// Puts the player's own unverified run into the server's leaderboard, in place of a slower one. The server sends the rows sorted, and the player's position.
static const char* NO_RUN = "{\"run\":null,\"position\":-2}";
static std::string withOwn(const std::string& body, const std::string& level, int country, bool onlyMine) {
  std::vector<std::string> rows; size_t p = body.find("\"runs\":"); p = p == std::string::npos ? p : body.find('[', p); if (p == std::string::npos) return onlyMine ? NO_RUN : body;
  int depth = 0; bool text = false; size_t from = 0;
  for (size_t i = p + 1; i < body.size(); i++) { char c = body[i]; if (text) { if (c == '\\') i++; else if (c == '"') text = false; continue; }
    if (c == '"') text = true; else if (c == '{' && !depth++) from = i; else if (c == '}' && depth && !--depth) rows.push_back(body.substr(from, i - from + 1)); else if (c == ']' && !depth) { p = i; break; } }
  std::string ps = jsonGet(body.substr(p), "position"); int pos = ps.empty() ? -2 : atoi(ps.c_str()); const Own* o = nullptr; for (auto& x : own) if (x.who == nowUser && x.level == level && (country < 0 || x.country == country) && (!o || x.ms < o->ms)) o = &x;
  auto timeOf = [](const std::string& row) { size_t i = row.find("\"time\":"); return i == std::string::npos ? INT64_MAX : (int64_t)atoll(row.c_str() + i + 7); };
  if (o && !(pos >= 0 && pos < (int)rows.size() && timeOf(rows[pos]) <= o->ms)) {
    if (pos >= 0 && pos < (int)rows.size()) rows.erase(rows.begin() + pos);
    pos = 0; while (pos < (int)rows.size() && timeOf(rows[pos]) <= o->ms) pos++;
    rows.insert(rows.begin() + pos, o->row); }
  if (onlyMine) return pos >= 0 && pos < (int)rows.size() ? "{\"run\": " + rows[pos] + ", \"position\": " + std::to_string(pos) + "}" : NO_RUN;
  std::string out = "{\"runs\": ["; for (size_t i = 0; i < rows.size(); i++) out += (i ? ", " : "") + rows[i]; return out + "], \"position\": " + std::to_string(pos) + "}";
}
static bool hasOwn(const std::string& level) { return std::any_of(own.begin(), own.end(), [&](Own& o) { return o.who == nowUser && o.level == level; }); }
static void feed(Il2CppClass* closure, MI parse, int cbOff, void* callback, const std::string& path, const char* empty, std::function<std::string(const std::string&)> change = nullptr) {
  uint32_t pin = il2::pin(callback);
  auto deliver = [=](net::Reply r) {
    if (r.status == 200 && change) r.body = change(r.body);
    for (size_t p = 0; r.status == 200 && (p = r.body.find("\"id\": \"", p)) != std::string::npos; ) { p += 7; size_t e = r.body.find('"', p); if (e == std::string::npos) break; boardIds.insert(r.body.substr(p, e - p)); }
    auto c = il2::newObject(closure); il2::setRef(c, cbOff, il2::target(pin)); il2::unpin(pin);
    int code = r.status == 200 ? 0 : r.status == 0 ? 5 : 1; void* a[] = {&code, il2::str(r.body)}; Flag f(feeding); il2::invoke(parse, c, a); };
  if (net::configured()) return net::request("GET", path, "", deliver);
  toast("This copy of the mod has no CBF leaderboard server"); net::Reply r; r.status = 200; r.body = empty; deliver(r);
}
static std::string levelQuery(Il2CppString* l, int v) { return "?levelId=" + il2::utf8(l) + "&levelVersion=" + std::to_string(v); }
static void board(const std::string& level, int country, void* cb) {
  feed(C.cl7, C.cb7, F.rrCallback7, cb, "/v1/leaderboard" + level + (country < 0 ? "" : "&country=" + std::to_string(country)), "{\"runs\":[],\"position\":-2}", [=](const std::string& b) { return hasOwn(level) ? withOwn(b, level, country, false) : b; });
}
static void mine(const std::string& level, void* cb) {     // the player's own row. With an unverified run it comes out of the whole board
  if (!hasOwn(level)) return feed(C.cl3, C.cb3, F.rrCallback3, cb, "/v1/me" + level, NO_RUN);
  feed(C.cl3, C.cb3, F.rrCallback3, cb, "/v1/leaderboard" + level, NO_RUN, [=](const std::string& b) { return withOwn(b, level, -1, true); });
}
static void (*oW)(Il2CppString*, int, void*, MI); static void hW(Il2CppString* l, int v, void* c, MI m) { 
  if (toCbf()) return board(levelQuery(l, v), -1, c);
#ifdef CBF_SELFTEST
  return selftest::officialAnswer(c);
#endif
  oW(l, v, c, m); }
static void (*oR)(Il2CppString*, int, int, void*, MI); static void hR(Il2CppString* l, int v, int co, void* c, MI m) { toCbf() ? board(levelQuery(l, v), co, c) : oR(l, v, co, c, m); }
// The player's own row. Hooked where the leaderboard window asks for it, and only while that window asks: DataController
// caches official personal bests for the rest of the game, CBF times must never end up in there.
static void (*oMine)(void*, Il2CppString*, int, void*, MI);
static void hMine(void* d, Il2CppString* l, int v, void* c, MI m) { toCbf() ? mine(levelQuery(l, v), c) : oMine(d, l, v, c, m); }
// Answers can arrive after the player has switched boards. The page has one list for both, so late answers are dropped.
static bool late() { return feeding != cbfBoard; }
static void (*oGotRun)(void*, int, void*, MI); static void hGotRun(void* ui, int r, void* run, MI m) { if (!late()) oGotRun(ui, r, run, m); }
using GotRuns = void (*)(void*, int, void*, int, MI); static GotRuns oGotW, oGotR, oGotF;
static void hGotW(void* ui, int r, void* l, int p, MI m) { if (!late()) oGotW(ui, r, l, p, m); }
static void hGotR(void* ui, int r, void* l, int p, MI m) { if (!late()) oGotR(ui, r, l, p, m); }
static void hGotF(void* ui, int r, void* l, int p, MI m) { if (!late()) oGotF(ui, r, l, p, m); }

static void* cbfTab(void* w) {                             // made once per window
  void* t = il2::target(tabPin); if (ui::alive(t)) return t; il2::unpin(tabPin); tabPin = 0;
  void* g = ui::go(at<void*>(w, F.rbGlobalToggle)); void* c = ui::copy(g, "CbfToggle"); void* d = ui::copy(at<void*>(w, F.rbGlobalDivider), "CbfDivider"); if (!c || !d) return nullptr;
  t = ui::counterpart(g, at<void*>(w, F.rbGlobalToggle), c, ui::cToggle); if (!t) return nullptr;
  ui::mute(t); ui::quiet(t, false); ui::label(c, "CBF"); ui::index(ui::transform(d), ui::integer(ui::sibling, ui::transform(g)) + 1); ui::active(d, true); ui::active(c, true);
  tabPin = il2::pin(t); return t;
}
static void forget(void* w) {                              // both boards share the page's cache
  for (int f : {F.rbWorld, F.rbRegion, F.rbFriends}) if (void* v = at<void*>(w, f)) { auto k = (Il2CppClass*)((Object*)v)->klass;
    il2::setRef(v, il2::off(k, "value"), nullptr); for (auto n : {"<Fetched>k__BackingField", "<AllFetched>k__BackingField", "<HasValue>k__BackingField"}) at<bool>(v, il2::off(k, n)) = false; }
}
static void (*oBoardUi)(void*, MI);
static void hBoardUi(void* w, MI m) {                      // RunBrowserUI.UpdateUI: runs on opening and on every tab change
  void* t = cbfTab(w); if (!t) return oBoardUi(w, m);
  bool want = openOn >= 0 ? openOn == 1 : ui::isOn(t); openOn = -1;
  if (want != cbfBoard) { cbfBoard = want; forget(w); logf("leaderboard: %s", want ? "CBF" : "normal"); }
  if (cbfBoard) { at<int>(w, F.rbTab) = 1; if (at<int>(w, F.rbScope) == 2) at<int>(w, F.rbScope) = 0; }
  ui::active(ui::go(at<void*>(w, F.rbFriendsToggle)), !cbfBoard);         // the CBF server does not know who your friends are
  { Flag f(boardOpen); oBoardUi(w, m); }
  ui::quiet(t, cbfBoard);
}
static void pollTab() {                                    // a click on the copied tab
  void* t = il2::target(tabPin); if (!ui::alive(t) || !ui::isOn(t) || cbfBoard) return;
  void* w = il2::target(C.boardPin); if (ui::alive(w)) il2::invoke(C.updateBoard, w, nullptr);
}
static void refreshBoard() {                               // after an own run was added, verified or refused. The game asks only once per level
  if (!boardOld) return; boardOld = false; void* w = il2::target(C.boardPin); if (!cbfBoard || !ui::alive(w)) return;
  forget(w); if (at<bool>(w, F.rbOpen) && at<int>(w, F.rbTab) == 1) il2::invoke(C.updateBoard, w, nullptr);
}
static void opening(void* w) { if (!ui::alive(il2::target(C.boardPin))) { il2::unpin(C.boardPin); C.boardPin = il2::pin(w); } if (cbfBoard) forget(w); openOn = cfg.enabled && net::configured(); }
static void (*oOpen1)(void*, void*, bool, void*, MI); static void hOpen1(void* w, void* d, bool g, void* cb, MI m) { opening(w); oOpen1(w, d, g, cb, m); }
static void (*oOpen2)(void*, void*, void*, void*, void*, MI); static void hOpen2(void* w, void* d, void* sel, void* base, void* cb, MI m) { opening(w); oOpen2(w, d, sel, base, cb, m); }
static void (*oReplayData)(Il2CppString*, int, Il2CppString*, Il2CppString*, void*, MI);
static void hReplayData(Il2CppString* l, int v, Il2CppString* id, Il2CppString* path, void* cb, MI m) {
  for (auto& o : own) if (o.id == il2::utf8(id)) {        // not on the server's board yet, but this is the run that was just made
    int code = plat::write(il2::utf8(path), o.replay) ? 0 : 5; auto c = il2::newObject(C.cl1); il2::setRef(c, F.rrCallback1, cb); void* a[] = {&code, nullptr}; il2::invoke(C.cb1, c, a); return; }
  if (!boardIds.count(il2::utf8(id))) return oReplayData(l, v, id, path, cb, m);
  uint32_t pin = il2::pin(cb); std::string p = il2::utf8(path);
  net::request("GET", "/v1/replay?runId=" + il2::utf8(id), "", [=](net::Reply r) {
    int code = r.status == 200 && plat::write(p, r.body) ? 0 : 5; auto c = il2::newObject(C.cl1); il2::setRef(c, F.rrCallback1, il2::target(pin)); il2::unpin(pin);
    void* a[] = {&code, nullptr}; il2::invoke(C.cb1, c, a); });
}

// ---- settings screen: a CBF switch at the top of the Game page -------------------------------------------------------
static uint32_t switchPin; static bool switchShown;
static void setEnabled(bool on) { if (cfg.enabled == on) return; cfg.enabled = on; saveCfg(); toast(on ? "CBF ON from the next attempt" : "CBF OFF from the next attempt"); }
static uint32_t advPin; static bool advShown;
static void setAdvanced(bool on) { if (cfg.advanced == on) return; cfg.advanced = on; saveCfg(); toast(on ? "Advanced editor ON: levels are uploaded to the CBF server" : "Advanced editor OFF"); }
static void* switchRow(void* row, void* model, const char* name, const char* label, int place, uint32_t& pin) {      // a copy of a row of the settings with a switch of ours
  il2::unpin(pin); pin = 0; void* c = ui::copy(row, name); if (!c) return nullptr; void* t = ui::counterpart(row, model, c, ui::cToggle); if (!t) { ui::active(c, false); return nullptr; } ui::mute(t); ui::label(c, label); ui::index(ui::transform(c), place); ui::active(c, true); pin = il2::pin(t); return t;
}
static void (*oGameUi)(void*, MI);
static void hGameUi(void* w, MI m) {
  oGameUi(w, m); void *t = il2::target(switchPin), *a = il2::target(advPin); void* model = at<void*>(w, F.setModel);      // toggle > Container > row
  auto row = [&] { return ui::go(ui::parent(ui::parent(ui::transform(ui::go(model))))); }; if (!ui::alive(t)) t = switchRow(row(), model, "ClickBetweenFrames", "Click between frames (CBF)", 0, switchPin); if (!ui::alive(a)) a = switchRow(row(), model, "AdvancedEditor", "Advanced editor", 1, advPin);
  if (t) ui::quiet(t, switchShown = cfg.enabled); if (a) ui::quiet(a, advShown = cfg.advanced);
}
#ifdef __ANDROID__                                       // phones have their own settings screen; tablets use the one above
static uint32_t phonePin, phoneAdv; static bool phoneShown, phoneAdvShown;
static void (*oPhoneUi)(void*, MI);
static void hPhoneUi(void* w, MI m) {
  oPhoneUi(w, m); void *t = il2::target(phonePin), *a = il2::target(phoneAdv); void* model = at<void*>(w, F.phoneModel); auto row = [&] { void* tr = ui::transform(ui::go(model)); for (void* p; (p = ui::parent(tr)) && ui::all(ui::go(p), ui::cToggle).size() == 1;) tr = p; return ui::go(tr); };      // up to the part that holds only this switch
  if (!ui::alive(t)) t = switchRow(row(), model, "ClickBetweenFrames", "Click between frames (CBF)", 1, phonePin); if (!ui::alive(a)) a = switchRow(row(), model, "AdvancedEditor", "Advanced editor", 2, phoneAdv);
  if (t) ui::quiet(t, phoneShown = cfg.enabled); if (a) ui::quiet(a, phoneAdvShown = cfg.advanced);
}
#endif
static void pollOne(uint32_t pin, bool& shown, bool& value, void (*set)(bool)) { void* t = il2::target(pin); if (!ui::alive(t)) return; bool on = ui::isOn(t); if (on != shown) { shown = on; set(on); } else if (value != shown) ui::quiet(t, shown = value); }      // the second: F8 was used
static void pollSwitch() {
#ifdef __ANDROID__
  pollOne(phonePin, phoneShown, cfg.enabled, setEnabled); pollOne(phoneAdv, phoneAdvShown, cfg.advanced, setAdvanced);
#endif
  pollOne(switchPin, switchShown, cfg.enabled, setEnabled); pollOne(advPin, advShown, cfg.advanced, setAdvanced);
}

// ---- first launch: explain the switch once -----------------------------------------------------------------------------
// The game's own message window. Without buttons it gets the game's "Ok". A button runs its function on the main thread and closes the window.
[[maybe_unused]] static int alerts;                       // how many were shown
struct AlertChoice { const char* text; void (*run)(void*, MI); };
static bool showAlert(const std::string& head, const std::string& detail, std::initializer_list<AlertChoice> choices = {}) {
  auto alert = il2::invoke(C.alertGet, nullptr, nullptr); void* none[] = {nullptr}; auto lc = il2::paramClass(C.alertOpen, 2); if (!alert || !lc) return false;
  auto list = il2::newObject(lc); il2::invoke(il2::method(lc, ".ctor", 0), list, nullptr); auto put = [&](Object* b) { void* add[] = {b}; il2::invoke(il2::method(lc, "Add", 1), list, add); };
  if (!choices.size()) { auto ok = il2::invoke(C.alertOk, nullptr, none); if (!ok) return false; put(ok); }
  for (auto& c : choices) {
    static Il2CppClass* act = il2::cls("System", "Action"); auto b = il2::invoke(C.alertOk, nullptr, none); if (!b || !act) return false; auto bc = (Il2CppClass*)b->klass; auto a = il2::newObject(act);     // a C# delegate that calls our function
    at<void*>(a, il2::off(act, "method_ptr")) = at<void*>(a, il2::off(act, "invoke_impl")) = (void*)c.run; at<void*>(a, il2::off(act, "method_code")) = a; at<const void*>(a, il2::off(act, "method")) = C.alertOk;
    il2::setRef(b, il2::off(bc, "callback"), a); il2::setRef(b, il2::off(bc, "key"), nullptr); il2::setRef(b, il2::off(bc, "text"), il2::str(c.text)); put(b); }
  void* a[] = {il2::str(head), il2::str(detail), list}; bool threw = false; il2::invoke(C.alertOpen, alert, a, &threw); alerts++; return !threw;
}
static bool hook(MI, void*, void**, const char*);
#include "score.inc"
// Something to do a little later on the main thread
struct Later { uint64_t at; std::function<void()> run; }; static std::vector<Later> waiting;
static void netStop() { network::stop("", false); }      // a new attempt: the level's scripts start again, and with them their connection
static void pollLater() { for (size_t i = 0; i < waiting.size(); i++) if (plat::ms() >= waiting[i].at) { auto f = std::move(waiting[i].run); waiting.erase(waiting.begin() + i--); f(); } }
#include "network.inc"
#include "advanced.inc"
static bool showIntro() {
  std::string key = "F" + std::to_string(cfg.hotkey);
  // the headline text is white, the detail text a dim purple: the instructions belong in the first one
#ifdef __ANDROID__
  std::string how = "To turn it on or off, use the switch\nin <b>Settings > Advanced settings</b>";
#else
  std::string how = "To turn it on or off, press <b>" + key + "</b>\nor use the switch in <b>Settings > Game</b>";
#endif
  return showAlert(std::string("Click between frames (CBF) is ") + (cfg.enabled ? "ON" : "OFF") + "\n\n<size=80%>" + how + "</size>", "CBF runs have their own leaderboard and give no medals.");
}
static bool menuInFront() {                                // main menu open, nothing on top of it (patch notes, rewards, login, ...)
  auto s = il2::invoke(C.screensGet, nullptr, nullptr); auto cur = s ? il2::invoke(C.screenNow, s, nullptr) : nullptr; if (!ui::alive(cur) || strcmp(il2::className(cur), "MenuScreen")) return false;
  for (int f : {F.menuWide, F.menuTall}) if (auto m = at<void*>(cur, f)) { auto o = il2::invoke(C.uiFocused, m, nullptr); if (o && *(bool*)(o + 1)) return true; }
  auto o = il2::invoke(C.screenFocused, cur, nullptr); return o && *(bool*)(o + 1);
}
static void pollIntro() {
  static uint64_t next, since; static int tries; if (cfg.introShown || plat::ms() < next) return; next = plat::ms() + 250;
  if (!menuInFront()) { since = 0; return; } if (!since) since = plat::ms(); if (plat::ms() - since < 1000) return;
  if (showIntro()) { cfg.introShown = true; saveCfg(); logf("welcome message shown"); } else if (++tries >= 3) cfg.introShown = true;   // not saved: tried again at the next launch
}

static void pollNote() {
  static uint64_t next, since; if (note.say.empty() || plat::ms() < next) return; next = plat::ms() + 250; if (!menuInFront()) { since = 0; return; } if (!since) since = plat::ms(); if (plat::ms() - since < 700) return; since = 0;
  auto n = note; note.say.clear(); if (!showAlert(n.say, n.detail)) logf("the message could not be shown");
}

// ---- new versions of the mod -----------------------------------------------------------------------------------------------
// Looked up once per start, asked once per start, installed only after the player says so. Used from the next start on.
#ifdef CBF_UPDATE_REPO
static std::string releases() {
#ifdef CBF_SELFTEST
  if (auto u = plat::env("EXO_CBF_UPDATES"); !u.empty()) return u;
#endif
  return "https://github.com/" CBF_UPDATE_REPO "/releases";
}
static struct { update::Info info; bool found = false, asked = false; std::string say, detail; bool page = false; } upd;     // say: a message that waits for the main menu
static void openPage(void* = nullptr, MI = nullptr) { void* a[] = {il2::str(releases() + "/latest")}; il2::invoke(C.openUrl, nullptr, a); }
static void later(void*, MI) { logf("update: later"); }
static void updateFailed(const std::string& why) { logf("update failed: %s", why.c_str()); upd.say = "The update did not work.\n\n<size=80%>" + why + "</size>"; upd.detail = "You can keep playing with this version, or install the new one from the download page."; upd.page = true; }
static void startUpdate(void*, MI) {
#ifdef __ANDROID__
  logf("update: opening the ExoCBF app"); if (!android::openInstaller()) openPage();
#else
  if (upd.info.file.empty()) return openPage();
  logf("update: downloading %s", upd.info.version.c_str()); toast("Downloading ExoCBF " + upd.info.version);
  net::request("GET", releases() + "/download/v" + upd.info.version + "/" + upd.info.file, "", [](net::Reply r) {
    if (r.status != 200) return updateFailed("The download failed.");
    if (r.body.size() != upd.info.size || plat::sha256(r.body) != upd.info.sha256) return updateFailed("The downloaded file is damaged, so it was not used.");
    if (!plat::replaceSelf(r.body)) return updateFailed("The new file could not be saved in the game folder.");
    logf("update: %s installed", upd.info.version.c_str()); upd.say = "ExoCBF " + upd.info.version + " is installed.\n\n<size=80%>Restart Exoracer to use it.</size>"; upd.detail = "Until then you play with version " MOD_VERSION "."; });
#endif
}
static void checkUpdate() {
  plat::cleanOld(); if (!cfg.updates) return;
#ifdef CBF_SELFTEST
  if (plat::env("EXO_CBF_UPDATES").empty()) return;
#endif
  net::request("GET", releases() + "/latest/download/update.txt", "", [](net::Reply r) {
    if (r.status != 200) { logf("update check: no answer (%d)", r.status); return; } update::Info i;
#ifdef CBF_SELFTEST
    std::string key = plat::env("EXO_CBF_UPDATE_KEY"); if (key.empty()) key = update::PUBLIC_KEY;
#else
    std::string key = update::PUBLIC_KEY;
#endif
    if (!update::read(r.body, SYSTEM, i, key.c_str())) { logf("update check: the answer is not signed with the right key or not readable, ignored"); return; }
    upd.found = update::newer(i.version, MOD_VERSION); logf("update check: newest version %s%s", i.version.c_str(), upd.found ? "" : ", nothing to do"); upd.info = i; });
}
static bool modOff;                                      // the mod does not know this version of the game
static void pollUpdate() {
  static uint64_t next, since; if ((!upd.found || upd.asked) && upd.say.empty()) return; if (plat::ms() < next) return; next = plat::ms() + 250;
  if (!menuInFront()) { since = 0; return; } if (!since) since = plat::ms(); if (plat::ms() - since < 700) return; since = 0;
  if (!upd.say.empty()) { auto s = upd.say, d = upd.detail; upd.say.clear(); if (upd.page) showAlert(s, d, {{"Later", later}, {"Open page", openPage}}); else showAlert(s, d); upd.page = false; return; }
  upd.asked = true; bool page = upd.info.file.empty();
  if (!showAlert("ExoCBF " + upd.info.version + " is available.\n\n<size=80%>" + (modOff ? std::string("CBF is off, because this version of ExoCBF does not know this version of Exoracer.") : "You have " MOD_VERSION ".") + (upd.info.notes.empty() ? "" : "\n" + upd.info.notes) + "</size>",
      page ? "This update needs the installer from the download page." : "You keep your settings and your leaderboard account.", {{"Later", later}, {page ? "Open page" : "Update", startUpdate}})) logf("update: the message could not be shown");
}
#else
static bool modOff; static void checkUpdate() {} static void pollUpdate() {}
#endif

// ---- server mode: replay a run from its inputs -------------------------------------------------------------------
static struct { bool on = false; std::string dir; std::string port, id; std::vector<Event> ev; size_t next = 0; uint32_t tick = 0, ticks = 0; bool held = false, loaded = false;
  int diffs = 0, badRevives = 0; int firstDiff = -1; bool trace = false; std::string log; } sv;
static void (*oStartGame)(void*, MI);
// A community level is only loaded after a look at the list of revised levels, which the game gets from its makers after a login. The replay
// server never logs in, so it gets an empty list: the level file that came with the run is used as it is.
static void emptyRevisions() {
  auto dcC = il2::cls("NyanStudio", "DataController"), scC = il2::cls("NyanStudio", "ServerConstants"); auto dc = il2::invoke(C.dataGet, nullptr, nullptr); if (!dcC || !scC || !dc) { logf("server mode: no game data object, community levels will not load"); return; }
  int c = il2::off(dcC, "<ServerConstants>k__BackingField"), r = il2::off(scC, "levelRevisions"); void* sc = at<void*>(dc, c); if (!sc) { auto n = il2::newObject(scC); il2::invoke(il2::method(scC, ".ctor", 0), n, nullptr); il2::setRef(dc, c, n); sc = at<void*>(dc, c); }
  if (!at<void*>(sc, r)) if (auto d = il2::fieldClass(scC, "levelRevisions")) { auto n = il2::newObject(d); il2::invoke(il2::method(d, ".ctor", 0), n, nullptr); il2::setRef(sc, r, n); }
  logf("server mode: community levels %s", at<void*>(sc, r) ? "ready" : "will not load");
}
static void hStartGame(void* s, MI) { logf("server mode: starting the replay validator"); if (sv.on) emptyRevisions(); il2::invoke(C.loadLocal, nullptr, nullptr);   // camera and UI code expects the settings object
  il2::invoke(C.startValidator, s, nullptr); int fps = 60; void* a[] = {&fps}; il2::invoke(C.setFps, nullptr, a); }
static void (*oSteam)(void*, MI);
static void hSteam(void*, MI) {}                          // the replay server never talks to Steam
static void (*oPrefix)(void*, Il2CppString*, MI);
static void hPrefix(void* s, Il2CppString* u, MI m) {      // the validator listens on localhost only; allow another port
  std::string x = il2::utf8(u); size_t p = x.find(":8000/"); if (p != std::string::npos && !sv.port.empty()) x.replace(p, 6, ":" + sv.port + "/"); logf("listening on %s", x.c_str()); oPrefix(s, il2::str(x), m);
}
static void (*oValOpen)(void*, void*, void*, void*, void*, int, MI);
static void hValOpen(void* s, void* rd, void* level, void* cb, void* bot, int tol, MI m) {
  sv.id = il2::utf8(at<Il2CppString*>(rd, F.rdId)); sv.ev.clear(); sv.loaded = false;
  if (safeId(sv.id)) {
    std::string d = plat::read(sv.dir + sv.id + ".events"); EventHeader h;
    if (d.size() >= sizeof h) { memcpy(&h, d.data(), sizeof h); if (!memcmp(h.magic, "CBFE", 4) && h.version == EVENT_VERSION && d.size() == sizeof h + (uint64_t)h.count * sizeof(Event)) {
      sv.ev.resize(h.count); memcpy(sv.ev.data(), d.data() + sizeof h, h.count * sizeof(Event)); sv.ticks = h.ticks; sv.loaded = true; } }
  }
  logf("run %s: %zu inputs, %u ticks%s", sv.id.c_str(), sv.ev.size(), sv.ticks, sv.loaded ? "" : " (no input file!)");
  oValOpen(s, rd, level, cb, bot, tol, m);
}
static void (*oValRestart)(void*, int, MI);
static void hValRestart(void* s, int st, MI m) { sv.next = 0; sv.tick = 0; sv.held = false; sv.diffs = sv.badRevives = 0; sv.firstDiff = -1; sv.log.clear(); oValRestart(s, st, m); }
static void* valScreen;
static void (*oValFrame)(void*, bool, MI);
static void hValFrame(void* s, bool step, MI m) { valScreen = s; oValFrame(s, step, m); }
static void traceTick(void* game) {                       // EXO_CBF_TRACE=1: one 32 byte record per tick, used by the tests
  if (!sv.trace) return;
  struct { double time; float x, y, vx, vy; int jump, logic; } r{}; r.time = at<double>(game, sim::O.time); r.jump = at<bool>(at<void*>(game, sim::O.inputState), sim::O.jump);
  if (void* c = at<void*>(valScreen, F.vsChar)) { memcpy(&r.x, (char*)c + sim::O.pos, 8); memcpy(&r.vx, (char*)c + sim::O.velocity, 8); r.logic = at<int>(c, sim::O.chLogic);
    static const int z = il2::off((Il2CppClass*)((Object*)c)->klass, "inFloatingZone"), f = il2::off((Il2CppClass*)((Object*)c)->klass, "usingFan"), h = il2::off((Il2CppClass*)((Object*)c)->klass, "hooked");
    r.logic |= at<bool>(c, z) << 8 | at<bool>(c, f) << 9 | at<bool>(c, h) << 10; }
  sv.log.append((char*)&r, sizeof r);
  SELFTEST(dumpTick(game, at<void*>(valScreen, F.vsChar), sv.tick));
}
static void serverTick(sim::StepFn orig, void* game, float dt, bool partial, MI m) {
  if (!sv.loaded) { orig(game, dt, partial, m); sv.tick++; traceTick(game); return; }   // no input file: plain replay, reported as loaded=false
  Event ev[MAX_EVENTS_PER_TICK]; int n = 0;
  while (sv.next < sv.ev.size() && sv.ev[sv.next].tick <= sv.tick) {
    Event e = sv.ev[sv.next++];
    if (e.kind == EV_REVIVE) { void* c = at<void*>(valScreen, F.vsChar); if (c && at<int>(c, sim::O.chCheckpoint) != 0) oReviveCp(c, nullptr); else sv.badRevives++; }
    else if (n < MAX_EVENTS_PER_TICK) ev[n++] = e;
  }
  sim::tick(orig, game, dt, partial, m, ev, n, sv.held); sv.tick++; traceTick(game);
}
static bool (*oDiff)(void*, void*, MI);
static bool hDiff(void* s, void* state, MI m) {            // count differences to the uploaded replay, but never copy its state into the simulation
  if (oDiff(s, state, m)) { if (sv.firstDiff < 0) sv.firstDiff = (int)sv.tick; sv.diffs++; } return false;
}
static void (*oSendJson)(void*, void*, int, void*, MI);
static void hSendJson(void* s, void* ctx, int code, void* data, MI m) {
  if (code == 200 && data && safeId(sv.id)) {
    std::ostringstream o; o << "{\"loaded\":" << (sv.loaded ? "true" : "false") << ",\"ticks\":" << sv.tick << ",\"claimedTicks\":" << sv.ticks << ",\"unusedInputs\":" << sv.ev.size() - sv.next
      << ",\"differences\":" << sv.diffs << ",\"firstDifference\":" << sv.firstDiff << ",\"badRevives\":" << sv.badRevives << ",\"gameHash\":\"" << gameHash << "\",\"mod\":\"" MOD_VERSION "\"}";
    if (sv.trace) plat::write(sv.dir + sv.id + ".trace", sv.log); SELFTEST(writeDump(sv.dir + sv.id + ".dump"));
    plat::write(sv.dir + sv.id + ".result", o.str()); logf("run %s: %s", sv.id.c_str(), o.str().c_str());
  }
  oSendJson(s, ctx, code, data, m);
}

// ---- video mode of the server: films a checked run ------------------------------------------------------------------
// EXO_CBF_VIDEO=file: a run that is sent to the validator is shown in the game's own replay viewer instead, and every picture is written to that file (or pipe) as
// raw RGBA, 60 per second of game time however slow the computer is. Only the level is filmed: the window with the buttons is another layer.
static struct { bool on = false; std::string out; int w = 1280, h = 720, state = 0, wait = 0, tail = 0; long frames = 0; uint64_t until = 0; uint32_t rd = 0, level = 0, cb = 0, rt = 0, tex = 0; FILE* f = nullptr; double end = 0;
  Il2CppClass *tRt, *tTex, *tCtx, *tRes; MI open, close, play, setTarget, setActive, read, data, ctorRt, ctorTex, vsync; int sReplay, sState, sRep, sGame, sCam, cCam, gTime, gLogic, rdTime, rTime; void (*step)(float) = nullptr; } vid;
static const int VIDEO_MAX = 15 * 60, VIDEO_TAIL = 60;     // in pictures: at most 15 seconds, the last of them after the finish
static void (*oOpenVal)(void*, void*, void*, void*, MI);
static void hOpenVal(void* s, void* rd, void* level, void* cb, MI m) {
  if (!vid.on) return oOpenVal(s, rd, level, cb, m); for (uint32_t* p : {&vid.rd, &vid.level, &vid.cb}) { il2::unpin(*p); *p = 0; }
  vid.rd = il2::pin(rd); vid.level = il2::pin(level); vid.cb = il2::pin(cb); vid.state = 1; vid.wait = vid.tail = 0; vid.frames = 0; vid.end = at<int64_t>(rd, vid.rdTime) / 1000.0;
}
static bool hook(MI m, void* h, void** o, const char* n);
static bool setupVideo() {
  auto N = "NyanStudio", U = "UnityEngine"; auto ss = il2::cls(N, "Screens"), rs = il2::cls(N, "ReplayScreen"), gc = il2::cls(N, "GameCamera"), g = il2::cls(N, "Game"), rd = il2::cls(N, "RunData"); vid.tCtx = il2::cls(N, "Context"); vid.tRes = il2::cls(N, "ReplayValidationResult");
  vid.tRt = il2::cls(U, "RenderTexture"); vid.tTex = il2::cls(U, "Texture2D"); auto cam = il2::cls(U, "Camera"); if (!ss || !rs || !gc || !g || !rd || !vid.tCtx || !vid.tRes || !vid.tRt || !vid.tTex || !cam) return false;
  vid.open = il2::methodSig(ss, "OpenReplay", {"NyanStudio.RunData", "NyanStudio.LevelData", "NyanStudio.Context"}); vid.close = il2::method(ss, "Close", 0); vid.play = il2::method(rs, "Play", 0); vid.setTarget = il2::method(cam, "set_targetTexture", 1); vid.setActive = il2::method(vid.tRt, "set_active", 1);
  vid.read = il2::method(vid.tTex, "ReadPixels", 3); vid.data = il2::method(vid.tTex, "GetWritableImageData", 1); vid.ctorRt = il2::method(vid.tRt, ".ctor", 3); vid.ctorTex = il2::methodSig(vid.tTex, ".ctor", {"System.Int32", "System.Int32", "UnityEngine.TextureFormat", "System.Boolean"}); vid.vsync = il2::method(il2::cls(U, "QualitySettings"), "set_vSyncCount", 1);
  vid.sReplay = il2::off(ss, "replayScreen"); vid.sState = il2::off(rs, "<State>k__BackingField"); vid.sRep = il2::off(rs, "<Replay>k__BackingField"); vid.sGame = il2::off(rs, "game"); vid.sCam = il2::off(rs, "gameCamera"); vid.cCam = il2::off(gc, "<Camera>k__BackingField");
  vid.gTime = il2::off(g, "time"); vid.gLogic = il2::off(g, "logicState"); vid.rdTime = il2::off(rd, "time"); vid.rTime = il2::off(vid.tRes, "time");
  auto icall = (void* (*)(const char*))plat::symbol("il2cpp_resolve_icall"); vid.step = icall ? (void (*)(float))icall("UnityEngine.Time::set_captureDeltaTime") : nullptr; if (!vid.step) { logf("video: no fixed time step in this build"); return false; }
  return hook(il2::methodSig(ss, "OpenReplayValidator", {"NyanStudio.RunData", "NyanStudio.LevelData", "System.Action<NyanStudio.ReplayValidationResult>"}), (void*)hOpenVal, (void**)&oOpenVal, "Screens.OpenReplayValidator");
}
static void videoDone(const char* why) {                   // answers the request: time 0 = no video
  bool ok = !why; logf("video: %s, %ld pictures", ok ? "done" : why, vid.frames); if (vid.f) { fclose(vid.f); vid.f = nullptr; } vid.step(0); vid.state = 0;
  if (auto ss = il2::invoke(C.screensGet, nullptr, nullptr)) il2::invoke(vid.close, ss, nullptr);      // the viewer has the replay file open, and the validator deletes it now
  auto cb = (Object*)il2::target(vid.cb); auto res = il2::newObject(vid.tRes); il2::invoke(il2::method(vid.tRes, ".ctor", 0), res, nullptr); at<int64_t>(res, vid.rTime) = ok ? (int64_t)vid.frames : 0; void* a[] = {res}; if (cb) il2::invoke(il2::method((Il2CppClass*)cb->klass, "Invoke", 1), cb, a);
}
static void videoFrame() {                                 // once per picture, before the next one is made
  if (!vid.state) return; auto ss = il2::invoke(C.screensGet, nullptr, nullptr); void* rs = ss ? at<void*>(ss, vid.sReplay) : nullptr; if (!rs) return videoDone("no replay viewer");
  if (vid.state == 1) {
    auto ctx = il2::newObject(vid.tCtx); il2::invoke(il2::method(vid.tCtx, ".ctor", 0), ctx, nullptr); at<int>(ctx, F.ctxOrigin) = 17;      // as from the editor: then the viewer does not ask the official servers for the player's best
    void* a[] = {il2::target(vid.rd), il2::target(vid.level), ctx}; bool threw = false; il2::invoke(vid.open, ss, a, &threw); if (threw) return videoDone("the replay viewer did not open"); vid.state = 2; vid.until = plat::ms() + 15000; return; }
  void* game = at<void*>(rs, vid.sGame); int st = at<int>(rs, vid.sState);
  if (vid.state == 2) {
    if (plat::ms() > vid.until) return videoDone("the replay did not load"); if (st != 3 || !at<void*>(rs, vid.sRep)) return;
    void* gc = at<void*>(rs, vid.sCam); void* cam = gc ? at<void*>(gc, vid.cCam) : nullptr; if (!cam) return videoDone("no camera");
    if (!il2::target(vid.rt)) { int d = 24, f = 4; bool no = false; auto rt = il2::newObject(vid.tRt); void* a[] = {&vid.w, &vid.h, &d}; il2::invoke(vid.ctorRt, rt, a); vid.rt = il2::pin(rt); auto tx = il2::newObject(vid.tTex); void* b[] = {&vid.w, &vid.h, &f, &no}; il2::invoke(vid.ctorTex, tx, b); vid.tex = il2::pin(tx); }
    void* a[] = {il2::target(vid.rt)}; il2::invoke(vid.setTarget, cam, a); int off = 0, max = -1; void* v[] = {&off}; if (vid.vsync) il2::invoke(vid.vsync, nullptr, v); void* fp[] = {&max}; il2::invoke(C.setFps, nullptr, fp);
    vid.f = fopen(vid.out.c_str(), "r+b"); if (!vid.f) return videoDone("the output can not be opened"); vid.step(1 / 60.0f); il2::invoke(vid.play, rs, nullptr); vid.state = 3; vid.wait = 0; return; }
  double t = at<double>(game, vid.gTime); int logic = at<int>(game, vid.gLogic); if (!vid.wait++) {             // the first picture is still from before
    return; }
  if (vid.end <= 13 || t >= vid.end - 14) {                // longer runs: only the last part, with the finish
    struct { float x, y, w, h; } rect = {0, 0, (float)vid.w, (float)vid.h}; int z = 0; void* act[] = {il2::target(vid.rt)}; il2::invoke(vid.setActive, nullptr, act); void* a[] = {&rect, &z, &z}; il2::invoke(vid.read, il2::target(vid.tex), a); void* none[] = {nullptr}; il2::invoke(vid.setActive, nullptr, none);
    void* b[] = {&z}; auto p = il2::invoke(vid.data, il2::target(vid.tex), b); void* px = p ? *(void**)(p + 1) : nullptr; size_t n = (size_t)vid.w * vid.h * 4; if (!px || fwrite(px, 1, n, vid.f) != n) return videoDone("the picture could not be written"); vid.frames++; }
  if (logic >= 2) vid.tail++; if (vid.tail >= VIDEO_TAIL || vid.frames >= VIDEO_MAX || st == 4) return videoDone(vid.tail ? nullptr : "the replay ended before the finish"); if (vid.wait > 60 * 60 * 20) videoDone("too long");
}

// ---- Game.Step: the one place where both modes enter the simulation -----------------------------------------------
static sim::StepFn oStep;
static void hStep(void* game, float dt, bool partial, MI m) {
  if (vid.on) return oStep(game, dt, partial, m); if (sv.on) return serverTick(oStep, game, dt, partial, m);
  if (inGsStep && run.cbf && !sim::inTick()) return clientTick(oStep, game, dt, partial, m);
  oStep(game, dt, partial, m);
}
static void (*oPump)(void*, MI);
static void hPump(void* s, MI m) {                         // EventSystem.Update: once per frame on the main thread
  sim::recover(); inGsStep = boardOpen = feeding = false;    // in case the game threw an error through one of our hooks
  oPump(s, m); [[maybe_unused]] int64_t w0 = plat::now(); net::pump(); if (vid.on) videoFrame(); if (sv.on) return;
  if (auto fo = il2::invoke(C.focused, nullptr, nullptr)) input::setFocused(*(bool*)(fo + 1));
#ifdef CBF_SELFTEST
  selftest::frame();
#endif
#ifdef __ANDROID__
  static uint64_t fast; if (plat::ms() > fast) { fast = plat::ms() + 2000; android::wantFastScreen(); }    // again and again: the surface is a new one after the game was in the background
#endif
  watchUser(); sendNext(); refreshBoard(); pollTab(); pollSwitch(); pollLater(); network::frame(); levels::poll(); pollIntro(); if (cfg.introShown) { pollNote(); pollUpdate(); }
#ifdef CBF_SELFTEST
  selftest::workMs += (plat::now() - w0) * 1000.0 / plat::freq();
#endif
  if (plat::hotkey(cfg.hotkey)) setEnabled(!cfg.enabled);
  if (!pendingRuns.empty() && plat::ms() > nextPoll) {
    nextPoll = plat::ms() + 1500; auto [id, c] = *pendingRuns.begin();
    if (plat::ms() > c.until) { pendingRuns.erase(id); forgetOwn(id); toast("CBF: the server is still checking your run, look at the leaderboard later"); }
    else net::requestAs(cfg.users[c.who].token, "GET", "/v1/runs?runId=" + id, "", [id = id](net::Reply r) { if (r.status == 200 && pendingRuns.count(id)) result(id, r.body); });
  }
}

#include "autorun.inc"
#ifdef CBF_SELFTEST
#define N "NyanStudio"
static bool hook(MI, void*, void**, const char*);
#include "selftest.inc"
#undef N
#endif

// ---- setup -------------------------------------------------------------------------------------------------------
static bool hook(MI m, void* h, void** o, const char* n) {
  if (!m) return false; if (plat::hookCreate(m->methodPointer, h, o)) return true;
  logf("hook %s failed: %s", n, plat::hookError()); return false;
}
#define N "NyanStudio"
static bool setup() {
#ifdef CBF_SELFTEST
  if (!plat::env("EXO_CBF_BREAK").empty()) { logf("selftest: pretending not to know this game version"); return false; }
#endif
  if (!sim::init()) { logf("unsupported game version. missing: %s", il2::missing.c_str()); return false; }
  auto gsC = il2::cls(N, "GameScreen"), lv = il2::cls(N, "LevelData"), ctx = il2::cls(N, "Context"), gp = il2::cls(N, "GameParams"), lr = il2::cls(N, "LocalRun"), ld = il2::cls(N, "LocalData"),
       ls = il2::cls(N, "LocalSettings"), lc = il2::cls(N, "LocalControlSettings"), ai = il2::cls(N, "ActionInput"), dc = il2::cls(N, "DataController"), us = il2::cls(N, "User"), rs = il2::cls(N, "RunService"),
       vs = il2::cls(N, "ReplayValidatorScreen"), vc = il2::cls(N, "ReplayValidatorController"), rd = il2::cls(N, "RunData"), gm = il2::cls(N, "Game"), ch = il2::cls(N, "CharacterEntity"), gi = il2::cls(N, "GameInput"),
       ru = il2::cls(N, "RunUploadController"), rb = il2::cls(N, "RunBrowserUI"), tc = il2::cls(N, "ToastController"), sl = il2::cls(N, "SettingsLandscapeUI"), ms = il2::cls(N, "MenuScreen"), al = il2::cls(N, "AlertController"), ab = il2::cls(N, "AlertButton"), ss = il2::cls(N, "Screens"), bu = il2::cls(N, "BaseUI"), sc = il2::cls(N, "StartController"), st = il2::cls(N, "SteamManager"),
       ti = il2::cls("UnityEngine", "Time"), ap = il2::cls("UnityEngine", "Application"), es = il2::cls("UnityEngine.EventSystems", "EventSystem"), hp = il2::cls("System.Net", "HttpListenerPrefixCollection");
  C.context = ctx; C.localData = ld; C.cl7 = il2::cls(N, "RunService/<>c__DisplayClass7_0"); C.cl3 = il2::cls(N, "RunService/<>c__DisplayClass3_0"); C.cl1 = il2::cls(N, "RunService/<>c__DisplayClass1_0");
  if (!il2::missing.empty()) { logf("classes missing: %s", il2::missing.c_str()); return false; }
  if (!ui::init()) { logf("UI names missing: %s", il2::missing.c_str()); return false; }
  using il2::off;
  F = {off(gsC, "game"), off(gsC, "<Character>k__BackingField"), off(gsC, "<LevelData>k__BackingField"), off(gsC, "<LocalRun>k__BackingField"), off(gsC, "currentRunId"), off(gsC, "<Autorun>k__BackingField"),
       off(gsC, "autorunActiveThisRun"), off(lv, "id"), off(lv, "version"), off(ctx, "origin"), off(ctx, "gameParams"), off(ctx, "spectator"), off(ctx, "webSocketUrl"), off(gp, "gameMode"),
       off(lr, "id"), off(lr, "levelVersion"), off(lr, "levelId"), off(lr, "time"), off(lr, "uploadState"), off(lr, "autorun"), off(ld, "settings"), off(ls, "control"), off(lc, "jumpAction"), off(lc, "jumpAltAction"),
       off(lc, "jumpLeftAction"), off(lc, "jumpRightAction"), off(ai, "primaryType"), off(ai, "primaryCode"), off(ai, "secondaryType"), off(ai, "secondaryCode"), off(lv, "allowDirectionChange"),
       off(dc, "<User>k__BackingField"), off(us, "id"), off(us, "displayName"), off(us, "country"), off(us, "skin"), off(us, "gliderSkin"), off(us, "hookSkin"), off(us, "trail"), off(us, "secondaryTrail"), off(us, "playerIcon"),
       off(vs, "<RunData>k__BackingField"), off(vs, "<Character>k__BackingField"), off(vs, "game"), off(rd, "id"), off(C.cl7, "callback"), off(C.cl3, "callback"), off(C.cl1, "callback"), off(rb, "currentTab"), off(rb, "scope"), off(rb, "<IsOpen>k__BackingField"),
       off(rb, "globalToggle"), off(rb, "globalDivider"), off(rb, "globalFriendsToggle"), off(rb, "globalRuns"), off(rb, "globalRegionRuns"), off(rb, "globalFriendsRuns"), off(sl, "gameShowSpeedMeterToggle"), off(ms, "menuLandscapeUI"), off(ms, "menuUI"),
#ifdef __ANDROID__
       off(il2::cls(N, "AdvancedSettingsUI"), "showSpeedMeterToggle")
#endif
  };

  auto mm = [](Il2CppClass* c, const char* n, int a) { return il2::method(c, n, a); };
  C.getReplayPath = mm(lr, "GetReplayPath", 0); C.persistent = mm(lv, "HasPersistentVariables", 0); C.toastGet = mm(tc, "get_Instance", 0); C.toastShow = il2::method(tc, "Show", 1, "String");
  C.dataGet = mm(dc, "get_Instance", 0); C.cb7 = mm(C.cl7, "<GetBestGlobalWorldRuns>b__0", 2); C.cb3 = mm(C.cl3, "<GetUserBestGlobalRun>b__0", 2); C.cb1 = mm(C.cl1, "<GetReplayData>b__0", 2);
  C.alertGet = mm(al, "get_Instance", 0); C.alertOk = mm(ab, "Ok", 1); C.alertOpen = il2::methodSig(al, "Open", {"System.String", "System.String", "System.Collections.Generic.List<NyanStudio.AlertButton>"});
  C.screensGet = mm(ss, "get_Instance", 0); C.screenNow = mm(ss, "get_CurrentScreen", 0); C.uiFocused = mm(bu, "IsFocused", 0); C.screenFocused = mm(ms, "IsFocused", 0);
  C.loadLocal = mm(ld, "Load", 0); C.levelPath = mm(il2::cls(N, "LevelDataSerializer"), "GetDownloadedFilePath", 2); C.focused = mm(ap, "get_isFocused", 0); C.openUrl = mm(ap, "OpenURL", 1); C.timeScale = mm(ti, "get_timeScale", 0); C.setFps = mm(ap, "set_targetFrameRate", 1); C.isOnline = mm(gsC, "IsOnline", 0); C.updateBoard = mm(rb, "UpdateUI", 0); C.startValidator = mm(sc, "StartReplayValidator", 0);
  bool ok = hook(mm(gm, "Step", 2), (void*)hStep, (void**)&oStep, "Game.Step") && hook(mm(gm, "ProcessRunningScripts", 1), (void*)hScripts, (void**)&oScripts, "ProcessRunningScripts") &&
    hook(mm(gm, "ProcessScriptActivations", 1), (void*)hActivations, (void**)&oActivations, "ProcessScriptActivations") && hook(mm(es, "Update", 0), (void*)hPump, (void**)&oPump, "EventSystem.Update") &&
    hook(mm(ch, "ReviveAtCheckpoint", 0), (void*)hReviveCp, (void**)&oReviveCp, "ReviveAtCheckpoint") &&
    hook(mm(ch, "CollideWithEndFlag", 1), (void*)hEndFlag, (void**)&oEndFlag, "CollideWithEndFlag") && hook(mm(ch, "FinishLevel", 1), (void*)hFinishLevel, (void**)&oFinishLevel, "FinishLevel");
#if defined(__ANDROID__) && defined(CBF_SELFTEST)          // only to compare the physics of the phone version with the server's
  if (sv.on) ok = ok && selftest::hookStart() &&
#else
#ifdef CBF_SELFTEST
  if (sv.on) ok = ok && selftest::hookDump();
#endif
  if (vid.on) ok = ok && setupVideo();
  if (sv.on) ok = ok && hook(mm(sc, "StartGame", 0), (void*)hStartGame, (void**)&oStartGame, "StartGame") &&
#endif
    hook(mm(st, "Awake", 0), (void*)hSteam, (void**)&oSteam, "SteamManager.Awake") &&
    hook(mm(hp, "Add", 1), (void*)hPrefix, (void**)&oPrefix, "HttpListenerPrefixCollection.Add") && hook(mm(vs, "Open", 5), (void*)hValOpen, (void**)&oValOpen, "Validator.Open") &&
    hook(mm(vs, "Restart", 1), (void*)hValRestart, (void**)&oValRestart, "Validator.Restart") && hook(mm(vs, "ProcessFrame", 1), (void*)hValFrame, (void**)&oValFrame, "Validator.ProcessFrame") &&
    hook(mm(vs, "HasDifferences", 1), (void*)hDiff, (void**)&oDiff, "Validator.HasDifferences") && hook(mm(vc, "SendJson", 3), (void*)hSendJson, (void**)&oSendJson, "Validator.SendJson");
  else ok = ok && hook(mm(gsC, "Restart", 0), (void*)hRestart, (void**)&oRestart, "GameScreen.Restart") && hook(mm(gsC, "Step", 1), (void*)hGsStep, (void**)&oGsStep, "GameScreen.Step") &&
#ifdef __ANDROID__
    hook(mm(gi, "ProcessInputMobile", 0), (void*)hInput, (void**)&oInput, "ProcessInputMobile") && (miOverUi = mm(gi, "IsOverUI", 1)) && (screenW = mm(il2::cls("UnityEngine", "Screen"), "get_width", 0)) && (screenH = mm(il2::cls("UnityEngine", "Screen"), "get_height", 0)) &&
#else
    hook(mm(gi, "ProcessInputDesktop", 0), (void*)hInput, (void**)&oInput, "ProcessInputDesktop") && hook(mm(gi, "IsOverUI", 1), (void*)hOverUi, (void**)&oOverUi, "IsOverUI") &&
#endif
    hook(mm(ch, "Revive", 0), (void*)hRevive, (void**)&oRevive, "Revive") && hook(mm(gsC, "OnGameEnding", 0), (void*)hEnding, (void**)&oEnding, "OnGameEnding") &&
    hook(mm(gsC, "ContinueFinalizeRun", 6), (void*)hFinalize, (void**)&oFinalize, "ContinueFinalizeRun") && hook(mm(ru, "UploadRun", 4), (void*)hUpload, (void**)&oUpload, "UploadRun") &&
    hook(mm(ru, "UploadTeamSurvivalReplay", 2), (void*)hUploadTeam, (void**)&oUploadTeam, "UploadTeamSurvivalReplay") && hook(mm(rs, "CheckRunRewards", 4), (void*)hRewards, (void**)&oRewards, "CheckRunRewards") &&
    hook(mm(rs, "GetBestGlobalWorldRuns", 3), (void*)hW, (void**)&oW, "GetBestGlobalWorldRuns") && hook(mm(rs, "GetBestGlobalRegionRuns", 4), (void*)hR, (void**)&oR, "GetBestGlobalRegionRuns") &&
    hook(mm(dc, "FetchGlobalUserRun", 3), (void*)hMine, (void**)&oMine, "FetchGlobalUserRun") && hook(mm(rb, "<UpdateGlobalUI>b__102_0", 2), (void*)hGotRun, (void**)&oGotRun, "got own run") &&
    hook(mm(rb, "<LoadGlobalWorldRuns>b__104_0", 3), (void*)hGotW, (void**)&oGotW, "got world runs") && hook(mm(rb, "<LoadGlobalRegionRuns>b__105_0", 3), (void*)hGotR, (void**)&oGotR, "got region runs") &&
    hook(mm(rb, "<LoadGlobalFriendsRuns>b__106_0", 3), (void*)hGotF, (void**)&oGotF, "got friends runs") && hook(mm(rb, "Open", 3), (void*)hOpen1, (void**)&oOpen1, "RunBrowserUI.Open") &&
    hook(mm(rb, "Open", 4), (void*)hOpen2, (void**)&oOpen2, "RunBrowserUI.Open (several)") && hook(mm(sl, "UpdateGameUI", 0), (void*)hGameUi, (void**)&oGameUi, "SettingsLandscapeUI.UpdateGameUI") &&
    hook(mm(rb, "UpdateUI", 0), (void*)hBoardUi, (void**)&oBoardUi, "RunBrowserUI.UpdateUI") && hook(mm(rs, "GetReplayData", 5), (void*)hReplayData, (void**)&oReplayData, "GetReplayData");
#ifdef __ANDROID__
  if (!sv.on) ok = ok && hook(mm(il2::cls(N, "AdvancedSettingsUI"), "Open", 0), (void*)hPhoneUi, (void**)&oPhoneUi, "AdvancedSettingsUI.Open");
#endif
#ifdef CBF_SELFTEST
  if (!sv.on) ok = ok && selftest::setup();
#endif
  if (!il2::missing.empty()) { logf("methods missing: %s", il2::missing.c_str()); ok = false; }
  if (!ok) { plat::hookRemoveAll(); return false; }
  if (!sv.on && !(autorun::ready = autorun::setup())) { logf("autoruns play without CBF, missing: %s", il2::missing.c_str()); il2::missing.clear(); }      // the rest works without it
  if (!sv.on && !(score::ready = score::setup())) { logf("no playerscore in the leaderboard window, missing: %s", il2::missing.c_str()); il2::missing.clear(); }
  if (!sv.on && !(network::ready = network::setup())) { logf("no network actions, missing: %s", il2::missing.c_str()); il2::missing.clear(); }
  if (!sv.on && !(levels::ready = network::ready && levels::setup())) { logf("no advanced levels, missing: %s", il2::missing.c_str()); il2::missing.clear(); }
#ifdef CBF_SELFTEST
  if (!plat::env("EXO_CBF_BARE").empty()) {                    // measurement run: nothing of the mod is active except the frame pump
    auto on = [](MI m) { plat::hookEnable(m->methodPointer); }; on(mm(es, "Update", 0)); on(mm(st, "Awake", 0)); if (plat::env("EXO_CBF_BARE") != "nostart") on(mm(sc, "StartGame", 0)); logf("BARE run"); return true; }
#endif
  if (plat::hookEnableAll()) return true; logf("%s", plat::hookError()); return false;
}

// The mod is off, for example after a game update. The message about a new version should still appear, and it only needs the menu.
static void hPumpOff(void* s, MI m) {
#ifdef __ANDROID__
  static uint64_t fast; if (plat::ms() > fast) { fast = plat::ms() + 2000; android::wantFastScreen(); }    // again and again: the surface is a new one after the game was in the background
#endif
  oPump(s, m); net::pump(); pollUpdate();
#ifdef CBF_SELFTEST
  selftest::offFrame();
#endif
}
static void setupOff() {
#ifdef CBF_UPDATE_REPO
  il2::missing.clear(); auto mm = [](Il2CppClass* c, const char* n, int a) { return c ? il2::method(c, n, a) : nullptr; }; auto al = il2::cls(N, "AlertController"), ss = il2::cls(N, "Screens"), ms = il2::cls(N, "MenuScreen"), bu = il2::cls(N, "BaseUI"), tc = il2::cls(N, "ToastController"), es = il2::cls("UnityEngine.EventSystems", "EventSystem");
  if (!al || !ss || !ms || !bu || !es || !ui::init()) return; F.menuWide = il2::off(ms, "menuLandscapeUI"); F.menuTall = il2::off(ms, "menuUI"); C.alertGet = mm(al, "get_Instance", 0); C.alertOk = mm(il2::cls(N, "AlertButton"), "Ok", 1); C.alertOpen = il2::methodSig(al, "Open", {"System.String", "System.String", "System.Collections.Generic.List<NyanStudio.AlertButton>"});
  C.screensGet = mm(ss, "get_Instance", 0); C.screenNow = mm(ss, "get_CurrentScreen", 0); C.uiFocused = mm(bu, "IsFocused", 0); C.screenFocused = mm(ms, "IsFocused", 0); C.openUrl = mm(il2::cls("UnityEngine", "Application"), "OpenURL", 1); if (!il2::missing.empty()) { logf("update message not possible here: %s", il2::missing.c_str()); return; }
  C.toastGet = mm(tc, "get_Instance", 0); C.toastShow = tc ? il2::method(tc, "Show", 1, "String") : nullptr; auto up = mm(es, "Update", 0); modOff = true;
  if (up && hook(up, (void*)hPumpOff, (void**)&oPump, "EventSystem.Update") && plat::hookEnable(up->methodPointer)) checkUpdate();
#ifdef CBF_SELFTEST
  selftest::setup(); plat::hookEnableAll();
#endif
#endif
}
static int (*oInit)(const char*);
static int hInit(const char* d) {
  int r = oInit(d); bool ok = false;
#ifdef CBF_SELFTEST
  if (auto f = plat::env("EXO_CBF_DUMP"); !f.empty()) selftest::dumpMethods(plat::gameDir() + f);
#endif
  if (il2::load()) ok = setup(); else logf("il2cpp exports missing: %s", il2::missing.c_str());
  logf(ok ? "ready" : "CBF is DISABLED, the game runs unmodified"); if (!ok) { if (!sv.on && il2::missing.find("il2cpp_") == std::string::npos) setupOff(); return r; }
  std::thread([] { gameHash = plat::sha256(plat::read(plat::assembly())); logf("game build %s", gameHash.substr(0, 12).c_str()); }).detach();
  // The game reports exceptions to its developers. Reports from a modded game would only mislead them.
  if (auto cr = il2::cls("UnityEngine.CrashReportHandler", "CrashReportHandler")) if (auto set = il2::method(cr, "set_enableCaptureExceptions", 1)) { bool off = false; void* a[] = {&off}; il2::invoke(set, nullptr, a); }
  if (!sv.on) { std::istringstream f(plat::read(plat::gameDir() + "cbf_runs.txt")); std::string l; while (std::getline(f, l)) cbfIds.insert(l); input::start(); net::configure(cfg.server); checkUpdate(); }
  return r;
}
static void begin() {                                      // before the game's code library is used
  sv.on = plat::env("EXO_CBF_SERVER") == "1"; if (sv.on) { vid.out = plat::env("EXO_CBF_VIDEO"); vid.on = !vid.out.empty(); sv.dir = plat::env("EXO_CBF_DIR"); char sep = sv.dir.find('\\') != std::string::npos ? '\\' : '/'; if (!sv.dir.empty() && sv.dir.back() != sep) sv.dir += sep; sv.port = plat::env("EXO_CBF_PORT"); sv.trace = !plat::env("EXO_CBF_TRACE").empty(); }
  logf("ExoCBF " MOD_VERSION "%s on %s", sv.on ? " (replay server)" : "", plat::name().c_str()); loadCfg();
}
static void hookInit(void* p) { if (!p || !plat::hookCreate(p, (void*)hInit, (void**)&oInit) || !plat::hookEnable(p)) logf("il2cpp_init could not be hooked: %s", p ? plat::hookError() : "not found"); }
#ifdef _WIN32
#include <winternl.h>
bool loadRealVersionDll();
struct DllNote { ULONG flags; const UNICODE_STRING *full, *baseName; void* base; ULONG size; };
static void CALLBACK onDll(ULONG why, const DllNote* d, void*) {
  if (why != 1 || !d->baseName || d->baseName->Length != 32 || _wcsnicmp(d->baseName->Buffer, L"GameAssembly.dll", 16)) return;
  // The notification runs under the loader lock before DllMain of GameAssembly; only install the one entry hook here.
  static bool once; if (once) return; once = true; hookInit((void*)GetProcAddress((HMODULE)d->base, "il2cpp_init"));
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID) {
  if (why != DLL_PROCESS_ATTACH) return TRUE;
  DisableThreadLibraryCalls(h); if (!loadRealVersionDll()) return FALSE;
  wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH); if (_wcsicmp(wcsrchr(exe, L'\\') + 1, L"Exoracer.exe")) return TRUE;   // e.g. the crash handler
  begin(); typedef LONG(NTAPI * Reg)(ULONG, void*, void*, void**); void* c;
  if (auto reg = (Reg)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrRegisterDllNotification")) reg(0, (void*)onDll, nullptr, &c); else logf("LdrRegisterDllNotification missing");
  return TRUE;
}
#elif defined(__ANDROID__)
// The mod takes the place of libmain.so, the small library that Android loads first and that then loads Unity. The game's own one is kept as libexomain.so.
#include <dlfcn.h>
void platStart(void* gameAssembly, const std::string& assembly);
extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void* reserved) {
  android::start(vm); std::string dir = android::libDir(), lib = dir + "libil2cpp.so"; void* ga = dlopen(lib.c_str(), RTLD_NOW); platStart(ga, lib); begin();
  if (ga) hookInit(dlsym(ga, "il2cpp_init")); else logf("%s", dlerror());
  std::string unity = dir + "libunity.so"; if (!dlopen(unity.c_str(), RTLD_NOW)) logf("%s", dlerror()); else if (!android::watchTouches(unity)) logf("Unity's touch function was not found");
  void* own = dlopen((dir + "libexomain.so").c_str(), RTLD_NOW); auto f = own ? (jint (*)(JavaVM*, void*))dlsym(own, "JNI_OnLoad") : nullptr;
  if (!f) { logf("the game's start library is missing: %s", dlerror()); return JNI_VERSION_1_6; } return f(vm, reserved);
}
#else
#include <dlfcn.h>
#include <sys/stat.h>
void platStart(void* gameAssembly, const std::string& assembly, const std::string& settings);
extern "C" __attribute__((visibility("default"))) void exocbf_start(const char* exeDir) {   // called by launcher.c
#ifdef __APPLE__
  std::string lib = std::string(exeDir) + "/../Frameworks/GameAssembly.dylib", set = plat::env("HOME") + "/Library/Application Support/ExoCBF"; mkdir(set.c_str(), 0755); set += "/";
#else
  std::string lib = std::string(exeDir) + "/GameAssembly.so", set = std::string(exeDir) + "/";
#endif
  void* ga = dlopen(lib.c_str(), RTLD_NOW | RTLD_LOCAL); platStart(ga, lib, set); begin();
  if (ga) hookInit(dlsym(ga, "il2cpp_init")); else logf("%s", dlerror());
}
#endif
