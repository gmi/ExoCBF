// Sub-tick simulation shared by the client and the replay server. Both run exactly this code on the real
// game engine, so a recorded run replays identically.
#pragma once
#include "il2cpp.h"

enum : uint8_t { EV_UP = 0, EV_DOWN = 1, EV_REVIVE = 2 };
#pragma pack(push, 1)
struct Event { uint32_t tick; uint16_t frac; uint8_t kind; uint8_t pad; };   // frac: 1/65536 of a 1/60 s tick (0.25 us)
struct EventHeader { char magic[4]; uint32_t version, ticks, count; };        // "CBFE"
#pragma pack(pop)
constexpr uint32_t EVENT_VERSION = 1;
constexpr int INPUT_HZ = 480, MAX_EVENTS_PER_TICK = INPUT_HZ / 60, SLOT = 65536 / MAX_EVENTS_PER_TICK;   // presses count on a grid of 480 per second: 8 moments per tick

namespace sim {
bool init();                                    // resolve names, patch the per-tick constants; false = unsupported game build
typedef void (*StepFn)(void* game, float dt, bool partial, const MethodInfo* m);
void tick(StepFn orig, void* game, float dt, bool partial, const MethodInfo* m, const Event* ev, int n, bool& held);
void recover();
void touchedFlag(void* character, void* flag, void* collider);   // the game says the level is finished
bool inTick();                                  // true while a split tick is running
void scriptsDt(void* game, float& dt);          // called before the game's per-tick scripts run
struct Off { int time, logicState, logicStateDuration, inputDown, inputHeld, inputReleased, inputEnabled, entities, currentDeltaTime,
  inputState, levelData, jump, direction, eNova, ePartial, eStatPos, eStatScale, eStatRot, eForce, chLogic, chFriction, chCheckpoint, pos, velocity; };
extern Off O;
}
