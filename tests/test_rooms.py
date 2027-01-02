#!/usr/bin/env python3
"""The room service of advanced levels: matching, messages, shared variables, saves, text, limits, bad input. With the program for server scripts and its test level also those.
usage: test_rooms.py [EXOROOM LEVEL]      LEVEL: made by sim/room/test_level.py (both are not part of this repository; without them only the rest is tested)"""
import asyncio, base64, hashlib, json, os, pathlib, signal, sqlite3, struct, subprocess, sys, tempfile, time
T = pathlib.Path(tempfile.mkdtemp()); D, R = T / "data", T / "rooms"; (D / "adv").mkdir(parents=True); S = pathlib.Path(__file__).resolve().parent.parent / "server"; PORT = 18931; ROOM, LEVEL = (sys.argv[1:3] + [None, None])[:2]; fails = [0, 0]
def check(n, ok, got=""): fails[0] += not ok; fails[1] += 1; print("ok  " if ok else "FAIL", n, "" if ok else str(got)[:400], flush=True)
sha = lambda t: hashlib.sha256(t.encode()).hexdigest(); PLAIN, SCRIPTS = "cbfad000-0000-4000-8000-000000000001", "cbfad000-0000-4000-8000-000000000002"
c = sqlite3.connect(D / "cbf.sqlite"); c.executescript("""create table players(id integer primary key, name text, token_hash text, info text, banned integer default 0, created real default 0, seen real default 0, user_id text); create table tokens(hash text primary key, player integer, created real);
create table adv(id text, version integer, server integer, network integer, deleted integer default 0, primary key(id, version));""")
for i in range(1, 30): c.execute("insert into players(id,name,info,banned) values(?,?,?,?)", (i, f"P{i}", '{"country": 5, "skin": "siren"}', i == 9)); c.execute("insert into tokens values(?,?,0)", (sha(f"t{i}"), i))
c.execute("insert into adv values(?,1,0,1,0)", (PLAIN,)); c.execute("insert into adv values(?,1,1,1,0)", (SCRIPTS,)); c.commit()
if LEVEL: (D / "adv" / f"{SCRIPTS}-1.level").write_bytes(open(LEVEL, "rb").read())
env = dict(os.environ, CBF_DATA=str(D), CBF_ROOMS_DATA=str(R), CBF_ROOMS_PORT=str(PORT), CBF_ROOM=os.path.abspath(ROOM) if ROOM else "/none", PYTHONDONTWRITEBYTECODE="1"); logf = open(T / "log", "w"); srv = subprocess.Popen([sys.executable, "-u", str(S / "cbf_rooms.py")], env=env, stdout=logf, stderr=logf)
async def http(method, path, body=None, token=None):
    r, w = await asyncio.open_connection("127.0.0.1", PORT); b = json.dumps(body).encode() if body is not None else b""; w.write(f"{method} {path} HTTP/1.1\r\nHost: x\r\nContent-Length: {len(b)}\r\n{'Authorization: Bearer ' + token if token else 'X: y'}\r\n\r\n".encode() + b); d = await asyncio.wait_for(r.read(), 10); w.close(); h, _, b = d.partition(b"\r\n\r\n"); return int(h.split()[1]), json.loads(b)
