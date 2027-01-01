#!/usr/bin/env python3
"""ExoCBF server: accepts click-between-frames runs, replays every run in the real game engine, keeps the leaderboard.

Only the Python standard library is used. The replay itself runs in a headless copy of Exoracer (Wine + Xvfb) with the
ExoCBF version.dll in server mode; see Validator below.

  cbf_server.py serve                      run the server
  cbf_server.py runs [levelId]             list runs            cbf_server.py delete-run RUNID
  cbf_server.py players                    list players         cbf_server.py ban|unban PLAYERID
  cbf_server.py levels                     list level files     cbf_server.py pin-level LEVELID VERSION HASH
"""
import base64, collections, gzip, hashlib, http.client, ipaddress, json, os, re, resource, secrets, shutil, signal, socket, sqlite3, struct, subprocess, sys, threading, time, unicodedata, zlib
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

CFG = {k: os.environ.get("CBF_" + k.upper(), v) for k, v in dict(
    data="/var/lib/exo-cbf", game="/opt/exo-cbf/game", host="127.0.0.1", port="8787", socket="", validator_port="18787", idle_seconds="90", trust_proxy="0", rate="1", max_disk_mb="5120", sim=str(Path(__file__).resolve().parent / "sim")).items()}
DATA, GAME = Path(CFG["data"]), Path(CFG["game"])
MAX_LEVEL = 8 << 20; MAX_REPLAY = 16 << 20; MAX_BODY = MAX_LEVEL + MAX_REPLAY + (2 << 20); MAX_TICKS = 60 * 60 * 15; MAX_EVENTS = 200_000; REPLAY_VERSION = 20
ID = re.compile(r"[A-Za-z0-9_-]{1,64}\Z")
RUN_ID = re.compile(r"[0-9A-Fa-f]{8}(-[0-9A-Fa-f]{4}){3}-[0-9A-Fa-f]{12}\Z")      # becomes a file name, also inside Wine, where names like CON are devices

SCHEMA = """
create table if not exists players(id integer primary key, name text not null, token_hash text not null unique, info text not null, banned integer not null default 0, created real not null);
create table if not exists runs(id text primary key, player integer not null references players(id), level text not null, version integer not null, claimed integer not null,
  time integer, status text not null, error text, level_hash text not null, events_hash text not null, ticks integer, inputs integer, details text, created real not null);
create index if not exists runs_board on runs(level, version, status, time);
create table if not exists news(id integer primary key autoincrement, run text not null, level text not null, version integer not null, level_name text not null, player text not null,
  time integer not null, rank integer not null, best integer, created real not null);
create table if not exists levels(level text not null, version integer not null, hash text not null, pinned integer not null default 0, first_seen real not null, primary key(level, version, hash));
"""

def setup_db():
    c = db(); c.executescript(SCHEMA)
    has = lambda t: [r["name"] for r in c.execute(f"pragma table_info({t})")]
    if "tries" not in has("runs"): c.execute("alter table runs add column tries integer not null default 0")
    if "client" not in has("runs"): c.execute("alter table runs add column client text not null default ''")             # system and mod version, e.g. "linux 1.5.1"
    if "level_name" not in has("runs"): c.execute("alter table runs add column level_name text not null default ''")      # what the player's game calls the level, only for the message on Discord
    if "seen" not in has("players"): c.execute("alter table players add column seen real not null default 0")
    return c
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
    if len(b) > min(MAX_REPLAY, (64 << 10) + 256 * ticks): raise Bad("the replay file is too big for this run")      # real ones need about 85 bytes per tick; other players download this file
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
        self.builds = {self.game_hash: "windows"}        # the same game version on other systems: hash -> system
        try: lines = Path(__file__).with_name("builds.txt").read_text().splitlines()
        except OSError: lines = []
        for l in lines:
            w = l.split("#")[0].lower().split()
            if self.game_hash in w: self.builds.update(zip(w, ("windows", "linux", "mac", "android")))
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
        except RuntimeError: print("replay engine did not start, trying once more", flush=True); STATS.problem("engine", "The replay engine got stuck while starting. The server started it again."); self.stop(); self.launch()
    def launch(self):
        STATS.add("engine")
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

