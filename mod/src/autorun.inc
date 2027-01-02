// ---- the game's autorun editor with exact times -------------------------------------------------------------------
// An autorun is a list of steps: so many frames with the jump held or not. While CBF is on, a step can end at any of the 8 moments of a frame. "frames" keeps its meaning
// for the game (whole frames between the starts of two steps, rounded down), and the eighths of a step's end are kept in a field that the game copies and saves with the
// step but does not use: the id of a second finger that does not touch. So undo, copy, share and files work, and without the mod the autorun still plays, at 60 per second.
namespace autorun {
constexpr int MARK = 0x43424600, PART = MAX_EVENTS_PER_TICK;
static struct { int steps, frames, state, jump, dir, touch, touchId, index, frame, uiAutorun, uiScreen, uiHistory, uiPos, itemData, itemUi, itemScreen, itemText, itemPlace, dIndex, dAutorun, dStep, items, size, limit, runId, all, id; } O;
static struct { Il2CppClass *step; MI ctor, lists, save, change, update, next, quiet, getType, setType; } M;
struct Step { void* o; int frames, end; bool jump; int dir; };      // end: in eighths of a frame since the start of the autorun
static std::vector<void*> items(void* list) { std::vector<void*> r; if (list) for (int i = 0, n = at<int>(list, O.size); i < n; i++) r.push_back(at<void*>(at<void*>(list, O.items), 0x20 + 8 * i)); return r; }
static int& part(void* step) { return at<int>(at<void*>(at<void*>(step, O.state), O.touch), O.touchId); }
static std::vector<Step> read(void* a) {
  std::vector<Step> r; int sum = 0, last = 0;
  for (void* s : items(at<void*>(a, O.steps))) { void* in = at<void*>(s, O.state); int f = at<int>(s, O.frames), p = part(s); sum += f; last = std::max(last, sum * PART + ((p & ~7) == MARK ? p & 7 : 0)); r.push_back({s, f, last, at<bool>(in, O.jump), at<int>(in, O.dir)}); }
  return r;
}
static int start(const std::vector<Step>& s, size_t i) { return i ? s[i - 1].end : 0; }
static void setPart(void* step, int end) { int &p = part(step), e = end % PART; if (e || (p & ~7) == MARK) p = e ? MARK | e : 0; }
static void setLength(std::vector<Step>& s, size_t i, int length) {  // the later steps keep their lengths
  int by = length - (s[i].end - start(s, i)); for (size_t k = i; k < s.size(); k++) { s[k].end += by; at<int>(s[k].o, O.frames) = s[k].frames = s[k].end / PART - start(s, k) / PART; setPart(s[k].o, s[k].end); }
}
static bool exact(const std::vector<Step>& s) { return std::any_of(s.begin(), s.end(), [](const Step& x) { return x.end % PART; }); }
static std::string text(int n) { char b[32]; snprintf(b, sizeof b, "%d.%03d", n / PART, n % PART * 1000 / PART); std::string s = b; while (s.back() == '0') s.pop_back(); if (s.back() == '.') s.pop_back(); return s; }

// -- the exact inputs of finished CBF runs, because replays only have the jump button at 60 per second
static std::string file() { return plat::gameDir() + "cbf_inputs.bin"; }
static void keep(const Run& r) {
  if (r.id.empty() || r.id.size() > 255) return; EventHeader h = {{'C','B','F','E'}, EVENT_VERSION, r.ticks, (uint32_t)r.ev.size()};
  plat::write(file(), std::string(1, (char)r.id.size()) + r.id + std::string((char*)&h, sizeof h) + std::string((char*)r.ev.data(), r.ev.size() * sizeof(Event)), true);
}
template <class F> static void each(const std::string& d, F f) {     // f(id, header, where the events are, where the record starts)
  for (size_t p = 0; p < d.size(); ) { size_t from = p, n = (uint8_t)d[p++]; EventHeader h; if (p + n + sizeof h > d.size()) return; std::string id = d.substr(p, n); memcpy(&h, &d[p += n], sizeof h); p += sizeof h;
    if (memcmp(h.magic, "CBFE", 4) || h.count > (d.size() - p) / sizeof(Event)) return; f(id, h, p, from); p += h.count * sizeof(Event); }
}
static bool inputs(const std::string& id, std::vector<Event>& ev) {
  std::string d = plat::read(file()); bool found = false; each(d, [&](const std::string& i, const EventHeader& h, size_t p, size_t) { if (i == id) { found = true; ev.resize(h.count); if (h.count) memcpy(ev.data(), &d[p], h.count * sizeof(Event)); } }); return found;
}
static void trim() {                                       // over 4 MB (more than 10000 runs): the newer half stays
  std::string d = plat::read(file()); if (d.size() < 4u << 20) return; size_t cut = d.size(); each(d, [&](const std::string&, const EventHeader&, size_t, size_t from) { if (from >= d.size() / 2) cut = std::min(cut, from); }); plat::write(file(), d.substr(cut));
}

static void saveList(void* g) {
  auto ld = il2::staticRef(C.localData, "<Instance>k__BackingField"); void* lv = at<void*>(g, F.gsLevel); if (!ld || !lv) return;
  void* a[] = {at<void*>(lv, F.lvId)}; if (auto l = il2::invoke(M.lists, ld, a)) il2::invoke(M.save, l, nullptr);
}
// -- playing
static void (*oProcess)(void*, MI);
static void hProcess(void* g, MI m) {
  plan.clear(); playing = false; void* a = run.cbf && inGsStep ? at<void*>(g, F.gsAutorun) : nullptr; if (!a) return oProcess(g, m);
  run.upload = false; run.why = "autorun"; auto s = read(a); int now = (int)run.ticks * PART; size_t i = 0; while (i < s.size() && s[i].end <= now) i++;
  if (i == s.size()) { at<int>(g, O.index) = (int)i; return oProcess(g, m); }                       // over: the game lets the player go on
  at<int>(g, O.index) = (int)i; at<int>(g, O.frame) = (int)run.ticks - start(s, i) / PART; oProcess(g, m); playing = true;
  void* in = at<void*>(at<void*>(g, F.gsGame), sim::O.inputState);
  for (; i < s.size() && start(s, i) < now + PART; i++) if (s[i].end > start(s, i)) { plan.push_back({run.ticks, (uint16_t)(std::max(0, start(s, i) - now) * SLOT), (uint8_t)(s[i].jump ? EV_DOWN : EV_UP), 0}); at<int>(in, sim::O.direction) = s[i].dir; }
  at<int>(at<void*>(in, O.touch), O.touchId) = 0;
}
// -- an autorun made from a run
static void* (*oFromRun)(void*, void*, MI);
static void* hFromRun(void* g, void* rd, MI m) {
  void* a = oFromRun(g, rd, m); std::string id = rd ? il2::utf8(at<Il2CppString*>(rd, O.runId)) : ""; std::vector<Event> ev; if (!a || !cfg.enabled) return a;
  if (!inputs(id, ev)) { if (isCbf(id) || boardIds.count(id)) toast("CBF: the exact times of this run are not on this device, so the autorun can go differently"); return a; }
  std::vector<int> dir; for (auto& s : read(a)) dir.insert(dir.end(), s.frames, s.dir); if (dir.empty()) return a;      // one for each frame, from the replay
  struct Piece { int from; bool jump; int dir; }; std::vector<Piece> p; bool held = false; size_t k = 0;
  auto add = [&](int from, bool j, int d) { if (!p.empty() && p.back().from == from) p.pop_back(); if (p.empty() || p.back().jump != j || p.back().dir != d) p.push_back({from, j, d}); };
  for (int t = 0; t < (int)dir.size(); t++) { add(t * PART, held, dir[t]); for (; k < ev.size() && ev[k].tick <= (uint32_t)t; k++) if (ev[k].kind != EV_REVIVE) { held = ev[k].kind == EV_DOWN; add(t * PART + ev[k].frac / SLOT, held, dir[t]); } }
  void* list = at<void*>(a, O.steps); auto lc = (Il2CppClass*)((Object*)list)->klass; static MI clear = il2::method(lc, "Clear", 0), push = il2::method(lc, "Add", 1); if (!clear || !push) return a;
  il2::invoke(clear, list, nullptr);
  for (size_t i = 0; i < p.size(); i++) { int end = i + 1 < p.size() ? p[i + 1].from : (int)dir.size() * PART; void* s = il2::newObject(M.step); il2::invoke(M.ctor, s, nullptr); at<int>(s, O.frames) = end / PART - p[i].from / PART;
    void* in = at<void*>(s, O.state); at<bool>(in, O.jump) = p[i].jump; at<int>(in, O.dir) = p[i].dir; setPart(s, end); void* x[] = {s}; il2::invoke(push, list, x); }
  saveList(g); logf("autorun from CBF run %s: %zu steps, %zu frames, %zu inputs", id.c_str(), p.size(), dir.size(), ev.size()); return a;
}
// -- the editor: lengths with eighths
static void (*oItem)(void*, void*, MI);
static void hItem(void* s, void* data, MI m) {
  oItem(s, data, m); if (!cfg.enabled || !data || !at<void*>(data, O.dStep)) return; auto v = read(at<void*>(data, O.dAutorun)); size_t i = (size_t)at<int>(data, O.dIndex); void* f = at<void*>(s, O.itemText); if (i >= v.size() || !f) return;
  if (auto t = il2::invoke(M.getType, f, nullptr); t && *(int*)(t + 1) != 3) { int dec = 3; void* a[] = {&dec}; il2::invoke(M.setType, f, a); } if (int& l = at<int>(f, O.limit); l > 0 && l < 9) l = 9;      // 3: numbers with a point
  void* a[] = {il2::str(text(v[i].end - start(v, i)))}; il2::invoke(M.quiet, f, a); void* b[] = {il2::str(text(start(v, i)))}; il2::invoke(ui::setText, at<void*>(s, O.itemPlace), b);
}
static void* dataOf(void* item, std::vector<Step>& v, size_t& i) { void* d = at<void*>(item, O.itemData); if (!d || !at<void*>(d, O.dStep)) return nullptr; v = read(at<void*>(d, O.dAutorun)); i = (size_t)at<int>(d, O.dIndex); return i < v.size() ? d : nullptr; }
static void (*oFrames)(void*, Il2CppString*, MI);
static void hFrames(void* s, Il2CppString* value, MI m) {
  std::vector<Step> v; size_t i; if (!cfg.enabled || !value || !dataOf(s, v, i)) return oFrames(s, value, m);
  std::string t = il2::utf8(value); std::replace(t.begin(), t.end(), ',', '.'); char* e; double d = 0; { int whole = 0; size_t p = t.find('.'); whole = (int)strtol(t.c_str(), &e, 10); bool ok = !t.empty() && t.find_first_not_of("0123456789.") == std::string::npos && t.size() <= 12 && std::count(t.begin(), t.end(), '.') <= 1; double f = 0, w = .1; if (ok && p != std::string::npos) for (size_t k = p + 1; k < t.size(); k++, w /= 10) f += (t[k] - '0') * w; d = ok ? whole + f : 0; }      // by hand: strtod follows the language of the system
  int n = (int)std::min(1e7, d * PART + .5); if (n < 1 || (n % PART == 0 && !exact(v))) return oFrames(s, value, m);
  setLength(v, i, n); bool yes = true; void* a[] = {&yes}; il2::invoke(M.change, at<void*>(s, O.itemUi), a);
}
// + and -: one eighth of a frame, and never shorter than that
static void nudge(void* s, int by, void (*orig)(void*, MI), MI m) {
  std::vector<Step> v; size_t i; if (!cfg.enabled || !dataOf(s, v, i)) return orig(s, m); int n = v[i].end - start(v, i) + by; if (n < 1) return;
  setLength(v, i, n); bool yes = true; void* a[] = {&yes}; il2::invoke(M.change, at<void*>(s, O.itemUi), a);
}
static void (*oMore)(void*, MI); static void hMore(void* s, MI m) { nudge(s, 1, oMore, m); }
static void (*oLess)(void*, MI); static void hLess(void* s, MI m) { nudge(s, -1, oLess, m); }
// A new step is one whole frame long and starts where the step before it ends. The editor has written its history and the file by then, so both get the end as well.
static void fixNew(void* w, size_t i) {
  auto v = read(at<void*>(w, O.uiAutorun)); if (i >= v.size() || !i || v[i - 1].end % PART == 0) return; int e = v[i - 1].end; setPart(v[i].o, e);
  auto h = items(at<void*>(w, O.uiHistory)); int p = at<int>(w, O.uiPos); if (p >= 0 && p < (int)h.size()) { auto q = items(at<void*>(h[p], O.steps)); if (i < q.size()) setPart(q[i], e); }
  saveList(at<void*>(w, O.uiScreen)); il2::invoke(M.update, w, nullptr);
}
static void (*oBefore)(void*, MI); static void hBefore(void* s, MI m) { std::vector<Step> v; size_t i; void* w = cfg.enabled && dataOf(s, v, i) ? at<void*>(s, O.itemUi) : nullptr; oBefore(s, m); if (w) fixNew(w, i); }
static void (*oLast)(void*, MI); static void hLast(void* w, MI m) { oLast(w, m); void* a = at<void*>(w, O.uiAutorun); if (cfg.enabled && a) fixNew(w, items(at<void*>(a, O.steps)).size() - 1); }
static void (*oDelete)(void*, MI); static void hDelete(void* s, MI m) { std::vector<Step> v; size_t i; if (cfg.enabled && dataOf(s, v, i) && exact(v)) setLength(v, i, v[i].frames * PART); oDelete(s, m); }
static void (*oPlayLast)(void*, MI); static void hPlayLast(void* w, MI m) { oPlayLast(w, m); void* a = at<void*>(w, O.uiAutorun); if (!cfg.enabled || !a) return; auto v = read(a); if (!v.empty() && v.back().end % PART) il2::invoke(M.next, at<void*>(w, O.uiScreen), nullptr); }

// A bug of the game: Undo and Redo go on with a copy of the autorun that is not in the saved list, so every change after that was lost. The copy takes the place of the old one.
// This is also done while CBF is off.
static void (*oUndo)(void*, MI); static void (*oRedo)(void*, MI);
static void keepCopy(void* w, void* old) {
  void* now = at<void*>(w, O.uiAutorun); void* g = at<void*>(w, O.uiScreen); auto ld = il2::staticRef(C.localData, "<Instance>k__BackingField"); void* lv = g ? at<void*>(g, F.gsLevel) : nullptr; if (!now || now == old || !ld || !lv) return;
  void* a[] = {at<void*>(lv, F.lvId)}; auto l = il2::invoke(M.lists, ld, a); void* all = l ? at<void*>(l, O.all) : nullptr; if (!all) return; std::string id = il2::utf8(at<Il2CppString*>(now, O.id)); auto v = items(all);
  for (size_t i = 0; i < v.size(); i++) if (v[i] == old || (v[i] && il2::utf8(at<Il2CppString*>(v[i], O.id)) == id)) { il2::setRef(at<void*>(all, O.items), 0x20 + 8 * (int)i, now); il2::invoke(M.save, l, nullptr); break; }
  if (old && at<void*>(g, F.gsAutorun) == old) il2::setRef(g, F.gsAutorun, now);      // the level plays this one, too
}
static void hUndo(void* w, MI m) { void* old = at<void*>(w, O.uiAutorun); oUndo(w, m); keepCopy(w, old); }
static void hRedo(void* w, MI m) { void* old = at<void*>(w, O.uiAutorun); oRedo(w, m); keepCopy(w, old); }

static bool setup() {
  using il2::off; auto N_ = "NyanStudio"; auto au = il2::cls(N_, "Autorun"), st = il2::cls(N_, "AutorunStep"), is = il2::cls(N_, "GameInputState"), to = il2::cls(N_, "GameInputTouch"), g = il2::cls(N_, "GameScreen"), w = il2::cls(N_, "AutorunUI"), it = il2::cls(N_, "AutorunStepItem"), da = il2::cls(N_, "AutorunStepItemData"),
    in = il2::cls("TMPro", "TMP_InputField"), ld = il2::cls(N_, "LocalData"), ll = il2::cls(N_, "LocalAutorunList"), rd = il2::cls(N_, "RunData"); if (!il2::missing.empty()) return false; auto li = il2::fieldClass(au, "steps"); if (!li) return false;
  O = {off(au, "steps"), off(st, "frames"), off(st, "inputState"), off(is, "jump"), off(is, "direction"), off(is, "secondaryTouch"), off(to, "id"), off(g, "autorunIndex"), off(g, "autorunFrame"), off(w, "autorun"), off(w, "gameScreen"), off(w, "history"), off(w, "historyPos"),
    off(it, "data"), off(it, "autorunUI"), off(it, "gameScreen"), off(it, "framesInputField"), off(it, "framePositionLabel"), off(da, "index"), off(da, "autorun"), off(da, "step"), off(li, "_items"), off(li, "_size"), off(in, "m_CharacterLimit"), off(rd, "id"), off(ll, "autoruns"), off(au, "id")};
  auto mm = [](Il2CppClass* c, const char* n, int a) { return il2::method(c, n, a); };
  M = {st, mm(st, ".ctor", 0), mm(ld, "GetLocalAutorunList", 1), mm(ll, "Save", 0), mm(w, "RegisterChange", 1), mm(w, "UpdateUI", 0), mm(g, "AutorunNextFrame", 0), mm(in, "SetTextWithoutNotify", 1), mm(in, "get_contentType", 0), mm(in, "set_contentType", 1)};
  if (!il2::missing.empty()) return false; trim();
  return hook(mm(g, "ProcessInput", 0), (void*)hProcess, (void**)&oProcess, "GameScreen.ProcessInput") && hook(mm(g, "CreateAutorunFromRun", 1), (void*)hFromRun, (void**)&oFromRun, "CreateAutorunFromRun") &&
    hook(mm(it, "Initialize", 1), (void*)hItem, (void**)&oItem, "AutorunStepItem.Initialize") && hook(mm(it, "OnChangeFrames", 1), (void*)hFrames, (void**)&oFrames, "OnChangeFrames") && hook(mm(it, "OnClickAddBefore", 0), (void*)hBefore, (void**)&oBefore, "OnClickAddBefore") &&
    hook(mm(w, "Undo", 0), (void*)hUndo, (void**)&oUndo, "AutorunUI.Undo") && hook(mm(w, "Redo", 0), (void*)hRedo, (void**)&oRedo, "AutorunUI.Redo") &&
    hook(mm(it, "OnClickFrameIncrease", 0), (void*)hMore, (void**)&oMore, "OnClickFrameIncrease") && hook(mm(it, "OnClickFrameDecrease", 0), (void*)hLess, (void**)&oLess, "OnClickFrameDecrease") &&
    hook(mm(it, "OnClickDelete", 0), (void*)hDelete, (void**)&oDelete, "OnClickDelete") && hook(mm(w, "OnClickAddLast", 0), (void*)hLast, (void**)&oLast, "OnClickAddLast") && hook(mm(w, "OnClickPlayLast", 0), (void*)hPlayLast, (void**)&oPlayLast, "OnClickPlayLast");
}
}
