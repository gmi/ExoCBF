// Minimal IL2CPP access layer. Everything is looked up by name through the exports of GameAssembly.dll,
// so no addresses are hard-coded and small game updates do not break the mod.
#pragma once
#include "plat.h"
#include <cstdint>
#include <string>
#include <vector>

struct Il2CppClass; struct Il2CppImage; struct Il2CppDomain; struct Il2CppAssembly; struct Il2CppType; struct FieldInfo;
struct MethodInfo { void* methodPointer; };           // methodPointer is the first member
struct Object { void* klass; void* monitor; };
struct Il2CppString : Object { int32_t length; char16_t chars[1]; };

namespace il2 {
bool load();
Il2CppClass* cls(const char* ns, const char* name);                       // nested: "Outer/Inner"
const MethodInfo* method(Il2CppClass* c, const char* name, int argc);     // first match
const MethodInfo* method(Il2CppClass* c, const char* name, int argc, const char* firstParamType);
const MethodInfo* methodSig(Il2CppClass* c, const char* name, std::vector<const char*> paramTypes);   // exact parameter list, by type name
void* codeEnd(Il2CppClass* c, const MethodInfo* m);                         // where the code of this method ends at the latest: at the next method of the class
Il2CppClass* paramClass(const MethodInfo* m, int index);                   // class of a parameter, e.g. a concrete List<T>
Il2CppClass* fieldClass(Il2CppClass* c, const char* field);                // class of a field's type
Object* typeObject(Il2CppClass* c);                                       // System.Type
const char* className(void* obj);
int off(Il2CppClass* c, const char* field);                               // instance field offset
void* staticRef(Il2CppClass* c, const char* field);                       // value of a static reference field
Il2CppString* str(const std::string& utf8);
std::string utf8(const Il2CppString* s);
Object* newObject(Il2CppClass* c);
void setRef(void* obj, int offset, void* value);                          // with GC write barrier
uint32_t pin(void* obj); void unpin(uint32_t h); void* target(uint32_t h);
Object* invoke(const MethodInfo* m, void* self, void** args, bool* threw = nullptr);
extern std::string missing;                                               // names that could not be resolved
}
template <class T> T& at(void* o, int off) { return *reinterpret_cast<T*>(reinterpret_cast<char*>(o) + off); }
