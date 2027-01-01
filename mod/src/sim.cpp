#include "sim.h"
#ifdef __aarch64__
#include "arm64.h"
#else
#include "../third_party/minhook/src/hde/hde64.h"
#endif
#include <cmath>
#include <cstring>
#include "shapes.h"

namespace sim {
Off O;
static Il2CppClass *clsCharacter, *clsGame;
static void (*physSimulate)(float, const MethodInfo*);
static const MethodInfo* miSimulate;
// virtual slots, resolved per object through its class: Step, PostStep, SynchronizeTransform, SynchronizeEntity
struct VM { void* klass; const MethodInfo *step, *post, *syncT, *syncE; };
static std::vector<VM> vms;

// ---- constants the game applies once per tick ------------------------------------------------------------
// The game multiplies or lerps by these every tick without looking at dt. In a split tick each part must apply
// only its share, c^(part), or extra clicks would add extra friction or extra swim/fan acceleration.
// swim2 and fan2 are the same numbers for the compilers that handle two values in one instruction (Linux, macOS builds).
struct Consts { float air, swimTurn, swimAccel, swimDrag, fan, pad[3]; alignas(16) float swim2[4]; alignas(16) float fan2[4]; };
static Consts* live;                                   // lives within 2 GB of the game code, read by the patched code
static const Consts ORIG = {0.99f, 0.1f, 0.5f, 0.95f, 0.4f, {}, {0.1f, 0.5f, 0, 0}, {0.4f, 0.4f, 0, 0}};

// c^(k/65536) from repeated square roots only: sqrt and multiply are exactly rounded by IEEE 754, so every CPU
// gives the same bits (the CRT's pow may take different code paths on different CPUs).
static double roots[5][16];
static float share(int which, uint32_t k) { double r = 1; for (int b = 0; b < 16; b++) if (k >> b & 1) r *= roots[which][b]; return (float)r; }
static double fricShare(double c, uint32_t k) { double r = 1; for (int b = 15; b >= 0; b--) { c = sqrt(c); if (k >> b & 1) r *= c; } return r; }
static void setPart(uint32_t k) {
  if (k >= 65536) { *live = ORIG; return; }
  live->air = share(0, k); live->swimTurn = 1.0f - share(1, k); live->swimAccel = 1.0f - share(2, k);
  live->swimDrag = share(3, k); live->fan = 1.0f - share(4, k);
  live->swim2[0] = live->swimTurn; live->swim2[1] = live->swimAccel; live->fan2[0] = live->fan2[1] = live->fan;
}

#ifdef __aarch64__
// ARM loads a constant with one instruction of its own. That instruction is replaced with a load of our copy.
enum Kind { LITERAL, IMMEDIATE, PAIR };                // ldr s, [address] | fmov s, #value | dup v.2s, w (the same value twice)
static std::vector<uint32_t*> findConst(const MethodInfo* m, Kind kind, float value) {
  std::vector<uint32_t*> out; auto p = (uint32_t*)m->methodPointer, end = (uint32_t*)il2::codeEnd(clsCharacter, m); uint64_t page[32] = {}; uint32_t whole[32] = {}, want; memcpy(&want, &value, 4);
  for (; p < end; p++) { uint32_t i = *p, d = i & 31, n = i >> 5 & 31;
    if (arm64::isAdrp(i)) page[d] = arm64::target(p);
    else if ((i & 0xFFE00000) == 0x52800000) whole[d] = i >> 5 & 0xFFFF;                                        // mov w, #low
    else if ((i & 0xFFE00000) == 0x72A00000) whole[d] = (whole[d] & 0xFFFF) | (i >> 5 & 0xFFFF) << 16;          // movk w, #high
    else if (kind == LITERAL && (i & 0xFFC00000) == 0xBD400000 && page[n] && *(uint32_t*)(page[n] + (i >> 10 & 0xFFF) * 4) == want) out.push_back(p);
    else if (kind == IMMEDIATE && (i & 0xFFE01FE0) == 0x1E201000) { uint32_t b = i >> 13 & 0xFF, f = (b >> 7) << 31 | ((b >> 6 & 1) ? 0x1Fu : 0x20u) << 25 | (b & 63) << 19; if (f == want) out.push_back(p); }
    else if (kind == PAIR && (i & 0xFFFFFC00) == 0x0E040C00 && whole[n] == want) out.push_back(p);
    if ((i & 0xFFC00000) == 0xBD400000 || (i & 0xFFC00000) == 0xF9400000) { if ((i & 0xFFC00000) == 0xF9400000) page[d] = 0; } }
  return out;
}
static bool patchConstants() {
  auto step = il2::method(clsCharacter, "Step", 1), inp = il2::method(clsCharacter, "UpdateInput", 1), fan = il2::method(clsCharacter, "UseFan", 0);
  if (!step || !inp || !fan) return false;
  live = (Consts*)(((uintptr_t)plat::nearAlloc(step->methodPointer, sizeof(Consts) + 16) + 15) & ~15ull); if ((uintptr_t)live < 4096) { logf("no memory near the game code"); return false; }
  *live = ORIG; auto a = findConst(step, LITERAL, ORIG.air), b = findConst(inp, LITERAL, ORIG.swimTurn), c = findConst(inp, IMMEDIATE, ORIG.swimAccel), d = findConst(inp, LITERAL, ORIG.swimDrag), e = findConst(fan, PAIR, ORIG.fan);
  logf("per-tick constants found: air %zu, swim turn %zu, swim accel %zu, swim drag %zu, fan %zu", a.size(), b.size(), c.size(), d.size(), e.size());
  if (a.size() != 2 || b.size() != 1 || c.size() != 1 || d.size() != 1 || e.size() != 1) return false;       // physics code changed: refuse to run
  bool ok = plat::loadFrom(a[0], &live->air, 4) && plat::loadFrom(a[1], &live->air, 4) && plat::loadFrom(b[0], &live->swimTurn, 4) && plat::loadFrom(c[0], &live->swimAccel, 4) && plat::loadFrom(d[0], &live->swimDrag, 4) && plat::loadFrom(e[0], live->fan2, 8);
  if (!ok) logf("constants: %s", plat::hookError()); return ok;
}
#else
struct Site { int32_t* disp; uint8_t* next; void* to; };
// Finds instructions that read exactly this constant: one float (movss, mulss) or four floats (mulps).
static int findConst(void* fn, const void* value, size_t size, void* to, std::vector<Site>& out) {
  auto p = (uint8_t*)fn, end = plat::functionEnd(p); int n = 0; if (!end) return -1;
  while (p < end) {
    hde64s h; unsigned len = hde64_disasm(p, &h); if (h.flags & F_ERROR || !len) return -1;
    if ((h.flags & F_MODRM) && h.modrm_mod == 0 && h.modrm_rm == 5 && h.opcode == 0x0F && (size == 4 ? h.p_rep == 0xF3 : !h.p_rep && !h.p_66 && h.opcode2 == 0x59)) {
      int imm = (h.flags & F_IMM8 ? 1 : 0) + (h.flags & F_IMM16 ? 2 : 0) + (h.flags & F_IMM32 ? 4 : 0);
      auto d = (int32_t*)(p + len - imm - 4); if (!memcmp(p + len + *d, value, size)) { out.push_back({d, p + len, to}); n++; }
    }
    p += len;
  }
  return n;
}
static bool patchConstants() {
  auto step = il2::method(clsCharacter, "Step", 1), inp = il2::method(clsCharacter, "UpdateInput", 1), fan = il2::method(clsCharacter, "UseFan", 0);
  if (!step || !inp || !fan) return false;
  live = (Consts*)plat::nearAlloc(step->methodPointer, 4096); if (!live) { logf("no memory near the game code"); return false; }
  *live = ORIG; std::vector<Site> s;
  auto one = [&](const MethodInfo* m, const float& v, float& to) { return findConst(m->methodPointer, &v, 4, &to, s); }; auto four = [&](const MethodInfo* m, const float (&v)[4], float (&to)[4]) { return findConst(m->methodPointer, v, 16, to, s); };
  int a = one(step, ORIG.air, live->air), d = one(inp, ORIG.swimDrag, live->swimDrag), v = four(inp, ORIG.swim2, live->swim2), w = four(fan, ORIG.fan2, live->fan2);
  int b = v ? 0 : one(inp, ORIG.swimTurn, live->swimTurn), c = v ? 0 : one(inp, ORIG.swimAccel, live->swimAccel), e = w ? 0 : one(fan, ORIG.fan, live->fan);
  logf("per-tick constants found: air %d, swim turn %d, swim accel %d, swim drag %d, fan %d, pairs %d %d", a, b, c, d, e, v, w);
  if (a != 2 || d != 1 || !(v == 1 || (v == 0 && b == 1 && c == 1)) || !(w == 1 || (w == 0 && e == 2))) return false;       // physics code changed: refuse to run
  for (auto& x : s) { int64_t rel = (uint8_t*)x.to - x.next; if (rel != (int32_t)rel) return false; }
  for (auto& x : s) { int32_t rel = (int32_t)((uint8_t*)x.to - x.next); if (!plat::patch(x.disp, &rel, 4)) { logf("the system does not allow changing the game code"); return false; } }
  return true;
}
#endif

// ---- true finish time --------------------------------------------------------------------------------------------
// The game notices the flag only at the end of a step and then adds a rough correction that depends on the length of the step. After the
// step in which a CBF run ends, the path of the last steps is searched for the moment the player first touched the flag. Extra presses
// at the flag split steps, but do not move that moment.
struct Pose { float x, y, r; }; struct FlagPose { void* e; Pose p; };
struct Snap { double t; Pose c; float vx, vy; int flags; FlagPose f[8]; };
static Snap snaps[64]; static int snapN; static void *finChar, *finFlag, *finCollider, *snapGame; static Il2CppClass* clsFlag; static int oRot, oMainCollider;
struct Dist { float ax, ay, bx, by, nx, ny, distance; int valid; };
static void (*distanceFrom)(void*, const float*, float, void*, const float*, float, Dist*);   // Unity's own shape test, at positions of our choice
static void* (*bodyOf)(void*);

bool init() {
  clsGame = il2::cls("NyanStudio", "Game"); clsCharacter = il2::cls("NyanStudio", "CharacterEntity");
  auto ent = il2::cls("NyanStudio", "Entity"), gis = il2::cls("NyanStudio", "GameInputState"), phys = il2::cls("UnityEngine", "Physics2D");
  if (!clsGame || !clsCharacter || !ent || !gis || !phys) return false;
  O = {il2::off(clsGame, "time"), il2::off(clsGame, "logicState"), il2::off(clsGame, "logicStateDuration"), il2::off(clsGame, "inputDown"),
       il2::off(clsGame, "inputHeld"), il2::off(clsGame, "inputReleased"), il2::off(clsGame, "inputEnabled"), il2::off(clsGame, "entities"),
       il2::off(clsGame, "currentDeltaTime"), il2::off(clsGame, "inputState"), il2::off(clsGame, "levelData"), il2::off(gis, "jump"),
       il2::off(gis, "direction"), il2::off(ent, "novaObject"), il2::off(ent, "partialSimulation"), il2::off(ent, "isStaticPos"),
       il2::off(ent, "isStaticScale"), il2::off(ent, "isStaticRotation"), il2::off(ent, "forceSynchronizeTransform"),
       il2::off(clsCharacter, "logicState"), il2::off(clsCharacter, "groundFriction"), il2::off(clsCharacter, "checkpointEntityId"),
       il2::off(ent, "pos"), il2::off(clsCharacter, "velocity")};
  miSimulate = il2::method(phys, "Simulate", 1); if (!miSimulate) return false;
  physSimulate = (decltype(physSimulate))miSimulate->methodPointer;
  double base[5] = {0.99, 0.9, 0.5, 0.95, 0.6};
  for (int w = 0; w < 5; w++) { double c = base[w]; for (int b = 15; b >= 0; b--) { c = sqrt(c); roots[w][b] = c; } }
  clsFlag = il2::cls("NyanStudio", "EndFlagEntity"); oRot = il2::off(ent, "rotation"); oMainCollider = il2::off(clsCharacter, "mainCollider");
#ifdef __ANDROID__
  if (!clsFlag) return false;
#else
  auto icall = (void* (*)(const char*))plat::symbol("il2cpp_resolve_icall"); if (icall) { *(void**)&distanceFrom = icall("UnityEngine.Physics2D::DistanceFrom_Internal_Injected"); *(void**)&bodyOf = icall("UnityEngine.Collider2D::get_attachedRigidbody_Injected"); }
  if (!clsFlag || !distanceFrom || !bodyOf) { logf("Unity's distance test is missing"); return false; }
#endif
  if (!il2::missing.empty()) return false;
  return patchConstants();
}

void touchedFlag(void* c, void* f, void* col) { finChar = c; finFlag = f; finCollider = col; }
static void snap(void* game, double t) {
  if (snapGame != game || (snapN && t < snaps[(snapN - 1) & 63].t)) { snapN = 0; snapGame = game; }       // a new attempt
  Snap s = {}; s.t = t; void* c = nullptr; auto pose = [](void* e) { return Pose{at<float>(e, O.pos), at<float>(e, O.pos + 4), at<float>(e, oRot)}; };
  void* list = at<void*>(game, O.entities); int n = at<int>(list, 0x18); auto items = at<void*>(list, 0x10);
  for (int i = 0; i < n; i++) { void* e = at<void*>(items, 0x20 + 8 * i); if (!e) continue; auto k = ((Object*)e)->klass; if (!c && k == (void*)clsCharacter) c = e; else if (k == (void*)clsFlag && s.flags < 8) s.f[s.flags++] = {e, pose(e)}; }
  if (!c) return;
  s.c = pose(c); s.vx = at<float>(c, O.velocity); s.vy = at<float>(c, O.velocity + 4); snaps[snapN++ & 63] = s;
}
static double trueFinish(double fallback) {
  void *a = finChar ? at<void*>(at<void*>(finChar, oMainCollider), 0x10) : nullptr, *b = finCollider ? at<void*>(finCollider, 0x10) : nullptr;   // UnityEngine.Object.m_CachedPtr
  if (!a || !b || snapN < 2) return fallback;
#ifdef __ANDROID__
  bool fixed = shapes::fixed(b); auto touch = [&](const float* pc, float rc, const float* pf, float rf) { return shapes::touch(a, pc, rc, b, pf, rf) == 1; };
#else
  bool fixed = !bodyOf(b); auto touch = [&](const float* pc, float rc, const float* pf, float rf) { Dist d = {}; distanceFrom(a, pc, rc, b, pf, rf, &d); bool t = d.valid && d.distance <= 0;
#if defined(CBF_SELFTEST) && !defined(_WIN32)             // the Android version's own test must agree with Unity's (on Windows the shapes are stored differently)
    static int n, bad; int o = shapes::touch(a, pc, rc, b, pf, rf); n++; if (o != t) { bad++; logf("shapes: differ %d %d, distance %.9g, %d of %d", o, t, d.distance, bad, n); } if (shapes::fixed(b) != !bodyOf(b)) logf("shapes: fixed differs"); if (n % 200 == 0) logf("shapes: %d tests, %d differ", n, bad);
#endif
    return t; };
#endif
  // fixed: no body of its own: it can not move, and its shape is stored in world coordinates
  auto flagAt = [&](const Snap& s, Pose& p) { if (fixed) { p = {}; return true; } for (int i = 0; i < s.flags; i++) if (s.f[i].e == finFlag) { p = s.f[i].p; return true; } return false; };
  auto touches = [&](const Snap& s, const Snap& e, double k) {
    Pose p, q; if (!flagAt(s, p) || !flagAt(e, q)) return false; auto mix = [&](float u, float v) { return (float)(u + (v - u) * k); };
    float pc[2] = {mix(s.c.x, e.c.x), mix(s.c.y, e.c.y)}, pf[2] = {mix(p.x, q.x), mix(p.y, q.y)}; return touch(pc, e.c.r, pf, q.r); };
  int last = snapN - 1, first = std::max(0, snapN - 63), i = last; auto S = [&](int k) -> const Snap& { return snaps[k & 63]; };
  if (!touches(S(i), S(i), 0)) i--;                                          // it can be past the flag again at the end of the step
  while (i > first && touches(S(i), S(i), 0)) i--;                           // i: last known moment before the touch
  for (; i < last; i++) {
    auto &s = S(i), &e = S(i + 1); double dt = e.t - s.t; float dx = e.c.x - s.c.x, dy = e.c.y - s.c.y, v = std::max(hypotf(s.vx, s.vy), hypotf(e.vx, e.vy));
    if (hypotf(dx, dy) > v * dt * 1.5f + 0.5f) { if (touches(e, e, 0)) return e.t; continue; }      // teleported: there is no path in between
    if (touches(s, e, 0)) return s.t;
    double lo = 0, hi = -1; for (int k = 1; k <= 16 && hi < 0; k++) if (touches(s, e, k / 16.0)) hi = k / 16.0; else lo = k / 16.0;
    if (hi < 0) continue;
    for (int k = 0; k < 16; k++) { double m = (lo + hi) / 2; (touches(s, e, m) ? hi : lo) = m; }
    return s.t + dt * hi;
  }
  return fallback;
}
static void settle(void* game, double end) {                                 // after each part of a tick
  snap(game, end); if (!finFlag) return;
  double was = at<double>(game, O.time), t = trueFinish(-1); if (t >= 0) at<double>(game, O.time) = t; else at<double>(game, O.time) = end;
  logf("finish: %.6f s, noticed by the game at %.6f, its own estimate %.6f%s", at<double>(game, O.time), end, was, t < 0 ? " (touch not found, end of the step used)" : ""); finChar = finFlag = finCollider = nullptr;
}

static VM& vmOf(void* e) {
  void* k = ((Object*)e)->klass; for (auto& v : vms) if (v.klass == k) return v;
  auto c = (Il2CppClass*)k;
  vms.push_back({k, il2::method(c, "Step", 1), il2::method(c, "PostStep", 1), il2::method(c, "SynchronizeTransform", 0), il2::method(c, "SynchronizeEntity", 0)});
  return vms.back();
}
static bool active(void* e) { return !at<bool>(e, O.eNova) && !at<bool>(e, O.ePartial); }
static bool syncs(void* e) { return !at<bool>(e, O.eStatPos) || !at<bool>(e, O.eStatScale) || !at<bool>(e, O.eStatRot) || at<bool>(e, O.eForce); }

static bool splitting, scriptsPending, anyDown, anyUp; static float fullDt;
bool inTick() { return splitting; }

template <class F> static void each(void* game, F f) {   // List<Entity>: _items +0x10, _size +0x18; array data +0x20
  void* list = at<void*>(game, O.entities);
  for (int i = 0; i < at<int>(list, 0x18); i++) { void* e = at<void*>(at<void*>(list, 0x10), 0x20 + 8 * i); if (e && active(e)) f(e); }
}
static void scaleFriction(void* game, uint32_t part) {   // custom ground friction between 0 and 1 is also applied once per tick
  if (part >= 65536) return;
  each(game, [&](void* e) { if (((Object*)e)->klass != (void*)clsCharacter) return;
    float& f = at<float>(e, O.chFriction); if (f > 0.0f && f < 1.0f) f = (float)fricShare(f, part); });
}
// The physics part of Game.Step for a slice of a tick: no scripts, no frame counters.
static void slice(void* game, float dt) {
  void* in = at<void*>(game, O.inputState); bool j = at<bool>(in, O.jump), was = at<bool>(game, O.inputHeld);
  at<bool>(game, O.inputDown) = j && !was; at<bool>(game, O.inputReleased) = !j && was; at<bool>(game, O.inputHeld) = j;
  anyDown |= j && !was; anyUp |= !j && was;
  at<float>(game, O.currentDeltaTime) = dt;
  if (at<int>(game, O.logicState) == 1) at<double>(game, O.time) += (double)dt;
  typedef void (*F1)(void*, float, const MethodInfo*); typedef void (*F0)(void*, const MethodInfo*);
  each(game, [&](void* e) { auto m = vmOf(e).step; ((F1)m->methodPointer)(e, dt, m); });
  each(game, [&](void* e) { if (syncs(e)) { auto m = vmOf(e).syncT; ((F0)m->methodPointer)(e, m); } });
  physSimulate(dt, miSimulate);
  each(game, [&](void* e) { if (syncs(e)) { auto m = vmOf(e).syncE; ((F0)m->methodPointer)(e, m); } });
  each(game, [&](void* e) { auto m = vmOf(e).post; ((F1)m->methodPointer)(e, dt, m); });
}
void recover() { if (splitting) { splitting = scriptsPending = false; *live = ORIG; } }   // the game threw an error in the middle of a split tick
struct Reset { ~Reset() { recover(); } };

void tick(StepFn orig, void* game, float dt, bool partial, const MethodInfo* m, const Event* ev, int n, bool& held) {
  void* in = at<void*>(game, O.inputState);
  finChar = finFlag = finCollider = nullptr; double t0 = at<double>(game, O.time); bool playing = at<int>(game, O.logicState) == 1 && !partial;
  if (playing) snap(game, t0);
  int i = 0; while (i < n && ev[i].frac == 0) held = ev[i++].kind == EV_DOWN;
  if (i == n || at<int>(game, O.logicState) != 1) {                     // nothing inside the tick: exactly the game's own step
    for (; i < n; i++) held = ev[i].kind == EV_DOWN;
    at<bool>(in, O.jump) = held; orig(game, dt, partial, m); if (playing) settle(game, t0 + (double)dt); return;
  }
  Reset guard; splitting = true; anyDown = anyUp = false; fullDt = dt;
  uint32_t from = 0; auto when = [&](uint32_t f) { return t0 + (double)dt * f / 65536.0; };
  at<bool>(in, O.jump) = held;
  for (; i < n; i++) {
    uint32_t part = ev[i].frac - from; float d = dt * (float)part / 65536.0f;
    if (part) { setPart(part); scaleFriction(game, part); slice(game, d); from = ev[i].frac; if (playing) { settle(game, when(from)); playing = at<int>(game, O.logicState) == 1; } }
    held = ev[i].kind == EV_DOWN; at<bool>(in, O.jump) = held;
  }
  uint32_t part = 65536 - from; float d = dt * (float)part / 65536.0f;
  setPart(part); scaleFriction(game, part);
  scriptsPending = true;
  orig(game, d, partial, m);
  if (playing) settle(game, t0 + (double)dt);
  if (playing && at<int>(game, O.logicState) == 1) at<double>(game, O.time) = t0 + (double)dt;   // no rounding drift against vanilla
}
void scriptsDt(void* game, float& dt) {                                  // scripts run once per tick with the full dt
  if (!splitting) return;
  dt = fullDt;
  if (scriptsPending) { scriptsPending = false; at<bool>(game, O.inputDown) |= anyDown; at<bool>(game, O.inputReleased) |= anyUp; }
}
}
