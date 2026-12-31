#!/usr/bin/env python3
"""ExoCBF server: accepts click-between-frames runs, replays every run in the real game engine, keeps the leaderboard.

Only the Python standard library is used. The replay itself runs in a headless copy of Exoracer (Wine + Xvfb) with the
ExoCBF version.dll in server mode; see Validator below.

  cbf_server.py serve                      run the server
  cbf_server.py runs [levelId]             list runs            cbf_server.py delete-run RUNID
  cbf_server.py players                    list players         cbf_server.py ban|unban PLAYERID
  cbf_server.py levels                     list level files     cbf_server.py pin-level LEVELID VERSION HASH
"""
import base64, collections, gzip, hashlib, http.client, json, os, re, secrets, shutil, signal, sqlite3, struct, subprocess, sys, threading, time
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

CFG = {k: os.environ.get("CBF_" + k.upper(), v) for k, v in dict(
    data="/var/lib/exo-cbf", game="/opt/exo-cbf/game", host="127.0.0.1", port="8787", validator_port="18787", idle_seconds="90", trust_proxy="0", rate="1").items()}
DATA, GAME = Path(CFG["data"]), Path(CFG["game"])
MAX_BODY = 48 << 20; MAX_TICKS = 60 * 60 * 15; MAX_EVENTS = 200_000; REPLAY_VERSION = 20
ID = re.compile(r"[A-Za-z0-9_-]{1,64}\Z")

SCHEMA = """
create table if not exists players(id integer primary key, name text not null, token_hash text not null unique, info text not null, banned integer not null default 0, created real not null);
create table if not exists runs(id text primary key, player integer not null references players(id), level text not null, version integer not null, claimed integer not null,
  time integer, status text not null, error text, level_hash text not null, events_hash text not null, ticks integer, inputs integer, details text, created real not null);
create index if not exists runs_board on runs(level, version, status, time);
create table if not exists levels(level text not null, version integer not null, hash text not null, pinned integer not null default 0, first_seen real not null, primary key(level, version, hash));
"""

def db():
    c = sqlite3.connect(DATA / "cbf.sqlite", timeout=20, isolation_level=None); c.row_factory = sqlite3.Row
    c.execute("pragma journal_mode=wal"); c.execute("pragma foreign_keys=on"); return c

class Bad(Exception):
    def __init__(self, msg, code=400): super().__init__(msg); self.code = code

# ---- upload format -----------------------------------------------------------------------------------------------
def parse_upload(b):
    """"CBF1" + 4 length-prefixed parts: json, events, replay, level file (may be empty)."""
    if b[:4] != b"CBF1": raise Bad("this mod version is not supported, please update")
    parts, p = [], 4
    for _ in range(4):
        if p + 4 > len(b): raise Bad("incomplete upload")
        n = struct.unpack_from("<I", b, p)[0]; p += 4
        if p + n > len(b): raise Bad("incomplete upload")
        parts.append(b[p:p + n]); p += n
    if p != len(b): raise Bad("incomplete upload")
    return parts