class Simulator:
    """The C++ port of the game's physics and scripts. Much faster than the game, and there is one build for each system, because their maths differ in the last digit.
    It only ever says yes: a run that it does not accept, or can not judge, is checked in the real game."""
    ORDERS = range(int(os.environ.get("CBF_SIM_ORDERS", "16")))        # the real game is not always the same: what was played before decides which of two edges is touched first. These are different pasts
    def __init__(self): self.dir = Path(CFG["sim"])
    def check(self, r, system, game):
        """Returns (details, None) if the run is valid, otherwise (None, why not)."""
        builds = [b for b in dict.fromkeys((system, "windows")) if (self.dir / f"sim-{b}").is_file()]      # Windows last: it is what the real game on this server would say
        if not builds: return None, "no simulator"
        try: known = (self.dir / "GAME").read_text().split()
        except OSError: known = []
        if VALIDATOR.game_hash not in known: return None, "the simulator was made for another version of the game"
        tmp = DATA / "jobs" / (r["id"] + ".replay"); why = ""; end = time.time() + 40; seen = {}
        try:
            tmp.write_bytes(gzip.decompress(run_file(r["id"], ".replay.gz").read_bytes())); level = str(level_file(r["level"], r["version"], r["level_hash"])) if r["level_hash"] != "none" else "-"
            args = ["--level", level, "--id", f"{r['level']}-{r['version']}", "--game", str(game), "--events", str(run_file(r["id"], ".events")), "--replay", str(tmp)]
            for order in self.ORDERS:
                for b in list(builds):
                    if time.time() > end: return None, why or "too slow"
                    j, err = self.once(b, args + ["--order", str(order)], r)
                    if not err: return dict(j, system=b, order=order), None
                    why = why or f"{b}: {err}"
                    if j is not None: seen.setdefault(b, []).append(j)
                    if j is None or len(seen[b]) == 4 and all(x == j for x in seen[b]): builds.remove(b)      # it can not judge this run, or the order makes no difference in it
            return None, why
        except (OSError, ValueError, KeyError, EOFError, zlib.error) as e: return None, "simulator: " + type(e).__name__
        finally: tmp.unlink(missing_ok=True)
    def once(self, system, args, r):
        def limits():
            resource.setrlimit(resource.RLIMIT_CPU, (10, 11)); resource.setrlimit(resource.RLIMIT_AS, (1 << 30, 1 << 30)); resource.setrlimit(resource.RLIMIT_FSIZE, (0, 0)); resource.setrlimit(resource.RLIMIT_CORE, (0, 0)); resource.setrlimit(resource.RLIMIT_NOFILE, (32, 32))
        try: p = subprocess.run([str(self.dir / f"sim-{system}"), "check", *args], stdin=subprocess.DEVNULL, capture_output=True, timeout=20, env={"LANG": "C"}, cwd="/", preexec_fn=limits)
        except subprocess.SubprocessError as e: return None, type(e).__name__
        if p.returncode not in (0, 3): return None, f"stopped with {p.returncode}"
        try: j = json.loads(p.stdout)
        except ValueError: j = None
        if not isinstance(j, dict): return None, "an answer that makes no sense"
        if p.returncode == 3: return None, "not supported: " + str(j.get("unsupported", ""))[:200]
        if any(type(j.get(k)) is not int for k in ("time", "ticks", "claimedTicks", "unusedInputs", "differences", "badRevives")) or j.get("loaded") is not True or type(j.get("replayEndedBeforeFinish")) is not bool: return None, "an incomplete answer"
        return j, judge(j, j, r["claimed"], r["ticks"]) or ("the replay file does not match the inputs" if j["differences"] else None) or ("not as long as the run" if not j["ticks"] == j["claimedTicks"] == r["ticks"] else None)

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
    def __init__(self, validator): super().__init__(daemon=True); self.v = validator; self.sim = Simulator(); self.wake = threading.Event()
    def run(self):
        c = db(); cleaned = 0
        # A run that was being replayed when the server went down gets one more chance. Without the limit, a run that crashes the server would do so for ever.
        for r in c.execute("select * from runs where status='running' and tries>=2").fetchall():
            c.execute("update runs set status='failed', error='server error, please tell the server owner' where id=?", (r["id"],)); self.forget(c, r); print(f"run {r['id']} given up after {r['tries']} interrupted tries", flush=True)
        c.execute("update runs set status='queued' where status='running'")
        while True:
            # the player with the fewest runs in the last hour comes first, so nobody can keep the others waiting
            r = c.execute("""select * from runs r where status='queued' order by (select count(*) from runs x where x.player=r.player and x.status<>'queued' and x.created>?), created limit 1""", (time.time() - 3600,)).fetchone()
            if not r:
                if time.time() - cleaned > 3600: cleaned = time.time(); c.execute("delete from runs where status in ('rejected','failed') and created<?", (cleaned - 30 * 86400,))
                self.v.idle(); self.wake.wait(5); self.wake.clear(); continue
            c.execute("update runs set status='running', tries=tries+1 where id=?", (r["id"],))
            try: status, err, t, det = self.check(r)
            except Bad as e: status, err, t, det = "rejected", str(e), None, {}
            except Exception as e:
                print("validator error:", repr(e), flush=True); STATS.problem("replay", repr(e)); status, err, t, det = "failed", "server error, please tell the server owner", None, {"exception": repr(e)}
            if STOPPING.is_set(): return                                  # the engine was closed under this run: it is replayed after the restart
            c.execute("update runs set status=?, error=?, time=?, details=? where id=?", (status, err, t, json.dumps(det), r["id"]))
            if status == "accepted": self.keep_best(c, r); self.tell(c, r["id"])
            else: self.forget(c, r)
            print(f"run {r['id']} player {r['player']} level {r['level']}-{r['version']}: {status} {err or t} {json.dumps(det)}", flush=True)
    def forget(self, c, r):
        """Deletes the files of a run that did not count, and its level file if no other run needs it."""
        for s in (".replay.gz", ".events"): run_file(r["id"], s).unlink(missing_ok=True)
        with FILES:
            k = (r["level"], r["version"], r["level_hash"])
            if c.execute("select 1 from runs where level=? and version=? and level_hash=? and status in ('queued','running','accepted','superseded')", k).fetchone(): return
            if c.execute("delete from levels where level=? and version=? and hash=? and pinned=0", k).rowcount and k[2] != "none": level_file(*k).unlink(missing_ok=True)
    def check(self, r):
        ev = run_file(r["id"], ".events").read_bytes(); rep = gzip.decompress(run_file(r["id"], ".replay.gz").read_bytes())
        lf = level_file(r["level"], r["version"], r["level_hash"]).read_bytes() if r["level_hash"] != "none" else b""
        system = (r["client"] or "windows").split()[0]; fast, why = self.sim.check(r, system, GAME)
        if fast: STATS.add("sim"); return "accepted", None, fast["time"], dict(fast, by="simulator")
        STATS.add("simno")
        # The engine itself has tiny contact-order differences between processes, so nobody is rejected on one try.
        for attempt in range(3):
            if attempt == 2: self.v.stop()
            res, det = self.v.replay(r["id"], r["level"], r["version"], r["claimed"], r["ticks"], ev, rep, lf); det.update(attempts=attempt + 1, by="game", simulator=why)
            err = judge(res, det, r["claimed"], r["ticks"])
            if err is None: return "accepted", None, res["time"], det
        return "rejected", err, None, det
    def keep_best(self, c, r):
        """One run per player and level version: the fastest."""
        rows = c.execute("select id from runs where player=? and level=? and version=? and level_hash=? and status='accepted' order by time, created", (r["player"], r["level"], r["version"], r["level_hash"])).fetchall()
        for x in rows[1:]:
            c.execute("update runs set status='superseded' where id=?", (x["id"],))
            for s in (".replay.gz", ".events"): run_file(x["id"], s).unlink(missing_ok=True)

    def tell(self, c, i):
        """Notes a run that reached the top 10 of its level. cbf_discord.py, a service of its own, reads these notes and posts them: this one has no network."""
        r = c.execute("select r.*, p.name, p.banned from runs r join players p on p.id=r.player where r.id=?", (i,)).fetchone()
        if not r or r["status"] != "accepted" or r["banned"]: return
        n = rank(c, r)
        if not 1 <= n <= 10: return
        # the best time before this run, which can be the player's own
        name = r["level_name"] or (c.execute("select level_name from runs where level=? and version=? and level_name<>'' order by created desc limit 1", (r["level"], r["version"])).fetchone() or [""])[0]      # older versions of the mod do not send it, but maybe another player's did
        best = c.execute("select min(r.time) from runs r join players p on p.id=r.player where r.level=? and r.version=? and r.level_hash=? and r.status in ('accepted','superseded') and p.banned=0 and r.id<>?", (r["level"], r["version"], r["level_hash"], i)).fetchone()[0]
        c.execute("insert into news(run, level, version, level_name, player, time, rank, best, created) values(?,?,?,?,?,?,?,?,?)", (i, r["level"], r["version"], name, r["name"], r["time"], n, best, time.time()))
        c.execute("delete from news where created<?", (time.time() - 7 * 86400,))

