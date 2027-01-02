#!/usr/bin/env python3
"""Playerscore: the formula, who counts, the answers for the game, the admin command, and keeping the times of the normal leaderboard up to date. Starts its own server and a stand-in for ExoStats."""
import http.client, http.server, importlib.util, json, os, pathlib, sqlite3, subprocess, sys, tempfile, threading, time
T = pathlib.Path(tempfile.mkdtemp()); D, G = T / "data", T / "game"; G.mkdir(); (G / "GameAssembly.dll").write_bytes(b"x"); [(D / d).mkdir(parents=True) for d in ("runs", "levels", "jobs")]; S = pathlib.Path(__file__).resolve().parent.parent / "server"; sys.dont_write_bytecode = True
ENV = dict(CBF_DATA=str(D), CBF_GAME=str(G), CBF_MARKS=str(T / "marks.json"), PYTHONDONTWRITEBYTECODE="1"); os.environ.update(ENV); fails = 0
def check(name, ok, got=""):
    global fails; fails += not ok; print("ok  " if ok else "FAIL", name, "" if ok else got)
def write(**k): (T / "new").write_text(json.dumps({"levels": {n: dict(version=v, gen=g, name=n, wr=w, t150=t) for n, (v, g, w, t) in k.items()}})); os.replace(T / "new", T / "marks.json")
write(a=(1, 1, 6020, 6420), b=(2, 1, 7020, 7020), c=(1, 3, 8020, 8120))
spec = importlib.util.spec_from_file_location("srv", S / "cbf_server.py"); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); near = lambda x, y: abs(x - y) < .0006
# ---- the formula. The example and the cutoff are the ones on ExoStats
check("example: 984.375", near(m.level_score(6100, 6000, 6400), 984.375)); check("record 1000, place 150 937.5, 16 times as far 0, never less", [m.level_score(t, 6000, 6400) for t in (6000, 6400, 12400, 99999)] == [1000, 937.5, 0, 0])
check("cutoff of SS with 36 levels: 35888.49", m.tier(35888.50, 36) == "SS" and m.tier(35888.48, 36) == "S+"); check("no points: F", m.tier(0, 36) == "F"); check("place 150 level with the record: one step", near(m.level_score(6017, 6000, 6000), 937.5))
real = json.loads((S / "marks.json").read_text())["levels"]; check("list of levels", len(real) == 105 and {g: sum(x["gen"] == g for x in real.values()) for g in (1, 2, 3)} == {1: 39, 2: 30, 3: 36} and all(0 < x["wr"] <= x["t150"] for x in real.values()))
# ---- players
m.setup_db().close(); d = sqlite3.connect(D / "cbf.sqlite"); n = [0]
for i, (name, banned) in enumerate((("Ann", 0), ("Bob", 0), ("Cheat", 1), ("Dan", 0)), 1): d.execute("insert into players(id,name,token_hash,info,banned,created) values(?,?,?,'{\"country\": 5}',?,0)", (i, name, f"h{i}", banned)); d.execute("insert into tokens values(?,?,0)", (m.secret_hash(f"t{i}"), i))
def run(p, level, v, t, status="accepted", h="none"):
    n[0] += 1; d.execute("insert into runs(id,player,level,version,claimed,time,status,level_hash,events_hash,created) values(?,?,?,?,?,?,?,?,?,?)", (f"r{n[0]}", p, level, v, t, t, status, h, f"e{n[0]}", 1e9 + n[0])); d.execute("insert or ignore into levels values(?,?,?,0,?)", (level, v, h, n[0])); d.commit()