class C:
    """a player"""
    @classmethod
    async def open(cls, i, level=PLAIN, ticket=None):
        s = cls(); s.seen = []; s.new = asyncio.Event(); ticket = ticket or (await http("POST", "/v1/rooms/ticket", {"level": level, "version": 1}, f"t{i}"))[1]["ticket"]; s.r, s.w = await asyncio.open_connection("127.0.0.1", PORT); s.w.write(f"GET /v1/rooms/live?ticket={ticket} HTTP/1.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {base64.b64encode(os.urandom(16)).decode()}\r\n\r\n".encode()); h = await asyncio.wait_for(s.r.readuntil(b"\r\n\r\n"), 5); s.ok = b" 101 " in h; s.closed = False; s.task = asyncio.create_task(s.read()); return s
    async def read(self):
        try:
            while True:
                h = await self.r.readexactly(2); n = h[1]
                if n == 126: n = struct.unpack(">H", await self.r.readexactly(2))[0]
                elif n == 127: n = struct.unpack(">Q", await self.r.readexactly(8))[0]
                b = await self.r.readexactly(n)
                if h[0] & 15 == 8: break
                if h[0] & 15 == 1: self.seen.append(json.loads(b)); self.new.set()
        except (OSError, asyncio.IncompleteReadError): pass
        self.closed = True; self.new.set()
    def raw(self, b, op=1, mask=True): n = len(b); k = os.urandom(4); self.w.write(bytes([128 | op]) + (bytes([128 * mask | n]) if n < 126 else bytes([128 * mask | 126]) + struct.pack(">H", n) if n < 65536 else bytes([128 * mask | 127]) + struct.pack(">Q", n)) + (k + bytes(x ^ k[i % 4] for i, x in enumerate(b)) if mask else b))
    def send(self, **m): self.raw(json.dumps(m).encode())
    async def get(self, t, seconds=3, **has):
        """the first message of this kind that was not fetched yet"""
        e = time.time() + seconds
        while True:
            for i, m in enumerate(self.seen):
                if m["t"] == t and all(m.get(k) == v for k, v in has.items()): return self.seen.pop(i)
            if self.closed or time.time() > e: return None
            self.new.clear()
            try: await asyncio.wait_for(self.new.wait(), max(.01, e - time.time()))
            except asyncio.TimeoutError: pass
    async def join(self, **k): self.send(t="join", **k); e = time.time() + 6; return next((m for m in [await self.get("in", 6)] if m), None)
    async def close(self): self.w.close(); await asyncio.sleep(.1)
