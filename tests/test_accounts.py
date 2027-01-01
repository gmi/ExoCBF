#!/usr/bin/env python3
"""Accounts that belong to users of the game: old accounts, several devices, requests, and attempts to get into the account of somebody else. Starts its own server with a stand-in for the game, so nothing else is needed."""
import contextlib, hashlib, http.client, importlib.util, io, json, os, pathlib, random, re, sqlite3, struct, subprocess, sys, tempfile, threading, time, uuid
T = pathlib.Path(tempfile.mkdtemp()); D, G = T / "data", T / "game"; D.mkdir(); G.mkdir(); (G / "GameAssembly.dll").write_bytes(b"x"); SRC = pathlib.Path(__file__).resolve().parent.parent / "server/cbf_server.py"; sys.dont_write_bytecode = True
ENV = dict(CBF_DATA=str(D), CBF_GAME=str(G), CBF_SIM=str(T / "sim"), CBF_TRUST_PROXY="1", CBF_RATE="1", PYTHONDONTWRITEBYTECODE="1"); os.environ.update(ENV)
sha = lambda t: hashlib.sha256(t.encode()).hexdigest(); now = time.time(); L = "level-1"; fails = count = 0
# ---- a database as version 1.5.6 left it: 6 accounts, all with runs, number 6 is banned
o = sqlite3.connect(D / "cbf.sqlite"); o.executescript("""create table players(id integer primary key, name text not null, token_hash text not null unique, info text not null, banned integer not null default 0, created real not null);
create table runs(id text primary key, player integer not null references players(id), level text not null, version integer not null, claimed integer not null, time integer, status text not null, error text, level_hash text not null, events_hash text not null, ticks integer, inputs integer, details text, created real not null);
create index runs_board on runs(level, version, status, time);
create table news(id integer primary key autoincrement, run text not null, level text not null, version integer not null, level_name text not null, player text not null, time integer not null, rank integer not null, best integer, created real not null);
create table levels(level text not null, version integer not null, hash text not null, pinned integer not null default 0, first_seen real not null, primary key(level, version, hash));
alter table runs add column tries integer not null default 0; alter table runs add column client text not null default ''; alter table runs add column level_name text not null default ''; alter table players add column seen real not null default 0;""")
for i in range(1, 7):
    o.execute("insert into players values(?,?,?,?,?,?,0)", (i, f"Old {i}", sha(f"old-token-{i}"), '{"country": 5}', i == 6, now - 1000))
    for l, t in ((L, 5000 + i), ("level-2", 7000 - i)): o.execute("insert into runs(id,player,level,version,claimed,time,status,level_hash,events_hash,ticks,inputs,created) values(?,?,?,1,?,?,'accepted','none',?,300,4,?)", (str(uuid.uuid4()), i, l, t, t, f"e{i}{l}", now - 900 + i))
for l in (L, "level-2"): o.execute("insert into levels values(?,1,'none',0,0)", (l,))
o.commit(); o.close()
spec = importlib.util.spec_from_file_location("srv", SRC); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); [(D / d).mkdir(exist_ok=True) for d in ("runs", "levels", "jobs")]
class Game:
    game_hash = "abc"; builds = {"abc": "windows"}; gate = threading.Event(); gate.set()
    def alive(s): return True
    def stop(s): pass
    def idle(s): pass
    def replay(s, i, l, v, claimed, *a): Game.gate.wait(20); return dict(time=claimed), dict(loaded=True)
m.VALIDATOR = Game(); m.setup_db().close(); m.setup_db().close(); m.WORKER = m.Worker(m.VALIDATOR); m.WORKER.start(); srv = m.Server(("127.0.0.1", 0), m.Handler); threading.Thread(target=srv.serve_forever, daemon=True).start(); PORT = srv.server_port; log = io.StringIO(); n = [0]
def sql(q, *a):
    c = sqlite3.connect(D / "cbf.sqlite", timeout=20)
    try: r = c.execute(q, a).fetchall(); c.commit(); return r
    finally: c.close()
