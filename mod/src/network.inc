// Network actions, events and server scripts for advanced levels.
//
// To the game an action is a call of a function ("Run function"): a function has a name and typed parameters, so the editor shows the right fields by itself, and a level file stays
// readable without the mod. Our functions have ids of their own and no contents; the mod does the work when one is called. An event is the other way round: a function of the level
// that the mod calls, with what happened as its parameters. Which function waits for which event, and which scripts run on the server, is in one more function without contents.
//
// Levels from the mod's server: the scripts for the server are not in the file, they run there (server/cbf_rooms.py). In the editor there is no server: everything runs here and the
// player is alone in a room, so a level can be tried out before it is uploaded.
namespace network {
enum { BOOL, INT, FLOAT, STRING, COLOR, VECTOR, LISTS = 16 };      // NovaValueCategory. The lists of these six follow at LISTS
static constexpr int BASE = 0x45434200, SETTINGS = BASE + 900, PICK = 1000, RUN_FUNCTION = 47; static const int CONSTANT[] = {0, 38, 56, 94, 99, 103};      // NovaValueType of a constant, by category
struct Param { const char* name; int type; }; struct Act { const char *name, *detail; std::vector<Param> params; };
enum { SEND, JOIN, LEAVE, SHARE, SAVE, LOAD, SHOW, ASK, KICK };      // the same numbers as in server/cbf_rooms.py and sim/room/room.cpp
static const std::vector<Act> ACTS = {
  {"Network: Send message", "To everyone in the room, one player or the server", {{"To player (0 = everyone, -1 = server)", INT}, {"Message", STRING}, {"Number", FLOAT}, {"Text", STRING}, {"Position", VECTOR}}},
  {"Network: Join room", "Play with others. Empty room code: with anyone", {{"Players", INT}, {"Group", STRING}, {"Room code", STRING}, {"New private room", BOOL}}},
  {"Network: Leave room", "Play alone again", {{"Reason", STRING}}},
  {"Network: Share variable", "Keeps a variable the same for everyone", {{"Variable", STRING}, {"Only the server changes it", BOOL}}},
  {"Network: Save variable", "Keeps it for the next time", {{"Variable", STRING}, {"For everyone", BOOL}, {"Player (server scripts)", INT}}},
  {"Network: Load variable", "Gets a saved variable", {{"Variable", STRING}, {"For everyone", BOOL}, {"Player (server scripts)", INT}}},
  {"Network: Show players", "Shows the others in your level", {{"Show", BOOL}}},
  {"Network: Ask for text", "The player types something for everyone", {{"Question", STRING}, {"Longest", INT}}},
  {"Network: Remove player", "Only in server scripts", {{"Player", INT}, {"Reason", STRING}}}};
enum { CONNECTED, DISCONNECTED, JOINED, LEFT, MESSAGE, CHANGED, LOADED, TEXT, SCREEN };
struct Event_ { const char *id, *name; std::vector<Param> params; };
static const std::vector<Event_> EVENTS = {
  {"connected", "Connected", {{"My number", INT}, {"Players", INT}, {"Room code", STRING}}}, {"disconnected", "Disconnected", {{"Reason", STRING}}}, {"joined", "Player joined", {{"Player", INT}, {"Name", STRING}}}, {"left", "Player left", {{"Player", INT}, {"Name", STRING}}},
  {"message", "Message received", {{"From", INT}, {"Message", STRING}, {"Number", FLOAT}, {"Text", STRING}, {"Position", VECTOR}}}, {"changed", "Shared variable changed", {{"Variable", STRING}, {"Player", INT}}}, {"loaded", "Variable loaded", {{"Variable", STRING}, {"Found", BOOL}, {"Player", INT}}}, {"text", "Text typed", {{"Player", INT}, {"Name", STRING}, {"Text", STRING}}},
  {"screen", "Screen size", {{"Player", INT}, {"Phone or tablet", BOOL}, {"Width", FLOAT}, {"Height", FLOAT}}}};
static bool ready; static int adding = -1;
struct Values { int b, i, f, s, c, v, l[6]; }; static Values OV, OP;      // where a variable and a parameter keep their value, by type
static struct { int values, pView, screen, level, scripts, variables, sId, sName, sFunc, sParams, pId, pName, pType, pDefault, vType, vString, text, detail, value, action, call, args, rowAction, rowTitle, scriptCtx, ctxGame, ctxScript, ctxParams, instCtx, gLevel, gScripts, gVars, varOf, varName, varType, listScript, listCount, uiScript, uiToggle, uiFolder, uiScreen, dOptions, dList, dText, dValue, wOpen, wMessage, wClosed, wError; } O;
static struct { Il2CppClass *script, *param, *value, *item, *type, *call, *inst, *pinst, *option, *uri, *ws, *dOpen, *dMessage, *dClosed, *dError, *dText, *game; } K;
static struct { MI dictGet, dictSet, listAdd, paramAdd, paramClear, paramRemove, scriptsGet, varsGet, ctxSet, activate, uri, ws, open, send, close, optAdd, optClear, refresh, quiet, input, registerChange, listUi; } M;

static Object* make(Il2CppClass* c) { auto o = il2::newObject(c); il2::invoke(il2::method(c, ".ctor", 0), o, nullptr); return o; }
static void* find(void* dict, MI get, int id) { void* r = nullptr; if (!dict) return r; void* a[] = {&id, &r}; il2::invoke(get, dict, a); return r; }
static int count(void* list) { return list ? at<int>(list, 0x18) : 0; } static void* item(void* list, int i) { return at<void*>(at<void*>(list, 0x10), 0x20 + 8 * i); }
static std::string str(void* o, int off) { return o ? il2::utf8(at<Il2CppString*>(o, off)) : ""; }

// ---- JSON: what the server says
struct Json { char t = 'n'; double n = 0; std::string s; std::vector<Json> a; std::vector<std::string> k;      // n null, b bool, 0 number, " text, [ list, { object
  const Json& operator[](const char* name) const { static const Json none; if (t == '{') for (size_t i = 0; i < k.size(); i++) if (k[i] == name) return a[i]; return none; } int i() const { return n > -2e9 && n < 2e9 ? (int)n : 0; } };
struct Parser { const char *p, *e; int depth = 0; bool bad = false;
  void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
  std::string text() { std::string o; for (p++; p < e && *p != '"'; p++) { if (*p != '\\') { o += *p; continue; } if (++p >= e) break; char c = *p; if (c == 'u' && e - p > 4) { int v = (int)strtol(std::string(p + 1, 4).c_str(), nullptr, 16); p += 4; if (v >= 0xd800 && v < 0xdc00 && e - p > 6 && p[1] == '\\' && p[2] == 'u') { int w = (int)strtol(std::string(p + 3, 4).c_str(), nullptr, 16); v = 0x10000 + ((v - 0xd800) << 10) + (w - 0xdc00); p += 6; }
      if (v < 0x80) o += (char)v; else if (v < 0x800) { o += (char)(0xc0 | v >> 6); o += (char)(0x80 | (v & 63)); } else if (v < 0x10000) { o += (char)(0xe0 | v >> 12); o += (char)(0x80 | (v >> 6 & 63)); o += (char)(0x80 | (v & 63)); } else { o += (char)(0xf0 | v >> 18); o += (char)(0x80 | (v >> 12 & 63)); o += (char)(0x80 | (v >> 6 & 63)); o += (char)(0x80 | (v & 63)); } }
      else o += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' || c == 'f' ? ' ' : c; } if (p < e) p++; else bad = true; return o; }
  Json value() { Json j; ws(); if (p >= e || ++depth > 40) { bad = true; return j; } char c = *p;
    if (c == '"') { j.t = '"'; j.s = text(); } else if (c == '[' || c == '{') { j.t = c; char z = c == '[' ? ']' : '}'; p++; ws(); if (p < e && *p == z) p++; else while (!bad) { if (c == '{') { ws(); if (p >= e || *p != '"') { bad = true; break; } j.k.push_back(text()); ws(); if (p >= e || *p++ != ':') { bad = true; break; } } j.a.push_back(value()); ws(); if (p >= e) { bad = true; break; } char d = *p++; if (d == z) break; if (d != ',') bad = true; } }
    else if (c == 't') { j.t = 'b'; j.n = 1; p += 4; } else if (c == 'f') { j.t = 'b'; p += 5; } else if (c == 'n') p += 4; else { char* q; j.t = '0'; j.n = strtod(std::string(p, std::min<size_t>(e - p, 40)).c_str(), &q); while (p < e && strchr("+-.eE0123456789", *p)) p++; } if (p > e) bad = true; depth--; return j; } };
static Json parse(const std::string& s) { Parser p{s.data(), s.data() + s.size()}; Json j = p.value(); return p.bad ? Json() : j; }

// ---- values of variables and parameters as JSON: ["i",5]. See server/cbf_rooms.py
static std::string number(double v) { char b[40]; snprintf(b, sizeof b, "%.9g", std::isfinite(v) ? v : 0.0); return b; }
static std::string plain(const char* p, int t) { auto f = (const float*)p; switch (t) { case BOOL: return *(const bool*)p ? "true" : "false"; case INT: return std::to_string(*(const int*)p); case FLOAT: return number(*f); case STRING: return jsonStr(il2::utf8(*(Il2CppString* const*)p)); case COLOR: return "[" + number(f[0]) + "," + number(f[1]) + "," + number(f[2]) + "," + number(f[3]) + "]"; default: return "[" + number(f[0]) + "," + number(f[1]) + "]"; } }
static const int SIZE[] = {1, 4, 4, 8, 16, 8}; static const char LETTER[] = "bifscv"; static int place(const Values& o, int t) { return (&o.b)[t]; }
static bool known(int t) { return (t >= 0 && t <= VECTOR) || (t >= LISTS && t <= LISTS + VECTOR); }
static std::string encode(void* x, const Values& o, int t) {
  if (!known(t)) return ""; if (t < LISTS) return std::string("[\"") + LETTER[t] + "\"," + plain((char*)x + place(o, t), t) + "]"; t -= LISTS; void* l = at<void*>(x, o.l[t]); int n = std::min(count(l), 16384);
  std::string r = std::string("[\"") + LETTER[t] + "l\",["; for (int i = 0; i < n; i++) r += (i ? "," : "") + plain((char*)at<void*>(l, 0x10) + 0x20 + (size_t)SIZE[t] * i, t); return r + "]]";
}
struct Any { bool b = false; int i = 0; float f[4] = {}; Il2CppString* s = nullptr; void* ptr(int t) { return t == BOOL ? (void*)&b : t == INT ? (void*)&i : t == STRING ? (void*)s : (void*)f; } };
static Any any(const Json& j, int t) { Any a; if (t == BOOL) a.b = j.n != 0; else if (t == INT) a.i = j.i(); else if (t == FLOAT) a.f[0] = (float)j.n; else if (t == STRING) a.s = il2::str(j.s); else for (size_t i = 0; i < j.a.size() && i < 4; i++) a.f[i] = (float)j.a[i].n; return a; }
static void store(void* x, const Values& o, int t, Any a) { if (t == STRING) il2::setRef(x, o.s, a.s); else memcpy((char*)x + place(o, t), a.ptr(t), SIZE[t]); }
static bool decode(void* x, Il2CppClass* k, const Values& o, int t, const Json& v) {      // false: another type
  if (!known(t) || v.t != '[' || v.a.size() != 2) return false; int e = t >= LISTS ? t - LISTS : t; std::string name = std::string(1, LETTER[e]) + (t >= LISTS ? "l" : ""); if (v.a[0].s != name && !(t == FLOAT && v.a[0].s == "i")) return false;
  if (t < LISTS) { store(x, o, t, any(v.a[1], t)); return true; }
  static const char* FIELD[] = {"boolValues", "intValues", "floatValues", "stringValues", "colorValues", "vectorValues"}; auto lc = il2::fieldClass(k, FIELD[e]); if (!lc) return false; auto l = make(lc); uint32_t keep = il2::pin(l); auto add = il2::method(lc, "Add", 1); for (auto& q : v.a[1].a) { Any a = any(q, e); void* p[] = {a.ptr(e)}; il2::invoke(add, l, p); } il2::setRef(x, o.l[e], l); il2::unpin(keep); return true;
}

// ---- marks: which scripts run on the server and which wait for an event: parameters of one function without contents, id = the script, name = "server", "on:EVENT" or both
struct Mark { bool server = false; int event = -1; };
static void* settings(void* level, bool create) {
  void* all = at<void*>(level, O.scripts); void* s = find(all, M.dictGet, SETTINGS); if (s || !create) return s; s = make(K.script); int id = SETTINGS; at<int>(s, O.sId) = id; il2::setRef(s, O.sName, il2::str("Network: settings")); at<bool>(s, O.sFunc) = true; void* a[] = {&id, s}; il2::invoke(M.dictSet, all, a); return s;
}
static std::map<int, Mark> marks(void* level) {
  std::map<int, Mark> r; void* s = level ? settings(level, false) : nullptr; void* l = s ? at<void*>(s, O.sParams) : nullptr; for (int i = 0; i < count(l); i++) { void* p = item(l, i); std::istringstream w(str(p, O.pName)); Mark m; for (std::string q; w >> q;) { if (q == "server") m.server = true; for (size_t k = 0; k < EVENTS.size(); k++) if (q == std::string("on:") + EVENTS[k].id) m.event = (int)k; } r[at<int>(p, O.pId)] = m; } return r;
}
static Object* parameter(int id, const char* name, int type) { auto p = make(K.param); uint32_t keep = il2::pin(p); at<int>(p, O.pId) = id; il2::setRef(p, O.pName, il2::str(name)); at<int>(p, O.pType) = type; auto v = make(K.value); at<int>(v, O.vType) = CONSTANT[type]; if (type == STRING) il2::setRef(v, O.vString, il2::str("")); il2::setRef(p, O.pDefault, v); il2::unpin(keep); return p; }
static void mark(void* level, int script, Mark m) {
  void* s = settings(level, m.server || m.event >= 0); if (!s) return; void* l = at<void*>(s, O.sParams); for (int i = count(l) - 1; i >= 0; i--) if (at<int>(item(l, i), O.pId) == script) { void* a[] = {&i}; il2::invoke(M.paramRemove, l, a); }
  if (!m.server && m.event < 0) return; std::string n = std::string(m.server ? "server" : "") + (m.event >= 0 ? std::string(m.server ? " on:" : "on:") + EVENTS[m.event].id : ""); void* a[] = {parameter(script, n.c_str(), BOOL)}; il2::invoke(M.paramAdd, l, a);
}
static void fill(void* script, const std::vector<Param>& q) { void* l = at<void*>(script, O.sParams); il2::invoke(M.paramClear, l, nullptr); int n = 0; for (auto& p : q) { void* a[] = {parameter(++n, p.name, p.type)}; il2::invoke(M.paramAdd, l, a); } }
static void function(void* level, int k) { void* all = at<void*>(level, O.scripts); int id = BASE + k; if (find(all, M.dictGet, id)) return; auto s = make(K.script); uint32_t keep = il2::pin(s); at<int>(s, O.sId) = id; il2::setRef(s, O.sName, il2::str(ACTS[k].name)); at<bool>(s, O.sFunc) = true; fill(s, ACTS[k].params); void* a[] = {&id, s}; il2::invoke(M.dictSet, all, a); il2::unpin(keep); }

// ---- the editor: our entries in the list behind "Add action"
static Object* box(int v) { auto o = il2::newObject(K.type); at<int>(o, sizeof(Object)) = v; return o; }
static std::vector<uint32_t> lists; static bool inList = true;
static void offer(void* l) {                               // only while the advanced editor is on
  bool has = false; for (int i = 0; i < count(l); i++) if (void* v = at<void*>(item(l, i), O.value); v && at<int>(v, sizeof(Object)) >= PICK) has = true; if (has == cfg.advanced) return;
  if (has) { auto rm = il2::method((Il2CppClass*)((Object*)l)->klass, "RemoveAt", 1); for (int i = count(l) - 1; i >= 0; i--) if (void* v = at<void*>(item(l, i), O.value); v && at<int>(v, sizeof(Object)) >= PICK) { void* a[] = {&i}; il2::invoke(rm, l, a); } return; }
  for (size_t k = 0; k < ACTS.size(); k++) { auto i = make(K.item); uint32_t keep = il2::pin(i); il2::setRef(i, O.text, il2::str(ACTS[k].name)); il2::setRef(i, O.detail, il2::str(ACTS[k].detail)); il2::setRef(i, O.value, box(PICK + (int)k)); void* a[] = {i}; il2::invoke(M.listAdd, l, a); il2::unpin(keep); }
}
static void (*oAwake)(void*, MI); static void hAwake(void* w, MI m) { oAwake(w, m); if (void* l = at<void*>(w, O.values)) { lists.push_back(il2::pin(l)); offer(l); } }
static void (*oPicked)(void*, Object*, MI); static void hPicked(void* c, Object* v, MI m) {
  int k = v && v->klass == (void*)K.type ? at<int>(v, sizeof(Object)) - PICK : -1; if (k < 0 || k >= (int)ACTS.size()) return oPicked(c, v, m);
  function(at<void*>(at<void*>(at<void*>(c, O.pView), O.screen), O.level), k); adding = k; oPicked(c, box(RUN_FUNCTION), m); adding = -1;
}
static void (*oCtor)(void*, MI); static void hCtor(void* a, MI m) { oCtor(a, m); if (adding >= 0) at<int>(a, O.call) = BASE + adding; }      // before the editor copies it for "Undo"
static int actOf(void* action) { int k = action && ((Object*)action)->klass == (void*)K.call ? at<int>(action, O.call) - BASE : -1; return k < (int)ACTS.size() ? k : -1; }
static void write(void* label, const std::string& s) { void* x[] = {il2::str(s)}; if (label) il2::invoke(ui::setText, label, x); }
static void (*oRow)(void*, void*, MI); static void hRow(void* i, void* d, MI m) { oRow(i, d, m); if (int k = actOf(d ? at<void*>(d, O.rowAction) : nullptr); k >= 0) write(at<void*>(i, O.rowTitle), ACTS[k].name); }      // its own name as the title
// The list of scripts: what is special about one stands in front of the number of its actions
static void (*oScriptRow)(void*, void*, MI); static void hScriptRow(void* i, void* s, MI m) {
  oScriptRow(i, s, m); void* ed = at<void*>(i, O.screen); void* l = ed && s ? at<void*>(ed, O.level) : nullptr; if (!l) return; auto q = marks(l); auto it = q.find(at<int>(s, O.sId)); if (it == q.end()) return;
  void* c = at<void*>(i, O.listCount); std::string t = it->second.server ? "<color=#66ffaa>SERVER</color>\n" : ""; write(c, t + (it->second.event >= 0 ? EVENTS[it->second.event].name : il2::utf8((Il2CppString*)il2::invoke(ui::getText, c, nullptr)).c_str()));
}
// The window for a new or an existing script: a switch "Runs on server" and a list "Starts on", made from the game's "Function" switch and its list of folders
static struct { uint32_t window, server, event; bool shown = false, edit = false; int script = 0; float high = 0; Mark now; } dlg;
static void* rowOf(void* component, Il2CppClass* other) {      // the biggest part of the window that holds only this control. A list has a switch in it, the model of its entries
  void* t = ui::transform(ui::go(component)); bool list = ((Object*)component)->klass == (void*)other; auto one = [&](void* g) { return (list ? 0 : ui::all(g, ui::cToggle).size()) + ui::all(g, other).size() == 1 && ui::all(g, il2::cls("TMPro", "TMP_InputField")).empty(); }; for (void* p; (p = ui::parent(t)) && one(ui::go(p));) t = p; return ui::go(t);
}
static void options(void* d, const std::vector<std::string>& o) { void* l = at<void*>(at<void*>(d, O.dOptions), O.dList); il2::invoke(M.optClear, l, nullptr); for (auto& s : o) { auto q = make(K.option); uint32_t keep = il2::pin(q); il2::setRef(q, O.dText, il2::str(s)); void* a[] = {q}; il2::invoke(M.optAdd, l, a); il2::unpin(keep); } }
static void (*oDialog)(void*, void*, bool, bool, void*, void*, MI); static void hDialog(void* w, void* script, bool edit, bool locked, void* key, void* cb, MI m) {
  oDialog(w, script, edit, locked, key, cb, m); auto cDrop = il2::cls("TMPro", "TMP_Dropdown"); void *t = il2::target(dlg.server), *d = il2::target(dlg.event);
  if (il2::target(dlg.window) != w || !ui::alive(t) || !ui::alive(d)) {
    il2::unpin(dlg.window); il2::unpin(dlg.server); il2::unpin(dlg.event); dlg.window = il2::pin(w); dlg.server = dlg.event = 0; dlg.high = 0; void *ft = at<void*>(w, O.uiToggle), *fd = at<void*>(w, O.uiFolder); void *r1 = rowOf(ft, cDrop), *r2 = rowOf(fd, cDrop);
    void* c2 = ui::copy(r2, "StartsOn"); void* c1 = ui::copy(r1, "RunsOnServer"); if (!c1 || !c2) return; t = ui::counterpart(r1, ft, c1, ui::cToggle); d = ui::counterpart(r2, fd, c2, cDrop); if (!t || !d) { ui::active(c1, false); ui::active(c2, false); return; }
    ui::mute(t); ui::label(c1, "Runs on server"); static int oEv = il2::off(cDrop, "m_OnValueChanged"); auto ev = at<Object*>(d, oEv); auto e = make((Il2CppClass*)ev->klass); il2::setRef(d, oEv, e); std::vector<std::string> n = {"Activation"}; for (auto& x : EVENTS) n.push_back(std::string("Network: ") + x.name); options(d, n); ui::label(c2, "Starts on"); dlg.server = il2::pin(t); dlg.event = il2::pin(d);
  }
  bool on = cfg.advanced && !locked; void* level = at<void*>(at<void*>(w, O.uiScreen), O.level); dlg.script = at<int>(script, O.sId); dlg.edit = edit; dlg.now = Mark(); if (level) { auto q = marks(level); if (auto it = q.find(dlg.script); it != q.end()) dlg.now = it->second; } dlg.shown = on; static auto one = [](void* g, bool o) { ui::active(g, o); };
  one(rowOf(t, cDrop), on); one(rowOf(d, cDrop), on); { static auto rt = il2::cls("UnityEngine", "RectTransform"); static MI get = il2::method(rt, "get_sizeDelta", 0), put_ = il2::method(rt, "set_sizeDelta", 1), high = il2::method(rt, "get_rect", 0); void* p = ui::transform(ui::go(at<void*>(w, O.uiToggle))); for (void* q; (q = ui::parent(p)) && ui::go(q) != ui::go(w);) p = q;      // "Panel", the part right below the window
    void* r = ui::transform(rowOf(t, cDrop)); if (auto o = il2::invoke(get, p, nullptr)) { float v[2] = {((float*)(o + 1))[0], ((float*)(o + 1))[1]}; if (!dlg.high) dlg.high = v[1]; auto h = il2::invoke(high, r, nullptr); float row = h ? ((float*)(h + 1))[3] : 0; if (row < 20 || row > 120) row = 50; v[1] = dlg.high + (on ? 2 * row + 16 : 0); void* a[] = {v}; il2::invoke(put_, p, a); } } ui::quiet(t, dlg.now.server); int v = dlg.now.event + 1; void* a[] = {&v}; il2::invoke(M.quiet, d, a); il2::invoke(M.refresh, d, nullptr);
}
static void apply(void* w) {                               // what is chosen in the window goes into the script and the level
  void* script = at<void*>(w, O.uiScript); void* ed = at<void*>(w, O.uiScreen); void* level = ed ? at<void*>(ed, O.level) : nullptr; if (!script || !level) return; mark(level, at<int>(script, O.sId), dlg.now); if (dlg.now.event < 0) return;
  at<bool>(script, O.sFunc) = true; auto& q = EVENTS[dlg.now.event].params; void* l = at<void*>(script, O.sParams); bool same = count(l) == (int)q.size(); for (int i = 0; same && i < count(l); i++) same = at<int>(item(l, i), O.pType) == q[i].type; if (!same) fill(script, q); ui::quiet(at<void*>(w, O.uiToggle), true);
}
static void (*oCreate)(void*, MI); static void hCreate(void* w, MI m) { if (dlg.shown && il2::target(dlg.window) == w) apply(w); dlg.shown = false; oCreate(w, m); }
static void pollDialog() {
  if (!dlg.shown) return; void *w = il2::target(dlg.window), *t = il2::target(dlg.server), *d = il2::target(dlg.event); if (!ui::alive(w) || !ui::alive(t) || !ui::alive(d)) return; static int oOpen = il2::off(il2::cls("NyanStudio", "BaseUI"), "<IsOpen>k__BackingField"); if (!at<bool>(w, oOpen)) { dlg.shown = false; return; }
  Mark m; m.server = ui::isOn(t); m.event = at<int>(d, O.dValue) - 1; if (m.server == dlg.now.server && m.event == dlg.now.event) return; bool was = dlg.now.event >= 0; dlg.now = m; if (m.event >= 0) ui::quiet(at<void*>(w, O.uiToggle), true); (void)was;
  if (!dlg.edit) return; apply(w); void* ed = at<void*>(w, O.uiScreen); bool save = true; void* a[] = {il2::str("editor_change_edit_script"), &save}; il2::invoke(M.registerChange, ed, a); auto L = il2::cls("NyanStudio", "NovaScriptListView"); void* x = ui::transform(ui::go(w)); for (void* p; (p = ui::parent(x));) x = p; static MI seen = il2::method(il2::cls("UnityEngine", "GameObject"), "get_activeInHierarchy", 0); for (void* v : ui::all(ui::go(x), L)) if (auto o = il2::invoke(seen, ui::go(v), nullptr); o && *(bool*)(o + 1)) il2::invoke(M.listUi, v, nullptr);
}

// ---- a room
struct Arg { double n = 0; float x = 0, y = 0; std::string s; }; struct Happened { int event; std::vector<Arg> args; bool server; };
struct Other { std::string name, looks; float x = 0, y = 0, r = 0; std::vector<float> d; uint64_t at = 0; void* view = nullptr; };
enum State { NONE, TICKET, CONNECTING, OPEN, ROOM };
static struct Session { uint32_t game = 0; bool on = false, local = false, show = false, fresh = false; State state = NONE; std::string level; int version = 0, me = 0, most = 1; std::string code, join; std::map<int, Other> others; std::map<std::string, std::string> shared, saved; std::deque<Happened> events; std::deque<std::string> out; std::map<int, Mark> mark; uint64_t since = 0, next = 0, vars = 0, seen = 0; double tokens = 20; int tries = 0; float w = 0, h = 0; bool pointer = false; } S;
static void* idle;                                         // a game whose level has nothing for the network, so it is not looked at again
static void* screen() { static int o = il2::off(il2::cls("NyanStudio", "Screens"), "gameScreen"); auto s = il2::invoke(C.screensGet, nullptr, nullptr); return s ? at<void*>(s, o) : nullptr; }      // where levels are played. gs is not enough: the scripts at the start of a level run before the mod hears of the first attempt
static uint32_t sock; static int side = 1; static int serial;      // side: who calls a plain function, 1 a script of the player, -1 one of the server (only in the editor)
static bool advanced(const std::string& level) { return level.compare(0, 9, "cbfad000-") == 0; }
static void happen(int e, std::vector<Arg> a, bool server = false) { if (S.events.size() < 2000) S.events.push_back({e, std::move(a), server}); }
static Arg N(double n) { Arg a; a.n = n; return a; } static Arg T(const std::string& s) { Arg a; a.s = s; return a; }
static void put(const std::string& json) { if (S.out.size() < 400) S.out.push_back(json); }
static void hangUp() { void* w = il2::target(sock); il2::unpin(sock); sock = 0; if (w) { bool t; il2::invoke(M.close, w, nullptr, &t); } }
static void showOthers(bool on); static void moveOther(Other& o, const Json& d); static void forgetOther(Other& o);
static void stop(const std::string& why, bool tell) {
  if (!tell) idle = nullptr;
  if (!S.on) return; serial++; hangUp(); for (auto& [n, o] : S.others) forgetOther(o); S.others.clear(); bool was = S.state != NONE; S.state = NONE; S.me = 0; S.out.clear(); S.join.clear(); if (tell && was) { happen(DISCONNECTED, {T(why)}); if (!why.empty()) toast(why); } if (!tell) { il2::unpin(S.game); S = Session(); }
}
static std::string base() { static const std::string test = plat::env("EXO_CBF_ROOMS"); return test.empty() ? cfg.server : test; }

#ifdef __ANDROID__
static constexpr bool PHONE = true;
#else
static constexpr bool PHONE = false;
#endif
static void tellScreen() { if (S.w > 0) put("{\"t\":\"screen\",\"w\":" + number(S.w) + ",\"h\":" + number(S.h) + ",\"phone\":" + (PHONE ? "true" : "false") + "}"); }
static void lookAtScreen() {                               // tells the level at its start, and again when a window gets another size or a phone is turned
  static MI w = il2::method(il2::cls("UnityEngine", "Screen"), "get_width", 0), h = il2::method(il2::cls("UnityEngine", "Screen"), "get_height", 0); auto a = il2::invoke(w, nullptr, nullptr), b = il2::invoke(h, nullptr, nullptr); if (!a || !b) return; float x = (float)*(int*)(a + 1), y = (float)*(int*)(b + 1); if (x < 1 || y < 1 || (x == S.w && y == S.h)) return;
  S.w = x; S.h = y; for (bool server : {false, true}) if (!server || S.local) happen(SCREEN, {N(server ? 1 : S.me), N(PHONE), N(x), N(y)}, server); if (S.state == ROOM && !S.local) tellScreen();
}

// the connection. These are called by the game's WebSocket class, on the main thread
static bool mine(void* ws) { return ws && ws == il2::target(sock); }
static void onOpen(void*, void* ws, MI) { if (!mine(ws)) return; S.state = OPEN; if (!S.join.empty()) { void* a[] = {il2::str(S.join)}; il2::invoke(M.send, ws, a); } }
static void* variable(const std::string& name) {
  void* g = il2::target(S.game); void* d = g ? at<void*>(g, O.gVars) : nullptr; if (!d) return nullptr; auto k = (Il2CppClass*)((Object*)d)->klass; static int oE = il2::off(k, "_entries"), oC = il2::off(k, "_count"); void* e = at<void*>(d, oE); int n = at<int>(d, oC);      // entry: hash, next, key, value
  for (int i = 0; e && i < n; i++) { char* q = (char*)e + 0x20 + 24 * (size_t)i; if (*(int*)(q + 4) < -1) continue; void* v = *(void**)(q + 16); void* of = v ? at<void*>(v, O.varOf) : nullptr; if (of && str(of, O.varName) == name) return v; } return nullptr;
}
static std::string read(const std::string& name) { void* v = variable(name); return v ? encode(v, OV, at<int>(at<void*>(v, O.varOf), O.varType)) : ""; }
static bool set(const std::string& name, const Json& v) { void* x = variable(name); return x && decode(x, (Il2CppClass*)((Object*)x)->klass, OV, at<int>(at<void*>(x, O.varOf), O.varType), v); }
static void openInput(const std::string& question, int longest);
static void onMessage(void*, void* ws, Il2CppString* text, MI) {
  if (!mine(ws) || !S.on) return; Json j = parse(il2::utf8(text)); const std::string& t = j["t"].s;
  if (t == "pos") { for (auto& d : j["d"].a) if (d.a.size() >= 3) if (auto it = S.others.find(d.a[0].i()); it != S.others.end()) moveOther(it->second, d); }
  else if (t == "in") { S.state = ROOM; S.me = j["me"].i(); S.code = j["code"].s; S.tries = 0; auto see = [](int n, const Json& name, const Json& looks) { Other o; o.name = name.s; for (auto k : {"skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail", "playerIcon"}) o.looks += std::string(o.looks.empty() ? "" : ",") + k + "=" + looks[k].s; S.others[n] = o; }; for (auto& p : j["players"].a) if (p.a.size() == 3) see(p.a[0].i(), p.a[1], p.a[2]);
    logf("network: in room %s as player %d, %zu others, server scripts %d", S.code.c_str(), S.me, S.others.size(), (int)(j["server"].n != 0)); const Json& v = j["vars"]; for (size_t i = 0; i < v.k.size(); i++) if (set(v.k[i], v.a[i])) S.shared[v.k[i]] = read(v.k[i]);
    for (auto& [k, last] : S.shared) { S.out.push_front("{\"t\":\"share\",\"k\":" + jsonStr(k) + "}"); if (v[k.c_str()].t == 'n') last.clear(); } tellScreen(); happen(CONNECTED, {N(S.me), N((double)S.others.size() + 1), T(S.code)}); }
  else if (t == "joined") { int n = j["p"].i(); Other o; o.name = j["name"].s; const Json& l = j["looks"]; for (auto k : {"skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail", "playerIcon"}) o.looks += std::string(o.looks.empty() ? "" : ",") + k + "=" + l[k].s; S.others[n] = o; happen(JOINED, {N(n), T(o.name)}); }
  else if (t == "left") { int n = j["p"].i(); if (auto it = S.others.find(n); it != S.others.end()) { forgetOther(it->second); S.others.erase(it); } happen(LEFT, {N(n), T(j["name"].s)}); }
  else if (t == "msg") { Arg p; if (j["p"].a.size() == 2) { p.x = (float)j["p"].a[0].n; p.y = (float)j["p"].a[1].n; } happen(MESSAGE, {N(j["from"].i()), T(j["m"].s), N(j["n"].n), T(j["x"].s), p}); }
  else if (t == "var") { const std::string& k = j["k"].s; if (!S.shared.count(k)) return; if (set(k, j["v"])) { S.shared[k] = read(k); happen(CHANGED, {T(k), N(j["by"].i())}); } }
  else if (t == "loaded") { const std::string& k = j["k"].s; bool f = j["found"].n != 0 && set(k, j["v"]); happen(LOADED, {T(k), N(f), N(S.me)}); }
  else if (t == "text") happen(TEXT, {N(j["p"].i()), T(j["name"].s), T(j["x"].s)}); else if (t == "ask") openInput(j["q"].s, j["n"].i()); else if (t == "no" || t == "problem") toast(j["why"].s); else if (t == "out") stop(j["why"].s, true);
}
static void onClosed(void*, void* ws, uint16_t, Il2CppString*, MI) { if (mine(ws)) stop(S.state == ROOM ? "The connection to the room has ended." : "The room could not be reached.", true); }
static void onError(void*, void* ws, Il2CppString* why, MI) { if (!mine(ws)) return; logf("network: %s", il2::utf8(why).c_str()); stop(S.state == ROOM ? "The connection to the room has ended." : "The room could not be reached.", true); }
static Object* delegate(Il2CppClass* c, void* f) { auto a = il2::newObject(c); at<void*>(a, il2::off(c, "method_ptr")) = at<void*>(a, il2::off(c, "invoke_impl")) = f; at<void*>(a, il2::off(c, "method_code")) = a; at<const void*>(a, il2::off(c, "method")) = M.close; return a; }
static void connect(const std::string& ticket) {
  std::string u = base(); u = (u.compare(0, 5, "https") ? "ws" + u.substr(4) : "wss" + u.substr(5)) + "/v1/rooms/live?ticket=" + ticket; auto uri = il2::newObject(K.uri); uint32_t k = il2::pin(uri); void* a[] = {il2::str(u)}; bool t; il2::invoke(M.uri, uri, a, &t); auto w = il2::newObject(K.ws); hangUp(); sock = il2::pin(w); void* b[] = {uri}; il2::invoke(M.ws, w, b, &t); il2::unpin(k); if (t) return stop("The room could not be reached.", true);
  il2::setRef(w, O.wOpen, delegate(K.dOpen, (void*)onOpen)); il2::setRef(w, O.wMessage, delegate(K.dMessage, (void*)onMessage)); il2::setRef(w, O.wClosed, delegate(K.dClosed, (void*)onClosed)); il2::setRef(w, O.wError, delegate(K.dError, (void*)onError)); S.state = CONNECTING; il2::invoke(M.open, w, nullptr, &t); if (t) stop("The room could not be reached.", true);
}
static bool account() {                                    // a token for the user who plays. Asks for one if there is none yet
  if (nowUser.empty() || !net::configured()) return false; auto it = cfg.users.find(nowUser); if (it != cfg.users.end() && !it->second.token.empty()) return true; if (!sending && (it == cfg.users.end() || plat::ms() >= it->second.at)) ::join(nowUser, userJson()); return false;
}
static void enter(const std::string& join) {               // gets a ticket, connects and goes into a room
  S.join = join; S.since = plat::ms(); S.state = TICKET; int n = ++serial; if (!account()) { S.next = plat::ms() + 500; return; } S.next = 0;
  net::requestAs(cfg.users[nowUser].token, "POST", "/v1/rooms/ticket", "{\"level\":" + jsonStr(S.level) + ",\"version\":" + std::to_string(S.version) + "}", [n](net::Reply r) { if (n != serial || !S.on) return; if (r.status != 200) return stop("No room: " + errorOf(r), true); connect(jsonGet(r.body, "ticket")); });
}

// ---- the level's scripts call an action
static bool usesPointer(void* level) {                     // does a script wait for clicks or touches?
  static int oA = il2::off(K.script, "activations"); void* d = at<void*>(level, O.scripts); auto k = d ? (Il2CppClass*)((Object*)d)->klass : nullptr; if (!k) return false; void* e = at<void*>(d, il2::off(k, "_entries")); int n = at<int>(d, il2::off(k, "_count"));
  for (int i = 0; e && i < n; i++) { char* q = (char*)e + 0x20 + 24 * (size_t)i; void* s = *(int*)(q + 4) < -1 ? nullptr : *(void**)(q + 16); void* l = s ? at<void*>(s, oA) : nullptr; for (int j = 0; l && j < count(l); j++) if (int t = at<int>(item(l, j), 0x10); t >= 39 && t <= 41) return true; } return false;
}
static void start(void* game) {
  void* l = at<void*>(game, O.gLevel); S = Session(); S.on = true; S.game = il2::pin(game); S.level = str(l, F.lvId); S.version = at<int>(l, F.lvVer); S.local = !advanced(S.level); S.mark = marks(l); S.since = S.seen = plat::ms(); S.fresh = true; side = 1; S.pointer = usesPointer(l); lookAtScreen(); logf("network: level %s-%d %s", S.level.c_str(), S.version, S.local ? "(tried out here)" : "");
}
static bool flag(const std::vector<Arg>& a, size_t i) { return i < a.size() && a[i].n != 0; }
static void run(int k, const std::vector<Arg>& a, bool server) {      // server: only in the editor, where the scripts for the server run here
  std::string name = a.size() ? a[0].s : ""; if (k == KICK) return S.local && server ? stop(a[1].s, true) : void();
  if (k == SHARE) { if (S.shared.size() < 64 && !S.shared.count(name)) { S.shared[name] = S.local ? read(name) : ""; if (!variable(name)) toast("Network: there is no variable \"" + name + "\" in this level"); if (S.state == ROOM) put("{\"t\":\"share\",\"k\":" + jsonStr(name) + "}"); } return; }
  if (k == SHOW) { S.show = flag(a, 0); return showOthers(S.show); } if (k == ASK) return openInput(name, (int)a[1].n); if (k == LEAVE) { if (S.state == ROOM && S.local == false) put("{\"t\":\"leave\"}"); S.fresh = false; return stop(name, true); }
  if (S.local) {
    if (k == JOIN) { if (S.state == ROOM) return; S.state = ROOM; S.me = 1; S.code = "TEST"; S.fresh = false; happen(CONNECTED, {N(1), N(1), T(S.code)}); auto u = user(); happen(JOINED, {N(1), T(u ? str(u, F.uName) : "Player")}, true); return; }
    int to = (int)a[0].n; Arg p = a.size() > 4 ? a[4] : Arg(); if (k == SEND && server && (to == 0 || to == 1)) happen(MESSAGE, {N(-1), a[1], a[2], a[3], p}); if (k == SEND && !server && to <= 0) happen(MESSAGE, {N(1), a[1], a[2], a[3], p}, true);
    std::string key = (flag(a, 1) ? "*" : "") + name; if (k == SAVE) S.saved[key] = read(name); if (k == LOAD) { auto it = S.saved.find(key); bool f = it != S.saved.end() && set(name, parse(it->second)); happen(LOADED, {T(name), N(f), N(server ? a[2].n : 1)}, server); } return; }
  if (server) return;
  if (k == JOIN) { S.fresh = false; std::string j = "{\"t\":\"join\",\"n\":" + std::to_string(std::max(1, std::min(16, (int)a[0].n))) + ",\"group\":" + jsonStr(a[1].s) + ",\"code\":" + jsonStr(a[2].s) + ",\"private\":" + (flag(a, 3) ? "true" : "false") + "}"; if (S.state != NONE) { auto keep = S.shared; stop("", true); S.shared = keep; } return enter(j); }
  if (k == SEND) put("{\"t\":\"msg\",\"to\":" + std::to_string((int)a[0].n) + ",\"m\":" + jsonStr(a[1].s) + ",\"n\":" + number(a[2].n) + ",\"x\":" + jsonStr(a[3].s) + ",\"p\":[" + number(a[4].x) + "," + number(a[4].y) + "]}");
  else if (k == SAVE) { std::string v = read(name); if (v.empty()) toast("Network: there is no variable \"" + name + "\" in this level"); else put("{\"t\":\"save\",\"k\":" + jsonStr(name) + ",\"v\":" + v + ",\"all\":" + (flag(a, 1) ? "true" : "false") + "}"); } else if (k == LOAD) put("{\"t\":\"load\",\"k\":" + jsonStr(name) + ",\"all\":" + (flag(a, 1) ? "true" : "false") + "}");
}
// Where a call arrives: the start of a function call can not be hooked, because on Linux it is built into its callers. But for every parameter of the function the game calls
// NovaScriptParameterInstance.Set, which is far too big for that, with the calling action in its context. After the last parameter the call is complete. So every action needs at least one.
static void (*oSet)(void*, void*, int, void*, MI); static void hSet(void* p, void* c, int type, void* value, MI m) {
  oSet(p, c, type, value, m); int k = c ? actOf(at<void*>(c, O.action)) : -1; if (k < 0) return; static std::vector<Arg> v; static void* from; if (from != c) v.clear(); from = c; auto& q = ACTS[k].params[v.size()]; Arg r;
  if (q.type == INT) r.n = at<int>(p, OP.i); else if (q.type == FLOAT) r.n = at<float>(p, OP.f); else if (q.type == BOOL) r.n = at<bool>(p, OP.b); else if (q.type == STRING) r.s = str(p, OP.s); else { r.x = at<float>(p, OP.v); r.y = at<float>(p, OP.v + 4); }
  v.push_back(r); if (v.size() < ACTS[k].params.size()) return; auto done = std::move(v); v.clear(); from = nullptr;
  void* sc = at<void*>(c, O.scriptCtx); void* g = sc ? at<void*>(sc, O.ctxGame) : nullptr; void* p_ = g ? screen() : nullptr; if (!p_ || g != at<void*>(p_, F.gsGame)) return;      // the editor's own picture of the level, a replay, a preview
  if (!S.on || il2::target(S.game) != g) { stop("", false); start(g); } void* s = at<void*>(sc, O.ctxScript); int from_ = side; if (s) { auto it = S.mark.find(at<int>(s, O.sId)); if (it != S.mark.end()) from_ = it->second.server ? -1 : 1; else if (!at<bool>(s, O.sFunc)) from_ = 1; } SELFTEST(netAction(k, done.size())); run(k, done, from_ < 0);
}
// Calls the functions of the level that wait for this
static void deliver(void* g, const Happened& h) {
  void* scripts = at<void*>(g, O.gScripts); for (auto& [id, m] : S.mark) { if (m.event != h.event || (S.local ? m.server != h.server : m.server)) continue; void* ref = find(scripts, M.scriptsGet, id); if (!ref) continue; static int oRef = il2::off(il2::cls("NyanStudio", "NovaScriptRef"), "script"); void* s = at<void*>(ref, oRef); auto i = make(K.inst); uint32_t keep = il2::pin(i); void* d = at<void*>(at<void*>(i, O.instCtx), O.ctxParams); void* l = at<void*>(s, O.sParams);
    for (int n = 0; n < count(l) && n < (int)h.args.size(); n++) { void* q = item(l, n); auto x = make(K.pinst); const Arg& a = h.args[n]; int t = at<int>(q, O.pType); uint32_t kx = il2::pin(x); if (t == INT) at<int>(x, OP.i) = (int)a.n; else if (t == FLOAT) at<float>(x, OP.f) = (float)a.n; else if (t == BOOL) at<bool>(x, OP.b) = a.n != 0; else if (t == STRING) il2::setRef(x, OP.s, il2::str(a.s)); else if (t == VECTOR) { at<float>(x, OP.v) = a.x; at<float>(x, OP.v + 4) = a.y; } void* p[] = {&at<int>(q, O.pId), x}; il2::invoke(M.ctxSet, d, p); il2::unpin(kx); }
    side = h.server ? -1 : 1; void* p[] = {ref, i}; bool t; il2::invoke(M.activate, g, p, &t); side = 1; il2::unpin(keep); }
}
static void tick(void* g) {                                // before the game runs the scripts of a tick
  if (!S.on && ready && g && g != idle) { void* p = screen(); if (p && g == at<void*>(p, F.gsGame)) { void* l = at<void*>(g, O.gLevel); if (l && !marks(l).empty()) start(g); else idle = g; } }
  if (!S.on || il2::target(S.game) != g) return; for (size_t n = S.events.size(); n > 0 && !S.events.empty() && S.on; n--) { Happened h = std::move(S.events.front()); S.events.pop_front(); deliver(g, h); }
  if (!S.on) return; if (S.local) { for (auto& [k, last] : S.shared) { std::string v = read(k); if (v != last) { last = v; happen(CHANGED, {T(k), N(1)}, true); happen(CHANGED, {T(k), N(-1)}); } } return; }
  if (S.state == ROOM && plat::ms() >= S.vars) { S.vars = plat::ms() + 50; for (auto& [k, last] : S.shared) { std::string v = read(k); if (v.empty() || v == last || S.out.size() > 100) continue; last = v; put("{\"t\":\"var\",\"k\":" + jsonStr(k) + ",\"v\":" + v + "}"); } }
}
static void sendPlace();
static void frame() {                                      // once per picture
  if (!ready) return; pollDialog(); if (inList != cfg.advanced) { inList = cfg.advanced; std::erase_if(lists, [](uint32_t p) { void* l = il2::target(p); if (!l) { il2::unpin(p); return true; } offer(l); return false; }); } if (!S.on) return;
  auto sc = il2::invoke(C.screensGet, nullptr, nullptr); void* now = sc ? il2::invoke(C.screenNow, sc, nullptr) : nullptr; uint64_t t = plat::ms(); void* p = screen(); if (p && now == p && at<void*>(p, F.gsGame) == il2::target(S.game)) S.seen = t; else if (t - S.seen > 1500) return stop("", false);
  if (S.state == TICKET && S.next && t >= S.next) { if (t - S.since > 15000) return stop(nowUser.empty() ? "Log in to the game to play with others." : "No room: this device has no account on the server yet.", true); uint64_t s = S.since; enter(S.join); S.since = s; }
  if ((S.state == CONNECTING || S.state == OPEN) && t - S.since > 20000) return stop("The room could not be reached.", true);
  if (S.state == NONE && S.fresh && !S.local && !S.out.empty() && t - S.since > 1000) { S.fresh = false; auto q = S.out; enter("{\"t\":\"join\",\"n\":1,\"group\":\"\",\"code\":\"\",\"private\":true}"); S.out = q; }      // a level that only saves something
  static uint64_t look; if (t >= look) { look = t + 250; lookAtScreen(); }
  if (S.pointer && !PHONE && now == p) { static auto cu = il2::cls("UnityEngine", "Cursor"); static MI get = il2::method(cu, "get_lockState", 0), put_ = il2::method(cu, "set_lockState", 1);      // the setting "lock cursor" would keep the pointer in the middle
    if (auto o = il2::invoke(get, nullptr, nullptr); o && *(int*)(o + 1)) { int free_ = 0; void* a[] = {&free_}; il2::invoke(put_, nullptr, a); } }
  static uint64_t alive; if (S.state == ROOM && t >= alive) { alive = t + 20000; put("{\"t\":\"ping\",\"at\":0}"); }      // the server ends a connection that says nothing for 90 seconds, for example while one waits for another player
  static uint64_t last; S.tokens = std::min(40.0, S.tokens + (double)(t - std::min(last, t)) * 0.04); last = t; if (S.state == ROOM) { sendPlace(); void* w = il2::target(sock); while (w && S.tokens >= 1 && !S.out.empty() && S.state == ROOM) { S.tokens--; std::string m = std::move(S.out.front()); S.out.pop_front(); void* a[] = {il2::str(m)}; bool x; il2::invoke(M.send, w, a, &x); } }
}
#include "players.inc"
static bool setup() {
  using il2::off; auto N_ = "NyanStudio"; auto Q = [&](const char* n) { return il2::cls(N_, n); }; auto vw = Q("NovaScriptView"), cb = Q("NovaScriptView/<>c__DisplayClass56_0"), es = Q("NovaEditorScreen"), ld = Q("LevelData"), cx = Q("NovaScriptActionContext"), sx = Q("NovaScriptContext"), va = Q("NovaVariableInstance"), nv = Q("NovaVariable"), si = Q("NovaScriptItem"), su = Q("NovaScriptUI"), lv = Q("NovaScriptListView"), dd = il2::cls("TMPro", "TMP_Dropdown"), ol = il2::cls("TMPro", "TMP_Dropdown/OptionDataList"), iu = Q("GenericInputFieldUI");
  K = {Q("NovaScript"), Q("NovaScriptParameter"), Q("NovaValue"), Q("GenericItemData"), Q("NovaScriptActionType"), Q("RunFunctionNovaScriptAction"), Q("NovaScriptInstance"), Q("NovaScriptParameterInstance"), il2::cls("TMPro", "TMP_Dropdown/OptionData"), il2::cls("System", "Uri"), il2::cls("BestHTTP.WebSocket", "WebSocket"), il2::cls("BestHTTP.WebSocket", "OnWebSocketOpenDelegate"), il2::cls("BestHTTP.WebSocket", "OnWebSocketMessageDelegate"), il2::cls("BestHTTP.WebSocket", "OnWebSocketClosedDelegate"), il2::cls("BestHTTP.WebSocket", "OnWebSocketErrorDelegate"), nullptr, Q("Game")}; if (!il2::missing.empty()) return false;
  O.values = off(vw, "actionValues"); O.screen = off(vw, "editorScreen"); O.pView = off(cb, "<>4__this"); O.level = off(es, "<LevelData>k__BackingField"); O.scripts = off(ld, "novaScripts"); O.variables = off(ld, "variables"); O.sId = off(K.script, "id"); O.sName = off(K.script, "name"); O.sFunc = off(K.script, "function"); O.sParams = off(K.script, "parameters"); O.pId = off(K.param, "id"); O.pName = off(K.param, "name"); O.pType = off(K.param, "type"); O.pDefault = off(K.param, "defaultValue");
  O.vType = off(K.value, "type"); O.vString = off(K.value, "stringValue"); O.text = off(K.item, "text"); O.detail = off(K.item, "detail"); O.value = off(K.item, "value"); O.action = off(cx, "action"); O.scriptCtx = off(cx, "scriptContext"); O.call = off(K.call, "scriptId"); O.args = off(K.call, "parameterValues"); O.rowAction = off(Q("NovaScriptActionItemData"), "action"); O.rowTitle = off(Q("NovaScriptActionItem"), "typeLabel"); O.ctxGame = off(sx, "game"); O.ctxScript = off(sx, "script"); O.ctxParams = off(sx, "parameterInstances"); O.instCtx = off(K.inst, "context");
  O.gLevel = off(K.game, "levelData"); O.gScripts = off(K.game, "scripts"); O.gVars = off(K.game, "variables"); O.varOf = off(va, "variable"); O.varName = off(nv, "name"); O.varType = off(nv, "type"); O.listCount = off(si, "actionCountLabel"); O.uiScript = off(su, "script"); O.uiToggle = off(su, "functionToggle"); O.uiFolder = off(su, "folderDropdown"); O.uiScreen = off(su, "editorScreen"); O.dOptions = off(dd, "m_Options"); O.dList = off(ol, "m_Options"); O.dText = off(K.option, "m_Text"); O.dValue = off(dd, "m_Value"); if (off(si, "editorScreen") != O.screen) return false;
  O.wOpen = off(K.ws, "OnOpen"); O.wMessage = off(K.ws, "OnMessage"); O.wClosed = off(K.ws, "OnClosed"); O.wError = off(K.ws, "OnError"); for (auto [o, k] : {std::pair{&OV, va}, std::pair{&OP, K.pinst}}) *o = {off(k, "boolValue"), off(k, "intValue"), off(k, "floatValue"), off(k, "stringValue"), off(k, "colorValue"), off(k, "vectorValue"), {off(k, "boolValues"), off(k, "intValues"), off(k, "floatValues"), off(k, "stringValues"), off(k, "colorValues"), off(k, "vectorValues")}};
  auto mm = [](Il2CppClass* c, const char* n, int a) { return il2::method(c, n, a); }; auto D = il2::fieldClass(ld, "novaScripts"), L = il2::fieldClass(vw, "actionValues"), P = il2::fieldClass(K.script, "parameters"), GS = il2::fieldClass(K.game, "scripts"), CP = il2::fieldClass(sx, "parameterInstances"), OL = il2::fieldClass(ol, "m_Options"); if (!D || !L || !P || !GS || !CP || !OL) return false; K.dText = il2::fieldClass(iu, "callback");
  M.dictGet = mm(D, "TryGetValue", 2); M.dictSet = mm(D, "set_Item", 2); M.listAdd = mm(L, "Add", 1); M.paramAdd = mm(P, "Add", 1); M.paramClear = mm(P, "Clear", 0); M.paramRemove = mm(P, "RemoveAt", 1); M.scriptsGet = mm(GS, "TryGetValue", 2); M.ctxSet = mm(CP, "set_Item", 2); M.activate = il2::methodSig(K.game, "ActivateScript", {"NyanStudio.NovaScriptRef", "NyanStudio.NovaScriptInstance"}); M.uri = il2::method(K.uri, ".ctor", 1, "String"); M.ws = mm(K.ws, ".ctor", 1); M.open = mm(K.ws, "Open", 0); M.send = il2::method(K.ws, "Send", 1, "String"); M.close = mm(K.ws, "Close", 0);
  M.optAdd = mm(OL, "Add", 1); M.optClear = mm(OL, "Clear", 0); M.refresh = mm(dd, "RefreshShownValue", 0); M.quiet = mm(dd, "SetValueWithoutNotify", 1); M.input = mm(iu, "Open", 3); M.registerChange = mm(es, "RegisterChange", 2); M.listUi = mm(lv, "UpdateUI", 0); if (!il2::missing.empty()) return false;
  return hook(mm(Q("NovaScriptActionItem"), "Initialize", 1), (void*)hRow, (void**)&oRow, "NovaScriptActionItem.Initialize") && hook(mm(si, "Initialize", 1), (void*)hScriptRow, (void**)&oScriptRow, "NovaScriptItem.Initialize") && hook(mm(su, "Open", 5), (void*)hDialog, (void**)&oDialog, "NovaScriptUI.Open") && hook(mm(su, "OnClickCreate", 0), (void*)hCreate, (void**)&oCreate, "NovaScriptUI.OnClickCreate") && hook(mm(vw, "Awake", 0), (void*)hAwake, (void**)&oAwake, "NovaScriptView.Awake") &&
    hook(mm(cb, "<AddAction>b__0", 1), (void*)hPicked, (void**)&oPicked, "action picked") && hook(mm(K.call, ".ctor", 0), (void*)hCtor, (void**)&oCtor, "RunFunction action") && hook(mm(K.pinst, "Set", 3), (void*)hSet, (void**)&oSet, "NovaScriptParameterInstance.Set") && setupPlayers();
}
}
