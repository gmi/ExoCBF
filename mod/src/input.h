// Timestamped capture of the jump bindings, independent of the frame rate.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
struct Binding { int type, code; };                    // game's ActionInputType: 1 keyboard (Unity Key), 2 mouse button
struct Press { int64_t qpc; bool down; bool mouse; };
namespace input {
void start();                                          // spawns the capture thread(s)
void setBindings(const std::vector<Binding>& b);
void setActive(bool on);                               // capture only while a CBF level is being played
void setFocused(bool on);                              // Linux, macOS: told by the game every frame
std::vector<Press> take(int64_t untilQpc);             // events up to that time, in order
bool held(bool includeMouse);
int64_t lastEvent();                                   // time of the last captured change, 0 = none yet
std::string backend();                                 // human readable, for the log
bool isWine();
bool hotkey(int f); bool keyDown(int linuxCode);       // Linux, macOS
}
