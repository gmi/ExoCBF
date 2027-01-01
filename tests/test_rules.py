#!/usr/bin/env python3
"""Checks server rules that need no game: which level file counts, crash loops, address limits, updating an old database, storage limit."""
import os, sys, tempfile, time
T = tempfile.TemporaryDirectory(); G = T.name + "/game"; os.makedirs(G); open(G + "/GameAssembly.dll", "wb").write(b"x")
os.environ.update(CBF_DATA=T.name, CBF_GAME=G); sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)) + "/../server")
import cbf_server as s
fails = 0
def check(name, good, info=""):
    global fails; fails += not good; print("ok  " if good else "FAIL", name, info)
for d in ("runs", "levels", "jobs"): os.makedirs(f"{T.name}/{d}")
c = s.db(); c.executescript(s.SCHEMA); c.execute("insert into players(id,name,token_hash,info,created) values(1,'a','a','{}',0),(2,'b','b','{}',0),(3,'c','c','{}',0),(4,'d','d','{}',0)"); c = s.setup_db(); s.setup_db()
check("old database gets the new column", "tries" in [r["name"] for r in c.execute("pragma table_info(runs)")])
n = 0
def run(player, level, h, status="accepted", tries=0):
    global n; n += 1; c.execute("insert or ignore into levels values(?,1,?,0,?)", (level, h, n)); c.execute("insert into runs(id,player,level,version,claimed,time,status,level_hash,events_hash,created,tries) values(?,?,?,1,1,1,?,?,'',?,?)", (f"r{n}", player, level, status, h, n, tries)); return f"r{n}"
run(1, "L", "real"); [run(p, "L", "fake") for p in (2, 3, 4)]
check("community level: more accounts do not take it over", s.canonical(c, "L", 1) == "real")
run(2, "M", "fake"); run(1, "M", "none"); check("built-in level: the game's own file wins even when it came later", s.canonical(c, "M", 1) == "none")
run(2, "N", "fake", "rejected"); run(1, "N", "real"); check("a file without a verified run does not count", s.canonical(c, "N", 1) == "real")
c.execute("update levels set pinned=1 where level='L' and hash='fake'"); check("the admin's choice comes first", s.canonical(c, "L", 1) == "fake")
class H:
    headers = {}; client_address = ("1.2.3.4", 1)
def ip(a): s.CFG["trust_proxy"] = "1"; H.headers = {"X-Forwarded-For": a}; return s.Handler.ip(H)
check("IPv6 addresses count per network", ip("2001:db8:1:2::1") == ip("2001:db8:1:2:ffff::9") != ip("2001:db8:1:3::1")); check("IPv4 addresses count one by one", ip("9.9.9.9, 1.1.1.1") == "1.1.1.1" and ip("::ffff:1.1.1.1") == "1.1.1.1")
class V:                                                 # stands in for the game
    def idle(self): pass
    def stop(self): pass
    def replay(self, *a): done.append(a[0]); return {"time": 1}, {"loaded": 1}
done = []; c.execute("delete from runs"); 
def files(i): open(f"{T.name}/runs/{i}.events", "wb").write(b""); open(f"{T.name}/runs/{i}.replay.gz", "wb").write(s.gzip.compress(b""))
bad, once = run(1, "P", "none", "running", 2), run(1, "P", "none", "running", 1); hog = [run(2, "Q", "none", "queued") for _ in range(4)]; fair = run(3, "Q", "none", "queued"); c.execute("update runs set created=created+?, ticks=60", (time.time() - 100,)); [files(r["id"]) for r in c.execute("select id from runs")]
s.Worker(V()).start(); t0 = time.time()
while c.execute("select count(*) from runs where status in ('queued','running')").fetchone()[0] and time.time() - t0 < 10: time.sleep(0.02)
check("a run that took the server down twice is given up", c.execute("select status from runs where id=?", (bad,)).fetchone()[0] == "failed" and bad not in done); check("a run interrupted once is replayed", once in done)
check("players take turns", done.index(fair) <= 2, str(done))
check("storage limit", not s.storage_full() and (s.CFG.update(max_disk_mb="0"), open(T.name + "/levels/x", "wb").write(b"x"), s.storage_full())[2])
print("FAILED:" if fails else "all good,", fails, "failures"); sys.exit(bool(fails))
