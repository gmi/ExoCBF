#!/usr/bin/env python3
"""ExoCBF rooms: the live part of advanced levels. Players of a level meet in a room, send messages, share variables, see each other and save values. Server scripts of the level run in
a program of their own for each room (exoroom). Its own service, so that nothing here can slow down or stop the leaderboard.

  GET  /v1/rooms/live?ticket=T     WebSocket, one for each player in a room. The ticket comes from POST /v1/rooms/ticket (needs the account) and works once, for half a minute
  POST /v1/rooms/ticket            {"level": ID, "version": N} -> {"ticket": T}
  GET  /healthz

Only the Python standard library. Everything from a player is checked and limited here; a level's scripts can only reach their own room.
Messages are JSON objects, "t" says what it is:
  player -> server   join {n, group, code, private}   msg {to, m, n, x, p}   var {k, v}   share {k, only}   save/load {k, v, all}   text {x}   pos {d}   leave
  server -> player   in {me, code, players, vars, server}   joined/left {p, name}   msg {from, m, n, x, p}   var {k, v, by}   loaded {k, v, found, all}   text {p, name, x}   pos {d}   out {why}
"""
import asyncio, base64, collections, hashlib, json, math, os, re, resource, secrets, signal, sqlite3, struct, sys, time, unicodedata
from pathlib import Path
from urllib.parse import parse_qs, urlparse
CFG = {k: os.environ.get("CBF_" + k.upper(), v) for k, v in dict(data="/var/lib/exo-cbf", rooms_data="/var/lib/exo-cbf-rooms", rooms_socket="", rooms_port="8789", room=str(Path(__file__).resolve().parent / "room/exoroom"), trust_proxy="0").items()}
DATA, MINE = Path(CFG["data"]), Path(CFG["rooms_data"]); MAX_PLAYERS, MAX_FRAME, MAX_VALUE, MAX_VARS = 16, 70_000, 65_536, 64; PLAYER_KB = 64; SCRIPT_MB, SCRIPT_START, SCRIPT_ANSWER, MAX_ROOMS, MAX_PER_IP = 160, 5.0, 1.5, 200, 8
ACTIONS = ("send", "join", "leave", "share", "save", "load", "show", "ask", "kick"); CODE = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
ID = re.compile(r"[A-Za-z0-9_-]{1,64}\Z")
def log(*a): print(*a, flush=True)
def sha(t): return hashlib.sha256(t.encode("utf-8", "replace")).hexdigest()
class Bad(Exception): pass

# ---- values: {"int": 5} style is too long for live data, so a value is [type, content] with the types b i f s c v and bl il fl sl cl vl
def number(x):
    if isinstance(x, bool) or not isinstance(x, (int, float)) or not math.isfinite(x) or abs(x) > 3.5e38: raise Bad("a number")
    return float(x)
def whole(x):
    if type(x) is not int or not -2**31 <= x < 2**31: raise Bad("a whole number")
    return x
def text(x, n=4096):
    if not isinstance(x, str) or len(x) > n: raise Bad("a text")
    return "".join(c for c in x.encode("utf-8", "ignore").decode() if c in "\n\t" or unicodedata.category(c)[0] != "C" or c == "\u200d")
def some(x, n, f):
    if not isinstance(x, list) or len(x) != n: raise Bad("a value")
    return [f(y) for y in x]
def yes(x):
    if not isinstance(x, bool): raise Bad("a value")
    return x
ONE = {"b": yes, "i": whole, "f": number, "s": lambda x: text(x, 16384), "c": lambda x: some(x, 4, number), "v": lambda x: some(x, 2, number)}
def value(v):
    """A checked copy of a value, or Bad."""
    if not isinstance(v, list) or len(v) != 2 or not isinstance(v[0], str): raise Bad("a value")
    t, x = v; f = ONE.get(t[:1]) if t in ONE or (len(t) == 2 and t[1] == "l" and t[0] in ONE) else None
    if not f: raise Bad("a value")
    if len(t) == 1: r = f(x)
    elif isinstance(x, list) and len(x) <= 16384: r = [f(y) for y in x]
    else: raise Bad("a list")
    return [t, r]
