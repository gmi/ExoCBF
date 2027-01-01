// Android: every touch carries the time the touch screen noticed it. Unity only looks at touches once per frame, so they are read one
// step earlier, where Java hands each event to Unity. Nothing is changed or held back.
#ifdef __ANDROID__
#include "android.h"
#include "input_state.h"
#include "plat.h"
#include <algorithm>
#include <cstring>
namespace input {
static std::deque<Touch> touches; static std::atomic<bool> focus{true}; static std::atomic<int64_t> lastTouch{0};
void setFocused(bool on) { focus = on; } bool isWine() { return false; } void changed() {} bool keyDown(int) { return false; } bool hotkey(int) { return false; }
std::vector<Touch> takeTouches(int64_t until) { std::lock_guard l(mx); std::vector<Touch> r; while (!touches.empty() && touches.front().t <= until) { r.push_back(touches.front()); touches.pop_front(); } return r; }
int64_t lastTouchTime() { return lastTouch; }
static void touch(int id, bool d, bool canceled, float x, float y, int64_t t) {
#ifdef CBF_SELFTEST
  logf("touch %d %s at %.6f s, %.3f %.3f, handled %.3f ms later", id, d ? "down" : canceled ? "cancel" : "up", t / 1e9, x, y, (plat::now() - t) / 1e6);
#endif
  std::lock_guard l(mx); lastTouch = t; touches.push_back({t, id, d, canceled, x, y}); if (touches.size() > 1024) touches.pop_front();
}
static jboolean (*original)(JNIEnv*, jobject, jobject, jint);
static jboolean onEvent(JNIEnv* e, jobject self, jobject ev, jint display) {
  static jclass motion; static jmethodID action, index, count, pid, getX, getY, nanos, millis;
  if (!motion) {
    auto c = e->FindClass("android/view/MotionEvent"); motion = (jclass)e->NewGlobalRef(c); action = e->GetMethodID(c, "getActionMasked", "()I"); index = e->GetMethodID(c, "getActionIndex", "()I"); count = e->GetMethodID(c, "getPointerCount", "()I");
    pid = e->GetMethodID(c, "getPointerId", "(I)I"); getX = e->GetMethodID(c, "getX", "(I)F"); getY = e->GetMethodID(c, "getY", "(I)F"); millis = e->GetMethodID(c, "getEventTime", "()J");
    for (auto n : {"getEventTimeNanos", "getEventTimeNano"}) if (!nanos) { nanos = e->GetMethodID(c, n, "()J"); if (e->ExceptionCheck()) { e->ExceptionClear(); nanos = nullptr; } }      // Android 14 and newer; before that under another name
    back = nanos ? "touches with the screen's own times" : "touches with the screen's own times, in milliseconds"; logf("input backend: %s", back.c_str());
  }
  if (ev && e->IsInstanceOf(ev, motion)) {
    int a = e->CallIntMethod(ev, action), i = a == 5 || a == 6 ? e->CallIntMethod(ev, index) : 0; int64_t n = plat::now(), t = nanos ? e->CallLongMethod(ev, nanos) : e->CallLongMethod(ev, millis) * 1000000ll; if (t > n || n - t > 1000000000ll) t = n;
    static jmethodID layout = e->GetMethodID(e->GetObjectClass(self), "getFrameLayout", "()Landroid/widget/FrameLayout;"), vw, vh; float w = 1, h = 1;
    if (a == 0 || a == 5) { auto v = e->CallObjectMethod(self, layout); if (v) { if (!vw) { auto c = e->FindClass("android/view/View"); vw = e->GetMethodID(c, "getWidth", "()I"); vh = e->GetMethodID(c, "getHeight", "()I"); } w = std::max(1, e->CallIntMethod(v, vw)); h = std::max(1, e->CallIntMethod(v, vh)); e->DeleteLocalRef(v); } }
    auto one = [&](int k, bool d, bool c) { touch(e->CallIntMethod(ev, pid, k), d, c, e->CallFloatMethod(ev, getX, k) / w, e->CallFloatMethod(ev, getY, k) / h, t); };
    if (a == 0 || a == 5) one(i, true, false); else if (a == 1 || a == 6) one(i, false, false); else if (a == 3) for (int k = 0, m = e->CallIntMethod(ev, count); k < m; k++) one(k, false, true);   // DOWN, POINTER_DOWN | UP, POINTER_UP | CANCEL
    if (e->ExceptionCheck()) e->ExceptionClear();
  }
  return original(e, self, ev, display);
}
void start() {}
}
// Unity keeps a list of the functions it offers to Java: name, signature, address. The entry of the one that receives input is changed
// after the library is in memory and before Unity hands the list to Java.
#include <link.h>
namespace android {
bool watchTouches(const std::string& unity) {
  static bool found; static std::string lib; lib = unity;
  dl_iterate_phdr([](dl_phdr_info* d, size_t, void*) {
    if (!d->dlpi_name || lib != d->dlpi_name) return 0; auto in = [&](uint64_t a) { for (int i = 0; i < d->dlpi_phnum; i++) { auto& h = d->dlpi_phdr[i]; if (h.p_type == PT_LOAD && a >= d->dlpi_addr + h.p_vaddr && a < d->dlpi_addr + h.p_vaddr + h.p_filesz - 64) return true; } return false; };
    for (int i = 0; i < d->dlpi_phnum; i++) { auto& h = d->dlpi_phdr[i]; if (h.p_type != PT_LOAD || !(h.p_flags & PF_W)) continue; auto p = (uint64_t*)((d->dlpi_addr + h.p_vaddr + 7) & ~7ull), e = (uint64_t*)(d->dlpi_addr + h.p_vaddr + h.p_filesz) - 2;
      for (; p < e; p++) if (in(p[0]) && in(p[1]) && in(p[2]) && !strcmp((char*)p[0], "nativeInjectEvent") && !strcmp((char*)p[1], "(Landroid/view/InputEvent;I)Z")) { *(void**)&input::original = (void*)p[2]; void* f = (void*)input::onEvent; if (plat::write64(p + 2, f)) found = true; return 1; } }
    return 1; }, nullptr);
  return found;
}
}
#endif