def run_file(i, s): return DATA / "runs" / (i + s)
def level_file(level, version, h): return DATA / "levels" / f"{level}-{version}-{h}.level"
def storage_used():
    n = 0
    for d in ("runs", "levels"):
        for e in os.scandir(DATA / d):
            try: n += e.stat().st_size
            except FileNotFoundError: pass                # just deleted
    return n
def storage_full():
    return storage_used() > int(CFG["max_disk_mb"]) << 20 or shutil.disk_usage(DATA).free < 2 << 30

# ---- leaderboard ---------------------------------------------------------------------------------------------------
def canonical(c, level, version):
    """The level file that counts: pinned by the admin, else the game's own ("none", it can only be replayed if the level is part of the game),
    else the first one with a verified run. Never the one with the most players: accounts are free, so that could be taken over."""
    r = c.execute("""select l.hash from levels l left join runs r on r.level=l.level and r.version=l.version and r.level_hash=l.hash and r.status in ('accepted','superseded')
      where l.level=? and l.version=? group by l.hash having l.pinned or count(r.id) order by l.pinned desc, l.hash='none' desc, min(r.created) limit 1""", (level, version)).fetchone()
    return r["hash"] if r else "none"
BOARD = """select r.*, p.name, p.info from runs r join players p on p.id=r.player where r.level=? and r.version=? and r.level_hash=? and r.status='accepted' and p.banned=0"""
def run_json(r):
    i = json.loads(r["info"])
    u = dict(id=f"cbf-{r['player']}", displayName=r["name"], clubName=None, **{k: i.get(k) or "default" for k in ("playerIcon", "skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail")}, country=i.get("country", 0))
    return dict(id=r["id"], user=u, levelId=r["level"], levelVersion=r["version"], country=i.get("country", 0), time=r["time"], serverTime=r["time"], lapTimes=[], date=datetime.fromtimestamp(r["created"], timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), platform=1 if r["client"].startswith("android") else 16, **{"global": True})      # NyanStudio.Platform: 1 Android, 16 Steam. The game draws a phone or a computer
