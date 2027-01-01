#!/usr/bin/env python3
"""Attack tests: takes accepted runs from a running test server and sends forged variants of them.
usage: test_server.py URL DATA_DIR    (DATA_DIR = the server's data folder, needs at least two accepted runs)"""
import gzip, http.client, json, os, sqlite3, struct, sys, time, uuid
from urllib.parse import urlparse
URL, DATA = urlparse(sys.argv[1]), sys.argv[2]
def http_(m, path, body=None, token=None):
    c = (http.client.HTTPSConnection if URL.scheme == "https" else http.client.HTTPConnection)(URL.hostname, URL.port, timeout=30); c.request(m, path, body, {"Authorization": "Bearer " + token} if token else {}); r = c.getresponse(); b = r.read(); c.close()
    try: return r.status, json.loads(b)
    except ValueError: return r.status, b
def reg(name): return http_("POST", "/v1/register", json.dumps({"name": name, "country": 5, "userId": uuid.uuid4().hex}))[1]["token"]
part = lambda b: struct.pack("<I", len(b)) + b
GH = http_("GET", "/healthz")[1]["gameHash"]
def send(tok, level, ver, ms, ev, rep, lf=b"", rid=None, gh=GH, mod="1.4.2"):
    rid = rid or str(uuid.uuid4()); js = json.dumps(dict(runId=rid, levelId=level, levelVersion=ver, timeMs=ms, gameHash=gh, mod=mod, name="t")).encode()
    s, j = http_("POST", "/v1/runs", b"CBF1" + part(js) + part(ev) + part(rep) + part(lf), tok); t0 = time.time()
    while s == 200 and j["status"] in ("queued", "running") and time.time() - t0 < 40: time.sleep(0.1); s, j = http_("GET", "/v1/runs?runId=" + rid, None, tok)
    return s, j
def head(rep, rid=None, ms=None):
    """rewrite the run id (same length) and the claimed time in the replay header"""
    b = bytearray(rep); assert b[8] == 36
    if rid: b[9:45] = rid.encode()
    p = 45; n = b[p]; p += 1 + n + 4
    if ms is not None: struct.pack_into("<q", b, p, ms)
    return bytes(b)
def events(ev): return [list(x) for x in struct.iter_unpack("<IHBB", ev[16:])]
def pack(l, ticks): return b"CBFE" + struct.pack("<III", 1, ticks, len(l)) + b"".join(struct.pack("<IHBB", *x) for x in l)

d = sqlite3.connect(f"file:{DATA}/cbf.sqlite?mode=ro", uri=True); d.row_factory = sqlite3.Row
rows = d.execute("select * from runs where status='accepted' order by created").fetchall(); r = rows[0]
ev = open(f"{DATA}/runs/{r['id']}.events", "rb").read(); rep = gzip.open(f"{DATA}/runs/{r['id']}.replay.gz").read(); L, V, MS, T = r["level"], r["version"], r["time"], r["ticks"]
A = reg("attacker"); fails = 0
def expect(name, got, ok):
    global fails; good = ok(got); fails += not good; print("ok  " if good else "FAIL", name, "->", got[0], got[1].get("status", ""), got[1].get("error", "") if isinstance(got[1], dict) else "")
rej = lambda g: g[0] != 200 or g[1]["status"] == "rejected"
acc = lambda g: g[0] == 200 and g[1]["status"] == "accepted"
def forged(evs, ms=MS, ticks=T, tok=A, **k): i = str(uuid.uuid4()); return send(tok, L, V, ms, pack(evs, ticks), head(rep, i, ms), rid=i, **k)
e = events(ev); inputs = [i for i, x in enumerate(e) if x[0] > 70]
def variant():                                           # an honest run that is not a copy: one input moved by one 480 Hz slot, with the same finish time
    for i in range(len(e) - 1, 0, -1):
        for d in (8192, -8192):
            n = [x[:] for x in e]; n[i][1] += d
            if 0 <= n[i][1] < 65536 and n[i][2] < 2 and all((a[0], a[1]) < (b[0], b[1]) for a, b in zip(n, n[1:])) and acc(forged(n)): return n
    sys.exit("no honest variant found")
nudge = variant()
expect("untouched copy of another player's run", forged(e), rej)
expect("claims a faster time than the replay gives", forged(nudge, ms=MS - 500), rej)
expect("claims 2 ms less", forged(nudge, ms=MS - 2), rej)
expect("one jump removed", forged([x for i, x in enumerate(e) if i not in inputs[4:6]]), rej)
expect("all inputs 5 ticks earlier", forged([[x[0] - 5 * (x[0] > 70), *x[1:]] for x in e]), rej)
expect("no inputs at all", forged([]), rej)
expect("fake respawn event", forged(sorted(nudge + [[300, 0, 2, 0]], key=lambda x: (x[0], x[2] != 2))), rej)
expect("events out of order", forged(nudge[::-1]), rej)
expect("17 inputs in one tick", forged([[100, i * 100 + 1, 1 - i % 2, 0] for i in range(17)]), rej)
expect("absurd tick count", forged(nudge, ticks=2**31), rej)
expect("wrong game version", forged(nudge, gh="0" * 64), rej)
expect("older mod version", forged(nudge, mod="1.4.1"), rej)
expect("input finer than 480 Hz", forged([x[:] if i else [x[0], x[1] + 5, *x[2:]] for i, x in enumerate(nudge)]), rej)
expect("reused run id of another player", send(A, L, V, MS, pack(nudge, T), rep, rid=r["id"]), rej)
o = rows[1]; oe = open(f"{DATA}/runs/{o['id']}.events", "rb").read(); i = str(uuid.uuid4())
expect("inputs of a different level", send(A, L, V, MS, oe, head(rep, i), rid=i), rej)
b = bytearray(head(rep, i := str(uuid.uuid4()))); [b.__setitem__(k, b[k] ^ 0x55) for k in range(4000, len(b), 997)]
expect("corrupted replay frames", send(A, L, V, MS, pack(nudge, T), bytes(b), rid=i), rej)
expect("cut off upload", http_("POST", "/v1/runs", b"CBF1\xff\xff\xff\x7f{}", A), rej)
expect("no account", http_("POST", "/v1/runs", b"CBF1", "nope"), lambda g: g[0] == 401)
expect("path in level id", http_("GET", "/v1/leaderboard?levelId=../../etc&levelVersion=1"), lambda g: g[0] == 400)
expect("path in replay id", http_("GET", "/v1/replay?runId=../cbf"), lambda g: g[0] == 404)
expect("CONTROL: a small honest change is still accepted", forged(nudge), acc)
s, j = http_("GET", f"/v1/leaderboard?levelId={L}&levelVersion={V}", None, A); print("board:", [(x["user"]["displayName"], x["time"]) for x in j["runs"]], "own position", j["position"])
s, b = http_("GET", "/v1/replay?runId=" + r["id"]); same = s == 200 and gzip.decompress(b) == rep; fails += not same; print("ok  " if same else "FAIL", "replay download")
print("FAILED:" if fails else "all good,", fails, "failures"); sys.exit(bool(fails))