SLOTS = 8                                                # input moments per tick: 8 * 60 = 480 per second
def check_events(b):
    if len(b) < 16 or b[:4] != b"CBFE": raise Bad("bad input data")
    ver, ticks, n = struct.unpack_from("<III", b, 4)
    if ver != 1: raise Bad("this mod version is not supported, please update")
    if not 0 < ticks <= MAX_TICKS: raise Bad("the run is too long")
    if n > MAX_EVENTS or len(b) != 16 + 8 * n: raise Bad("bad input data")
    held, last, in_tick, inputs = 0, (-1, -1), 0, 0
    for tick, frac, kind, pad in struct.iter_unpack("<IHBB", b[16:]):
        if tick > ticks or kind > 2 or pad or tick < last[0]: raise Bad("bad input data")
        if tick != last[0]: in_tick = 0
        if kind == 2:                                    # respawn at a checkpoint: happens between ticks
            if in_tick: raise Bad("bad input data")
            last = (tick, -1); continue
        if tick == last[0] and frac <= last[1]: raise Bad("bad input data")
        in_tick += 1; inputs += 1
        if in_tick > SLOTS or kind == held: raise Bad("bad input data")
        if frac % (65536 // SLOTS): raise Bad("this leaderboard counts input 480 times per second, please update the mod")
        held, last = kind, (tick, frac)
    return ticks, inputs

class Reader:
    def __init__(s, b): s.b, s.p = b, 0
    def u(s, f): v = struct.unpack_from("<" + f, s.b, s.p)[0]; s.p += struct.calcsize("<" + f); return v
    def str(s):
        n = shift = 0
        while True:
            c = s.b[s.p]; s.p += 1; n |= (c & 127) << shift; shift += 7
            if c < 128: break
            if shift > 28: raise Bad("bad replay file")
        v = s.b[s.p:s.p + n].decode("utf-8", "replace"); s.p += n; return v

def check_replay(b, run_id, level, version, claimed, ticks):
    try:
        r = Reader(b)
        if b[:4] != b"NYA~": raise Bad("bad replay file")
        r.p = 4; ver = r.u("i")
        if ver != REPLAY_VERSION: raise Bad(f"replay format {ver} is not supported by this server")
        ok = r.str() == run_id and r.str() == level and r.u("i") == version and r.u("q") == claimed
        for _ in range(min(r.u("i"), 1000)): r.u("q")
        r.u("q"); duration = r.u("d")
    except (struct.error, IndexError): raise Bad("bad replay file")
    # the recording continues for the 0.4 s ending after the finish
    if not ok or not -0.1 < duration - ticks / 60 < 1: raise Bad("the replay does not belong to this run")

# ---- anticheat: replay in the real engine ----------------------------------------------------------------------------
XVFB = ["xvfb-run", "-a", "-s", "-screen 0 640x480x24 -nolisten tcp -extension GLX"]     # no OpenGL: not needed, and GPU drivers can crash Xvfb
class Validator:
    """One headless game process. It is started when a run arrives and stopped after some idle time."""
    def __init__(self):
        self.proc = None; self.jobs = DATA / "jobs"; self.prefix = DATA / "wine"; self.runs = 0; self.used = 0
        self.port = int(CFG["validator_port"]); self.lock = threading.RLock()
        self.game_hash = hashlib.sha256((GAME / "GameAssembly.dll").read_bytes()).hexdigest()
        self.builds = {self.game_hash}                   # the same game version on Windows, Linux and macOS
        try: lines = Path(__file__).with_name("builds.txt").read_text().splitlines()
        except OSError: lines = []
        for l in lines:
            w = set(l.split("#")[0].lower().split())
            if self.game_hash in w: self.builds |= w
    def env(self):
        e = {k: v for k, v in os.environ.items() if k in ("PATH", "LANG", "TMPDIR")}
        run = DATA / "run"; run.mkdir(mode=0o700, exist_ok=True)            # private, so Wine never finds a real desktop session
        e.update(HOME=str(DATA), XDG_RUNTIME_DIR=str(run), WINEPREFIX=str(self.prefix), WINEDEBUG="-all", WINEDLLOVERRIDES="version=n,b;mscoree=;mshtml=;winemenubuilder.exe=",
                 EXO_CBF_SERVER="1", EXO_CBF_DIR="Z:" + str(self.jobs).replace("/", "\\"), EXO_CBF_PORT=str(self.port))
        if os.environ.get("EXO_CBF_TRACE"): e["EXO_CBF_TRACE"] = "1"
        return e
    def level_path(self, level, version):
        users = self.prefix / "drive_c/users"
        user = next((d.name for d in users.iterdir() if d.is_dir() and d.name != "Public"), None) if users.is_dir() else None
        if not user: raise RuntimeError("wine prefix has no user folder")
        return users / user / "AppData/LocalLow/Nyan Studio Games/Exoracer/levels/downloaded" / f"{level}-{version}.level"
    def alive(self): return self.proc is not None and self.proc.poll() is None
    def wineserver(self, flag):
        ws = shutil.which("wineserver") or next((str(p) for p in Path("/usr/lib").glob("*/wine/wineserver")), None)
        if ws: subprocess.run([ws, flag], env=self.env(), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
    def start(self):
        if self.alive(): return
        if not (self.prefix / "system.reg").exists():                     # the game can not open its window while Wine is still setting up a new prefix
            print("creating the Wine prefix", flush=True); self.prefix.mkdir(parents=True, exist_ok=True)
            subprocess.run([*XVFB, "wine", "wineboot", "-i"], env=self.env(), cwd=DATA, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=170); self.wineserver("-w")
        try: self.launch()
        except RuntimeError: print("replay engine did not start, trying once more", flush=True); self.stop(); self.launch()
    def launch(self):
        self.stop(); self.jobs.mkdir(parents=True, exist_ok=True); log = open(DATA / "validator.log", "wb")
        self.proc = subprocess.Popen([*XVFB, "wine", "Exoracer.exe", "-batchmode", "-nographics", "-logFile", "Z:" + str(DATA / "unity.log").replace("/", "\\")],
                                     cwd=GAME, env=self.env(), stdout=log, stderr=log, stdin=subprocess.DEVNULL, start_new_session=True)
        t0 = time.time(); self.runs = 0
        while time.time() - t0 < 60:
            if not self.alive(): raise RuntimeError("the replay engine exited during startup, see unity.log and game/cbf.log")
            try:
                if self.call("GET", "/", None, 2)[0] == 200: print(f"replay engine ready after {time.time() - t0:.1f} s", flush=True); return
            except OSError: pass
            time.sleep(0.25)
        self.stop(); raise RuntimeError("the replay engine did not start")
    def stop(self):
        if self.proc is None: return
        for sig in (signal.SIGTERM, signal.SIGKILL):
            try: os.killpg(self.proc.pid, sig)
            except ProcessLookupError: break
            try: self.proc.wait(3); break
            except subprocess.TimeoutExpired: pass
        self.wineserver("-k")                                             # Wine starts helper processes of its own
        self.proc = None
    def call(self, method, path, body, timeout):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=timeout)
        try: c.request(method, path, body, {"Host": f"127.0.0.1:{self.port}", "Content-Type": "application/json"}); r = c.getresponse(); return r.status, r.read()
        finally: c.close()
    def replay(self, run_id, level, version, claimed, ticks, events, replay, level_file):
        """Returns (validator reply, details written by the mod)."""
        with self.lock:
            if self.runs >= 300: self.stop()
            self.start(); self.runs += 1; self.used = time.time(); job = self.jobs / run_id; lp = self.level_path(level, version)
            try:
                job.with_suffix(".events").write_bytes(events); job.with_suffix(".result").unlink(missing_ok=True)
                lp.parent.mkdir(parents=True, exist_ok=True); lp.unlink(missing_ok=True)
                if level_file: lp.write_bytes(level_file)
                user = dict(id="cbf", displayName="cbf", skin="", gliderSkin="", hookSkin="", trail="", secondaryTrail="")
                body = json.dumps(dict(run=dict(id=run_id, user=user, levelId=level, levelVersion=version, time=claimed, lapTimes=[]),
                                       replayData=base64.b64encode(gzip.compress(replay, 1)).decode()))
                try: code, out = self.call("POST", "/validateReplay", body, 20 + ticks / 300)
                except OSError: self.stop(); raise Bad("the run could not be replayed in time")
                if code != 200: raise Bad("the level could not be loaded on the server")
                try: det = json.loads(job.with_suffix(".result").read_text())
                except (OSError, ValueError): self.stop(); raise RuntimeError("the replay engine gave no result")
                return json.loads(out), det
            finally:
                self.used = time.time(); lp.unlink(missing_ok=True)
                for s in (".events", ".result"): job.with_suffix(s).unlink(missing_ok=True)
    def idle(self):
        with self.lock:
            if self.alive() and time.time() - self.used > float(CFG["idle_seconds"]): self.stop()

def judge(res, det, claimed, ticks):
    """The verdict on one replay: None = accepted, otherwise the reason."""
    if res.get("error"): return "the server could not replay the run"
    if not det.get("loaded"): return "the inputs were not loaded"
    if res.get("replayEndedBeforeFinish") or not res.get("time"): return "the inputs do not reach the finish"
    if det.get("badRevives"): return "a respawn was used without a checkpoint"
    if abs(res["time"] - claimed) > 1: return f"the replay finishes in {res['time'] / 1000:.3f}s, not {claimed / 1000:.3f}s"
    if det.get("unusedInputs"): return "there are inputs after the finish"
    if det.get("differences", 0) > max(3, ticks // 50): return "the replay file does not match the inputs"
    return None

class Worker(threading.Thread):
    def __init__(self, validator): super().__init__(daemon=True); self.v = validator; self.wake = threading.Event()
    def run(self):
        c = db(); c.execute("update runs set status='queued' where status='running'")
        while True:
            r = c.execute("select * from runs where status='queued' order by created limit 1").fetchone()
            if not r: self.v.idle(); self.wake.wait(5); self.wake.clear(); continue
            c.execute("update runs set status='running' where id=?", (r["id"],))
            try: status, err, t, det = self.check(r)
            except Bad as e: status, err, t, det = "rejected", str(e), None, {}
            except Exception as e:
                print("validator error:", repr(e), flush=True); status, err, t, det = "failed", "server error, please tell the server owner", None, {"exception": repr(e)}
            c.execute("update runs set status=?, error=?, time=?, details=? where id=?", (status, err, t, json.dumps(det), r["id"]))
            if status == "accepted": self.keep_best(c, r)
            else: run_file(r["id"], ".replay.gz").unlink(missing_ok=True)
            print(f"run {r['id']} player {r['player']} level {r['level']}-{r['version']}: {status} {err or t} {json.dumps(det)}", flush=True)
    def check(self, r):
        ev = run_file(r["id"], ".events").read_bytes(); rep = gzip.decompress(run_file(r["id"], ".replay.gz").read_bytes())
        lf = level_file(r["level"], r["version"], r["level_hash"]).read_bytes() if r["level_hash"] != "none" else b""
        # The engine itself has tiny contact-order differences between processes, so nobody is rejected on one try.
        for attempt in range(3):
            if attempt == 2: self.v.stop()
            res, det = self.v.replay(r["id"], r["level"], r["version"], r["claimed"], r["ticks"], ev, rep, lf); det["attempts"] = attempt + 1
            err = judge(res, det, r["claimed"], r["ticks"])
            if err is None: return "accepted", None, res["time"], det
        return "rejected", err, None, det
    def keep_best(self, c, r):
        """One run per player and level version: the fastest."""
        rows = c.execute("select id from runs where player=? and level=? and version=? and level_hash=? and status='accepted' order by time, created", (r["player"], r["level"], r["version"], r["level_hash"])).fetchall()
        for x in rows[1:]:
            c.execute("update runs set status='superseded' where id=?", (x["id"],))
            for s in (".replay.gz", ".events"): run_file(x["id"], s).unlink(missing_ok=True)

def run_file(i, s): return DATA / "runs" / (i + s)
def level_file(level, version, h): return DATA / "levels" / f"{level}-{version}-{h}.level"

# ---- leaderboard ---------------------------------------------------------------------------------------------------
def canonical(c, level, version):
    """The level file that counts: pinned by the admin, else the one used by most players, else the oldest."""
    r = c.execute("""select l.hash from levels l left join runs r on r.level=l.level and r.version=l.version and r.level_hash=l.hash and r.status in ('accepted','superseded')
      where l.level=? and l.version=? group by l.hash order by l.pinned desc, count(distinct r.player) desc, l.first_seen limit 1""", (level, version)).fetchone()
    return r["hash"] if r else "none"
BOARD = """select r.*, p.name, p.info from runs r join players p on p.id=r.player where r.level=? and r.version=? and r.level_hash=? and r.status='accepted' and p.banned=0"""
def run_json(r):
    i = json.loads(r["info"])
    u = dict(id=f"cbf-{r['player']}", displayName=r["name"], clubName=None, **{k: i.get(k) or "default" for k in ("playerIcon", "skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail")}, country=i.get("country", 0))
    return dict(id=r["id"], user=u, levelId=r["level"], levelVersion=r["version"], country=i.get("country", 0), time=r["time"], serverTime=r["time"], lapTimes=[], date=datetime.fromtimestamp(r["created"], timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), platform=16, **{"global": True})
def rank(c, r):
    h = canonical(c, r["level"], r["version"])
    if r["level_hash"] != h: return 0
    return 1 + c.execute(BOARD.replace("r.*, p.name, p.info", "count(*)") + " and (r.time<? or (r.time=? and r.created<?))", (r["level"], r["version"], h, r["time"], r["time"], r["created"])).fetchone()[0]

# ---- HTTP ------------------------------------------------------------------------------------------------------------
class Limits:
    def __init__(self): self.d = collections.defaultdict(collections.deque); self.l = threading.Lock()
    def hit(self, key, n, seconds):
        n *= int(CFG["rate"])
        with self.l:
            q, now = self.d[key], time.time()
            while q and now - q[0] > seconds: q.popleft()
            if len(q) >= n: raise Bad("too many requests, please wait a moment", 429)
            q.append(now)
            if len(self.d) > 20000: self.d = collections.defaultdict(collections.deque, {k: v for k, v in self.d.items() if v and now - v[-1] < 3600})

class Handler(BaseHTTPRequestHandler):
    server_version = "web"; sys_version = ""; protocol_version = "HTTP/1.1"; timeout = 60
    def log_message(self, *a): pass
    def ip(self):
        fwd = self.headers.get("X-Forwarded-For") if CFG["trust_proxy"] == "1" else None
        return fwd.split(",")[-1].strip() if fwd else self.client_address[0]
    def send(self, code, data, ctype="application/json"):
        b = data if isinstance(data, bytes) else json.dumps(data).encode()
        self.send_response(code); self.send_header("Content-Type", ctype); self.send_header("Content-Length", str(len(b))); self.send_header("X-Content-Type-Options", "nosniff"); self.end_headers(); self.wfile.write(b)
    def player(self, c, need=True):
        t = self.headers.get("Authorization", ""); t = t[7:] if t.startswith("Bearer ") else ""
        p = c.execute("select * from players where token_hash=?", (hashlib.sha256(t.encode()).hexdigest(),)).fetchone() if t else None
        if need and not p: raise Bad("unknown account", 401)
        if need and p["banned"]: raise Bad("this account is banned", 403)
        return p
    def handle_any(self, method):
        self.length = 0; c = None
        try:
            u = urlparse(self.path); q = {k: v[0] for k, v in parse_qs(u.query).items()}; f = ROUTES.get((method, u.path))
            if method == "POST":
                try: self.length = int(self.headers.get("Content-Length", "-1"))
                except ValueError: self.length = -1
                if not 0 <= self.length <= MAX_BODY: self.close_connection = True; raise Bad("the upload is too big", 413)
            LIMITS.hit(("all", self.ip()), 240, 60)
            if not f: self.close_connection = True; raise Bad("not found", 404)
            c = db(); f(self, c, q)
        except Bad as e: self.close_connection = True; self.send(e.code, {"error": str(e)})
        except (BrokenPipeError, ConnectionResetError, TimeoutError): self.close_connection = True
        except Exception as e: print("request error:", self.path, repr(e), flush=True); self.close_connection = True; self.send(500, {"error": "server error"})
        finally:
            if c: c.close()
    def do_GET(self): self.handle_any("GET")
    def do_POST(self): self.handle_any("POST")
    def body(self, limit):
        if self.length > limit: raise Bad("the upload is too big", 413)
        b = self.rfile.read(self.length)
        if len(b) != self.length: raise Bad("incomplete upload")
        return b

def level_args(q):
    if not ID.match(q.get("levelId", "")) or not re.fullmatch(r"\d{1,6}", q.get("levelVersion", "")): raise Bad("bad level")
    return q["levelId"], int(q["levelVersion"])
def clean_info(j):
    s = lambda k: re.sub(r"[^A-Za-z0-9_.-]", "", str(j.get(k) or ""))[:64]
    name = re.sub(r"[\x00-\x1f\x7f<>]", "", str(j.get("name") or "")).strip()[:24] or "Player"       # < > would be markup in the game's text labels
    co = j.get("country"); co = co if isinstance(co, int) and 0 <= co < 400 else 0
    return name, json.dumps(dict(country=co, **{k: s(k) for k in ("playerIcon", "skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail")}))
def obj(b):
    try: j = json.loads(b)
    except ValueError: raise Bad("bad data")
    if not isinstance(j, dict): raise Bad("bad data")
    return j

def register(h, c, q):
    LIMITS.hit(("reg", h.ip()), 20, 3600); name, info = clean_info(obj(h.body(8192))); t = secrets.token_urlsafe(32)
    i = c.execute("insert into players(name, token_hash, info, created) values(?,?,?,?)", (name, hashlib.sha256(t.encode()).hexdigest(), info, time.time())).lastrowid
    h.send(200, {"playerId": i, "token": t})

def status_json(c, r):
    o = {"runId": r["id"], "status": "accepted" if r["status"] == "superseded" else r["status"]}
    if r["error"]: o["error"] = r["error"]
    if r["time"]: o.update(timeMs=r["time"], rank=rank(c, r))
    return o
MIN_MOD = (1, 4, 2)                                      # older versions time input or the finish differently
def submit(h, c, q):
    p = h.player(c); LIMITS.hit(("run", p["id"]), 20, 60); js, ev, rep, lf = parse_upload(h.body(MAX_BODY)); j = obj(js)
    rid, level, ver, ms = j.get("runId"), j.get("levelId"), j.get("levelVersion"), j.get("timeMs")
    if not (isinstance(rid, str) and ID.match(rid) and isinstance(level, str) and ID.match(level) and type(ver) is int and 0 <= ver < 10**6 and type(ms) is int and 0 < ms < 10**8): raise Bad("bad run data")
    v = re.fullmatch(r"(\d{1,4})\.(\d{1,4})\.(\d{1,4})", str(j.get("mod")))
    if not v or tuple(map(int, v.groups())) < MIN_MOD: raise Bad("this server needs ExoCBF " + ".".join(map(str, MIN_MOD)) + " or newer, please update the mod")
    if j.get("gameHash") not in VALIDATOR.builds: raise Bad("your game version differs from the server's, update the game or ask the server owner to update")
    if len(lf) > 16 << 20 or len(rep) > 24 << 20: raise Bad("the upload is too big", 413)
    ticks, inputs = check_events(ev); check_replay(rep, rid, level, ver, ms, ticks)
    old = c.execute("select * from runs where id=?", (rid,)).fetchone()
    if old:
        if old["player"] != p["id"]: raise Bad("this run was already uploaded by someone else")
        return h.send(200, status_json(c, old))
    eh = hashlib.sha256(ev[16:]).hexdigest()
    if inputs >= 4 and c.execute("select 1 from runs where level=? and version=? and events_hash=? and player<>?", (level, ver, eh, p["id"])).fetchone(): raise Bad("these inputs are a copy of another player's run")
    if c.execute("select count(*) from runs where status in ('queued','running')").fetchone()[0] > 200: raise Bad("the server is busy, try again later", 503)
    lh = hashlib.sha256(lf).hexdigest()[:32] if lf else "none"
    if lf and not level_file(level, ver, lh).exists():
        LIMITS.hit(("lvl", p["id"]), 60, 3600); level_file(level, ver, lh).write_bytes(lf)
    c.execute("insert or ignore into levels(level, version, hash, first_seen) values(?,?,?,?)", (level, ver, lh, time.time()))
    name, info = clean_info(j); c.execute("update players set name=?, info=? where id=?", (name, info, p["id"]))
    run_file(rid, ".events").write_bytes(ev); run_file(rid, ".replay.gz").write_bytes(gzip.compress(rep, 6))
    c.execute("insert into runs(id, player, level, version, claimed, status, level_hash, events_hash, ticks, inputs, created) values(?,?,?,?,?,'queued',?,?,?,?,?)", (rid, p["id"], level, ver, ms, lh, eh, ticks, inputs, time.time()))
    WORKER.wake.set(); h.send(200, {"runId": rid, "status": "queued"})

def run_status(h, c, q):
    r = c.execute("select * from runs where id=? and player=?", (q.get("runId", ""), h.player(c)["id"])).fetchone()
    if not r: raise Bad("run not found", 404)
    h.send(200, status_json(c, r))
# The game counts positions from 0 and shows -2 as "no position".
def board(h, c, q):
    level, ver = level_args(q); rows = c.execute(BOARD + " order by r.time, r.created limit 500", (level, ver, canonical(c, level, ver))).fetchall(); p = h.player(c, False)
    if "country" in q: rows = [r for r in rows if str(json.loads(r["info"]).get("country")) == q["country"]]
    h.send(200, {"runs": [run_json(r) for r in rows[:200]], "position": next((i for i, r in enumerate(rows) if p and r["player"] == p["id"]), -2)})
def me(h, c, q):
    level, ver = level_args(q); p = h.player(c, False)
    r = c.execute(BOARD + " and r.player=? order by r.time limit 1", (level, ver, canonical(c, level, ver), p["id"])).fetchone() if p else None
    h.send(200, {"run": run_json(r) if r else None, "position": rank(c, r) - 1 if r else -2})
def get_replay(h, c, q):
    i = q.get("runId", ""); f = run_file(i, ".replay.gz") if ID.match(i) else None
    if not f or not c.execute("select 1 from runs r join players p on p.id=r.player where r.id=? and r.status='accepted' and p.banned=0", (i,)).fetchone() or not f.exists(): raise Bad("replay not found", 404)
    h.send(200, f.read_bytes(), "application/octet-stream")
def health(h, c, q): h.send(200, {"ok": True, "gameHash": VALIDATOR.game_hash, "queued": c.execute("select count(*) from runs where status in ('queued','running')").fetchone()[0], "engineRunning": VALIDATOR.alive()})
ROUTES = {("POST", "/v1/register"): register, ("POST", "/v1/runs"): submit, ("GET", "/v1/runs"): run_status, ("GET", "/v1/leaderboard"): board, ("GET", "/v1/me"): me, ("GET", "/v1/replay"): get_replay, ("GET", "/healthz"): health}
LIMITS = Limits(); VALIDATOR = WORKER = None

def serve():
    global VALIDATOR, WORKER
    for d in ("runs", "levels", "jobs"): (DATA / d).mkdir(parents=True, exist_ok=True)
    c = db(); c.executescript(SCHEMA); c.close()
    VALIDATOR = Validator(); WORKER = Worker(VALIDATOR); WORKER.start()
    s = ThreadingHTTPServer((CFG["host"], int(CFG["port"])), Handler); s.daemon_threads = True
    def bye(*_): threading.Thread(target=s.shutdown).start()
    signal.signal(signal.SIGTERM, bye); signal.signal(signal.SIGINT, bye)
    print(f"ExoCBF server on {CFG['host']}:{CFG['port']}, game {VALIDATOR.game_hash[:12]}", flush=True)
    try: s.serve_forever()
    finally: VALIDATOR.stop()

def admin(a):
    c = db(); c.executescript(SCHEMA); show = lambda sql, *p: [print("  ".join(str(x) for x in r)) for r in c.execute(sql, p)]
    if a[0] == "runs": show("select r.id, r.level||'-'||r.version, coalesce(r.time, r.claimed), r.status, p.id, p.name, coalesce(r.error,'') from runs r join players p on p.id=r.player where ?='' or r.level=? order by r.level, r.time", *(a[1:2] or [""]) * 2)
    elif a[0] == "players": show("select id, name, case banned when 1 then 'BANNED' else '' end, datetime(created,'unixepoch') from players")
    elif a[0] == "levels": show("select l.level, l.version, l.hash, case l.pinned when 1 then 'PINNED' else '' end, (select count(distinct player) from runs r where r.level=l.level and r.version=l.version and r.level_hash=l.hash)||' players' from levels l")
    elif a[0] == "delete-run" and len(a) == 2:
        n = c.execute("delete from runs where id=?", (a[1],)).rowcount
        if n: [run_file(a[1], s).unlink(missing_ok=True) for s in (".replay.gz", ".events")]
        print("deleted" if n else "no such run")
    elif a[0] in ("ban", "unban") and len(a) == 2: print("done" if c.execute("update players set banned=? where id=?", (a[0] == "ban", a[1])).rowcount else "no such player")
    elif a[0] == "pin-level" and len(a) == 4:
        c.execute("update levels set pinned=0 where level=? and version=?", a[1:3]); print("done" if c.execute("update levels set pinned=1 where level=? and version=? and hash=?", a[1:4]).rowcount else "no such level file")
    else: sys.exit(__doc__)
if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    serve() if sys.argv[1] == "serve" else admin(sys.argv[1:])
