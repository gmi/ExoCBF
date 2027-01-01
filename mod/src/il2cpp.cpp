#include "il2cpp.h"
#include <cstring>

namespace il2 {
std::string missing;
#define API(r, n, a) static r(*n) a;
API(Il2CppDomain*, il2cpp_domain_get, ())
API(const Il2CppAssembly**, il2cpp_domain_get_assemblies, (const Il2CppDomain*, size_t*))
API(const Il2CppImage*, il2cpp_assembly_get_image, (const Il2CppAssembly*))
API(Il2CppClass*, il2cpp_class_from_name, (const Il2CppImage*, const char*, const char*))
API(Il2CppClass*, il2cpp_class_get_nested_types, (Il2CppClass*, void**))
API(const char*, il2cpp_class_get_name, (Il2CppClass*))
API(Il2CppClass*, il2cpp_class_get_parent, (Il2CppClass*))
API(const MethodInfo*, il2cpp_class_get_methods, (Il2CppClass*, void**))
API(const char*, il2cpp_method_get_name, (const MethodInfo*))
API(uint32_t, il2cpp_method_get_param_count, (const MethodInfo*))
API(const Il2CppType*, il2cpp_method_get_param, (const MethodInfo*, uint32_t))
API(char*, il2cpp_type_get_name, (const Il2CppType*))
API(void, il2cpp_free, (void*))
API(FieldInfo*, il2cpp_class_get_field_from_name, (Il2CppClass*, const char*))
API(size_t, il2cpp_field_get_offset, (FieldInfo*))
API(void, il2cpp_field_static_get_value, (FieldInfo*, void*))
API(void, il2cpp_runtime_class_init, (Il2CppClass*))
API(Il2CppString*, il2cpp_string_new_utf16, (const char16_t*, int32_t))
API(Object*, il2cpp_object_new, (Il2CppClass*))
API(void, il2cpp_gc_wbarrier_set_field, (void*, void**, void*))
API(void*, il2cpp_gchandle_new, (void*, bool))
API(void, il2cpp_gchandle_free, (void*))
API(void*, il2cpp_gchandle_get_target, (void*))
API(Object*, il2cpp_runtime_invoke, (const MethodInfo*, void*, void**, void**))
API(const Il2CppType*, il2cpp_class_get_type, (Il2CppClass*))
API(Object*, il2cpp_type_get_object, (const Il2CppType*))
API(Il2CppClass*, il2cpp_class_from_type, (const Il2CppType*))
API(void, il2cpp_format_exception, (void*, char*, int))
API(void, il2cpp_format_stack_trace, (void*, char*, int))
#undef API

static std::vector<void*> handles;   // gchandles are pointer sized in this runtime; index + 1 is our id

bool load() {
#define G(n) *(void**)&n = plat::symbol(#n); if (!n) { missing += #n " "; }
  G(il2cpp_domain_get) G(il2cpp_domain_get_assemblies) G(il2cpp_assembly_get_image) G(il2cpp_class_from_name)
  G(il2cpp_class_get_nested_types) G(il2cpp_class_get_name) G(il2cpp_class_get_parent) G(il2cpp_class_get_methods)
  G(il2cpp_method_get_name) G(il2cpp_method_get_param_count) G(il2cpp_method_get_param) G(il2cpp_type_get_name)
  G(il2cpp_free) G(il2cpp_class_get_field_from_name) G(il2cpp_field_get_offset) G(il2cpp_field_static_get_value)
  G(il2cpp_runtime_class_init) G(il2cpp_string_new_utf16) G(il2cpp_object_new) G(il2cpp_gc_wbarrier_set_field)
  G(il2cpp_gchandle_new) G(il2cpp_gchandle_free) G(il2cpp_gchandle_get_target) G(il2cpp_runtime_invoke)
  G(il2cpp_format_exception) G(il2cpp_format_stack_trace) G(il2cpp_class_get_type) G(il2cpp_type_get_object) G(il2cpp_class_from_type)
#undef G
  return missing.empty();
}
static Il2CppClass* top(const char* ns, const char* name) {
  size_t n = 0; auto as = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &n);
  for (size_t i = 0; i < n; i++)
    if (auto c = il2cpp_class_from_name(il2cpp_assembly_get_image(as[i]), ns, name)) return c;
  return nullptr;
}
Il2CppClass* cls(const char* ns, const char* name) {
  std::string s = name; size_t p = s.find('/');
  Il2CppClass* c = top(ns, s.substr(0, p).c_str());
  while (c && p != std::string::npos) {
    size_t q = s.find('/', p + 1); std::string in = s.substr(p + 1, q == std::string::npos ? q : q - p - 1);
    void* it = nullptr; Il2CppClass* found = nullptr;
    while (auto k = il2cpp_class_get_nested_types(c, &it)) if (in == il2cpp_class_get_name(k)) { found = k; break; }
    c = found; p = q;
  }
  if (!c) missing += std::string(ns) + "." + name + " ";
  return c;
}
const MethodInfo* method(Il2CppClass* c, const char* name, int argc) { return method(c, name, argc, nullptr); }
const MethodInfo* method(Il2CppClass* c, const char* name, int argc, const char* p0) {
  if (!c) return nullptr;
  for (auto k = c; k; k = il2cpp_class_get_parent(k)) {
    void* it = nullptr;
    while (auto m = il2cpp_class_get_methods(k, &it)) {
      if (strcmp(il2cpp_method_get_name(m), name) || (argc >= 0 && (int)il2cpp_method_get_param_count(m) != argc)) continue;
      if (p0) { char* t = il2cpp_type_get_name(il2cpp_method_get_param(m, 0)); bool ok = strstr(t, p0) != nullptr; il2cpp_free(t); if (!ok) continue; }
      if (m->methodPointer) return m;
    }
  }
  missing += std::string(il2cpp_class_get_name(c)) + "::" + name + " ";
  return nullptr;
}
const MethodInfo* methodSig(Il2CppClass* c, const char* name, std::vector<const char*> types) {
  for (auto k = c; k; k = il2cpp_class_get_parent(k)) {
    void* it = nullptr;
    while (auto m = il2cpp_class_get_methods(k, &it)) {
      if (strcmp(il2cpp_method_get_name(m), name) || il2cpp_method_get_param_count(m) != types.size() || !m->methodPointer) continue;
      bool ok = true; for (uint32_t i = 0; ok && i < types.size(); i++) { char* t = il2cpp_type_get_name(il2cpp_method_get_param(m, i)); ok = !strcmp(t, types[i]); il2cpp_free(t); }
      if (ok) return m;
    }
  }
  missing += std::string(c ? il2cpp_class_get_name(c) : "?") + "::" + name + " "; return nullptr;
}
void* codeEnd(Il2CppClass* c, const MethodInfo* m) {
  auto p = (char*)m->methodPointer, e = p + 16384; void* it = nullptr; while (auto k = il2cpp_class_get_methods(c, &it)) if ((char*)k->methodPointer > p && (char*)k->methodPointer < e) e = (char*)k->methodPointer; return e;
}
Il2CppClass* paramClass(const MethodInfo* m, int i) { return m ? il2cpp_class_from_type(il2cpp_method_get_param(m, i)) : nullptr; }
Il2CppClass* fieldClass(Il2CppClass* c, const char* f) { static auto type = (const Il2CppType* (*)(FieldInfo*))plat::symbol("il2cpp_field_get_type"); auto fi = c ? il2cpp_class_get_field_from_name(c, f) : nullptr; return fi && type ? il2cpp_class_from_type(type(fi)) : nullptr; }
Object* typeObject(Il2CppClass* c) { return il2cpp_type_get_object(il2cpp_class_get_type(c)); }
const char* className(void* o) { return il2cpp_class_get_name((Il2CppClass*)((Object*)o)->klass); }
int off(Il2CppClass* c, const char* f) {
  auto fi = c ? il2cpp_class_get_field_from_name(c, f) : nullptr;
  if (!fi) { missing += std::string(c ? il2cpp_class_get_name(c) : "?") + "." + f + " "; return 0; }
  return (int)il2cpp_field_get_offset(fi);
}
void* staticRef(Il2CppClass* c, const char* f) {
  auto fi = c ? il2cpp_class_get_field_from_name(c, f) : nullptr; if (!fi) return nullptr;
  il2cpp_runtime_class_init(c); void* v = nullptr; il2cpp_field_static_get_value(fi, &v); return v;
}
Il2CppString* str(const std::string& s) { auto u = utf16(s); return il2cpp_string_new_utf16(u.data(), (int32_t)u.size()); }
std::string utf8(const Il2CppString* s) { return s ? ::utf8(s->chars, s->length) : ""; }
Object* newObject(Il2CppClass* c) { return il2cpp_object_new(c); }
void setRef(void* o, int f, void* v) { il2cpp_gc_wbarrier_set_field(o, (void**)((char*)o + f), v); }
uint32_t pin(void* o) {
  void* h = il2cpp_gchandle_new(o, false);
  for (size_t i = 0; i < handles.size(); i++) if (!handles[i]) { handles[i] = h; return (uint32_t)i + 1; }
  handles.push_back(h); return (uint32_t)handles.size();
}
void unpin(uint32_t h) { if (h && handles[h - 1]) { il2cpp_gchandle_free(handles[h - 1]); handles[h - 1] = nullptr; } }
void* target(uint32_t h) { return h && handles[h - 1] ? il2cpp_gchandle_get_target(handles[h - 1]) : nullptr; }
Object* invoke(const MethodInfo* m, void* self, void** a, bool* threw) {
  if (!m) { static int n; if (n++ < 5) logf("call to a function this game build does not have"); if (threw) *threw = true; return nullptr; }
  void* ex = nullptr; auto r = il2cpp_runtime_invoke(m, self, a, &ex); if (threw) *threw = ex != nullptr;
  if (ex) { static int n; if (n++ < 50) { char a[512] = "", b[1536] = ""; il2cpp_format_exception(ex, a, sizeof a); il2cpp_format_stack_trace(ex, b, sizeof b); logf("game exception in %s: %s\n%s", il2cpp_method_get_name(m), a, b); } }
  return ex ? nullptr : r;
}
}