def size(v): return len(json.dumps(v, separators=(",", ":"), ensure_ascii=False).encode())
def num(x): return "%.9g" % x
def esc(s): return s.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "").replace("\x1f", "").replace("\0", "")
def unesc(s): return re.sub(r"\\(.)", lambda m: {"t": "\t", "n": "\n"}.get(m[1], m[1]), s)
def item(t, x): return ("1" if x else "0") if t == "b" else str(x) if t == "i" else num(x) if t == "f" else esc(x) if t == "s" else ",".join(map(num, x))
def to_script(v): t, x = v; return f"{t}:" + (item(t, x) if len(t) == 1 else "\x1f".join(item(t[0], y) for y in x))
def from_script(s):
    t, _, x = s.partition(":"); num_ = lambda y: float(y or 0); f = {"b": lambda y: y == "1", "i": lambda y: int(y or 0), "f": num_, "s": unesc, "c": lambda y: [num_(z) for z in y.split(",")], "v": lambda y: [num_(z) for z in y.split(",")]}[t[:1]]
    return [t, f(x) if len(t) == 1 else [f(y) for y in x.split("\x1f")] if x else []]

# ---- saved values
def store():
    c = sqlite3.connect(MINE / "saves.sqlite", timeout=20, isolation_level=None); c.execute("pragma journal_mode=wal"); c.execute("pragma synchronous=normal")
    c.executescript("""create table if not exists saves(level text not null, player integer not null, name text not null, value text not null, size integer not null, server integer not null default 0, changed real not null, primary key(level, player, name));
      create table if not exists limits(level text primary key, player_kb integer, level_kb integer);
      create table if not exists reports(id integer primary key autoincrement, level text not null, room text not null, player integer not null, name text not null, by integer not null, text text not null, created real not null);
      create table if not exists words(word text primary key);"""); return c
DB = None
def limits(level): r = DB.execute("select player_kb, level_kb from limits where level=?", (level,)).fetchone(); return (r[0] if r and r[0] is not None else PLAYER_KB) * 1024, r[1] * 1024 if r and r[1] is not None else None      # None: no limit of its own
def full(): 
    try: s = json.loads((DATA / "stats.json").read_text()); return s.get("storage", 0) + (MINE / "saves.sqlite").stat().st_size > s.get("storage_limit", 5 << 30)
    except (OSError, ValueError): return False
def save(level, player, name, v, server):
    """player 0: for everyone. Returns None, or why not."""
    t = json.dumps(v, separators=(",", ":"), ensure_ascii=False); n = len(t.encode()) + len(name.encode()); old = DB.execute("select size, server from saves where level=? and player=? and name=?", (level, player, name)).fetchone()
    if old and old[1] and not server: return "only the server may change this save"
    per, whole_ = limits(level); cap = per if player else whole_; used = DB.execute("select coalesce(sum(size),0) from saves where level=? and player=?", (level, player)).fetchone()[0] - (old[0] if old else 0)
    if cap is not None and used + n > cap: return f"the save is full ({cap // 1024} KB)"
    if full(): return "the server's storage is full"
    DB.execute("insert or replace into saves values(?,?,?,?,?,?,?)", (level, player, name, t, n, int(bool(server)), time.time())); return None
def load(level, player, name): r = DB.execute("select value from saves where level=? and player=? and name=?", (level, player, name)).fetchone(); return json.loads(r[0]) if r else None

# ---- the main database, only read
def main_db(): c = sqlite3.connect(f"file:{DATA}/cbf.sqlite?mode=ro", uri=True, timeout=5); c.row_factory = sqlite3.Row; return c
def player_of(token):
    c = main_db()
    try: return c.execute("select p.* from tokens t join players p on p.id=t.player where t.hash=?", (sha(token),)).fetchone() if token else None
    finally: c.close()
def level_of(i, version):
    c = main_db()
    try: return c.execute("select * from adv where id=? and version=? and deleted=0", (i, version)).fetchone()
    except sqlite3.OperationalError: return None
    finally: c.close()