run(1, "a", 1, 6100); run(1, "b", 2, 6990); run(2, "a", 1, 6400); run(2, "b", 2, 7007); run(3, "a", 1, 100); run(4, "c", 1, 8000); run(4, "zzz", 1, 50); run(4, "a", 7, 50); run(2, "a", 1, 5000, "rejected"); run(4, "a", 1, 5000, "accepted", "f" * 32)
c = m.db(); s1 = m.scores(c, 1); by = {p["name"]: p for p in s1}
check("only verified runs on the right version and level file, nobody banned", [p["name"] for p in s1] == ["Ann", "Bob"], [(p["name"], p["score"]) for p in s1])
check("normal times count 20 ms faster: 6.100 against 6.000 and 6.400", near(by["Ann"]["parts"]["a"][2], 984.375), by["Ann"]["parts"]); check("a CBF time can be the record", by["Ann"]["parts"]["b"] == (6990, 6990, 1000))
check("Bob", near(by["Bob"]["score"], 937.5 + 1000 - 62.5 * 17 / 17), by["Bob"]["score"]); check("generations are apart", [p["name"] for p in m.scores(c, 3)] == ["Dan"] and m.scores(c, 2) == []); check("firsts", (by["Ann"]["firsts"], by["Bob"]["firsts"]) == (2, 0))
c.close()
# ---- what the game gets
class Game: game_hash, builds = "abc", {"abc": "windows"}
m.VALIDATOR = Game(); srv = m.Server(("127.0.0.1", 0), m.Handler); threading.Thread(target=srv.serve_forever, daemon=True).start()
def get(path, token=None): c = http.client.HTTPConnection("127.0.0.1", srv.server_port, timeout=10); c.request("GET", path, headers={"Authorization": "Bearer " + token} if token else {}); r = c.getresponse(); b = json.loads(r.read()); c.close(); return r.status, b
Q = "/v1/scores?generation=1"; s, b = get(Q, "t2"); r = b["leaderboard"]["users"]
check("board", s == 200 and [x["displayName"] for x in r] == ["Ann", "Bob"] and (b["position"], b["score"], b["generation"], b["generations"]) == (1, by_bob := round(by["Bob"]["score"], 3), 1, 2), b); check("row, as the game wants it", r[0] == dict(id="cbf-1", displayName="Ann", clubName="S+, 2/2 levels", country=5, playerIcon="default", skin="default", speedPoints=1984.375), r[0])
check("without a run there", (get(Q, "t4")[1]["position"], get(Q, "t4")[1]["score"]) == (-1, 0)); check("not logged in", get(Q)[1]["position"] == -1); check("a banned player is not in it", get(Q, "t3")[1]["position"] == -1)
check("no generation: the player's own", get("/v1/scores", "t4")[1]["generation"] == 3); check("no generation, nobody: the one with most runs", get("/v1/scores")[1]["generation"] == 1); check("generations that do not exist", [get("/v1/scores?generation=" + g)[0] for g in ("2", "9", "x", "-1", "1;")] == [404] * 5); check("no user ids", "user_id" not in json.dumps(b) and "token" not in json.dumps(b))
s, b = get(Q + "&player=2"); u = b["leaderboard"]["users"]; check("breakdown of a player", s == 200 and (b["position"], b["score"]) == (1, by_bob) and [(x["id"], x["displayName"], x["clubName"]) for x in u] == [("level-a", "a", "6.400, record 6.000"), ("level-b", "b", "7.007, record 6.990")] and near(sum(x["speedPoints"] for x in u), by_bob), b)
check("breakdown: the record, and levels without a run", [x["clubName"] for x in get(Q + "&player=1")[1]["leaderboard"]["users"]] == ["6.100, record 6.000", "6.990, the record"] and get("/v1/scores?generation=3&player=4")[1]["leaderboard"]["users"][0]["clubName"] == "8.000, the record"); check("breakdown of nobody, a banned player, nonsense", [get(Q + "&player=" + x)[0] for x in ("99", "3", "4", "x", "")] == [404, 404, 404, 404, 200])
run(2, "a", 1, 6000); u = get(Q)[1]["leaderboard"]["users"]; check("a new run counts at once, and only the best one on a level", u[0]["displayName"] == "Ann" and near(u[1]["speedPoints"], 1937.5), u)
# ---- admin
def admin(*a): r = subprocess.run([sys.executable, str(S / "cbf_server.py"), *a], env=dict(os.environ, **ENV), capture_output=True, text=True); return r.stdout + r.stderr
o = admin("scores"); check("admin: all", "Generation 1\n  1.   1984.375  S+   2/2 levels" in o and "Generation 3" in o and "Cheat" not in o, o); o = admin("scores", "1", "2"); check("admin: one player", "Bob" in o and "record   6.000" in o, o)
# ---- keeping the times up to date
K = list(real); X, Y = K[0], K[1]; ask = []; mode = [""]
class Site(http.server.BaseHTTPRequestHandler):
    def log_message(s, *a): pass
    def do_GET(s):
        ask.append(s.path); l = s.path.split("/")[2] if s.path.startswith("/level/") else None
        if mode[0] == "down" or (mode[0] == "busy" and l): s.send_response(503); s.end_headers(); return
        t = lambda n, ms: f"<a id={n} data-runid=x href='/country/JP'>JP</a> <span style=\"color:#090\">Y</span>  {ms / 1000:.3f}s <span title='x'>x</span>"
        if l: w = real[l]["wr"] - (7 if l == X else 0); b = "changed" if mode[0] == "odd" else t(1, w) + t(15, w + 1) + t(150, real[l]["t150"] + 3) + t(1500, 99999)
        else: b = "".join(f"<a href='/level/{k}/v{x['version']}'>{x['name']}</a> WR {(x['wr'] - (5 if k == Y else 0)) / 1000:.3f} by <a>x</a><br>" for k, x in real.items()) if mode[0] != "odd" else "new design"
        s.send_response(200); s.end_headers(); s.wfile.write(b.encode())
site = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Site); threading.Thread(target=site.serve_forever, daemon=True).start(); F = T / "up" / "marks.json"; F.parent.mkdir()
def update(n): ask.clear(); r = subprocess.run([sys.executable, str(S / "cbf_marks.py"), str(F), str(n)], env=dict(os.environ, CBF_MARKS_SITE=f"http://127.0.0.1:{site.server_port}", CBF_MARKS_PAUSE="0"), capture_output=True, text=True); return r.returncode, r.stdout + r.stderr
L = lambda: json.loads(F.read_text())["levels"]
r = update(1); check("first time: front page and one level", r[0] == 0 and len(ask) == 2 and L()[X]["wr"] == real[X]["wr"] - 7 and L()[X]["t150"] == real[X]["t150"] + 3, (r, ask)); check("a record from the front page", L()[Y]["wr"] == real[Y]["wr"] - 5 and L()[Y]["t150"] == real[Y]["t150"])
update(60); first = set(ask); update(60); check("the oldest pages first, all levels after a while", len(first | set(ask)) == 106 and all(x.get("read") for x in L().values()), len(first | set(ask)))
before = L(); mode[0] = "down"; r = update(3); check("site not reachable: nothing changes", r[0] != 0 and L() == before, r); mode[0] = "odd"; r = update(3); check("site looks different: times stay", r[0] == 1 and {k: (x["wr"], x["t150"]) for k, x in L().items()} == {k: (x["wr"], x["t150"]) for k, x in before.items()}, r)
mode[0] = "busy"; r = update(9); check("site is busy: stops at once", r[0] == 0 and len(ask) == 2, (r, ask)); os.environ["CBF_MARKS"] = m.CFG["marks"] = str(F); check("the server reads the new file by itself", m.marks()[X]["t150"] == real[X]["t150"] + 3); F.write_text("{broken"); check("broken file: the list that came with the server", m.marks()[X]["t150"] == real[X]["t150"])
print("FAILED" if fails else "all good", fails); sys.exit(fails > 0)
