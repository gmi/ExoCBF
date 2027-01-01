#!/usr/bin/env python3
"""Community levels: sends an accepted run again as a run on an unknown level, together with the level file, like the mod does for levels the game downloaded.
usage: test_community.py URL DATA_DIR LEVEL_FILE OTHER_LEVEL_FILE    LEVEL_FILE: the level of an accepted run in DATA_DIR as the game saves it (levels/local/ID.level)"""
import gzip, http.client, json, os, sqlite3, struct, sys, time, uuid
from urllib.parse import urlparse
U, DATA = urlparse(sys.argv[1]), sys.argv[2]; good, other = (open(f, "rb").read() for f in sys.argv[3:5]); L = os.path.basename(sys.argv[3]).split(".")[0]; fails = 0
def http_(m, p, b=None, t=None):
    c = http.client.HTTPConnection(U.hostname, U.port, timeout=60); c.request(m, p, b, {"Authorization": "Bearer " + t} if t else {}); r = c.getresponse(); d = r.read(); c.close(); return r.status, json.loads(d)
part = lambda b: struct.pack("<I", len(b)) + bytes(b); GH = http_("GET", "/healthz")[1]["gameHash"]
r = sqlite3.connect(f"file:{DATA}/cbf.sqlite?mode=ro", uri=True).execute("select id,time from runs where level=? and status='accepted' and level_hash='none'", (L,)).fetchone(); EV = open(f"{DATA}/runs/{r[0]}.events", "rb").read(); REP = gzip.open(f"{DATA}/runs/{r[0]}.replay.gz").read()
def send(level, lf, name="c"):
    t = http_("POST", "/v1/register", json.dumps({"name": name, "userId": uuid.uuid4().hex}))[1]["token"]; i = str(uuid.uuid4()); b = bytearray(REP); b[9:45] = i.encode(); b[46:82] = level.encode()
    g = http_("POST", "/v1/runs", b"CBF1" + part(json.dumps(dict(runId=i, levelId=level, levelVersion=1, timeMs=r[1], gameHash=GH, mod="1.5.1", name=name)).encode()) + part(EV) + part(b) + part(lf), t); t0 = time.time()
    while g[0] == 200 and g[1]["status"] in ("queued", "running") and time.time() - t0 < 60: time.sleep(.2); g = http_("GET", "/v1/runs?runId=" + i, None, t)
    return g[1].get("status"), g[1].get("error", ""), g[1].get("rank")
def check(n, ok, info): global fails; fails += not ok; print("ok  " if ok else "FAIL", n, "->", *info)
new = str(uuid.uuid4()); a = send(new, good); check("run on a community level", a[0] == "accepted" and a[2] == 1, a)
a = send(str(uuid.uuid4()), other); check("with the file of another level", a[0] == "rejected", a); a = send(str(uuid.uuid4()), b""); check("without the level file", a[0] == "rejected", a)
a = send(str(uuid.uuid4()), b"not a level"); check("broken level file", a[0] == "rejected", a); a = send(str(uuid.uuid4()), good[:len(good) // 2]); check("half a level file", a[0] == "rejected", a)
b = http_("GET", f"/v1/leaderboard?levelId={new}&levelVersion=1")[1]; check("it is on that level's leaderboard", len(b["runs"]) == 1, [len(b["runs"]), "run"]); a = send(str(uuid.uuid4()), good); check("the server still works afterwards", a[0] == "accepted", a)
print("FAILED:" if fails else "all good,", fails, "failures"); sys.exit(bool(fails))
