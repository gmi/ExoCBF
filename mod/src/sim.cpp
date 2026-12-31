#include "sim.h"
#include "../third_party/minhook/src/hde/hde64.h"
#include <cmath>
#include <cstring>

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
  if (!il2::missing.empty()) return false;
  return patchConstants();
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
  int i = 0; while (i < n && ev[i].frac == 0) held = ev[i++].kind == EV_DOWN;
  if (i == n || at<int>(game, O.logicState) != 1) {                     // nothing inside the tick: exactly the game's own step
    for (; i < n; i++) held = ev[i].kind == EV_DOWN;
    at<bool>(in, O.jump) = held; orig(game, dt, partial, m); return;
  }
  Reset guard; splitting = true; anyDown = anyUp = false; fullDt = dt;
  double t0 = at<double>(game, O.time); uint32_t from = 0;
  at<bool>(in, O.jump) = held;
  for (; i < n; i++) {
    uint32_t part = ev[i].frac - from; float d = dt * (float)part / 65536.0f;
    if (part) { setPart(part); scaleFriction(game, part); slice(game, d); from = ev[i].frac; }
    held = ev[i].kind == EV_DOWN; at<bool>(in, O.jump) = held;
  }
  uint32_t part = 65536 - from; float d = dt * (float)part / 65536.0f;
  setPart(part); scaleFriction(game, part);
  bool playing = at<int>(game, O.logicState) == 1;
  scriptsPending = true;
  orig(game, d, partial, m);
  if (playing && at<int>(game, O.logicState) == 1) at<double>(game, O.time) = t0 + (double)dt;   // no rounding drift against vanilla
}
void scriptsDt(void* game, float& dt) {                                  // scripts run once per tick with the full dt
  if (!splitting) return;
  dt = fullDt;
  if (scriptsPending) { scriptsPending = false; at<bool>(game, O.inputDown) |= anyDown; at<bool>(game, O.inputReleased) |= anyUp; }
}
}