SEEN = []                                                # every answer of the server, to look for user ids in them
def req(method, path, body=None, token=None, ip=None):
    n[0] += 1; h = {"X-Forwarded-For": ip or f"10.{n[0] // 62500}.{n[0] // 250 % 250}.{n[0] % 250}"}
    if token: h["Authorization"] = "Bearer " + token
    c = http.client.HTTPConnection("127.0.0.1", PORT, timeout=40); c.request(method, path, body, h); r = c.getresponse(); b = r.read(); c.close(); SEEN.append((path, b)); return r.status, json.loads(b)
def reg(uid=None, token=None, ticket=None, ip=None, name="Tester", **k):
    j = dict(name=name, country=5, mod="1.5.7", system="linux", **k); j.update({a: b for a, b in (("userId", uid), ("ticket", ticket)) if b is not None}); return req("POST", "/v1/register", json.dumps(j), token, ip)
def upload(token, uid=None, ms=6000, level=L, mod="1.5.7", wait=True, rid=None, **k):
    rid = rid or str(uuid.uuid4()); s = lambda t: bytes([len(t)]) + t.encode(); part = lambda b: struct.pack("<I", len(b)) + b; ticks = ms * 60 // 1000
    ev = b"CBFE" + struct.pack("<III", 1, ticks, 6) + b"".join(struct.pack("<IHBB", t, random.randrange(8) * 8192, 1 - i % 2, 0) for i, t in enumerate(sorted(random.sample(range(ticks), 6)))); rep = b"NYA~" + struct.pack("<i", 20) + s(rid) + s(level) + struct.pack("<iqiqd", 1, ms, 0, 0, ms / 1000)
    j = dict(runId=rid, levelId=level, levelVersion=1, timeMs=ms, mod=mod, gameHash="abc", name=k.pop("name", "Tester"), **k); j.update({} if uid is None else {"userId": uid}); a = req("POST", "/v1/runs", b"CBF1" + part(json.dumps(j).encode()) + part(ev) + part(rep) + part(b""), token); e = time.time() + 15
    while wait and a[0] == 200 and a[1]["status"] in ("queued", "running") and time.time() < e: time.sleep(.03); a = req("GET", "/v1/runs?runId=" + rid, None, token)
    return a[0], dict(a[1], id=rid)
def admin(*a): r = subprocess.run([sys.executable, str(SRC), *map(str, a)], env=dict(os.environ, **ENV), capture_output=True, text=True); return r.stdout + r.stderr
def new(): return uuid.uuid4().hex[:28]
def player(uid): r = sql("select id from players where user_id=?", uid); return r[0][0] if r else None
def board(level=L, token=None): return req("GET", f"/v1/leaderboard?levelId={level}&levelVersion=1", None, token)[1]
good = lambda a: a[0] == 200 and a[1].get("status") == "accepted"
waits = lambda a: a[0] == 202 and re.fullmatch("[A-Z2-9]{6}", a[1].get("code", "")) is not None and "token" not in a[1]

