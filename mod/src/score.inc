// "CBF playerscore" in the list of the main menu's leaderboard window (Trophies, Exoduel, ...). It borrows the page of "Ranked levels", because that is a plain list of
// players with a number. The page gets its own data while it is borrowed, so scores and ranked points never mix. The season bar chooses the generation.
// A click on a player shows what the score is made of: the same list with levels in place of players. The bar leads back.
namespace score {
static bool ready, on, loading; static int gen, gens = 3, extra = -1, asked; static uint32_t window, board, kept; static std::string points, who, whoName, title, shown;      // gen 0: the server chooses. extra: our place in the list. kept: what the page shows. who: the player whose levels are shown
static int oMode, oTab, oOpen, oDrop, oOptions, oList, oText, oCache, oLocal, oSpin, oBar, oInfo, oField, oScroll, oBtn[4], oData, oUser, oId, oName, oRowPoints, oRowBack, oRowName, oRowPlace, oRowIcon, oRowSkin, oOwnPoints, oLeader, oPos, oClosure;
static Il2CppClass *cImage, *cOption, *cData, *cParser, *cAction; static int oTemplate; static MI getSize, setSize, update, quiet, add, refresh, fill, blank, parser, usable;
static void call(MI m, void* self, std::initializer_list<void*> a = {}) { void* v[4] = {}; int i = 0; for (void* x : a) v[i++] = x; il2::invoke(m, self, v); }
static void redraw() { void* w = il2::target(window); if (on && ui::alive(w) && at<bool>(w, oOpen)) il2::invoke(update, w, nullptr); }
static void got(void*, int result, void* leaderboard, int position, MI) {      // the game has read the answer
  loading = false; if (result || !leaderboard) return; auto d = il2::newObject(cData); il2::setRef(d, oLeader, leaderboard); at<int>(d, oPos) = position; il2::unpin(board); board = il2::pin(d);
}
static void load() {
  il2::unpin(board); board = 0; points.clear(); int n = ++asked; loading = net::configured(); if (!loading) return toast("This copy of the mod has no CBF leaderboard server");
  net::request("GET", "/v1/scores" + (gen ? "?generation=" + std::to_string(gen) : std::string()) + (who.empty() ? "" : "&player=" + who), "", [n](net::Reply r) {
    if (n != asked) return; loading = false; if (r.status != 200) { toast("CBF playerscore: " + errorOf(r)); return redraw(); }
    gen = atoi(jsonGet(r.body, "generation").c_str()); gens = std::max(1, atoi(jsonGet(r.body, "generations").c_str())); points = jsonGet(r.body, "score");
    auto a = il2::newObject(cAction); at<void*>(a, il2::off(cAction, "method_ptr")) = at<void*>(a, il2::off(cAction, "invoke_impl")) = (void*)got; at<void*>(a, il2::off(cAction, "method_code")) = a; at<const void*>(a, il2::off(cAction, "method")) = parser;      // a C# delegate that calls our function
    auto c = il2::newObject(cParser); il2::setRef(c, oClosure, a); int ok = 0; call(parser, c, {&ok, il2::str(r.body)}); redraw(); });
}
static void entry(void* w) {                               // once per window
  void* d = at<void*>(w, oDrop); void* l = d ? at<void*>(at<void*>(d, oOptions), oList) : nullptr; if (!l) return; int n = at<int>(l, 0x18); if (il2::target(window) == w && extra >= 0 && n > extra) return;
  auto o = il2::newObject(cOption); auto s = il2::str("CBF playerscore"); call(il2::method(cOption, ".ctor", 0), o); il2::setRef(o, oText, s); extra = n; call(add, l, {o}); call(refresh, d); il2::unpin(window); window = il2::pin(w);
  void* t = at<void*>(d, oTemplate); auto z = t ? il2::invoke(getSize, t, nullptr) : nullptr; if (!z || !n) return; struct { float x, y; } v = at<decltype(v)>(z, sizeof(Object)); v.y = v.y * (n + 1) / n; call(setSize, t, {&v});      // the opened list has room for the game's own entries only
}
static void (*oAwake)(void*, MI); static void hAwake(void* w, MI m) { oAwake(w, m); entry(w); }      // here the game makes its list
static void (*oChange)(void*, int, MI); static void hChange(void* w, int v, MI m) {
  who.clear(); if (v != extra || extra < 0) { on = false; return oChange(w, v, m); } on = true; load(); oChange(w, 3, m);      // 3: RANKED
}
static void (*oOpenUi)(void*, int, uint64_t, MI); static void hOpenUi(void* w, int tab, uint64_t mode, MI m) {     // mode: int?, the first byte says if there is one. Without one the window shows what it showed last
  who.clear(); if (mode & 0xFF) on = false; if (on) load(); oOpenUi(w, tab, mode, m);      // "UpdateUI" is not hooked, because it is built into its callers on some systems. All of them end in hRanked
}
static void badge(void* label) { if (label) for (void* i : ui::all(ui::go(label), cImage)) ui::active(ui::go(i), !on); }      // the picture "SP" (speed points) beside the number
static std::string idOf(void* data) { void* u = data ? at<void*>(data, oUser) : nullptr; return u ? il2::utf8(at<Il2CppString*>(u, oId)) : ""; }
static void (*oRow)(void*, void*, MI); static void hRow(void* i, void* d, MI m) {
  oRow(i, d, m); badge(at<void*>(i, oRowPoints)); bool player = idOf(d).rfind("level-", 0) != 0;
  for (int o : {oRowBack, oRowPlace, oRowIcon, oRowSkin}) if (void* c = at<void*>(i, o)) ui::active(ui::go(c), player);      // a level has no place, picture or skin. Rows are used again, so this is always set
  void* info = ui::parent(ui::transform(ui::go(at<void*>(i, oRowName)))); static int home = -1; if (!info) return; if (home < 0) home = ui::integer(ui::sibling, info); ui::index(info, player ? home : 1);      // the name goes to the left, and the empty columns keep the number where it is
}
static void head(void* local, bool mine) {                 // "Your position" is the first text of its row. It is the player's name while the levels of a player are shown
  auto t = ui::all(ui::go(local), ui::cText); if (t.empty() || t[0] == at<void*>(local, oOwnPoints)) return; auto now = il2::utf8((Il2CppString*)il2::invoke(ui::getText, t[0], nullptr));
  if (now != shown) title = now; shown = mine ? "" : "<noparse>" + whoName + "</noparse>"; auto want = mine ? title : shown; if (now != want) call(ui::setText, t[0], {il2::str(want)});
}
static void (*oRanked)(void*, MI); static void hRanked(void* w, MI m) {
  void* label = at<void*>(w, oInfo); if (!on) { oRanked(w, m); void* l = at<void*>(w, oLocal); head(l, true); return badge(at<void*>(l, oOwnPoints)); }
  void* real = at<void*>(w, oCache); void* mine = il2::target(kept); if (!mine) { mine = il2::newObject((Il2CppClass*)((Object*)real)->klass); kept = il2::pin(mine); }
  void* d = il2::target(board); if (!d) { d = il2::newObject(cData); auto lc = il2::fieldClass(cData, "leaderboard"); auto l = il2::newObject(lc); auto uc = il2::fieldClass(lc, "users"); auto u = il2::newObject(uc); call(il2::method(uc, ".ctor", 0), u); il2::setRef(l, il2::off(lc, "users"), u); il2::setRef(d, oLeader, l); at<int>(d, oPos) = -1; }
  auto k = (Il2CppClass*)((Object*)mine)->klass; il2::setRef(mine, il2::off(k, "value"), d); for (auto n : {"<Fetched>k__BackingField", "<AllFetched>k__BackingField", "<HasValue>k__BackingField"}) at<bool>(mine, il2::off(k, n)) = true;      // never "not fetched": then the game would ask for the ranked points
  il2::setRef(w, oCache, mine); oRanked(w, m); il2::setRef(w, oCache, real);
  call(quiet, at<void*>(w, oDrop), {&extra}); ui::active(at<void*>(w, oSpin), loading); void* local = at<void*>(w, oLocal); int pos = at<int>(d, oPos); float p = (float)atof(points.c_str()); if (pos >= 0) call(fill, local, {&p, &pos}); else call(blank, local); head(local, who.empty()); badge(at<void*>(local, oOwnPoints));
  ui::active(at<void*>(w, oBar), true); ui::active(ui::go(label), true); ui::active(ui::go(at<void*>(w, oField)), false); call(ui::setText, label, {il2::str(!who.empty() ? "Back to all players" : gen ? "Generation " + std::to_string(gen) : "")});
  for (int i = 0; i < 4; i++) { bool can = who.empty() ? gen && (i < 2 ? gen > 1 : gen < gens) : i < 2; call(usable, at<void*>(w, oBtn[i]), {&can}); }
}
// The answer for the ranked page can come after the player has gone on to ours: the game keeps it, but must not show it
static void (*oGot)(void*, int, void*, int, MI); static void hGot(void* w, int r, void* l, int p, MI m) { int& mode = at<int>(w, oMode); int was = mode; if (on) mode = 0; oGot(w, r, l, p, m); mode = was; if (on) ui::active(at<void*>(w, oSpin), loading); }
static void back() { who.clear(); load(); redraw(); }
static bool turn(void* w, int to) { if (!on || at<int>(w, oTab)) return false; if (!who.empty()) { back(); return true; } if (to < 1) to = 1; if (to > gens) to = gens; if (gen && to != gen) { gen = to; load(); redraw(); } return true; }
static void (*oFirst)(void*, MI); static void hFirst(void* w, MI m) { if (!turn(w, 1)) oFirst(w, m); }
static void (*oPrev)(void*, MI); static void hPrev(void* w, MI m) { if (!turn(w, gen - 1)) oPrev(w, m); }
static void (*oNext)(void*, MI); static void hNext(void* w, MI m) { if (!turn(w, gen + 1)) oNext(w, m); }
static void (*oLast)(void*, MI); static void hLast(void* w, MI m) { if (!turn(w, gens)) oLast(w, m); }
static void (*oType)(void*, MI); static void hType(void* w, MI m) { if (!on) oType(w, m); else if (!who.empty()) back(); }      // typing a season
// The server does not give out user ids, so there is no profile to open. A player opens the list of levels, a level explains the number
static bool pressed(void* item) {
  void* d = at<void*>(item, oData); std::string id = idOf(d); if (on && !id.rfind("cbf-", 0)) { who = id.substr(4); whoName = il2::utf8(at<Il2CppString*>(at<void*>(d, oUser), oName)); load(); redraw(); return true; }
  if (id.rfind("level-", 0) && id.rfind("cbf-", 0)) return false;
  showAlert("CBF playerscore", "Each official level of the generation gives up to 1000 points: 1000 for the record, 937.5 for the time of place 150 on the normal leaderboard, and less the further you are behind. Only runs on the CBF leaderboard count."); return true;
}
static void (*oClick)(void*, MI); static void hClick(void* i, MI m) { if (!pressed(i)) oClick(i, m); }
static void (*oHold)(void*, MI); static void hHold(void* i, MI m) { if (!pressed(i)) oHold(i, m); }
static bool setup() {
  using il2::off; auto N_ = "NyanStudio"; auto w = il2::cls(N_, "LeaderboardUI"), bu = il2::cls(N_, "BaseUI"), it = il2::cls(N_, "RankedLeaderboardUserItem"), da = il2::cls(N_, "RankedLeaderboardUserItemData"), us = il2::cls(N_, "RankedLeaderboardUser"), lo = il2::cls(N_, "RankedLeaderboardLocalUserItem"),
    dd = il2::cls("TMPro", "TMP_Dropdown"), ol = il2::cls("TMPro", "TMP_Dropdown/OptionDataList"), se = il2::cls("UnityEngine.UI", "Selectable"); cImage = il2::cls("UnityEngine.UI", "Image"); cOption = il2::cls("TMPro", "TMP_Dropdown/OptionData"); cData = il2::cls(N_, "RankedLeaderboardData"); cParser = il2::cls(N_, "RankedService/<>c__DisplayClass0_0"); if (!il2::missing.empty()) return false;
  cAction = il2::fieldClass(cParser, "callback"); oMode = off(w, "currentUserMode"); oTab = off(w, "currentTab"); oOpen = off(bu, "<IsOpen>k__BackingField"); oDrop = off(w, "usersModeDropdown"); oOptions = off(dd, "m_Options"); oTemplate = off(dd, "m_Template"); oList = off(ol, "m_Options"); oText = off(cOption, "m_Text"); oCache = off(w, "rankedLeaderboard"); oLocal = off(w, "usersRankedLocalUserItem");
  oSpin = off(w, "usersRankedSpinnerGo"); oBar = off(w, "usersSeasonInfoGo"); oInfo = off(w, "usersInfoLabel"); oField = off(w, "usersSeasonInputField"); int i = 0; for (auto n : {"usersFirstSeasonButton", "usersPrevSeasonButton", "usersNextSeasonButton", "usersLastSeasonButton"}) oBtn[i++] = off(w, n);
  oRowPoints = off(it, "speedPointLabel"); oOwnPoints = off(lo, "speedPointLabel"); oData = off(it, "data"); oUser = off(da, "user"); oId = off(us, "id"); oName = off(us, "displayName"); oRowBack = off(it, "positionBackground"); oRowName = off(it, "displayNameLabel"); oRowPlace = off(it, "positionLabel"); oRowIcon = off(it, "playerIconView"); oRowSkin = off(it, "skinView"); oLeader = off(cData, "leaderboard"); oPos = off(cData, "position"); oClosure = off(cParser, "callback"); auto mm = [](Il2CppClass* c, const char* n, int a) { return il2::method(c, n, a); }; auto lc = il2::fieldClass(ol, "m_Options"); if (!cAction || !lc) return false;
  update = mm(w, "UpdateUI", 0); quiet = mm(dd, "SetValueWithoutNotify", 1); refresh = mm(dd, "RefreshShownValue", 0); add = mm(lc, "Add", 1); fill = mm(lo, "Initialize", 2); blank = mm(lo, "InitializeEmpty", 0); parser = mm(cParser, "<GetRankedLeaderboard>b__0", 2); auto rt = il2::cls("UnityEngine", "RectTransform"); getSize = mm(rt, "get_sizeDelta", 0); setSize = mm(rt, "set_sizeDelta", 1); usable = mm(se, "set_interactable", 1); if (!il2::missing.empty()) return false;
  return hook(mm(w, "Awake", 0), (void*)hAwake, (void**)&oAwake, "LeaderboardUI.Awake") && hook(mm(w, "OnChangeUsersMode", 1), (void*)hChange, (void**)&oChange, "LeaderboardUI.OnChangeUsersMode") && hook(mm(w, "Open", 2), (void*)hOpenUi, (void**)&oOpenUi, "LeaderboardUI.Open") && hook(mm(w, "UpdateUsersRanked", 0), (void*)hRanked, (void**)&oRanked, "LeaderboardUI.UpdateUsersRanked") &&
    hook(mm(w, "<LoadRankedLeaderboard>b__100_0", 3), (void*)hGot, (void**)&oGot, "got ranked leaderboard") && hook(mm(w, "OnClickFirstSeason", 0), (void*)hFirst, (void**)&oFirst, "OnClickFirstSeason") && hook(mm(w, "OnClickPrevSeason", 0), (void*)hPrev, (void**)&oPrev, "OnClickPrevSeason") && hook(mm(w, "OnClickNextSeason", 0), (void*)hNext, (void**)&oNext, "OnClickNextSeason") &&
    hook(mm(w, "OnClickLastSeason", 0), (void*)hLast, (void**)&oLast, "OnClickLastSeason") && hook(mm(w, "OnClickUsersSeasonLabel", 0), (void*)hType, (void**)&oType, "OnClickUsersSeasonLabel") && hook(mm(it, "Initialize", 1), (void*)hRow, (void**)&oRow, "RankedLeaderboardUserItem.Initialize") && hook(mm(it, "OnClickSelect", 0), (void*)hClick, (void**)&oClick, "RankedLeaderboardUserItem.OnClickSelect") && hook(mm(it, "OnLongPressTooltip", 0), (void*)hHold, (void**)&oHold, "RankedLeaderboardUserItem.OnLongPressTooltip");
}
}