def ended(level, players):
    """Is this level deleted, and which of these players are blocked now? Nothing, if the database does not answer."""
    c = main_db()
    try: return not c.execute("select 1 from adv where id=? and version=? and deleted=0", (level["id"], level["version"])).fetchone(), {r[0] for r in c.execute(f"select id from players where banned=1 and id in ({','.join(map(str, map(int, players))) or 0})")}
    except sqlite3.OperationalError: return False, set()
    finally: c.close()

# ---- limits by player: so many per second, with some in reserve
class Rate:
    def __init__(self, per, burst): self.per, self.burst, self.left, self.at = per, burst, burst, time.monotonic()
    def ok(self, n=1):
        t = time.monotonic(); self.left = min(self.burst, self.left + (t - self.at) * self.per); self.at = t
        if self.left < n: return False
        self.left -= n; return True

WORDS = set()
def words():
    WORDS.clear(); f = Path(__file__).with_name("words.txt"); WORDS.update(w.strip().lower() for w in (f.read_text().split("\n") if f.exists() else []) if w.strip() and not w.startswith("#")); WORDS.update(r[0] for r in DB.execute("select word from words"))
LOOKS = str.maketrans({"0": "o", "1": "i", "3": "e", "4": "a", "5": "s", "7": "t", "@": "a", "$": "s", "!": "i", "|": "i", "€": "e"})
def filtered(t):
    """Words from the list become stars, also written with digits, repeated letters or dots in between. Only whole words, so a harmless word that contains one stays."""
    def plain(w): w = unicodedata.normalize("NFKD", w.lower()).translate(LOOKS); w = "".join(c for c in w if c.isalpha()); return w, re.sub(r"(.)\1+", r"\1", w)
    short = {re.sub(r"(.)\1+", r"\1", w) for w in WORDS}; hit = lambda w: any(a in WORDS or len(b) > 3 and b in short for a, b in (plain(w), plain(w.strip("!|@$€"))))
    t = re.sub(r"(?<!\w)(?:\w[\W_]{1,2}){2,}\w(?!\w)", lambda m: "*" * len(m[0]) if hit(m[0]) else m[0], t); return re.sub(r"[\w@$!|€]+", lambda m: "*" * len(m[0]) if hit(m[0]) else m[0], t)