async def main():
    for _ in range(50):
        try: s, b = await http("GET", "/healthz"); break
        except OSError: await asyncio.sleep(.1)
    check("healthz", s == 200 and b["ok"])
    # ---- tickets
    L = {"level": PLAIN, "version": 1}; check("no account", (await http("POST", "/v1/rooms/ticket", L))[0] == 401); check("wrong token", (await http("POST", "/v1/rooms/ticket", L, "x"))[0] == 401); check("banned", (await http("POST", "/v1/rooms/ticket", L, "t9"))[0] == 403)
    check("unknown level, version, nonsense", [(await http("POST", "/v1/rooms/ticket", b, "t1"))[0] for b in ({"level": "x", "version": 1}, {"level": PLAIN, "version": 2}, {"level": "../a", "version": 1}, {}, [], {"level": 5, "version": "1"})] == [404, 404, 404, 404, 400, 404]); k = (await http("POST", "/v1/rooms/ticket", L, "t1"))[1]["ticket"]
    a = await C.open(1, ticket=k); check("a ticket opens the connection", a.ok); z = await C.open(1, ticket=k); check("only once", not z.ok); z = await C.open(1, ticket="nonsense"); check("made-up ticket", not z.ok)
    # ---- matching
    m = await a.join(n=2); check("first player", m and m["me"] == 1 and m["players"] == [] and len(m["code"]) == 5 and m["server"] is False, m); b = await C.open(2); n = await b.join(n=2); check("second player comes into the same room", n and n["me"] == 2 and n["code"] == m["code"] and n["players"][0][:2] == [1, "P1"] and n["players"][0][2]["skin"] == "siren", n); j = await a.get("joined"); check("the first one hears about it", j and j["name"] == "P2" and j["p"] == 2)
    d = await C.open(3); o = await d.join(n=2); check("the third one gets a new room", o["code"] != m["code"] and o["me"] == 1); e = await C.open(4); o2 = await e.join(n=3); check("another number of players: another room", o2["code"] != o["code"]); f = await C.open(5); o3 = await f.join(n=2, group="chess"); check("another group: another room", o3["code"] not in (o["code"], m["code"]))
    g = await C.open(6); p = await g.join(n=2, private=True); h = await C.open(7); q = await h.join(n=2); check("a private room is not found by itself", q["code"] == o["code"], (q, p)); await h.close(); h = await C.open(7); q = await h.join(code=p["code"].lower()); check("but with its code", q and q["code"] == p["code"] and q["me"] == 2); i = await C.open(8); i.send(t="join", code=p["code"]); x = await i.get("no"); check("full room", x and "full" in x["why"]); i.send(t="join", code="ZZZZZ"); x = await i.get("no"); check("wrong code", x and "no room" in x["why"]); i.send(t="join", n="x"); check("nonsense in join", (await i.get("no")) is not None)
    # ---- messages
    a.send(t="msg", to=0, m="move", n=4.5, x="e2e4", p=[1, 2]); x = await b.get("msg"); check("message to everyone", x == {"t": "msg", "from": 1, "m": "move", "n": 4.5, "x": "e2e4", "p": [1, 2]}, x); await asyncio.sleep(.1); check("not to the sender, not to other rooms", not any(q["t"] == "msg" for q in a.seen + d.seen + h.seen)); b.send(t="msg", to=1, m="only"); check("message to one", (await a.get("msg"))["m"] == "only")
    a.send(t="msg", to=0, m="bad", n=float("nan")); check("not a number is refused", (await a.get("no")) is not None); a.send(t="msg", to=0, m="x" * 300); check("too long", (await a.get("no")) is not None); a.send(t="msg", to=0, m="\u202eabc\x07"); check("control characters are taken out", (await b.get("msg"))["m"] == "abc")
    # ---- variables
    a.send(t="var", k="HP", v=["i", 5]); check("a variable has to be shared first", (await a.get("no")) is not None); a.send(t="share", k="HP"); a.send(t="var", k="HP", v=["i", 5]); x = await b.get("var"); check("shared variable", x == {"t": "var", "k": "HP", "v": ["i", 5], "by": 1}, x)
    for v in (["f", 1.5], ["s", "ä\n"], ["b", True], ["v", [1, 2]], ["c", [1, 0, 0, 1]], ["il", [1, 2, 3]], ["sl", ["a", ""]], ["vl", [[1, 2], [3, 4]]], ["bl", []]): a.send(t="var", k="HP", v=v); x = await b.get("var"); check(f"type {v[0]}", x and x["v"] == v, x)
    for v in (["i", 1.5], ["i", 2**40], ["b", 1], ["v", [1]], ["zz", 1], ["il", 5], "x", ["il", ["a"]], ["f", True], [1, 2]): a.send(t="var", k="HP", v=v); check(f"refused: {str(v)[:20]}", (await a.get("no")) is not None)
    a.send(t="var", k="HP", v=["il", list(range(64))]); await b.get("var"); await d.close(); await a.close(); x = await b.get("left"); check("leaving", x and x["p"] == 1 and x["name"] == "P1"); d = await C.open(3); y = await d.join(n=2); check("a free place is used again, with the variables", y["code"] == m["code"] and y["me"] == 1 and y["vars"]["HP"] == ["il", list(range(64))], y)
    # ---- places
    d.send(t="pos", d=[1, 2, 0, 1]); x = await b.get("pos"); check("places", x and x["d"] == [[1, 1, 2, 0, 1]], x); d.send(t="pos", d=[1] * 9); check("too many numbers", (await d.get("no")) is not None); d.send(t="pos", d="x"); check("nonsense", (await d.get("no")) is not None)
    # ---- saves
    b.send(t="save", k="ELO", v=["i", 1200]); b.send(t="load", k="ELO"); x = await b.get("loaded"); check("save and load", x == {"t": "loaded", "k": "ELO", "v": ["i", 1200], "found": True, "all": False}, x); d.send(t="load", k="ELO"); check("everybody has their own", (await d.get("loaded"))["found"] is False); b.send(t="save", k="TOP", v=["s", "P2"], all=True); await asyncio.sleep(.1); d.send(t="load", k="TOP", all=True); check("save for everyone", (await d.get("loaded"))["v"] == ["s", "P2"])
    b.send(t="save", k="BIG", v=["s", "x" * 16000]); b.send(t="save", k="BIG2", v=["sl", ["x" * 16000] * 3]); await asyncio.sleep(.2); check("48 KB fit", not [q for q in b.seen if q["t"] == "no"], b.seen[-2:]); b.send(t="save", k="BIG3", v=["s", "y" * 16000]); x = await b.get("no"); check("more than 64 KB do not", x and "full (64 KB)" in x["why"], x)
    q = sqlite3.connect(R / "saves.sqlite"); q.execute("insert into limits values(?,100,1)", (PLAIN,)); q.commit(); await asyncio.sleep(1); b.send(t="save", k="BIG3", v=["s", "y" * 16000]); await asyncio.sleep(.2); check("another limit for this level", not [x for x in b.seen if x["t"] == "no"]); await asyncio.sleep(1); b.send(t="save", k="T2", v=["s", "z" * 2000], all=True); x = await b.get("no"); check("limit for the level's own save", x and "full (1 KB)" in x["why"], x)
    # ---- text
    b.send(t="text", x="hello  there"); x = await d.get("text"); check("typed text", x and x["name"] == "P2" and x["x"] == "hello  there", x); w = [l for l in (S / "words.txt").read_text().split("\n") if l and l[0] != "#"]; long = next(v for v in w if len(v) == 6 and v[2] == v[3]); b.send(t="text", x=f"you {long}, {long.upper()}! {'.'.join(long)}"); x = await d.get("text"); check("words from the list", x and long not in x["x"].lower() and x["x"].startswith("you ******, ******"), x); b.send(t="text", x="Scunthorpe, a class of cocktails"); x = await d.get("text"); check("harmless words stay", x and x["x"] == "Scunthorpe, a class of cocktails", x); b.send(t="text", x="x" * 121); check("too long", (await b.get("no")) is not None)
    for _ in range(8): b.send(t="text", x="spam")
    x = await b.get("no"); check("too fast", x and "too fast" in x["why"]); d.send(t="report", p=2); await asyncio.sleep(.2); x = q.execute("select name, by, text from reports").fetchall(); check("report with what was said", len(x) == 1 and x[0][:2] == ("P2", 3) and "P2: hello" in x[0][2], x)
    # ---- attacks
    for name, do in (("frame without mask", lambda p: p.raw(b"{}", mask=False)), ("not JSON", lambda p: p.raw(b"{{{")), ("a list", lambda p: p.raw(b"[]")), ("deep nesting", lambda p: p.raw(b"[" * 60000)), ("too long", lambda p: p.raw(b"x" * 80000)), ("continuation without start", lambda p: p.raw(b"x", op=0)), ("wrong bits", lambda p: p.w.write(b"\xf1\x80abcd"))):
        p = await C.open(10); do(p); x = await p.get("out"); await asyncio.sleep(.1); check(f"closed: {name}", (x is not None or p.closed) and (p.closed or (await asyncio.sleep(.5)) or p.closed), (x, p.closed))
    p = await C.open(11); await p.join(n=4)
    for _ in range(400): p.send(t="msg", to=0, m="x")
    x = await p.get("out"); await asyncio.sleep(.3); check("flooding", p.closed and (x is None or "too much" in x["why"]), x); p = await C.open(12)
    for _ in range(8): p.send(t="join", code="ZZZZZ")
    await asyncio.sleep(.3); check("guessing codes", any("Too many" in q["why"] for q in p.seen if q["t"] == "no")); l = [await C.open(20) for _ in range(9)]; check("connections from one address", not all(x.ok for x in l)); [await x.close() for x in l]
    for x in (a, b, d, e, f, g, h, i, p): await x.close()
    await asyncio.sleep(.5); s, x = await http("GET", "/healthz"); check("empty rooms are gone", x["rooms"] == 0, x)
    # ---- server scripts
    if ROOM:
        a = await C.open(1, SCRIPTS); m = await a.join(n=4); check("room with server scripts", m and m["server"] is True and m["vars"].get("TOTAL") == ["i", 100], m); x = await a.get("msg", m="welcome"); check("the server greets, with something only it knows", x and x["from"] == -1 and x["n"] == 1 and x["x"] == "only the server knows this", x); b = await C.open(2, SCRIPTS); n = await b.join(n=4); check("second player", n["me"] == 2)
        a.send(t="screen", w=1080, h=2400, phone=True); x = await a.get("msg", m="screen"); check("the server's scripts hear the screen size", x and x["n"] == 1080 and x["x"] == "2400", x); [a.send(t="screen", **q) for q in (dict(w=0, h=5), dict(w="a", h=5), dict(h=5), dict(w=1e9, h=5))]; check("made-up sizes are refused", all([(await a.get("no")) for _ in range(4)]))
        a.send(t="msg", to=-1, m="add", n=5); x = await b.get("var", k="TOTAL"); check("a server script changes a variable for all", x and x["v"] == ["i", 105] and x["by"] == -1, x); await asyncio.sleep(.1); check("a message to the server goes to nobody else", not [q for q in b.seen if q["t"] == "msg" and q["m"] == "add"]); a.seen.clear(); a.send(t="var", k="TOTAL", v=["i", 999]); x = await a.get("var"); check("players can not change it", x and x["v"] == ["i", 105], x); a.send(t="share", k="TOTAL", only=False); a.send(t="var", k="TOTAL", v=["i", 999]); await asyncio.sleep(.2); check("not with a trick either", not [q for q in b.seen if q["t"] == "var" and q["v"] == ["i", 999]])
        a.send(t="var", k="BOARD", v=["il", [7, 0, 0, 0]]); x = await b.get("msg", m="changed"); check("the server sees a change of a player", x and x["n"] == 7 and x["x"] == "BOARD", x); t = time.time(); a.send(t="msg", to=-1, m="wait"); x = await a.get("msg", m="before"); y = await a.get("msg", m="after"); check("waiting in a script", x and y and .4 < time.time() - t < .9, time.time() - t)
        a.send(t="msg", to=-1, m="save", n=42); await asyncio.sleep(.3); await a.close(); x = await b.get("msg", m="bye"); check("the server hears who leaves", x and x["x"] == "P1", x); a = await C.open(1, SCRIPTS); await a.join(n=4); x = await a.get("msg", m="loaded"); check("the server saves for a player", x and x["n"] == 42, x); a.send(t="save", k="TOTAL", v=["i", 1], all=True); x = await a.get("no"); check("players can not overwrite the server's save", x and "only the server" in x["why"], x)
        a.send(t="msg", to=-1, m="crash"); a.seen.clear(); a.send(t="msg", to=-1, m="add", n=1); check("an error in a script does not stop the others", (await a.get("var", k="TOTAL")) is not None); a.send(t="msg", to=-1, m="kick", n=2, x="bye bye"); x = await b.get("out"); check("the server removes a player", x and x["why"] == "bye bye", x); b.send(t="join", code=m["code"]); x = await b.get("no"); y = await b.join(n=4); check("who does not come back into this room", y is None or y["code"] != (await a.join(n=4) or {"code": None})["code"])
        p = await C.open(13, SCRIPTS); m = await p.join(n=4, private=True); t = time.time(); p.send(t="msg", to=-1, m="loop"); x = await p.get("problem", 6); check("an endless loop ends", x is not None and time.time() - t < 5, x); q_ = await C.open(14, SCRIPTS); m = await q_.join(n=4, private=True); check("other rooms go on", m and m["server"] is True); n = subprocess.run(["pgrep", "-fc", ROOM + " run"], capture_output=True, text=True).stdout.strip()
        for x in (a, b, p, q_): await x.close()
        await asyncio.sleep(1); n = subprocess.run(["pgrep", "-fc", ROOM + " run"], capture_output=True, text=True).stdout.strip(); check("no program is left", n == "0", n)
    srv.send_signal(signal.SIGTERM); srv.wait(5); t = (T / "log").read_text(); check("no errors in the log", "error:" not in t and "Traceback" not in t, t[-700:])
ROOM = ROOM and os.path.abspath(ROOM)
try: asyncio.run(asyncio.wait_for(main(), 100))
finally: srv.kill()
print("FAILED" if fails[0] else "all good,", fails[0], "failures in", fails[1], "checks"); sys.exit(fails[0] > 0)