with contextlib.redirect_stdout(io.StringIO()) as quiet:
    def say(*a, **k): print(*a, **k, file=sys.__stdout__)
    def ok(what, c, info=""):
        global fails, count; count += 1; fails += not c; say("ok  " if c else "FAIL", what, "" if c else f"-> {info}", flush=True)
    say("---- old accounts"); b = board()
    ok("all 6 old accounts are there, and the 5 that are not banned are on the board", sql("select count(*) from players")[0][0] == 6 and [r["user"]["id"] for r in b["runs"]] == [f"cbf-{i}" for i in range(1, 6)], b)
    ok("old tokens open their accounts", [board(token=f"old-token-{i}")["position"] for i in range(1, 6)] == [0, 1, 2, 3, 4]); ok("the migration can run again", sql("select count(*) from tokens")[0][0] == 6)
    for v in ("1.4.2", "1.5.0", "1.5.6"): a = upload("old-token-1", None, 4990 - int(v[-1]), mod=v); ok(f"mod {v} without an id: the account works as before", good(a), a)
    ok("and it is still tied to nobody", sql("select user_id from players where id=1")[0][0] is None)
    X1, X2, X3 = new(), new(), new(); a = reg(X1, "old-token-1"); ok("known token names an id: the same account, the same token", a[0] == 200 and a[1]["playerId"] == 1 and a[1]["token"] == "old-token-1" and not a[1]["keepOld"] and player(X1) == 1, a)
    a = upload("old-token-2", X2, 4900); ok("an upload with an id ties the account too, and keeps its runs", good(a) and player(X2) == 2 and sql("select count(*) from runs where player=2")[0][0] == 3, a)
    a = upload("old-token-2", None, 4890, mod="1.5.6"); ok("an older mod can still use the account after that", good(a), a)
    a = reg(new(), "old-token-6"); ok("banned old account: refused, and the ban stays with the user", a[0] == 403 and sql("select user_id from players where id=6")[0][0], a); a = reg(sql("select user_id from players where id=6")[0][0]); ok("without the token the banned user gets no new account", waits(a), a)
    a = reg(None); ok("old mod without an account: told to update", a[0] == 400 and "update the mod" in a[1]["error"] and "1.5.7" in a[1]["error"], a); ok("empty id: the same", reg("")[0] == 400)

    say("---- new accounts and a second device"); U = new(); a = reg(U, name="Same Name"); t1 = a[1].get("token"); ok("first device: account and token", a[0] == 200 and len(t1) > 40, a); r1 = upload(t1, U, 4500, name="Same Name"); ok("its run counts", good(r1) and r1[1]["rank"] == 1, r1)
    a = reg(U); code, tick = a[1].get("code"), a[1].get("ticket"); ok("second device: a code, no token", waits(a), a); ok("the ticket is not a token yet", upload(tick, U, 4400)[0] == 401)
    ok("it gets the same code when it asks again", [reg(U, ticket=tick)[1].get("code") for _ in range(15)] == [code] * 15 and sql("select count(*) from requests where user_id=?", U)[0][0] == 1)
    a = admin("requests"); ok("the owner sees id, name, code, system and account", all(x in a for x in (U, code, "Tester", "linux", "Same Name")), a)
    ok("wrong code", "no such request" in admin("allow", "AAAAAA")); a = admin("allow", code.lower()); ok("allowed", "done" in a, a)
    a = reg(U, ticket=tick); t2 = a[1].get("token"); ok("then it has its own token for the same account", a[0] == 200 and t2 and t2 != t1 and a[1]["playerId"] == player(U), a); r2 = upload(t2, U, 4400); ok("the waiting run is sent", good(r2), r2); ok("the first device still works", good(upload(t1, U, 4390)))
    ok("one run of them counts", len([r for r in board()["runs"] if r["user"]["id"] == f"cbf-{player(U)}"]) == 1); ok("the code works only once", "no such request" in admin("allow", code))
    a = reg(U); d = a[1]; admin("deny", d["code"]); a = reg(U, ticket=d["ticket"]); ok("denied: told so, no new request", a[0] == 403 and "did not allow" in a[1]["error"] and "no such request" in admin("allow", d["code"]), a)
    a = reg(U); d = a[1]; sql("update requests set created=created-8*86400 where code=?", d["code"]); ok("a request is gone after 7 days", d["code"] not in admin("requests") and "no such request" in admin("allow", d["code"])); a = reg(U, ticket=d["ticket"]); ok("the device gets a new code then", waits(a) and a[1]["code"] != d["code"], a)

    say("---- two accounts of one player"); O, t3 = new(), None; a = reg(O); t3 = a[1]["token"]; upload(t3, O, 4700); upload(t3, O, 9000, "level-3"); a = reg(O, "old-token-3"); k = a[1]; ok("old token, but the id has another account: not joined, a request", waits(a) and player(O) != 3 and sql("select count(*) from players where id=3")[0][0] == 1, a)
    ok("the owner sees that the device has an old account", "account 3 (Old 3)" in admin("requests")); admin("allow", k["code"]); before = sql("select count(*) from runs")[0][0]; a = reg(O, "old-token-3", k["ticket"]); ok("allowed: both tokens are shown, so the accounts are joined", a[0] == 200 and a[1]["playerId"] == player(O) and not sql("select 1 from players where id=3"), a)
    ok("no run is lost", sql("select count(*) from runs")[0][0] == before and sql("select count(*) from runs where player=?", player(O))[0][0] == 4); ok("one best run on each level", sorted(sql("select level,time from runs where player=? and status='accepted'", player(O))) == [(L, 4700), ("level-2", 6997), ("level-3", 9000)], sql("select level,time,status from runs where player=?", player(O)))
    ok("all three tokens open the joined account", [board(token=t)["position"] >= 0 for t in ("old-token-3", t3, k["ticket"])] == [True] * 3)
    O2 = new(); t4 = reg(O2)[1]["token"]; a = reg(O2, "old-token-4", t4); ok("both tokens from the start: joined at once", a[0] == 200 and a[1]["playerId"] == player(O2) and not sql("select 1 from players where id=4"), a)
    a = reg(U, t4, t1); ok("accounts of two users are never joined, even with both tokens", a[0] == 200 and a[1]["playerId"] == player(U) and a[1]["keepOld"] and player(O2), a)
    Game.gate.clear(); Q = new(); t5 = reg(Q)[1]["token"]; upload(t5, Q, 4800); r = upload("old-token-5", None, 4600, mod="1.5.6", wait=False); time.sleep(.3); a = reg(Q, "old-token-5", t5); Game.gate.set(); e = time.time() + 15
    while sql("select count(*) from runs where status in ('queued','running')")[0][0] and time.time() < e: time.sleep(.05)
    time.sleep(.2); ok("joined while a run is being checked: the run ends in the joined account", a[0] == 200 and sql("select time from runs where player=? and level=? and status='accepted'", player(Q), L) == [(4600,)], sql("select time,status from runs where player=? and level=?", player(Q), L))

    say("---- another user on the same device"); V = new(); a = upload(t1, V, 4000); ok("token of one user with the id of another: refused", a[0] == 409 and not player(V), a); a = reg(V, t1); ok("the other user gets an own account, and the device keeps the first token", a[0] == 200 and a[1]["token"] != t1 and a[1]["keepOld"] and player(V) != player(U), a)
    A, B = new(), new(); a, b = reg(A, name="Twin"), reg(B, name="Twin"); tA = a[1]["token"]; upload(a[1]["token"], A, 4300, name="Twin"); upload(b[1]["token"], B, 4310, name="Twin"); x = admin("players"); ok("same name, two users: two accounts, and the owner's list shows the ids", len([r for r in board()["runs"] if r["user"]["displayName"] == "Twin"]) == 2 and A in x and B in x, x)

    say("---- attacks"); before = (sql("select count(*) from tokens where player=?", player(U)), sql("select time from runs where player=? and status='accepted'", player(U)))
    evil = reg(new())[1]["token"]; a = [reg(U), reg(U, evil), reg(U, "x" * 50), reg(U, ticket="y" * 50), reg(U, ticket=evil), reg(U, ticket=sha(t1)), reg(U, ticket=["a"]), reg(U, ticket="t" * 7000)]; ok("claiming an id that has an account: only ever a request", all(waits(x) for x in a), a)
    ok("the own token does not open the account of another id", upload(evil, U, 3000)[0] == 409 and reg(U, evil, a[0][1]["ticket"])[0] == 202); ok("nothing changed for the player", before == (sql("select count(*) from tokens where player=?", player(U)), sql("select time from runs where player=? and status='accepted'", player(U))))
    ok("a ticket works only for the id it was made for", reg(A, ticket=a[0][1]["ticket"])[1].get("code") != a[0][1]["code"]); c = a[0][1]["code"]; x = [reg(U, ticket=c), reg(U, c), upload(c, U, 3000), reg(U, code=c)]; ok("the code opens nothing", all(q[0] in (202, 401) and "token" not in q[1] for q in x), x)
    ok("there is no address to answer or list requests", [req(w, p)[0] for w, p in (("GET", "/v1/requests"), ("POST", "/v1/allow"), ("GET", "/v1/register"))] == [404] * 3); ok("the hash from the database is not a token", upload(sha(t1), U, 3000)[0] == 401)
    a = [reg(x) for x in ("a" * 129, "a" * 7000, "a b", "a\n", "a=b", "<b>", "ä", "\u202e", "../../x", "'; drop table players;--", ["a"], {"a": 1}, 5, True, "a\0")]; ok("strange and very long ids are refused", all(x[0] == 400 for x in a), a); ok("the same in an upload", all(upload(evil, x, 3000)[0] == 400 for x in ("a" * 129, "a b", "", ["a"], 7))); ok("more than 8 KB", reg("a" * 9000)[0] == 413); ok("the longest allowed id", reg("z" * 128)[0] == 200)
    u = "AbC" + new()[:20]; ok("big and small letters are different users", reg(u)[0] == 200 and reg(u.lower())[0] == 200 and player(u) != player(u.lower()))
    x = [reg(U, ip="9.9.9.9")[0] for _ in range(7)]; ok("one address: 5 requests a day", x == [202] * 5 + [429] * 2, x); x = [reg(new(), ip="9.9.9.8")[0] for _ in range(12)]; ok("one address: 10 new accounts an hour", x == [200] * 10 + [429] * 2, x); x = [reg(None, ip="9.9.9.7")[0] for _ in range(12)]; ok("registrations without an id are limited as well", x == [400] * 10 + [429] * 2, x)
    w = reg(U)[1]; left = m.MAX_ASK - sql("select count(*) from requests where denied=0")[0][0]; x = [reg(U)[0] for _ in range(left + 3)]; ok("200 open requests in total", x == [202] * left + [503] * 3, (left, x[-5:])); ok("new players are not affected by that", reg(new())[0] == 200); ok("a device that waits already still gets its code", reg(U, ticket=w["ticket"])[1].get("code") == w["code"]); sql("delete from requests")
    R, out = new(), []; ts = [threading.Thread(target=lambda: out.append(reg(R))) for _ in range(20)]; [q.start() for q in ts]; [q.join() for q in ts]; ok("20 registrations of one id at once: one account", sorted(q[0] for q in out) == [200] + [202] * 19 and len(sql("select 1 from players where user_id=?", R)) == 1, sorted(q[0] for q in out))
    R, out = new(), []; olds = [f"race-{i}" for i in range(6)]
    for i, t in enumerate(olds): sql("insert into players(id,name,token_hash,info,created) values(?,?,?,'{}',?)", 900 + i, t, sha(t), now)
    m.setup_db().close(); ts = [threading.Thread(target=lambda t=t: out.append(upload(t, R, 5500, wait=False))) for t in olds]; [q.start() for q in ts]; [q.join() for q in ts]; ok("6 old accounts name one id at once: one gets it", sorted(q[0] for q in out) == [200] + [409] * 5, out)

    say("---- ban, logout, privacy"); admin("ban", player(A)); ok("ban: no upload, no new account, not on the board", upload(tA, A, 3000)[0] == 403 and waits(reg(A)) and not any(r["user"]["id"] == f"cbf-{player(A)}" for r in board()["runs"])); a = reg(A); ok("the owner sees in the request that the account is banned", "BANNED" in admin("requests"), a)
    admin("allow", a[1]["code"]); ok("an allowed device of a banned account stays banned", reg(A, ticket=a[1]["ticket"])[0] == 403 and upload(a[1]["ticket"], A, 3000)[0] == 403); a = admin("logout", player(U)); m.setup_db().close()
    ok("logout: no device can use the account, also after a restart", "done" in a and [upload(t, U, 3000)[0] for t in (t1, t2)] == [401, 401] and player(U)); a = reg(U); ok("its runs stay, and a device can be allowed again", waits(a) and "done" in admin("allow", a[1]["code"]) and good(upload(a[1]["ticket"], U, 3900)))
    ids = [r[0] for r in sql("select user_id from players where user_id is not null") if len(r[0]) > 12]; leaks = [(p, i, b[:200]) for p, b in SEEN for i in ids if i.encode() in b]; ok("no user id in any answer of the server", len(ids) > 20 and len(SEEN) > 300 and not leaks, (len(ids), len(SEEN), leaks[:3])); text = quiet.getvalue(); ok("no user id and no token in the log", "request " in text and not [i for i in ids if i in text] and t1 not in text and tick not in text)
    dump = "\n".join(str(r) for t in ("players", "tokens", "requests", "runs", "news") for r in sql("select * from " + t)); ok("no token or ticket in the database, only hashes", not [t for t in (t1, t2, t3, t5, tick, "old-token-1") if t in dump]); ok("the board names players by number", all(re.fullmatch(r"cbf-\d+", r["user"]["id"]) for r in board()["runs"])); ok("the tracker still gets its notes", sql("select count(*) from news")[0][0] > 5)
    ok("no error in the server", "request error" not in text and "validator error" not in text, text[-600:])
print(f"{'FAILED:' if fails else 'all good,'} {fails} failures in {count} checks"); sys.exit(bool(fails))