# ---- rooms
ROOMS = {}; TICKETS = {}; PER_IP = collections.Counter(); STATS = collections.Counter()
class Room:
    def __init__(self, level, group, code, most, private):
        self.level, self.group, self.code, self.most, self.private = level, group, code, most, private; self.key = f"{level['id']}-{level['version']}"; self.players = {}; self.vars = {}; self.only = set(); self.declared = set(); self.proc = None; self.queue = asyncio.Queue(2000); self.task = None; self.said = collections.deque(maxlen=40); self.spent = 0.0; self.born = time.monotonic(); self.pos = {}; self.mover = None; self.stopping = False; self.ready = asyncio.Event(); self.removed = set()
    def tell(self, m, but=None, only=None):
        d = frame(json.dumps(m, separators=(",", ":"), ensure_ascii=False).encode())
        for p in list(self.players.values()):
            if p is not but and (only is None or p.n == only): p.put(d)
    def names(self): return [[p.n, p.name, p.looks] for p in self.players.values()]
    # the server scripts
    async def start(self):
        f = DATA / "adv" / f"{self.level['id']}-{self.level['version']}.level"
        if not self.level["server"]: return
        if not Path(CFG["room"]).is_file(): self.trouble("server scripts are not available on this server"); return
        def few(): resource.setrlimit(resource.RLIMIT_AS, (SCRIPT_MB << 20,) * 2); resource.setrlimit(resource.RLIMIT_NOFILE, (16, 16)); resource.setrlimit(resource.RLIMIT_FSIZE, (0, 0)); os.nice(5)
        self.proc = await asyncio.create_subprocess_exec(CFG["room"], "run", str(f), stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.DEVNULL, preexec_fn=few, env={}, cwd="/", limit=4 << 20); idle = await self.answer(SCRIPT_START); self.task = asyncio.create_task(self.run(idle))
    def event(self, name, *args): self.put("E\t" + "\t".join([name] + [to_script(a) for a in args]))
    def put(self, line):
        if self.proc:
            try: self.queue.put_nowait(line)
            except asyncio.QueueFull: self.stop_scripts("too much to do")
    async def answer(self, seconds):
        """Reads what the scripts say until they are done with the last line. Returns True if nothing will happen by itself."""
        async def read():
            n = 0
            while True:
                l = await self.proc.stdout.readline()
                if not l: raise Bad("ended")
                n += len(l)
                if n > 4 << 20: raise Bad("said too much")
                p = l.decode("utf-8", "replace").rstrip("\n").split("\t")
                if p[0] == ".": return p[1] == "1"
                try: self.said_by_scripts(p)
                except (Bad, ValueError, KeyError, IndexError) as e: log("room", self.code, "scripts:", repr(e)[:100])
        t = time.monotonic()
        try: return await asyncio.wait_for(read(), seconds)
        finally: self.spent += time.monotonic() - t
    async def run(self, idle):
        """One line at a time. Between events the time goes on in steps of 50 ms, but only while a script needs it."""
        last = time.monotonic(); owed = 0.0
        try:
            while True:
                try: l = await asyncio.wait_for(self.queue.get(), None if idle else max(0.001, 0.05 - (time.monotonic() - last)))
                except asyncio.TimeoutError: l = None
                now = time.monotonic(); owed = min(owed + (0 if idle else now - last) * 60, 30); last = now
                if l is None: 
                    n = int(owed); owed -= n
                    if not n: continue
                    l = f"T\t{n}"
                self.proc.stdin.write(l.encode("utf-8", "replace") + b"\n"); await self.proc.stdin.drain(); idle = await self.answer(SCRIPT_ANSWER)
                if self.spent > 5 + 0.25 * (now - self.born): raise Bad("used too much of the processor")
        except (Bad, asyncio.TimeoutError, OSError, ValueError) as e: self.stop_scripts(str(e) or "took too long")
        except asyncio.CancelledError: pass
    def trouble(self, why): log("room", self.key, self.code, why); STATS["script problems"] += 1; self.tell({"t": "problem", "why": why})
    def stop_scripts(self, why):
        p, self.proc = self.proc, None
        if p:
            try: p.kill()
            except ProcessLookupError: pass
            if not self.stopping: self.trouble("The server scripts of this level have stopped: " + why)
    def said_by_scripts(self, p):
        if p[0] == "V": k, v = unesc(p[1]), from_script(p[2]); self.declared.add(k); self.vars[k] = v; self.tell({"t": "var", "k": k, "v": v, "by": -1}); return
        if p[0] == "P": log("room", self.key, self.code, "script:", p[1][:200]); self.tell({"t": "problem", "why": "A server script had to stop: " + unesc(p[1])[:200]}); return
        if p[0] != "A": return
        a = [from_script(x)[1] if x else None for x in p[2:]]; k = ACTIONS[int(p[1])]
        if k == "send": m = {"t": "msg", "from": -1, "m": a[1], "n": a[2], "x": a[3], "p": a[4]}; self.tell(m, only=a[0] or None)
        elif k == "share": self.declared.add(a[0]); (self.only.add if a[1] else self.only.discard)(a[0])
        elif k in ("save", "load"):
            who = None if a[1] else self.players.get(a[2]); pid = 0 if a[1] else who.id if who else None
            if pid is None: return
            if k == "save":
                e = save(self.level["id"], pid, a[0], from_script(p[5]), True) if len(p) > 5 and p[5] else "there is no variable " + str(a[0])
                if e: self.trouble("Saving failed: " + e)
            else:
                v = load(self.level["id"], pid, a[0]); 
                if v is not None: self.put(f"L\t{esc(a[0])}\t{to_script(v)}")
                self.event("loaded", ["s", a[0]], ["b", v is not None], ["i", a[2] or 0])
        elif k == "kick":
            q = self.players.get(a[0])
            if q: self.removed.add(q.id); q.out(a[1] or "The level has removed you from the room.")
        elif k == "ask": self.tell({"t": "ask", "q": a[0], "n": a[1]})
    # players
    def add(self, p):
        p.n = next(i for i in range(1, MAX_PLAYERS + 1) if i not in self.players); p.room = self; others = self.names(); self.players[p.n] = p; p.send({"t": "in", "me": p.n, "code": self.code, "private": self.private, "most": self.most, "players": others, "vars": self.vars, "server": bool(self.proc)}); self.tell({"t": "joined", "p": p.n, "name": p.name, "looks": p.looks}, but=p); self.event("joined", ["i", p.n], ["s", p.name])
    def remove(self, p):
        if self.players.get(p.n) is not p: return
        del self.players[p.n]; self.pos.pop(p.n, None); p.room = None; self.tell({"t": "left", "p": p.n, "name": p.name}); self.event("left", ["i", p.n], ["s", p.name])
        if not self.players: self.close()
    def close(self):
        ROOMS.pop(id(self), None); self.stopping = True; t = self.task; self.stop_scripts("")
        if t: t.cancel()
        if self.mover: self.mover.cancel()
    async def move(self):                                  # everybody's place, together, 20 times a second
        try:
            while True:
                await asyncio.sleep(0.05)
                if not self.players and time.monotonic() - self.born > 10: return self.close()      # whoever made it is gone again
                if self.pos: d = [[n, *x] for n, x in self.pos.items()]; self.pos = {}; self.tell({"t": "pos", "d": d})
        except asyncio.CancelledError: pass

