// Everything that differs between Windows, Linux and macOS. The rest of the mod is shared.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <cstring>
#endif

void logf(const char* fmt, ...);
namespace plat {
int64_t now(); int64_t freq();                         // monotonic clock used for all input times
uint64_t ms();                                         // the same clock in milliseconds
std::string env(const char* name);
std::string gameDir();                                 // folder with the settings and log, UTF-8, ends with a separator
std::string assembly();                                // full path of the GameAssembly library
std::string read(const std::string& path); bool write(const std::string& path, const std::string& data, bool append = false);
std::string sha256(const std::string& data);
std::string name();                                    // for the log
void* symbol(const char* name);                        // exported function of GameAssembly
void* nearAlloc(void* target, size_t size);            // memory within 2 GB of target
bool patch(void* at, const void* bytes, size_t n);     // write into code
uint8_t* functionEnd(uint8_t* start);
bool write64(void* at, void* value);                    // Android: change a pointer in a library's data
bool loadFrom(uint32_t* at, const void* value, int bytes);   // ARM: make a constant-loading instruction read our value
bool replaceSelf(const std::string& data);              // put a new version of the mod in the place of this one; it is used from the next start on
void cleanOld();                                       // remove what an earlier replaceSelf left behind
bool hotkey(int f);                                    // F1..F12 went down since the last call, game in front
bool hookCreate(void* target, void* detour, void** original); bool hookEnable(void* target); bool hookEnableAll(); void hookRemoveAll(); const char* hookError();
}
std::string utf8(const char16_t* s, size_t n); std::u16string utf16(const std::string& s);
