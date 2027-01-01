#!/usr/bin/env python3
"""Abuse tests against a LOCAL test server: memory, disk, request mix-ups, board takeover, queue hogging.
usage: test_security.py PORT DATA_DIR SERVER_PID    (start the server with CBF_RATE=100 CBF_TRUST_PROXY=1; DATA_DIR needs one accepted run made on the 480 Hz grid)
Some tests fill the server on purpose. Never point this at a live server."""
import glob, gzip, http.client, json, os, socket, sqlite3, struct, sys, threading, time, uuid
PORT, DATA, PID = int(sys.argv[1]), sys.argv[2], sys.argv[3]; N = 0
def http_(m, path, body=None, token=None, ip=None):
    global N; N += 1
    c = http.client.HTTPConnection("127.0.0.1", PORT, timeout=60); hd = {"X-Forwarded-For": ip or f"10.1.{N // 250 % 250}.{N % 250}"}
    if token: hd["Authorization"] = "Bearer " + token
    try: c.request(m, path, body, hd); r = c.getresponse(); b = r.read()
    except OSError as e: return 0, {"error": repr(e)}
    finally: c.close()
    try: return r.status, json.loads(b)
    except ValueError: return r.status, b
def reg(name, **k): return http_("POST", "/v1/register", json.dumps({"name": name, "userId": uuid.uuid4().hex, **k}))[1].get("token")
part = lambda b: struct.pack("<I", len(b)) + b
GH = http_("GET", "/healthz")[1]["gameHash"]
d = sqlite3.connect(f"file:{DATA}/cbf.sqlite?mode=ro", uri=True); d.row_factory = sqlite3.Row
r = d.execute("select * from runs where status='accepted' and level_hash='none' order by created").fetchone()
EV = open(f"{DATA}/runs/{r['id']}.events", "rb").read(); REP = gzip.open(f"{DATA}/runs/{r['id']}.replay.gz").read(); L, V, MS, T = r["level"], r["version"], r["time"], r["ticks"]
def head(rid, level=L):
    b = bytearray(REP); b[9:45] = rid.encode(); b[46:46 + len(L)] = level.encode(); return bytes(b)
def upload(tok, ev=EV, lf=b"", level=L, pad=b"", js=None, rid=None, **k):
    i = rid or str(uuid.uuid4()); js = js or json.dumps(dict(runId=i, levelId=level, levelVersion=V, timeMs=MS, gameHash=GH, mod="1.4.2", name="t")).encode()
    return i, http_("POST", "/v1/runs", b"CBF1" + part(js) + part(ev) + part(head(i, level) + pad) + part(lf), tok, **k)
def verdict(tok, i, got, s=60):
    t0 = time.time()
    while got[0] == 200 and got[1]["status"] in ("queued", "running") and time.time() - t0 < s: time.sleep(0.1); got = http_("GET", "/v1/runs?runId=" + i, None, tok)
    return got
def proc(k): return int(next(l.split()[1] for l in open(f"/proc/{PID}/status") if l.startswith(k)))
fails = 0
def check(name, good, info=""):
    global fails; fails += not good; print("ok  " if good else "FAIL", name, "->", info, flush=True)
def variants():                                          # honest runs that are not copies
    e = [list(x) for x in struct.iter_unpack("<IHBB", EV[16:])]
    for i in range(len(e) - 1, 0, -1):
        for s in (8192, -8192):
            n = [x[:] for x in e]; n[i][1] += s
            if 0 <= n[i][1] < 65536 and all((a[0], a[1]) < (b[0], b[1]) for a, b in zip(n, n[1:])): yield EV[:16] + b"".join(struct.pack("<IHBB", *x) for x in n)
size = lambda: sum(os.path.getsize(f) for p in ("levels", "runs") for f in glob.glob(f"{DATA}/{p}/*"))
board = lambda: [x["id"] for x in http_("GET", f"/v1/leaderboard?levelId={L}&levelVersion={V}")[1]["runs"]]

# requests must not run into each other on a shared proxy connection
s = socket.create_connection(("127.0.0.1", PORT)); s.settimeout(3); inner = b"GET /healthz HTTP/1.1\r\nHost: x\r\n\r\n"
s.sendall(b"GET /v1/leaderboard?levelId=a&levelVersion=1 HTTP/1.1\r\nHost: x\r\nContent-Length: %d\r\n\r\n" % len(inner) + inner); got = b""
try:
    while (x := s.recv(65536)): got += x
except OSError: pass
check("a request hidden in another one is not answered", got.count(b"HTTP/1.1 ") == 1, f"{got.count(b'HTTP/1.1 ')} answers to 1 request")