async def find(p, m):
    level = p.level; most = whole(m.get("n", 2)); most = max(1, min(most, MAX_PLAYERS)); group, code, private = text(m.get("group", ""), 40), text(m.get("code", ""), 12).strip().upper(), m.get("private") is True; same = [r for r in ROOMS.values() if r.level["id"] == level["id"] and r.level["version"] == level["version"]]
    if code:
        r = next((r for r in same if r.code == code), None)
        if not r: raise Bad("There is no room with this code.")
        if p.id in r.removed: raise Bad("You were removed from this room.")
        if len(r.players) >= r.most: raise Bad("This room is full.")
    else: r = None if private else next((r for r in same if not r.private and r.group == group and r.most == most and len(r.players) < r.most and p.id not in r.removed and all(q.id != p.id for q in r.players.values())), None)
    if r: await asyncio.wait_for(r.ready.wait(), 10); return r
    if len(ROOMS) >= MAX_ROOMS: raise Bad("The server has no room left. Try again later.")
    while True:
        c = "".join(secrets.choice(CODE) for _ in range(5))
        if all(r.code != c for r in ROOMS.values()): break
    r = Room(level, group, c, most, private); ROOMS[id(r)] = r; STATS["rooms"] += 1
    try: await r.start()
    except (Bad, asyncio.TimeoutError, OSError) as e: r.stop_scripts("they could not be started")
    r.ready.set()
    r.mover = asyncio.create_task(r.move()); return r