def rank(c, r):
    h = canonical(c, r["level"], r["version"])
    if r["level_hash"] != h: return 0
    return 1 + c.execute(BOARD.replace("r.*, p.name, p.info", "count(*)") + " and (r.time<? or (r.time=? and r.created<?))", (r["level"], r["version"], h, r["time"], r["time"], r["created"])).fetchone()[0]

# ---- HTTP ------------------------------------------------------------------------------------------------------------
class Stats:
    """Numbers for the panel (cbf_panel.py): counts per hour, refused requests by reason, errors. No addresses are kept. Written to stats.json, which
    the panel reads, so nothing of this can be asked for over the network."""
    def __init__(self):
        self.l = threading.Lock(); self.file = DATA / "stats.json"; self.d = dict(hours={}, refused={}, problems=[]); self.started = time.time()
        try: self.d.update({k: v for k, v in json.loads(self.file.read_text()).items() if k in self.d and type(v) is type(self.d[k])})
        except (OSError, ValueError, AttributeError): pass
    def add(self, what):
        with self.l: h = self.d["hours"].setdefault(str(int(time.time() // 3600)), {}); h[what] = h.get(what, 0) + 1
    def refuse(self, why):
        why = re.sub(r"\d+", "#", why)[:120]
        with self.l:
            r = self.d["refused"]; n = r.get(why, [0, 0])[0]
            if n or len(r) < 60: r[why] = [n + 1, time.time()]
    def problem(self, kind, text):
        with self.l: self.d["problems"] = (self.d["problems"] + [[time.time(), kind, text[:300]]])[-50:]
    def save(self):
        now = time.time()
        with self.l:
            self.d["hours"] = {h: v for h, v in self.d["hours"].items() if int(h) > now // 3600 - 24 * 15}; self.d["refused"] = {k: v for k, v in self.d["refused"].items() if now - v[1] < 7 * 86400}; self.d["problems"] = [p for p in self.d["problems"] if now - p[0] < 14 * 86400]
            t = json.dumps(dict(self.d, written=now, started=self.started, engine=bool(VALIDATOR and VALIDATOR.alive()), game=VALIDATOR.game_hash if VALIDATOR else "", storage=storage_used(), storage_limit=int(CFG["max_disk_mb"]) << 20))
        n = self.file.with_suffix(".new"); n.write_text(t); n.replace(self.file)
    def loop(self):
        while not STOPPING.wait(10):
            try: self.save()
            except OSError as e: print("stats:", e, flush=True)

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

class InUse:
    """How many requests run at the same time, per key."""
    def __init__(self): self.n = collections.Counter(); self.l = threading.Lock()
    def enter(self, key, limit):
        with self.l:
            if self.n[key] >= limit: raise Bad("the server is busy, try again later", 503)
            self.n[key] += 1
    def leave(self, key):
        with self.l:
            self.n[key] -= 1
            if self.n[key] <= 0: del self.n[key]

class Server(ThreadingHTTPServer):
    daemon_threads = True; request_queue_size = 64; slots = threading.BoundedSemaphore(100)
    def process_request(self, request, addr):
        if not self.slots.acquire(blocking=False): return self.shutdown_request(request)
        try: super().process_request(request, addr)
        except BaseException: self.slots.release(); raise
    def process_request_thread(self, request, addr):
        try: super().process_request_thread(request, addr)
        finally: self.slots.release()
class SocketServer(Server):
    """Listens on a file instead of a port, so the service needs no network at all."""
    address_family = socket.AF_UNIX
    def server_bind(self): Path(self.server_address).unlink(missing_ok=True); self.socket.bind(self.server_address); os.chmod(self.server_address, 0o666); self.server_name, self.server_port = "localhost", 0      # the folder decides who gets in

class Handler(BaseHTTPRequestHandler):
    server_version = "web"; sys_version = ""; protocol_version = "HTTP/1.1"; timeout = 20
    def log_message(self, *a): pass
    def ip(self):
        fwd = self.headers.get("X-Forwarded-For") if CFG["trust_proxy"] == "1" else None
        a = fwd.split(",")[-1].strip() if fwd else self.client_address[0] if self.client_address else "local"
        try: i = ipaddress.ip_address(a)
        except ValueError: return a[:64]
        if i.version == 6: return str(i.ipv4_mapped or ipaddress.ip_network((i, 64), strict=False))        # one customer owns a whole /64
        return a
    def send(self, code, data, ctype="application/json"):
        b = data if isinstance(data, bytes) else json.dumps(data).encode()
        self.send_response(code); self.send_header("Content-Type", ctype); self.send_header("Content-Length", str(len(b))); self.send_header("X-Content-Type-Options", "nosniff"); self.send_header("Connection", "close"); self.end_headers(); self.wfile.write(b)
    def fail(self, code, msg):
        try: self.send(code, {"error": msg})
        except OSError: pass                             # the player is gone
    def player(self, c, need=True):
        t = self.headers.get("Authorization", ""); t = t[7:] if t.startswith("Bearer ") else ""
        p = c.execute("select * from players where token_hash=?", (hashlib.sha256(t.encode()).hexdigest(),)).fetchone() if t else None
        if need and not p: raise Bad("unknown account", 401)
        if need and p["banned"]: raise Bad("this account is banned", 403)
        if p and time.time() - p["seen"] > 600: c.execute("update players set seen=? where id=?", (time.time(), p["id"]))
        return p
    def handle_any(self, method):
        # One request per connection: whatever follows it must never be read as the next request, because the proxy shares connections between players.
        self.close_connection = True; self.length = 0; c = None; ip = self.ip(); inside = False; STATS.add("requests")
        try:
            IN_USE.enter(ip, 10); inside = True
            if "Transfer-Encoding" in self.headers or (method != "POST" and self.headers.get("Content-Length", "0") != "0"): raise Bad("bad request")
            u = urlparse(self.path); q = {k: v[0] for k, v in parse_qs(u.query).items()}; f = ROUTES.get((method, u.path))
            if method == "POST":
                try: self.length = int(self.headers.get("Content-Length", "-1"))
                except ValueError: self.length = -1
                if not 0 <= self.length <= MAX_BODY: raise Bad("the upload is too big", 413)
            LIMITS.hit(("all", ip), 240, 60)
            if not f: raise Bad("not found", 404)
            c = db(); f(self, c, q)
        except Bad as e: STATS.add("refused"); STATS.refuse(str(e)); self.fail(e.code, str(e))
        except (BrokenPipeError, ConnectionResetError, TimeoutError): pass
        except Exception as e: print("request error:", repr(self.path[:200]), repr(e)[:500], flush=True); STATS.problem("request", repr(e)); self.fail(500, "server error")
        finally:
            if c: c.close()
            if inside: IN_USE.leave(ip)
    def do_GET(self): self.handle_any("GET")
    def do_POST(self): self.handle_any("POST")
    def body(self, limit, seconds=20):
        if self.length > limit: raise Bad("the upload is too big", 413)
        b, end = bytearray(), time.time() + seconds
        while len(b) < self.length:
            x = self.rfile.read1(min(self.length - len(b), 1 << 20))
            if not x: raise Bad("incomplete upload")
            b += x
            if time.time() > end: raise Bad("the upload is too slow", 408)
        return bytes(b)

def level_args(q):
    if not ID.match(q.get("levelId", "")) or not re.fullmatch(r"\d{1,6}", q.get("levelVersion", "")): raise Bad("bad level")
    return q["levelId"], int(q["levelVersion"])
def clean_text(t, n):
    # < > would be markup in the game's text labels; categories C and Zl/Zp are control, invisible and direction-changing characters
    return "".join(x for x in str(t or "")[:200] if x not in "<>" and unicodedata.category(x)[0] != "C" and unicodedata.category(x) not in ("Zl", "Zp")).strip()[:n].strip()
def clean_info(j):
    s = lambda k: re.sub(r"[^A-Za-z0-9_.-]", "", str(j.get(k) or ""))[:64]
    name = clean_text(j.get("name"), 24) or "Player"
    co = j.get("country"); co = co if isinstance(co, int) and 0 <= co < 400 else 0
    return name, json.dumps(dict(country=co, **{k: s(k) for k in ("playerIcon", "skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail")}))
def obj(b):
    try: j = json.loads(b)
    except (ValueError, RecursionError): raise Bad("bad data")
    if not isinstance(j, dict): raise Bad("bad data")
    return j

def register(h, c, q):
    LIMITS.hit(("reg", h.ip()), 10, 3600); name, info = clean_info(obj(h.body(8192))); t = secrets.token_urlsafe(32)
    i = c.execute("insert into players(name, token_hash, info, created) values(?,?,?,?)", (name, hashlib.sha256(t.encode()).hexdigest(), info, time.time())).lastrowid
    h.send(200, {"playerId": i, "token": t})

def status_json(c, r):
    o = {"runId": r["id"], "status": "accepted" if r["status"] == "superseded" else r["status"]}
    if r["error"]: o["error"] = r["error"]
    if r["time"]: o.update(timeMs=r["time"], rank=rank(c, r))
    return o
MIN_MOD = (1, 4, 2)                                      # older versions time input or the finish differently
def submit(h, c, q):
    p = h.player(c); LIMITS.hit(("run", p["id"]), 20, 60)
    # Uploads are held in memory, so only a few at a time; the mod tries again when it gets a 503 or 429.
    mine = "uploads " + h.ip(); IN_USE.enter(mine, 2)
    try:
        IN_USE.enter("uploads", 6)
        try: take(h, c, p, h.body(MAX_BODY, 120))
        finally: IN_USE.leave("uploads")
    finally: IN_USE.leave(mine)
def take(h, c, p, b):
    js, ev, rep, lf = parse_upload(b); del b
    if len(js) > 8192 or len(lf) > MAX_LEVEL or len(rep) > MAX_REPLAY: raise Bad("the upload is too big", 413)
    j = obj(js)
    rid, level, ver, ms = j.get("runId"), j.get("levelId"), j.get("levelVersion"), j.get("timeMs")
    if not (isinstance(rid, str) and RUN_ID.match(rid) and isinstance(level, str) and ID.match(level) and type(ver) is int and 0 <= ver < 10**6 and type(ms) is int and 0 < ms < 10**8): raise Bad("bad run data")
    v = re.fullmatch(r"(\d{1,4})\.(\d{1,4})\.(\d{1,4})", str(j.get("mod")))
    if not v or tuple(map(int, v.groups())) < MIN_MOD: raise Bad("this server needs ExoCBF " + ".".join(map(str, MIN_MOD)) + " or newer, please update the mod")
    if not isinstance(j.get("gameHash"), str) or j["gameHash"] not in VALIDATOR.builds: raise Bad("your game version differs from the server's, update the game or ask the server owner to update")
    ticks, inputs = check_events(ev); check_replay(rep, rid, level, ver, ms, ticks)
    old = c.execute("select * from runs where id=?", (rid,)).fetchone()
    if old:
        if old["player"] != p["id"]: raise Bad("this run was already uploaded by someone else")
        return h.send(200, status_json(c, old))
    eh = hashlib.sha256(ev[16:]).hexdigest()
    if inputs >= 4 and c.execute("select 1 from runs where level=? and version=? and events_hash=? and player<>?", (level, ver, eh, p["id"])).fetchone(): raise Bad("these inputs are a copy of another player's run")
    if c.execute("select count(*) from runs where status in ('queued','running')").fetchone()[0] > 200: raise Bad("the server is busy, try again later", 503)
    if c.execute("select count(*) from runs where player=? and status in ('queued','running')", (p["id"],)).fetchone()[0] >= 10: raise Bad("your earlier runs are still being checked", 429)
    if storage_full(): print("storage limit reached, run refused (CBF_MAX_DISK_MB)", flush=True); raise Bad("the server's storage is full, please tell the server owner", 503)
    lh = hashlib.sha256(lf).hexdigest()[:32] if lf else "none"
    name, info = clean_info(j); c.execute("update players set name=?, info=? where id=?", (name, info, p["id"])); rep = gzip.compress(rep, 6)
    with FILES:                                          # one at a time; the worker deletes level files nobody uses
        if c.execute("select 1 from runs where id=?", (rid,)).fetchone(): raise Bad("this run is already being uploaded", 429)
        if lf and not level_file(level, ver, lh).exists(): LIMITS.hit(("lvl", h.ip()), 60, 3600); level_file(level, ver, lh).write_bytes(lf)
        run_file(rid, ".events").write_bytes(ev); run_file(rid, ".replay.gz").write_bytes(rep)
        c.execute("insert or ignore into levels(level, version, hash, first_seen) values(?,?,?,?)", (level, ver, lh, time.time()))
        c.execute("insert into runs(id, player, level, version, claimed, status, level_hash, events_hash, ticks, inputs, created, client, level_name) values(?,?,?,?,?,'queued',?,?,?,?,?,?,?)", (rid, p["id"], level, ver, ms, lh, eh, ticks, inputs, time.time(), VALIDATOR.builds[j["gameHash"]] + " " + v[0], clean_text(j.get("levelName"), 48)))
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
LIMITS = Limits(); STATS = Stats(); IN_USE = InUse(); FILES = threading.Lock(); STOPPING = threading.Event(); VALIDATOR = WORKER = None

def serve():
    global VALIDATOR, WORKER
    for d in ("runs", "levels", "jobs"): (DATA / d).mkdir(parents=True, exist_ok=True)
    setup_db().close()
    VALIDATOR = Validator(); WORKER = Worker(VALIDATOR); WORKER.start(); threading.Thread(target=STATS.loop, daemon=True).start()
    s = SocketServer(CFG["socket"], Handler) if CFG["socket"] else Server((CFG["host"], int(CFG["port"])), Handler)
    def bye(*_): STOPPING.set(); threading.Thread(target=s.shutdown).start()
    signal.signal(signal.SIGTERM, bye); signal.signal(signal.SIGINT, bye)
    print(f"ExoCBF server on {CFG['socket'] or CFG['host'] + ':' + CFG['port']}, game {VALIDATOR.game_hash[:12]}", flush=True)
    try: s.serve_forever()
    finally: VALIDATOR.stop()

def admin(a):
    c = setup_db(); show = lambda sql, *p: [print("  ".join(str(x) for x in r)) for r in c.execute(sql, p)]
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
