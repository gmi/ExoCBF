// The advanced editor: levels on the mod's own server instead of the official one.
// Every request of the game to its server ends in one coroutine, RequestController._Run, with its address and its data. Its first step is hooked and not the functions that start it: there are
// three of those, and on Windows each has its own copy of the start, so a hook on one of them misses the others. The step is called through an interface, so it is a real call everywhere. So requests about advanced levels are answered here, in the
// format of the official server, and nothing about them ever reaches it. Such a level is known by its id, which starts with network::advanced's letters.
namespace levels {
static bool ready, browse; static uint32_t pinLand, pinTall; static struct { int url, data, path, cached, lvlId, lvlName, lvlPic; } R; static MI dataGet, invoke2; static Il2CppClass *cString, *cInt, *cBool, *cList;
static Il2CppClass* cAnswer; static int generation;      // goes up when the browser changes between normal and advanced: answers from before then are for the other list
static bool (*oStep)(void*, MI); static struct { int state, spec, cb; } I;
static Object* field(void* d, const char* k) { void* r = nullptr; if (!d) return nullptr; void* a[] = {il2::str(k), &r}; il2::invoke(dataGet, d, a); return (Object*)r; }
static std::string text(void* d, const char* k) { auto o = field(d, k); return o && o->klass == (void*)cString ? il2::utf8((Il2CppString*)o) : ""; }
static int whole(void* d, const char* k) { auto o = field(d, k); return o && o->klass == (void*)cInt ? *(int*)(o + 1) : 0; } static bool yes(void* d, const char* k) { auto o = field(d, k); return o && o->klass == (void*)cBool && *(bool*)(o + 1); }
static void answer(uint32_t pin, int result, const std::string& body) { void* cb = il2::target(pin); il2::unpin(pin); if (!cb) return; void* a[] = {&result, il2::str(body)}; bool t; il2::invoke(invoke2, cb, a, &t); if (t) logf("advanced: the game did not understand an answer"); }
static void fail(uint32_t pin, const net::Reply& r) { toast("Advanced levels: " + errorOf(r)); answer(pin, r.status == 0 ? 5 : 1, "{\"code\":\"INTERNAL_ERROR\"}"); }
static void pass(const std::string& method, const std::string& path, const std::string& body, uint32_t pin, const char* ok = nullptr, bool list = false) { int g = generation; net::request(method, path, body, [=](net::Reply r) { if (list && g != generation) return il2::unpin(pin); logf("advanced: %s %d, %zu bytes", path.substr(0, path.find('&')).c_str(), r.status, r.body.size()); if (r.status != 200) return fail(pin, r); answer(pin, 0, ok ? ok : r.body); }); }
static std::string escape(const std::string& s) { std::string o; char b[4]; for (unsigned char c : s) if (isalnum(c) || strchr("-_.~", c)) o += (char)c; else { snprintf(b, sizeof b, "%%%02X", c); o += b; } return o; }
static int b64(char c) { return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1; }
static std::string bytes(const std::string& s) { std::string o; o.reserve(s.size() * 3 / 4); int v = 0, n = 0; for (char c : s) { int d = b64(c); if (d < 0) continue; v = (v << 6 | d) & 0xffffff; n += 6; if (n >= 8) { n -= 8; o += (char)(v >> n & 255); } } return o; }
static std::string part(const std::string& s) { uint32_t n = (uint32_t)s.size(); return std::string((char*)&n, 4) + s; }
static std::vector<std::string> ids(void* d) { std::vector<std::string> r; void* l = field(d, "levelIds"); if (l) for (int i = 0; i < network::count(l); i++) r.push_back(il2::utf8((Il2CppString*)network::item(l, i))); return r; }
static void upload(void* d, uint32_t pin, int tries = 0) {
  if (!network::account()) { uint32_t pd = il2::pin(d); if (tries > 20 || nowUser.empty()) { il2::unpin(pd); toast(nowUser.empty() ? "Log in to the game to upload a level." : "This device has no account on the server yet."); return answer(pin, 1, "{\"code\":\"UNAUTHENTICATED\"}"); } waiting.push_back({plat::ms() + 500, [pd, pin, tries] { void* x = il2::target(pd); upload(x, pin, tries + 1); il2::unpin(pd); }}); return; }
  void* l = field(d, "localLevel"); std::string file = bytes(text(d, "levelData")); if (!l || file.empty()) return answer(pin, 1, "{\"code\":\"INVALID_DATA\"}");
  std::string pic = bytes(network::str(l, R.lvlPic)); if (pic.compare(0, 4, "\x89PNG")) pic.clear();      // the picture the editor made
  std::string j = "{\"localId\":" + jsonStr(network::str(l, R.lvlId)) + ",\"name\":" + jsonStr(network::str(l, R.lvlName)) + ",\"mod\":\"" MOD_VERSION "\"}"; logf("advanced: uploading a level, %zu bytes", file.size());
  net::request("POST", "/v1/levels", "CBFL" + part(j) + part(file) + (pic.empty() ? "" : part(pic)), [pin](net::Reply r) { if (r.status != 200) return fail(pin, r); toast(jsonGet(r.body, "network") == "true" ? "Uploaded to the advanced levels, with network scripts" : "Uploaded to the advanced levels"); answer(pin, 0, "{}"); });
}
static uint32_t shown; static bool open() { static int o = il2::off(il2::cls("NyanStudio", "BaseUI"), "<IsOpen>k__BackingField"); void* w = il2::target(shown); return ui::alive(w) && at<bool>(w, o); }      // other windows have such lists too, for example lobbies
static const std::set<std::string> LISTS = {"level/getNewLevels", "level/getDailyLevels", "level/getHotLevels", "level/getTopLevels", "level/getLevelsByName", "level/getUserCustomLevelProgressesWithLike"};
static std::string action(void* spec) {                    // "level/getHotLevels". The game has newer versions of some, like setLevelLikeV2, with the same data
  std::string u = network::str(spec, R.url); size_t p = u.find("://"); p = p == std::string::npos ? 0 : u.find('/', p + 3); u = p == std::string::npos ? "" : u.substr(p ? p + 1 : 0); size_t v = u.size(); while (v && isdigit((unsigned char)u[v - 1])) v--; if (v && v < u.size() && u[v - 1] == 'V') u.resize(v - 1); return u;
}
// A list of ids with levels of both kinds: each server is asked for its own ones, and the game gets one answer
struct Mix { uint32_t cb = 0, mine = 0; int result = -1; bool ours = false; std::string add, text; }; static std::vector<std::shared_ptr<Mix>> mixes; static std::shared_ptr<Mix> mixed;
static void finish(const std::shared_ptr<Mix>& m) {
  if (m->result < 0 || !m->ours) return; std::erase(mixes, m); il2::unpin(m->mine); std::string t = m->text; size_t p = t.find("\"levels\""); p = p == std::string::npos ? p : t.find('[', p); if (m->result == 0 && p != std::string::npos && !m->add.empty()) { size_t q = t.find_first_not_of(" \r\n\t", p + 1); t.insert(p + 1, m->add + (q != std::string::npos && t[q] != ']' ? "," : "")); } answer(m->cb, m->result, t);
}
static void onMixed(void* self, int result, Il2CppString* text, MI) { for (auto& m : mixes) if (il2::target(m->mine) == self) { auto k = m; k->result = result; k->text = il2::utf8(text); return finish(k); } }
static void mix(void* d, const std::vector<std::string>& all, const std::string& ours, void* cb) {
  auto old = field(d, "levelIds"); auto k = (Il2CppClass*)old->klass; auto l = network::make(k); uint32_t keep = il2::pin(l); MI add = il2::method(k, "Add", 1), set = il2::method((Il2CppClass*)((Object*)d)->klass, "set_Item", 2); for (auto& i : all) if (!network::advanced(i)) { void* a[] = {il2::str(i)}; il2::invoke(add, l, a); } void* b[] = {il2::str("levelIds"), l}; il2::invoke(set, d, b); il2::unpin(keep);
  auto m = mixed = std::make_shared<Mix>(); m->cb = il2::pin(cb); m->mine = il2::pin(network::delegate(cAnswer, (void*)onMixed)); mixes.push_back(m);
  net::request("GET", "/v1/levels?ids=" + ours, "", [m](net::Reply r) { m->ours = true; size_t a = r.body.find("\"levels\""), b = a == std::string::npos ? a : r.body.find('[', a), e = r.body.rfind(']'); if (r.status == 200 && b != std::string::npos && e > b) m->add = r.body.substr(b + 1, e - b - 1); finish(m); });
}
// Pictures of levels. The game gets them from the storage of the official server by level and version, and keeps them in its folder of downloaded levels. Ours come from the mod's server into the same place
static std::string picture(const std::string& u) {         // the path on our server for such an address, or nothing
  size_t p = u.find("/levels/cbfad000-"); if (p == std::string::npos || u.size() < p + 50 || u.compare(u.size() - 4, 4, ".png")) return ""; p += 8; return "/v1/levels/picture?levelId=" + u.substr(p, 36) + "&levelVersion=" + std::to_string(atoi(u.c_str() + p + 37));
}
static bool keep(const std::string& to, const std::string& png) { if (png.compare(0, 4, "\x89PNG")) return false; size_t p = to.find_last_of("/\\"); static MI make = il2::method(il2::cls("System.IO", "Directory"), "CreateDirectory", 1); if (p != std::string::npos) { void* a[] = {il2::str(to.substr(0, p))}; bool t; il2::invoke(make, nullptr, a, &t); } return plat::write(to, png); }
static std::map<std::string, std::pair<int, uint64_t>> pictures;      // by file: 1 on its way, 2 there, 3 not to be had, and since when
static struct { int state, now, self, address, path; MI loading, error; } P;
static bool (*oPicture)(void*, MI);
static bool hPicture(void* it, MI m) {                     // the first step of loading a picture. It is done again for every frame until the file is there
  void* w = ready && it && at<int>(it, P.state) == 0 ? at<void*>(it, P.self) : nullptr; std::string path = w ? picture(network::str(w, P.address)) : "", to = path.empty() ? "" : network::str(w, P.path); if (to.empty()) return oPicture(it, m);
  auto& q = pictures[to]; if (q.first == 3 && plat::ms() - q.second > 30000) q.first = 0; if (q.first == 0) { if (!plat::read(to).empty()) q.first = 2; else { q = {1, plat::ms()}; il2::invoke(P.loading, w, nullptr); net::request("GET", path, "", [to](net::Reply r) { bool ok = r.status == 200 && keep(to, r.body); pictures[to] = {ok ? 2 : 3, plat::ms()}; if (!ok) logf("advanced: no picture, %d", r.status); }); } }
  if (q.first == 1) { at<void*>(it, P.now) = nullptr; return true; } if (q.first == 2) { q.first = 0; return oPicture(it, m); } at<int>(it, P.state) = -1; il2::invoke(P.error, w, nullptr); return false;
}
static bool take(void* spec, void* cb) {                   // true: this request is answered here
  std::string u = action(spec); void* d = at<void*>(spec, R.data); std::string id = text(d, "levelId"); auto pin = [&] { return il2::pin(cb); }; static const std::string NONE = "{\"levels\":[],\"totalCount\":0}";
  if (std::string path = picture(u.empty() ? "" : "/" + u); !path.empty()) { std::string to = network::str(spec, R.path); uint32_t k = pin(); net::request("GET", path, "", [=](net::Reply r) { answer(k, r.status == 200 && keep(to, r.body) ? 0 : 1, ""); }); return true; }
  if (u == "level/uploadLevel" && cfg.advanced) { upload(d, pin()); return true; }
  if (u == "level/getUserLevels" && cfg.advanced) { pass("GET", "/v1/levels?sort=mine", "", pin()); return true; }
  if (u == "level/getSpecificLevels") { auto v = ids(d); std::string q; size_t n = 0; for (auto& i : v) if (network::advanced(i)) { q += (n++ ? "," : "") + i; } if (!n) return false; if (n == v.size()) { pass("GET", "/v1/levels?ids=" + q, "", pin()); return true; } mix(d, v, q, cb); return false; }
  if (u == "level/getAuthorLevels") { std::string a = text(d, "authorId"); if (a.compare(0, 4, "cbf-")) return false; if (field(d, "lastLevel")) answer(pin(), 0, NONE); else pass("GET", "/v1/levels?author=" + a, "", pin()); return true; }
  if (u == "level/getUserCustomLevelProgresses") { auto v = ids(d); if (v.empty() || !std::all_of(v.begin(), v.end(), network::advanced)) return false; pass("GET", "/v1/levels?sort=liked", "", pin()); return true; }
  if (browse && open()) { if (u == "level/getUserCustomLevelProgressesWithLike") { pass("GET", "/v1/levels?sort=liked", "", pin(), nullptr, true); return true; } std::string dir = text(d, "sortDirection") == "asc" ? "&dir=asc" : "", page = "&page=" + std::to_string(std::max(0, whole(d, "page"))); const char* sort = u == "level/getNewLevels" || u == "level/getDailyLevels" ? "new" : u == "level/getHotLevels" ? "hot" : u == "level/getTopLevels" ? "top" : nullptr;
    if (sort) { pass("GET", std::string("/v1/levels?sort=") + sort + dir + page, "", pin(), nullptr, true); return true; } if (u == "level/getLevelsByName") { if (field(d, "lastLevel")) answer(pin(), 0, NONE); else pass("GET", "/v1/levels?name=" + escape(text(d, "name")), "", pin(), nullptr, true); return true; } }
  if (!network::advanced(id)) return false;
  if (u == "level/getLevelData") { std::string to = network::str(spec, R.path); uint32_t k = pin(); net::request("GET", "/v1/levels/data?levelId=" + id + "&levelVersion=" + std::to_string(whole(d, "levelVersion")), "", [=](net::Reply r) { if (r.status != 200) return fail(k, r); answer(k, plat::write(to, r.body) ? 0 : 1, ""); }); return true; }
  auto act = [&](const std::string& j) { if (!network::account()) toast("Advanced levels: finish a CBF run or upload a level first, then you have an account"); pass("POST", "/v1/levels/act", "{\"id\":" + jsonStr(id) + "," + j + "}", pin(), "{}"); return true; };
  if (u == "level/setLevelLike") return act(std::string("\"do\":\"like\",\"like\":") + (yes(d, "like") ? "true" : "false")); if (u == "level/deleteLevel") return act("\"do\":\"delete\""); if (u == "report/reportLevel") return act("\"do\":\"report\",\"kind\":\"" + std::to_string(whole(d, "type")) + "\",\"text\":" + jsonStr(text(d, "text")));
  if (u == "level/getUserLevelPersistentVariables") { answer(pin(), 0, "{\"userLevelPersistentVariables\":null}"); return true; }
  logf("advanced: %s is not for the official server", u.c_str()); answer(pin(), 1, "{\"code\":\"LEVEL_NOT_FOUND\"}"); return true;
}
// The answer of the official server to a list: only if the browser still shows the normal levels
struct Waiting { uint32_t mine, game; int generation; }; static std::vector<Waiting> official;
static void onOfficial(void* self, int result, Il2CppString* text, MI) {
  for (size_t i = 0; i < official.size(); i++) if (il2::target(official[i].mine) == self) { Waiting w = official[i]; official.erase(official.begin() + i); il2::unpin(w.mine); void* cb = il2::target(w.game); il2::unpin(w.game); if (!cb || w.generation != generation) return logf("advanced: an answer for the other list, dropped"); void* a[] = {&result, text}; bool t; il2::invoke(invoke2, cb, a, &t); return; }
}
static bool hStep(void* it, MI m) {
  if (!ready || !it || at<int>(it, I.state) != 0) return oStep(it, m); void *spec = at<void*>(it, I.spec), *cb = at<void*>(it, I.cb); if (!spec) return oStep(it, m);
  if (take(spec, cb)) { at<int>(it, I.state) = -1; return false; }      // the coroutine is over before it has sent anything
  if (mixed) { cb = il2::target(mixed->mine); il2::setRef(it, I.cb, cb); mixed = nullptr; }
  if (cb && open() && LISTS.count(action(spec))) { auto mine = network::delegate(cAnswer, (void*)onOfficial); official.push_back({il2::pin(mine), il2::pin(cb), generation}); il2::setRef(it, I.cb, mine); cb = mine; }
#ifdef CBF_SELFTEST
  if (selftest::request(spec, cb)) { at<int>(it, I.state) = -1; return false; }
#endif
  return oStep(it, m);
}
// ---- the "Advanced" tab of the level browser: a copy of its "Levels" tab, which shows the same page. While it is chosen, the lists come from the mod's server
struct Browser { uint32_t* pin; int toggle, others[2], list; MI update, clear; }; static Browser land, tall; 
static void* tab(const Browser& b, void* w) {
  void* t = il2::target(*b.pin); if (ui::alive(t)) return t; il2::unpin(*b.pin); *b.pin = 0; void* f = at<void*>(w, b.toggle); void* g = ui::go(f); void* c = ui::copy(g, "AdvancedToggle"); if (!c) return nullptr; t = ui::counterpart(g, f, c, ui::cToggle); if (!t) { ui::active(c, false); return nullptr; } ui::mute(t); ui::quiet(t, false); ui::label(c, "Advanced"); ui::active(c, true); *b.pin = il2::pin(t); return t;
}
// UpdateUI of these screens is part of its callers on Linux, so a hook on it would never run there: the opening is hooked, and the rest is seen by looking at the tabs every frame
static const Browser* of; static int oTab1, oTab2;
static int& current(void* w) { return at<int>(w, of == &land ? oTab1 : oTab2); }
// The sort buttons and the search are for the many normal levels. Under "Advanced" they are gone, and the newest levels come first. What was chosen for the normal levels is kept
static struct { int name, container, order, desc, page; MI getMin, setMin; } V; static struct { uint32_t list; int order, page; bool desc; float min[2]; bool moved; } kept;
static void* part(void* list, void* inside) { void* l = ui::go(list); void* t = inside ? ui::transform(inside) : nullptr; for (void* p; t && (p = ui::parent(t)); t = p) if (ui::go(p) == l) return t; return nullptr; }      // the direct part of the list view that this is in
static void* filters(void* list) { void* n = at<void*>(list, V.name); void* t = n ? part(list, ui::go(n)) : nullptr; return t ? ui::go(t) : nullptr; }
static void only(void* w, bool advanced_) {
  void* l = at<void*>(w, of->list); void* f = l ? filters(l) : nullptr; if (!f) return; bool is = il2::target(kept.list) == l; if (is == advanced_) return; void* body = of == &land ? part(l, ui::go(at<void*>(l, V.container))) : nullptr;      // on phones the list moves up by itself
  auto min = [&](void* t, float* v) { auto o = il2::invoke(V.getMin, t, nullptr); if (!o) return false; v[0] = ((float*)(o + 1))[0]; v[1] = ((float*)(o + 1))[1]; return true; };
  if (advanced_) { il2::unpin(kept.list); kept = {il2::pin(l), at<int>(l, V.order), at<int>(l, V.page), at<bool>(l, V.desc), {0, 0}, false}; at<int>(l, V.order) = 2; at<bool>(l, V.desc) = true; at<int>(l, V.page) = 0; float left[2]; if (body && min(body, kept.min) && min(ui::transform(f), left)) { float v[2] = {left[0], kept.min[1]}; void* a[] = {v}; il2::invoke(V.setMin, body, a); kept.moved = true; } ui::active(f, false); }
  else { at<int>(l, V.order) = kept.order; at<int>(l, V.page) = kept.page; at<bool>(l, V.desc) = kept.desc; if (body && kept.moved) { void* a[] = {kept.min}; il2::invoke(V.setMin, body, a); } ui::active(f, true); il2::unpin(kept.list); kept = {}; }
}
static void change(void* w, bool on) { only(w, on); browse = on; generation++; logf("level browser: %s", on ? "advanced" : "normal"); if (void* l = at<void*>(w, of->list)) il2::invoke(of->clear, l, nullptr); }      // what it remembers belongs to the other server
static void opened(void* w, const Browser& b) { il2::unpin(shown); shown = il2::pin(w); of = &b; void* t = tab(b, w); if (!t) return; if (browse && current(w) == 0) return ui::quiet(t, true);
  if (browse) change(w, false); int k = current(w); ui::quiet(at<void*>(w, k == 1 || k == 2 ? b.others[k - 1] : b.toggle), true); }      // turning one on turns the others of the group off; the copy starts as on
static void (*oLand)(void*, MI); static void hLand(void* w, MI m) { oLand(w, m); opened(w, land); } static void (*oTall)(void*, MI); static void hTall(void* w, MI m) { oTall(w, m); opened(w, tall); }
static void poll() {
  if (!ready || !of) return; void* w = il2::target(shown); void* t = il2::target(*of->pin); if (!ui::alive(w) || !ui::alive(t)) return; bool on = ui::isOn(t); void* levels_ = at<void*>(w, of->toggle);
  if (on && !browse) { change(w, true); current(w) = 0; il2::invoke(of->update, w, nullptr); ui::quiet(t, true); ui::quiet(levels_, false); return; }
  if (!browse) return; static int oDaily = il2::off(il2::cls("NyanStudio", "CustomLevelListView"), "dailyLevelHeaderGo"); if (void* l = at<void*>(w, of->list)) if (void* g = at<void*>(l, oDaily); ui::alive(g)) if (auto o = il2::invoke(ui::activeSelf, g, nullptr); o && *(bool*)(o + 1)) ui::active(g, false);      // there is no daily level here
  only(w, true); bool left = !on || current(w) != 0;      // all tabs are in one group: when another one is chosen, ours goes off
  if (left) { change(w, false); ui::quiet(t, false); if (current(w) == 0) il2::invoke(of->update, w, nullptr); } else if (ui::isOn(levels_)) ui::quiet(levels_, false);      // the page was refreshed
}
static bool setup() {
  using il2::off; auto N_ = "NyanStudio"; auto rs = il2::cls(N_, "RequestSpec"), rc = il2::cls(N_, "RequestController"), ll = il2::cls(N_, "LocalLevel"), l1 = il2::cls(N_, "LevelBrowserLandscapeUI"), l2 = il2::cls(N_, "LevelBrowserUI"), cl = il2::cls(N_, "CustomLevelListView"); cString = il2::cls("System", "String"); cInt = il2::cls("System", "Int32"); cBool = il2::cls("System", "Boolean"); if (!il2::missing.empty()) return false;
  R = {off(rs, "url"), off(rs, "data"), off(rs, "downloadPath"), 0, off(ll, "id"), off(ll, "name"), off(ll, "thumbnail")}; auto D = il2::fieldClass(rs, "data"); auto run = il2::method(rc, "Run", 2, "RequestSpec"); auto A = cAnswer = run ? il2::paramClass(run, 1) : nullptr; (void)run;
  V = {off(cl, "nameInputField"), off(cl, "levelContainer"), off(cl, "currentSortOrder"), off(cl, "currentSortOrderDesc"), off(cl, "currentPage"), il2::method(il2::cls("UnityEngine", "RectTransform"), "get_offsetMin", 0), il2::method(il2::cls("UnityEngine", "RectTransform"), "set_offsetMin", 1)};
  auto routine = [&](const char* of, const char* name) { Il2CppClass* c = nullptr; for (int i = 1; i < 60 && !c; i++) { std::string keep_ = il2::missing; c = il2::cls(N_, (std::string(of) + "/<" + name + ">d__" + std::to_string(i)).c_str()); if (!c) il2::missing = keep_; } if (!c) il2::missing += std::string(of) + "." + name + " "; return c; };      // the compiler numbers them
  auto co = routine("RequestController", "_Run"), pc = routine("RemoteImageLoader", "_LoadImage"), pl = il2::cls(N_, "RemoteImageLoader"); if (!co || !pc || !pl) return false; P = {off(pc, "<>1__state"), off(pc, "<>2__current"), off(pc, "<>4__this"), off(pl, "address"), off(pl, "cachePath"), il2::method(pl, "SetLoading", 0), il2::method(pl, "SetLoadError", 0)}; auto pstep = il2::method(pc, "MoveNext", 0);
  I = {off(co, "<>1__state"), off(co, "requestSpec"), off(co, "callback")}; auto step = il2::method(co, "MoveNext", 0); if (!D || !A) return false; dataGet = il2::method(D, "TryGetValue", 2); invoke2 = il2::method(A, "Invoke", 2); auto clear = il2::method(cl, "ClearCache", 0), open1 = il2::method(l1, "Open", 0), open2 = il2::method(l2, "Open", 0); oTab1 = off(l1, "<CurrentTab>k__BackingField"); oTab2 = off(l2, "<CurrentTab>k__BackingField");
  land = {&pinLand, off(l1, "levelsToggle"), {off(l1, "levelCollectionsToggle"), off(l1, "downloadedToggle")}, off(l1, "customLevelListView"), il2::method(l1, "UpdateUI", 0), clear}; tall = {&pinTall, off(l2, "levelsToggle"), {off(l2, "levelCollectionsToggle"), off(l2, "downloadedToggle")}, off(l2, "customLevelListView"), il2::method(l2, "UpdateUI", 0), clear}; if (!il2::missing.empty()) return false;
  return hook(step, (void*)hStep, (void**)&oStep, "RequestController._Run") && hook(pstep, (void*)hPicture, (void**)&oPicture, "RemoteImageLoader._LoadImage") && hook(open1, (void*)hLand, (void**)&oLand, "LevelBrowserLandscapeUI.Open") && hook(open2, (void*)hTall, (void**)&oTall, "LevelBrowserUI.Open");
}
}