# ---- WebSocket
def frame(b, op=1): n = len(b); return bytes([128 | op]) + (bytes([n]) if n < 126 else b"\x7e" + struct.pack(">H", n) if n < 65536 else b"\x7f" + struct.pack(">Q", n)) + b
class Player:
    def __init__(self, reader, writer, row, level): self.r, self.w, self.id, self.level = reader, writer, row["id"], level; i = json.loads(row["info"]); self.name = row["name"]; self.looks = {k: i.get(k) or "default" for k in ("playerIcon", "skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail")} | {"country": i.get("country", 0)}; self.room = None; self.n = 0; self.q = asyncio.Queue(600); self.rate = Rate(90, 240); self.bytes = Rate(60_000, 400_000); self.texts = Rate(0.5, 5); self.saves = Rate(1, 10); self.joins = Rate(0.5, 6); self.muted = False; self.gone = False
    def put(self, d):
        try: self.q.put_nowait(d)
        except asyncio.QueueFull: self.out("Your connection is too slow.")
    def send(self, m): self.put(frame(json.dumps(m, separators=(",", ":"), ensure_ascii=False).encode()))
    def out(self, why):
        r = self.room; self.send({"t": "out", "why": why}) if not self.q.full() else None
        if r: r.remove(self)
    async def sender(self):
        try:
            while True:
                d = await self.q.get(); self.w.write(d); await asyncio.wait_for(self.w.drain(), 20)
                if d[:1] == b"\x88": break
        except (OSError, asyncio.TimeoutError, asyncio.CancelledError): pass
        finally: self.w.close()
    async def receive(self):
        """The next message, None at the end."""
        whole_ = b""; kind = 0
        while True:
            h = await asyncio.wait_for(self.r.readexactly(2), 90); fin, op, masked, n = h[0] & 128, h[0] & 15, h[1] & 128, h[1] & 127
            if h[0] & 0x70 or not masked: raise Bad("bad frame")
            if n == 126: n = struct.unpack(">H", await self.r.readexactly(2))[0]
            elif n == 127: n = struct.unpack(">Q", await self.r.readexactly(8))[0]
            if n > MAX_FRAME or len(whole_) + n > MAX_FRAME: raise Bad("too long")
            k = await self.r.readexactly(4); b = await self.r.readexactly(n); b = (int.from_bytes(b, "big") ^ int.from_bytes((k * (n // 4 + 1))[:n], "big")).to_bytes(n, "big") if n else b
            if op == 8: return None
            if op == 9: self.put(frame(b[:125], 10)); continue
            if op == 10: continue
            if op in (1, 2): kind = op
            elif op != 0 or not kind: raise Bad("bad frame")
            whole_ += b
            if fin: return whole_
    async def serve(self):
        s = asyncio.create_task(self.sender())
        try:
            while (b := await self.receive()) is not None:
                if not self.bytes.ok(len(b)) or not self.rate.ok(): raise Bad("You sent too much at once.")
                m = json.loads(b)
                if not isinstance(m, dict): raise Bad("bad message")
                try: await self.got(m)
                except Bad as e: self.send({"t": "no", "what": str(m.get("t"))[:20], "why": str(e)})
        except Bad as e: self.send({"t": "out", "why": str(e)})
        except (ValueError, RecursionError): self.send({"t": "out", "why": "bad message"})
        except (OSError, asyncio.IncompleteReadError, asyncio.TimeoutError): pass
        finally:
            if self.room: self.room.remove(self)
            self.put(frame(b"\x03\xe8", 8)); await asyncio.wait([s], timeout=5); s.cancel()
    async def got(self, m):
        t, r = m.get("t"), self.room
        if t == "join":
            if r: raise Bad("already in a room")
            if not self.joins.ok(): raise Bad("Too many tries. Wait a moment.")
            q = await find(self, m)
            if self.room: return
            if len(q.players) >= q.most: raise Bad("This room is full.")
            return q.add(self)
        if t == "ping": return self.send({"t": "pong", "at": number(m.get("at", 0))})
        if not r: return
        if t == "leave": self.send({"t": "out", "why": ""}); r.remove(self)
        elif t == "pos": d = m.get("d"); r.pos[self.n] = some(d, len(d) if isinstance(d, list) and len(d) <= 8 else -1, number)
        elif t == "screen":                                  # only for the level's server scripts, the other players are not told
            w, h, f = number(m.get("w")), number(m.get("h")), m.get("phone") is True
            if not (1 <= w <= 20000 and 1 <= h <= 20000): raise Bad("bad screen")
            r.event("screen", ["i", self.n], ["b", f], ["f", w], ["f", h])
        elif t == "msg":
            to, a = whole(m.get("to", 0)), {"t": "msg", "from": self.n, "m": text(m.get("m", ""), 200), "n": number(m.get("n", 0)), "x": text(m.get("x", "")), "p": some(m.get("p", [0, 0]), 2, number)}
            if to >= 0: r.tell(a, but=self if to == 0 else None, only=to or None)
            if to <= 0: r.event("message", ["i", self.n], ["s", a["m"]], ["f", a["n"]], ["s", a["x"]], ["v", a["p"]])
        elif t == "share":
            k = text(m.get("k", ""), 100)
            if len(r.declared) < MAX_VARS: r.declared.add(k)
            if k in r.vars: self.send({"t": "var", "k": k, "v": r.vars[k], "by": 0})
        elif t == "var":
            k, v = text(m.get("k", ""), 100), value(m.get("v"))
            if k not in r.declared: raise Bad("not a shared variable")
            if k in r.only: self.send({"t": "var", "k": k, "v": r.vars[k], "by": -1}) if k in r.vars else None; return
            if size(v) > MAX_VALUE // 2: raise Bad("The variable is too long to share.")
            r.vars[k] = v; r.tell({"t": "var", "k": k, "v": v, "by": self.n}, but=self); r.put(f"V\t{esc(k)}\t{to_script(v)}"); r.event("changed", ["s", k], ["i", self.n])
        elif t == "save":
            if not self.saves.ok(): raise Bad("saved too often")
            k, v = text(m.get("k", ""), 100), value(m.get("v")); e = save(self.level["id"], 0 if m.get("all") is True else self.id, k, v, False)
            if e: raise Bad(e)
        elif t == "load": k = text(m.get("k", ""), 100); a = m.get("all") is True; v = load(self.level["id"], 0 if a else self.id, k); self.send({"t": "loaded", "k": k, "v": v, "found": v is not None, "all": a})
        elif t == "text":
            x = text(m.get("x", ""), 120).replace("\n", " ").strip()
            if not x: return
            if not self.texts.ok(): raise Bad("You are writing too fast.")
            x = filtered(x); r.said.append((time.time(), self.id, self.name, x)); r.tell({"t": "text", "p": self.n, "name": self.name, "x": x}); r.event("text", ["i", self.n], ["s", self.name], ["s", x])
        elif t == "report":
            q = r.players.get(whole(m.get("p", 0))); n = text(m.get("name", ""), 64); who = (q.id, q.name) if q else next(((i, a) for _, i, a, _ in reversed(r.said) if a == n), None)      # also someone who has left
            if who and self.saves.ok(3): DB.execute("insert into reports(level, room, player, name, by, text, created) values(?,?,?,?,?,?,?)", (self.level["id"], r.code, who[0], who[1], self.id, "\n".join(f"{n}: {x}" for _, i, n, x in r.said if i == who[0])[-2000:], time.time()))

# ---- HTTP, just enough for these addresses
async def client(reader, writer):
    ip = "?"; counted = False
    def reply(code, j): b = json.dumps(j).encode(); writer.write(f"HTTP/1.1 {code} {'OK' if code == 200 else 'Error'}\r\nContent-Type: application/json\r\nContent-Length: {len(b)}\r\nConnection: close\r\n\r\n".encode() + b)
    try:
        head = (await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), 15)).decode("latin-1").split("\r\n"); method, target, _ = head[0].split(" "); h = {k.strip().lower(): v.strip() for k, _, v in (l.partition(":") for l in head[1:])}; u = urlparse(target); ip = h.get("x-forwarded-for", "?").split(",")[-1].strip() if CFG["trust_proxy"] == "1" else (writer.get_extra_info("peername") or ["?"])[0]
        if method == "GET" and u.path == "/healthz": return reply(200, {"ok": True, "rooms": len(ROOMS), "players": sum(len(r.players) for r in ROOMS.values())})
        if method == "POST" and u.path == "/v1/rooms/ticket":
            n = int(h.get("content-length", "0"))
            if not 0 < n <= 2000: return reply(400, {"error": "bad request"})
            j = json.loads(await asyncio.wait_for(reader.readexactly(n), 10)); a = h.get("authorization", ""); p = player_of(a[7:] if a.startswith("Bearer ") else "")
            if not p: return reply(401, {"error": "unknown account"})
            if p["banned"]: return reply(403, {"error": "this account is banned"})
            l = level_of(j["level"], j["version"]) if isinstance(j.get("level"), str) and ID.match(j["level"]) and type(j.get("version")) is int else None
            if not l: return reply(404, {"error": "level not found"})
            now = time.time(); [TICKETS.pop(k) for k in [k for k, v in TICKETS.items() if v[0] < now]]
            if sum(v[1]["id"] == p["id"] for v in TICKETS.values()) > 10: return reply(429, {"error": "too many requests"})
            t = secrets.token_urlsafe(24); TICKETS[t] = (now + 30, p, l); return reply(200, {"ticket": t})
        if method == "GET" and u.path == "/v1/rooms/live" and h.get("upgrade", "").lower() == "websocket" and h.get("sec-websocket-key"):
            t = TICKETS.pop(parse_qs(u.query).get("ticket", [""])[0], None)
            if not t or t[0] < time.time(): return reply(401, {"error": "this ticket is not valid any more"})
            if PER_IP[ip] >= MAX_PER_IP: return reply(429, {"error": "too many connections"})
            PER_IP[ip] += 1; counted = True; k = base64.b64encode(hashlib.sha1((h["sec-websocket-key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode(); writer.write(f"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: {k}\r\n\r\n".encode()); return await Player(reader, writer, t[1], t[2]).serve()
        reply(404, {"error": "not found"})
    except (OSError, asyncio.IncompleteReadError, asyncio.LimitOverrunError, asyncio.TimeoutError): pass
    except (ValueError, KeyError, TypeError, AttributeError, RecursionError): reply(400, {"error": "bad request"})
    except Exception as e: log("error:", repr(e)[:300])
    finally:
        if counted:
            PER_IP[ip] -= 1
            if PER_IP[ip] <= 0: del PER_IP[ip]
        try: await asyncio.wait_for(writer.drain(), 5)
        except (OSError, asyncio.TimeoutError): pass
        writer.close()

async def main():
    global DB
    MINE.mkdir(parents=True, exist_ok=True); DB = store(); words(); s = CFG["rooms_socket"]
    if s: Path(s).unlink(missing_ok=True); v = await asyncio.start_unix_server(client, s, limit=MAX_FRAME); os.chmod(s, 0o666)
    else: v = await asyncio.start_server(client, "127.0.0.1", int(CFG["rooms_port"]), limit=MAX_FRAME)
    stop = asyncio.Event(); [asyncio.get_running_loop().add_signal_handler(g, stop.set) for g in (signal.SIGTERM, signal.SIGINT)]; asyncio.get_running_loop().add_signal_handler(signal.SIGHUP, words); log("ExoCBF rooms on", s or CFG["rooms_port"], "" if Path(CFG["room"]).is_file() else "(without server scripts)")
    async def count():
        while True: (MINE / "rooms.new").write_text(json.dumps(dict(written=time.time(), stats=STATS, rooms=[dict(level=r.level["id"], code=r.code, private=r.private, players=[p.name for p in r.players.values()], scripts=bool(r.proc), cpu=round(r.spent, 2), age=round(time.monotonic() - r.born)) for r in ROOMS.values()]))); (MINE / "rooms.new").replace(MINE / "rooms.json"); await asyncio.sleep(5)
    async def watch():                                      # what the owner changes in the panel: deleted levels, blocked players, words
        while True:
            await asyncio.sleep(5); words()
            for r in list(ROOMS.values()):
                gone, blocked = ended(r.level, [p.id for p in r.players.values()])
                for p in list(r.players.values()):
                    if gone or p.id in blocked: p.out("This level was deleted." if gone else "This account is blocked.")
    t = asyncio.create_task(count()); w = asyncio.create_task(watch()); await stop.wait(); t.cancel(); w.cancel(); v.close()
    for r in list(ROOMS.values()):
        for p in list(r.players.values()): p.out("The server is restarting. Try again in a moment.")
    await asyncio.sleep(.3)
if __name__ == "__main__": asyncio.run(main())
