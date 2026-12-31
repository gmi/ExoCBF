// Helpers for the few controls the mod adds to the game's own screens. The controls are copies of existing ones, so they look native.
namespace ui {
static MI goOf, trOf, setActive, activeSelf, parentOf, childCount, childAt, sibling, setSibling, inst, comps, destroy, nameOf, setName, setText, getText, toggleQuiet, enable, relayout; static Il2CppClass *cComponent, *cToggle, *cText, *cLocText, *cGo; static int oOnValue, oIsOn, oCached;
static bool init() {
  auto U = "UnityEngine"; cGo = il2::cls(U, "GameObject"); cComponent = il2::cls(U, "Component"); auto tr = il2::cls(U, "Transform"), ob = il2::cls(U, "Object"), be = il2::cls(U, "Behaviour");
  cToggle = il2::cls("UnityEngine.UI", "Toggle"); cText = il2::cls("TMPro", "TMP_Text"); cLocText = il2::cls("NyanStudio", "LocalizedText"); auto lb = il2::cls("UnityEngine.UI", "LayoutRebuilder");
  if (!cGo || !cComponent || !tr || !ob || !be || !cToggle || !cText || !cLocText || !lb) return false;
  goOf = il2::method(cComponent, "get_gameObject", 0); trOf = il2::method(cGo, "get_transform", 0); setActive = il2::method(cGo, "SetActive", 1); activeSelf = il2::method(cGo, "get_activeSelf", 0); parentOf = il2::method(tr, "get_parent", 0);
  childCount = il2::method(tr, "get_childCount", 0); childAt = il2::method(tr, "GetChild", 1); sibling = il2::method(tr, "GetSiblingIndex", 0); setSibling = il2::method(tr, "SetSiblingIndex", 1);
  inst = il2::methodSig(ob, "Instantiate", {"UnityEngine.Object", "UnityEngine.Transform", "System.Boolean"}); comps = il2::method(cGo, "GetComponentsInternal", 6); destroy = il2::methodSig(ob, "DestroyImmediate", {"UnityEngine.Object"});
  nameOf = il2::method(ob, "get_name", 0); setName = il2::method(ob, "set_name", 1); setText = il2::method(cText, "set_text", 1); getText = il2::method(cText, "get_text", 0); toggleQuiet = il2::method(cToggle, "SetIsOnWithoutNotify", 1);
  enable = il2::method(be, "set_enabled", 1); relayout = il2::method(lb, "MarkLayoutForRebuild", 1); oOnValue = il2::off(cToggle, "onValueChanged"); oIsOn = il2::off(cToggle, "m_IsOn"); oCached = il2::off(ob, "m_CachedPtr");
  return il2::missing.empty();
}
static bool alive(void* o) { return o && at<void*>(o, oCached); }          // false once Unity destroyed the object
static void* go(void* component) { return il2::invoke(goOf, component, nullptr); }
static void* transform(void* gameObject) { return il2::invoke(trOf, gameObject, nullptr); }
static void* parent(void* t) { return il2::invoke(parentOf, t, nullptr); }
static int integer(MI m, void* t) { auto o = il2::invoke(m, t, nullptr); return o ? *(int*)(o + 1) : 0; }
static void* child(void* t, int i) { void* a[] = {&i}; return il2::invoke(childAt, t, a); }
static void index(void* t, int i) { void* a[] = {&i}; il2::invoke(setSibling, t, a); }
static void active(void* g, bool on) { void* a[] = {&on}; il2::invoke(setActive, g, a); }
static std::string name(void* o) { return il2::utf8((Il2CppString*)il2::invoke(nameOf, o, nullptr)); }
static std::vector<void*> all(void* gameObject, Il2CppClass* type) {      // components of that type, children and inactive ones included
  bool no = false, yes = true; void* a[] = {il2::typeObject(type), &no, &yes, &yes, &no, nullptr}; std::vector<void*> r; auto arr = il2::invoke(comps, gameObject, a);
  if (arr) for (int i = 0; i < at<int>(arr, 0x18); i++) if (void* c = at<void*>(arr, 0x20 + 8 * i)) r.push_back(c); return r;
}
static void quiet(void* toggle, bool on) { void* a[] = {&on}; il2::invoke(toggleQuiet, toggle, a); }
static bool isOn(void* toggle) { return at<bool>(toggle, oIsOn); }
static void label(void* gameObject, const std::string& s) {               // first text of the copy; its translation component would write the old text back
  for (void* l : all(gameObject, cLocText)) { void* a[] = {l}; il2::invoke(destroy, nullptr, a); }
  auto t = all(gameObject, cText); if (t.empty()) return; void* a[] = {il2::str(s)}; il2::invoke(setText, t[0], a);
}
static void* copy(void* gameObject, const char* newName) {                // sibling right after the original
  void* t = transform(gameObject); bool no = false; void* a[] = {gameObject, parent(t), &no}; void* c = il2::invoke(inst, nullptr, a); if (!c) return nullptr;
  void* n[] = {il2::str(newName)}; il2::invoke(setName, c, n); index(transform(c), integer(sibling, t) + 1); return c;
}
static void* counterpart(void* original, void* component, void* copied, Il2CppClass* type) {   // the same component in the copy; rows also contain hidden controls
  auto a = all(original, type), b = all(copied, type); if (a.size() != b.size()) return nullptr;
  for (size_t i = 0; i < a.size(); i++) if (a[i] == component) return b[i]; return nullptr;
}
static void mute(void* toggle) {                                          // drop the original's click handlers from a copied toggle
  auto ev = at<Object*>(toggle, oOnValue); auto k = (Il2CppClass*)ev->klass; auto e = il2::newObject(k); il2::invoke(il2::method(k, ".ctor", 0), e, nullptr); il2::setRef(toggle, oOnValue, e);
}
}