# names: control characters, invisible and direction-changing characters
t = reg("a\x9b31m\u202eb\u200b\ud800c"); nm = sqlite3.connect(f"file:{DATA}/cbf.sqlite?mode=ro", uri=True).execute("select name from players order by id desc limit 1").fetchone()[0] if t else None
check("control and invisible characters in names", nm == "a31mbc", repr(nm))
check("name of only invisible characters", (reg("\u200b\u2060"), sqlite3.connect(f"file:{DATA}/cbf.sqlite?mode=ro", uri=True).execute("select name from players order by id desc limit 1").fetchone()[0])[1] == "Player")
check("deeply nested json", http_("POST", "/v1/register", "[" * 8000)[0] == 400)
A = reg("abuser")
check("run id that is a Windows device name", upload(A, js=json.dumps(dict(runId="CON", levelId=L, levelVersion=V, timeMs=MS, gameHash=GH, mod="1.4.2")).encode())[1][1].get("error") == "bad run data")
vs = variants(); i, g = upload(A, next(vs), pad=b"\0" * (5 << 20)); g = verdict(A, i, g); check("replay with 5 MB of junk at the end", g[0] != 200 or g[1]["status"] != "accepted", g[1].get("error") or g[1].get("status"))

# board takeover: three throwaway accounts send a made-up file for a built-in level
before = board(); junk = b"not a level " + os.urandom(8); won = 0
for n in range(3):
    tok = reg(f"sock{n}")
    for v in vs:
        i, g = upload(tok, v, junk); g = verdict(tok, i, g)
        if g[0] == 200 and g[1]["status"] == "accepted": won += 1; break
check("fake level files can not take over a leaderboard", set(before) <= set(board()), f"{won} fake runs accepted, board had {len(before)}, now {len(board())} of the same")

# disk: rejected runs must leave nothing behind
s0 = size(); B = reg("filler")
for n in range(3): i, g = upload(B, EV[:12] + b"\0\0\0\0", os.urandom(3 << 20)); verdict(B, i, g)
check("rejected runs leave no files", size() - s0 < 1 << 20, f"{(size() - s0) / 2**20:.1f} MB left after 3 rejected runs")

# queue: one player can not keep everyone else waiting
C = reg("hog"); res = [upload(C, EV[:12] + b"\0\0\0\0")[1][0] for _ in range(40)]; D = reg("honest"); t0 = time.time(); i, g = upload(D, EV[:12] + b"\0\0\0\0"); g = verdict(D, i, g, 100)
ahead = sqlite3.connect(f"file:{DATA}/cbf.sqlite?mode=ro", uri=True).execute("select count(*) from runs where status='queued'").fetchone()[0]
check("one player can not fill the queue", res.count(200) <= 12 and (ahead > 0 or time.time() - t0 < 10), f"{res.count(200)} of 40 queued, the next player waited {time.time() - t0:.1f} s, {ahead} of the hog's still waiting")

# slow uploads: 150 connections from 1 address that never finish
socks = []
for n in range(150):
    try: s = socket.create_connection(("127.0.0.1", PORT), timeout=5); s.sendall(b"POST /v1/runs HTTP/1.1\r\nHost: x\r\nX-Forwarded-For: 10.9.9.9\r\nAuthorization: Bearer " + A.encode() + b"\r\nContent-Length: 9000000\r\n\r\nCBF1"); socks.append(s)
    except OSError: break
time.sleep(1.5); th = proc("Threads"); ok = http_("GET", "/healthz")[0]; [s.close() for s in socks]
check("150 stuck uploads", th < 40 and ok == 200, f"{th} threads, others get {ok}"); time.sleep(0.5)

# memory: big uploads at once, and json that grows when it is read
m0 = proc("VmHWM"); bomb = b"[" + b"[]," * (8 << 20) + b"[]]"
i, g = upload(A, js=bomb); m1 = proc("VmHWM"); check("24 MB of json", m1 - m0 < 300 << 10, f"memory peak {m0 >> 10} -> {m1 >> 10} MB, answer {g[0]}")
open(f"/proc/{PID}/clear_refs", "w").write("5")        # resets the peak
ts = [threading.Thread(target=lambda: upload(A, lf=b"\0" * (7 << 20), pad=b"\0" * (15 << 20))) for _ in range(12)]; [x.start() for x in ts]; [x.join() for x in ts]
m2 = proc("VmHWM"); check("12 big uploads at once", m2 < 500 << 10, f"memory peak {m2 >> 10} MB"); check("the server still answers", http_("GET", "/healthz")[0] == 200)
print("FAILED:" if fails else "all good,", fails, "failures"); sys.exit(bool(fails))
