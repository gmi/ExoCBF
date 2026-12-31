// Shared between the input backends.
#pragma once
#include "input.h"
#include <atomic>
#include <deque>
#include <mutex>
#include <thread>
namespace input {
extern std::mutex mx; extern std::vector<Binding> binds; extern std::atomic<bool> active; extern std::string back;
void keyVk(int vk, bool down, int64_t t); void keyEv(int linuxCode, bool down, int64_t t); void mouseBtn(int button, bool down, int64_t t);
void changed();                                        // bindings or activity changed: a backend may have to update its hooks
int macToLinux(int code); int vkToLinux(int vk);
}
