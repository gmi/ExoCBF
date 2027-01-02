#!/usr/bin/env python3
"""ExoCBF server: accepts click-between-frames runs, replays every run in the real game engine, keeps the leaderboard.

Only the Python standard library is used. The replay itself runs in a headless copy of Exoracer (Wine + Xvfb) with the
ExoCBF version.dll in server mode; see Validator below.

  cbf_server.py serve                      run the server
  cbf_server.py runs [levelId]             list runs            cbf_server.py delete-run RUNID
  cbf_server.py players                    list players         cbf_server.py ban|unban PLAYERID
  cbf_server.py requests                   devices that want to use an account that another device made
  cbf_server.py allow|deny CODE            answer such a request
  cbf_server.py logout PLAYERID            no device can use this account any more, until it is allowed again
  cbf_server.py scores [GENERATION [PLAYERID]]   playerscores, or what one of them is made of
  cbf_server.py levels                     list level files     cbf_server.py pin-level LEVELID VERSION HASH
"""
import base64, collections, contextlib, gzip, hashlib, http.client, ipaddress, json, os, re, resource, secrets, shutil, signal, socket, sqlite3, struct, subprocess, sys, threading, time, unicodedata, uuid, zlib
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

CFG = {k: os.environ.get("CBF_" + k.upper(), v) for k, v in dict(
    data="/var/lib/exo-cbf", game="/opt/exo-cbf/game", host="127.0.0.1", port="8787", socket="", validator_port="18787", idle_seconds="90", trust_proxy="0", rate="1", max_disk_mb="5120", sim=str(Path(__file__).resolve().parent / "sim"), marks="", room=str(Path(__file__).resolve().parent / "room/exoroom"), rooms_data="/var/lib/exo-cbf-rooms", admin_socket="").items()}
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
create table if not exists tokens(hash text primary key, player integer not null references players(id), created real not null);
create table if not exists requests(code text primary key, user_id text not null, name text not null, system text not null, old integer, ticket text not null unique, denied integer not null default 0, created real not null);
create table if not exists levels(level text not null, version integer not null, hash text not null, pinned integer not null default 0, first_seen real not null, primary key(level, version, hash));
"""

def setup_db():
    c = db(); c.executescript(SCHEMA)
    has = lambda t: [r["name"] for r in c.execute(f"pragma table_info({t})")]
    if "tries" not in has("runs"): c.execute("alter table runs add column tries integer not null default 0")
    if "client" not in has("runs"): c.execute("alter table runs add column client text not null default ''")             # system and mod version, e.g. "linux 1.5.1"
    if "level_name" not in has("runs"): c.execute("alter table runs add column level_name text not null default ''")      # what the player's game calls the level, only for the message on Discord
    if "seen" not in has("players"): c.execute("alter table players add column seen real not null default 0")
    # Accounts belong to a user of the game (user_id, empty until the mod has told it) and can have a token for each device. players.token_hash is the token from the time when
    # there was only one: it is still filled, so an older version of this server would find its accounts, but only the table "tokens" decides. logout makes it unusable.
    if "user_id" not in has("players"): c.execute("alter table players add column user_id text")
    c.execute("create unique index if not exists players_user on players(user_id)")
    c.execute("insert or ignore into tokens(hash, player, created) select token_hash, id, created from players where length(token_hash)=64")
    setup_adv(c); return c
@contextlib.contextmanager
def alone(c):
    """Everything inside happens at once or not at all, and nobody else writes in between, cbf-admin included."""
    c.execute("begin immediate")
    try: yield
    except BaseException: c.execute("rollback"); raise
    c.execute("commit")
def db():
    c = sqlite3.connect(DATA / "cbf.sqlite", timeout=20, isolation_level=None); c.row_factory = sqlite3.Row
    c.execute("pragma journal_mode=wal"); c.execute("pragma foreign_keys=on"); return c

class Bad(Exception):
    def __init__(self, msg, code=400): super().__init__(msg); self.code = code

# ---- upload format -----------------------------------------------------------------------------------------------
def parse_upload(b, magic=b"CBF1", count=4, more=0):
    """"CBF1" + 4 length-prefixed parts: json, events, replay, level file (may be empty). Or "CBFL" + json, level file and perhaps a picture, for advanced levels."""
    if b[:4] != magic: raise Bad("this mod version is not supported, please update")
    parts, p = [], 4
    for k in range(count + more):
        if k >= count and p == len(b): break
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
    screen, args = XVFB, ["-batchmode", "-nographics"]                     # cbf_video.py has others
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
        self.proc = subprocess.Popen([*self.screen, "wine", "Exoracer.exe", *self.args, "-logFile", "Z:" + str(DATA / "unity.log").replace("/", "\\")],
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
        """One run per player and level version: the fastest. The player is looked up again, because two accounts may have become one while the run was checked."""
        rows = c.execute("select id from runs where player=(select player from runs where id=?) and level=? and version=? and level_hash=? and status='accepted' order by time, created", (r["id"], r["level"], r["version"], r["level_hash"])).fetchall()
        for x in rows[1:]:
            c.execute("update runs set status='superseded' where id=?", (x["id"],))
            for s in (".replay.gz", ".events"): run_file(x["id"], s).unlink(missing_ok=True)

    def tell(self, c, i):
        """Notes a run that reached the top 10 of its level. cbf_discord.py, a service of its own, reads these notes and posts them: this one has no network."""
        r = c.execute("select r.*, p.name, p.info, p.banned from runs r join players p on p.id=r.player where r.id=?", (i,)).fetchone()
        if not r or r["status"] != "accepted" or r["banned"]: return
        n = rank(c, r)
        if not 1 <= n <= 10: return
        # the best time before this run, which can be the player's own
        name = r["level_name"] or (c.execute("select level_name from runs where level=? and version=? and level_name<>'' order by created desc limit 1", (r["level"], r["version"])).fetchone() or [""])[0]      # older versions of the mod do not send it, but maybe another player's did
        best = c.execute("select min(r.time) from runs r join players p on p.id=r.player where r.level=? and r.version=? and r.level_hash=? and r.status in ('accepted','superseded') and p.banned=0 and r.id<>?", (r["level"], r["version"], r["level_hash"], i)).fetchone()[0]
        c.execute("insert into news(run, level, version, level_name, player, time, rank, best, created) values(?,?,?,?,?,?,?,?,?)", (i, r["level"], r["version"], name, r["name"], r["time"], n, best, time.time()))
        if n == 1: ask_for_video(c.execute("select last_insert_rowid()").fetchone()[0], r)
        c.execute("delete from news where created<?", (time.time() - 7 * 86400,))


def run_file(i, s): return DATA / "runs" / (i + s)
def level_file(level, version, h): return DATA / "levels" / f"{level}-{version}-{h}.level"
def ask_for_video(news, r):
    """Leaves everything cbf_video.py needs, because the run's own files are deleted when the player gets faster. Only if that service is installed, it is the one the folder is made for."""
    d = DATA / "videos"
    try:
        if not d.is_dir() or len(list(d.glob("*.json"))) >= 20: return
        looks = json.loads(r["info"]); lf = level_file(r["level"], r["version"], r["level_hash"]).read_bytes() if r["level_hash"] != "none" else b""; rep = gzip.decompress(run_file(r["id"], ".replay.gz").read_bytes())
        f = d / f"{news}.new"; f.write_text(json.dumps(dict(run=r["id"], level=r["level"], version=r["version"], time=r["time"], looks={k: looks.get(k) or "" for k in ("skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail")},
            file=base64.b64encode(lf).decode(), replay=base64.b64encode(gzip.compress(rep, 1)).decode()))); f.replace(f.with_suffix(".json"))
    except (OSError, ValueError, EOFError, zlib.error) as e: print("no video job:", repr(e)[:200], flush=True)      # the run counts anyway
def storage_used():
    n = 0
    for d in ("runs", "levels", "adv"):
        for e in os.scandir(DATA / d) if (DATA / d).is_dir() else ():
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
    u = dict(id=f"cbf-{r['player']}", displayName=r["name"], clubName="not checked" if r["details"] == '{"by": "nobody"}' else None, **{k: i.get(k) or "default" for k in ("playerIcon", "skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail")}, country=i.get("country", 0))
    return dict(id=r["id"], user=u, levelId=r["level"], levelVersion=r["version"], country=i.get("country", 0), time=r["time"], serverTime=r["time"], lapTimes=[], date=datetime.fromtimestamp(r["created"], timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), platform=1 if r["client"].startswith("android") else 16, **{"global": True})      # NyanStudio.Platform: 1 Android, 16 Steam. The game draws a phone or a computer
def rank(c, r):
    h = canonical(c, r["level"], r["version"])
    if r["level_hash"] != h: return 0
    return 1 + c.execute(BOARD.replace("r.*, p.name, p.info", "count(*)") + " and (r.time<? or (r.time=? and r.created<?))", (r["level"], r["version"], h, r["time"], r["time"], r["created"])).fetchone()[0]

# ---- advanced levels ------------------------------------------------------------------------------------------------
# Levels from the mod's advanced editor. They get an id of their own that starts with ADV, so they can never be mistaken for a level of the official servers, whose ids the players' files
# name. Players get a copy without the contents of server scripts. cbf_rooms.py is the live part.
ADV = "cbfad000-"; MAX_ADV = 4 << 20; ADV_DAY, ADV_ALL = 10, 100
def setup_adv(c):
    c.executescript("""create table if not exists adv(id text not null, version integer not null, player integer not null references players(id), local text not null, name text not null, server integer not null, network integer not null, deleted integer not null default 0, laps integer not null,
      author_time integer not null, silver integer not null, gold integer not null, nova integer not null, size integer not null, hash text not null, created real not null, primary key(id, version));
      create index if not exists adv_local on adv(player, local); create table if not exists adv_likes(level text not null, player integer not null, created real not null, primary key(level, player));
      create table if not exists adv_reports(id integer primary key autoincrement, level text not null, by integer not null, kind text not null, text text not null, created real not null, unique(level, by));""")
def adv_file(i, v, public=False): return DATA / "adv" / f"{i}-{v}.{'public' if public else 'level'}"
def exoroom(*a):
    """The program that reads level files from strangers. It locks itself up before it looks at one."""
    def few(): resource.setrlimit(resource.RLIMIT_CPU, (10, 11)); resource.setrlimit(resource.RLIMIT_AS, (1 << 30, 1 << 30)); resource.setrlimit(resource.RLIMIT_FSIZE, (64 << 20, 64 << 20)); resource.setrlimit(resource.RLIMIT_NOFILE, (16, 16))
    try: p = subprocess.run([CFG["room"], *map(str, a)], stdin=subprocess.DEVNULL, capture_output=True, timeout=15, env={}, cwd="/", preexec_fn=few); j = json.loads(p.stdout)
    except FileNotFoundError: raise Bad("this server does not take advanced levels", 501)
    except (subprocess.SubprocessError, ValueError): raise Bad("the level could not be read")
    if p.returncode or "error" in j: raise Bad("the level could not be read: " + str(j.get("error", ""))[:120])
    return j
PIC_W, PIC_H, MAX_PIC = 201, 134, 150_000               # the size the game's editor makes
def picture(b):
    """A PNG written anew from what may be in one, or None without one. Other players' games read it, so nothing unexpected is passed on."""
    if not b: return None
    bad = Bad("the picture of the level can not be read")
    if len(b) > MAX_PIC or b[:8] != b"\x89PNG\r\n\x1a\n": raise bad
    p, head, data, out = 8, None, b"", []
    while p + 12 <= len(b):
        n = struct.unpack_from(">I", b, p)[0]; t, d = b[p + 4:p + 8], b[p + 8:p + 8 + n]
        if p + 12 + n > len(b) or zlib.crc32(t + d) != struct.unpack_from(">I", b, p + 8 + n)[0]: raise bad
        p += 12 + n
        if t == b"IHDR" and head is None: head = d
        elif t == b"IDAT": data += d
        elif t == b"IEND": break
    if not head or len(head) != 13: raise bad
    w, h, bits, kind, *rest = struct.unpack(">IIBBBBB", head)
    if (w, h, bits) != (PIC_W, PIC_H, 8) or kind not in (2, 6) or rest != [0, 0, 0]: raise bad
    z = zlib.decompressobj(); size = h * (1 + w * (4 if kind == 6 else 3))
    try: raw = z.decompress(data, size + 1)
    except zlib.error: raise bad
    if len(raw) != size or any(raw[i] > 4 for i in range(0, size, size // h)): raise bad
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return b[:8] + chunk(b"IHDR", head) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
def pic_file(i, v): return DATA / "adv" / f"{i}-{v}.png"
def whole(x, most): return x if type(x) is int and 0 <= x <= most else 0
def adv_upload(h, c, q):
    p = h.player(c); LIMITS.hit(("adv", p["id"]), 20, 600); IN_USE.enter("uploads", 6)
    try: b = h.body(MAX_ADV + MAX_PIC + 20000, 120)
    finally: IN_USE.leave("uploads")
    js, lf, *pic = parse_upload(b, b"CBFL", 2, 1); pic = picture(pic[0] if pic else b"")
    if len(js) > 8192 or len(lf) > MAX_ADV: raise Bad(f"the level is too big (at most {MAX_ADV >> 20} MB)", 413)
    j = obj(js); local = j.get("localId"); name = clean_text(j.get("name"), 64).strip()
    if not isinstance(local, str) or not ID.match(local): raise Bad("bad level")
    if not name: raise Bad("the level needs a name")
    if storage_full(): raise Bad("the server's storage is full, please tell the server owner", 503)
    old = c.execute("select * from adv where player=? and local=? and deleted=0 order by version desc limit 1", (p["id"], local)).fetchone(); now = time.time()
    if c.execute("select count(*) from adv where player=? and created>?", (p["id"], now - 86400)).fetchone()[0] >= ADV_DAY: raise Bad(f"you can upload {ADV_DAY} times a day")
    if not old and c.execute("select count(distinct id) from adv where player=? and deleted=0", (p["id"],)).fetchone()[0] >= ADV_ALL: raise Bad(f"you have {ADV_ALL} levels already, delete one first")
    i = old["id"] if old else ADV + str(uuid.uuid4())[9:]; v = old["version"] + 1 if old else 1; t = DATA / "adv" / (secrets.token_hex(8) + ".new"); pub = t.with_suffix(".pub")
    try:
        t.write_bytes(lf); x = exoroom("info", t); exoroom("public", t, pub, i, v); g = gzip.compress(pub.read_bytes(), 6, mtime=0); pub.write_bytes(g); hsh = hashlib.sha256(g).hexdigest()[:32]
        with FILES:
            c.execute("insert into adv(id, version, player, local, name, server, network, laps, author_time, silver, gold, nova, size, hash, created) values(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)", (i, v, p["id"], local, name, x["server"], x["network"], max(1, whole(x["laps"], 99)), *(whole(x[k], 10**8) for k in ("authorTime", "silverMedalTime", "goldMedalTime")), x["nova"], len(g), hsh, now))
            t.replace(adv_file(i, v)); pic_file(i, v).write_bytes(pic) if pic else None; pub.replace(adv_file(i, v, True)); level_file(i, v, hsh).write_bytes(g); c.execute("insert or replace into levels(level, version, hash, pinned, first_seen) values(?,?,?,1,?)", (i, v, hsh, now))
    finally: t.unlink(missing_ok=True); pub.unlink(missing_ok=True)
    print(f"advanced level {i}-{v} '{name}' by player {p['id']}", flush=True); h.send(200, {"id": i, "version": v, "network": bool(x["network"]), "server": bool(x["server"])})
ADV_LIST = """select a.*, p.name author, p.info, (select count(*) from adv_likes l where l.level=a.id) likes, (select min(created) from adv b where b.id=a.id) born, (select count(distinct player) from runs r where r.level=a.id) players
  from adv a join players p on p.id=a.player where a.deleted=0 and p.banned=0 and a.version=(select max(version) from adv b where b.id=a.id and b.deleted=0)"""
def adv_json(r):
    i = json.loads(r["info"]); day = lambda t: datetime.fromtimestamp(t, timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"); u = dict(id=f"cbf-{r['player']}", displayName=r["author"], clubName=None, country=i.get("country", 0), **{k: i.get(k) or "default" for k in ("playerIcon", "skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail")})
    return dict(id=r["id"], version=r["version"], name=r["name"], nameSearch=r["name"].lower(), hasThumbnail=pic_file(r["id"], r["version"]).exists(), author=u, creationDate=day(r["born"]), updateDate=day(r["created"]), authorTime=r["author_time"], authorLapTimes=[], silverMedalTime=r["silver"], goldMedalTime=r["gold"], laps=r["laps"], privateLevel=False, likes=r["likes"],
                likesPerTimeFrame={}, hotScore=0.0, pendingReports=0, locked=False, deleteLocked=False, dailyFeature=False, tags=[], novaLevel=bool(r["nova"]), network=bool(r["network"]))
PAGE = 20
def adv_liked(c, p):
    """What this player likes, in the format of the game's own progress"""
    day = lambda t: datetime.fromtimestamp(t, timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    return {"userCustomLevelProgresses": [dict(userId=p["user_id"], levelId=r[0], levelProgress=dict(levelVersionProgresses={}, like=True, likeDate=day(r[1]), rewardedMedalType=0)) for r in c.execute("select level, created from adv_likes l where player=? and exists(select 1 from adv a join players q on q.id=a.player where a.id=l.level and a.deleted=0 and q.banned=0) order by created", (p["id"],))]}
def adv_list(h, c, q):
    """sort: new, hot, top, liked, mine; or name=TEXT, author=cbf-N, ids=A,B. In the format of the official level lists."""
    p = h.player(c, False); w, a = "", []; s = q.get("sort", "new"); down = q.get("dir") != "asc"; per = PAGE
    if "ids" in q: ids = [x for x in q["ids"].split(",") if ID.match(x)][:100]; w = f" and a.id in ({','.join('?' * len(ids))})"; a = ids; per = 100
    elif "name" in q: w = " and a.name like ? escape '!'"; a = ["%" + re.sub(r"([!%_])", r"!\1", q["name"][:64]) + "%"]; per = 50
    elif "author" in q: w = " and a.player=?"; a = [q["author"][4:] if re.fullmatch(r"cbf-\d{1,9}", q["author"]) else -1]; per = 100
    elif s in ("mine", "liked"):
        if not p: return h.send(200, {"levels": [], "totalCount": 0, "userCustomLevelProgresses": []})
        w, a, per = (" and a.player=?" if s == "mine" else " and a.id in (select level from adv_likes where player=?)"), [p["id"]], 100
    order = {"top": "likes", "hot": "(likes + 0.3 * players + 1) / pow((? - born) / 86400.0 + 2, 1.2)"}.get(s, "born"); t = [time.time()] if s == "hot" else []; n = int(q["page"]) if re.fullmatch(r"\d{1,5}", q.get("page", "")) else 0
    rows = c.execute(f"{ADV_LIST}{w} order by {order} {'desc' if down else 'asc'}, a.id limit ? offset ?", (*a, *t, per, n * per)).fetchall(); h.send(200, {"levels": [adv_json(r) for r in rows], "totalCount": c.execute(f"select count(*) from ({ADV_LIST}{w})", a).fetchone()[0], **(adv_liked(c, p) if s == "liked" and p else {})})
def adv_row(c, i): return c.execute("select * from adv where id=? and deleted=0 order by version desc limit 1", (i,)).fetchone() if isinstance(i, str) and i.startswith(ADV) and ID.match(i) else None
def adv_data(h, c, q):
    i, v = level_args(q); f = adv_file(i, v, True)
    if not c.execute("select 1 from adv a join players p on p.id=a.player where a.id=? and a.version=? and a.deleted=0 and p.banned=0", (i, v)).fetchone() or not f.exists(): raise Bad("level not found", 404)
    h.send(200, f.read_bytes(), "application/octet-stream")
def adv_picture(h, c, q):
    i, v = level_args(q); f = pic_file(i, v)
    if not c.execute("select 1 from adv a join players p on p.id=a.player where a.id=? and a.version=? and a.deleted=0 and p.banned=0", (i, v)).fetchone() or not f.exists(): raise Bad("no picture", 404)
    h.send(200, f.read_bytes(), "image/png")
def adv_remove(c, i):
    c.execute("update adv set deleted=1 where id=?", (i,)); c.execute("delete from adv_reports where level=?", (i,))
    for f in (DATA / "adv").glob(i + "-*"): f.unlink(missing_ok=True)
def adv_act(h, c, q):
    """like, report or delete"""
    p = h.player(c); LIMITS.hit(("adv act", p["id"]), 60, 60); j = obj(h.body(4096)); r = adv_row(c, j.get("id"))
    if not r: raise Bad("level not found", 404)
    w = j.get("do")
    if w == "like": c.execute("insert or ignore into adv_likes values(?,?,?)", (r["id"], p["id"], time.time())) if j.get("like") is True else c.execute("delete from adv_likes where level=? and player=?", (r["id"], p["id"]))
    elif w == "report": LIMITS.hit(("adv report", p["id"]), 10, 3600); c.execute("insert or replace into adv_reports(level, by, kind, text, created) values(?,?,?,?,?)", (r["id"], p["id"], clean_text(str(j.get("kind", "")), 40), clean_text(j.get("text"), 500), time.time()))
    elif w == "delete":
        if r["player"] != p["id"]: raise Bad("this is not your level", 403)
        adv_remove(c, r["id"])
    else: raise Bad("bad request")
    h.send(200, {"ok": True})
# The panel's way to change something. Only on a socket of its own, which the proxy can not reach
def rooms_db(): c = sqlite3.connect(Path(CFG["rooms_data"]) / "saves.sqlite", timeout=10, isolation_level=None); c.row_factory = sqlite3.Row; return c
def admin_act(c, j):
    w, i = j.get("do"), j.get("level"); n = j.get("player")
    if w == "delete level": adv_remove(c, i) if adv_row(c, i) else None
    elif w == "delete picture" and isinstance(i, str) and adv_row(c, i): [f.unlink(missing_ok=True) for f in (DATA / "adv").glob(i + "-*.png")]
    elif w in ("ban", "unban") and type(n) is int: c.execute("update players set banned=? where id=?", (w == "ban", n))
    elif w == "dismiss" and isinstance(i, str): c.execute("delete from adv_reports where level=?", (i,))
    elif w in ("limits", "clear save", "dismiss text", "word", "no word"):
        r = rooms_db()
        try:
            kb = lambda x: x if type(x) is int and 0 <= x <= 10**9 else None
            if w == "limits" and adv_row(c, i): r.execute("insert or replace into limits values(?,?,?)", (i, kb(j.get("player_kb")), kb(j.get("level_kb"))))
            elif w == "clear save" and isinstance(i, str): r.execute("delete from saves where level=?", (i,))
            elif w == "dismiss text" and type(j.get("report")) is int: r.execute("delete from reports where id=?", (j["report"],))
            elif w in ("word", "no word"): x = re.sub(r"[^\w]", "", str(j.get("word", "")).lower())[:40]; r.execute("insert or ignore into words values(?)" if w == "word" else "delete from words where word=?", (x,)) if x else None
            else: raise Bad("bad request")
        finally: r.close()
    else: raise Bad("bad request")
    print("panel:", json.dumps(j)[:300], flush=True)

# ---- playerscore -----------------------------------------------------------------------------------------------------
# The formula of ExoStats (https://exostats.nl/rank/playerscore, made by the player God), for each generation of official levels on its own. A level gives
#   1000 - 62.5 * (time - record) / (time of place 150 - record), never less than 0
# so the record is 1000, place 150 is 937.5, and 16 times as far from the record as place 150 is 0. Place 150 is the one of the normal leaderboard, because CBF has too few
# players for one. The record is the fastest time on either leaderboard. Two things are different:
# - The normal game shows more milliseconds for the same run, because it does not look for the exact moment the flag is touched: 20.5 on average, 10 to 27, in the 85
#   runs this was measured with. So the times of the normal leaderboard count as that much faster.
# - On some old levels 150 players share the record. There the formula would give nothing for a single millisecond, so place 150 counts as at least one 60 Hz step behind.
NORMAL_SHOWS_MORE, MIN_GAP = 20, 17
TIERS = (("SS", -4.6), ("S+", -1.1), ("S", .6), ("A+", 1.9), ("A", 3), ("B+", 4.1), ("B", 4.95), ("C+", 5.8), ("C", 6.9), ("D+", 8.32), ("D", 9.14), ("E+", 9.453), ("E", 9.5795))
MARKS = {}
def marks():
    """level -> version, gen, name, wr, t150. From cbf_marks.py, which keeps its own newer copy, else the list that came with the server."""
    for f in (CFG["marks"], Path(__file__).with_name("marks.json")):
        try:
            if not f: continue
            k = (str(f), os.stat(f).st_mtime_ns)
            if MARKS.get("key") != k: MARKS.update(levels=json.loads(Path(f).read_text())["levels"], key=k)
            return MARKS["levels"]
        except FileNotFoundError: pass                # cbf_marks.py has not run yet
        except (OSError, ValueError, KeyError) as e: print("marks:", repr(e)[:200], flush=True)
    return {}
def level_score(t, record, t150): return max(0.0, min(1000.0, 1000 - 62.5 * (t - record) / max(t150 - record, MIN_GAP)))
def tier(score, levels): return next((n for n, a in TIERS if score >= (1000 - 20 * 1.5 ** a) * levels), "F")
def scores(c, gen):
    """All players with a run on a level of this generation, best first."""
    m = {k: v for k, v in marks().items() if v["gen"] == gen}; out = {}
    for l, x in m.items():
        rows = c.execute(BOARD + " order by r.time, r.created", (l, x["version"], canonical(c, l, x["version"]))).fetchall(); record = min([x["wr"] - NORMAL_SHOWS_MORE] + [r["time"] for r in rows[:1]])
        for r in rows:
            p = out.setdefault(r["player"], dict(player=r["player"], name=r["name"], info=r["info"], score=0.0, firsts=0, parts={}))
            if l in p["parts"]: continue                  # for a moment, while a faster run takes the place of the old one
            s = level_score(r["time"], record, x["t150"] - NORMAL_SHOWS_MORE)
            p["score"] += s; p["firsts"] += r["time"] == rows[0]["time"]; p["parts"][l] = (r["time"], record, s)
    for p in out.values(): p.update(tier=tier(p["score"], len(m)), levels=len(m))
    return sorted(out.values(), key=lambda p: (-p["score"], p["player"]))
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
        p = owner_of(c, t)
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

# ---- accounts ----------------------------------------------------------------------------------------------------------
# One account for each user of the game. The game's user id is public (it comes with every run on the official leaderboards), so it says whose account it is but never opens it:
# that takes a token. The first device that names an id gets the account. Every other device gets a ticket, which is worth nothing until the owner of this server allows
# it (cbf-admin allow CODE). Then the ticket is that device's token, so there is no answer with a token in it that could get lost on the way.
USER_ID = re.compile(r"[A-Za-z0-9_.:-]{1,128}\Z"); CODE = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; ASK_DAYS, MAX_ASK = 7, 200
def secret_hash(t): return hashlib.sha256(t.encode("utf-8", "replace")).hexdigest()
def owner_of(c, token): return c.execute("select p.* from tokens t join players p on p.id=t.player where t.hash=?", (secret_hash(token),)).fetchone() if token else None
def user_id(j):
    if not isinstance(j["userId"], str) or not USER_ID.match(j["userId"]): raise Bad("bad user id")
    return j["userId"]
def tie(c, p, uid):
    """Ties an account from before 1.5.7 to the first user it is used with. True if the account belongs to this user now."""
    if p["user_id"] is None:
        try: c.execute("update players set user_id=? where id=? and user_id is null", (uid, p["id"]))
        except sqlite3.IntegrityError: return False      # the user has another account already
    return c.execute("select user_id from players where id=?", (p["id"],)).fetchone()[0] == uid
def merge(c, old, new):
    """Everything of the account "old" goes to "new". Returns the levels that may have two runs of the same player now."""
    c.execute("update runs set player=? where player=?", (new, old)); c.execute("update tokens set player=? where player=?", (new, old)); c.execute("update requests set old=null where old=?", (old,)); c.execute("update adv set player=? where player=?", (new, old)); c.execute("update or ignore adv_likes set player=? where player=?", (new, old)); c.execute("delete from adv_likes where player=?", (old,)); c.execute("delete from players where id=?", (old,))
    return c.execute("select * from runs where player=? and status='accepted' group by level, version, level_hash having count(*)>1", (new,)).fetchall()
def register(h, c, q):
    """Gives a device its token. The body names the user of the game, and has the device's ticket if it waits for the owner. A token in the header is one the device already has, from before 1.5.7."""
    j = obj(h.body(8192)); name, info = clean_info(j); ip = h.ip()
    if not j.get("userId"): LIMITS.hit(("reg", ip), 10, 3600); raise Bad("new accounts need ExoCBF 1.5.7 or newer, please update the mod")
    uid = user_id(j); ticket = j["ticket"][:200] if isinstance(j.get("ticket"), str) else ""; me = h.player(c, False); double = []
    if me and me["banned"] and me["user_id"] in (None, uid): tie(c, me, uid); raise Bad("this account is banned", 403)      # tied as well, so the ban stays with the user
    with alone(c):
        mine = me is not None and me["user_id"] in (None, uid); a = c.execute("select * from players where user_id=?", (uid,)).fetchone(); dev = owner_of(c, ticket); dev = dev if dev and a and dev["id"] == a["id"] else None
        # keepOld: the token in the header is fine, but for somebody else who plays on this device
        answer = lambda p, t: (200, {"playerId": p["id"], "token": t, "keepOld": me is not None and not mine})
        if dev and dev["banned"]: raise Bad("this account is banned", 403)
        if mine and (not a or a["id"] == me["id"]) and tie(c, me, uid): out = answer(me, h.headers["Authorization"][7:])
        elif dev:
            if mine: double = merge(c, me["id"], a["id"]); print(f"account {me['id']} is now part of account {a['id']}", flush=True)      # the device has shown a token for both
            out = answer(a, ticket)
        else: out = ask(c, ip, uid, ticket, name, j, me["id"] if mine else None) if a else None
        if not out:
            LIMITS.hit(("reg", ip), 10, 3600); t = secrets.token_urlsafe(32); now = time.time()
            i = c.execute("insert into players(name, token_hash, info, created, user_id) values(?,?,?,?,?)", (name, secret_hash(t), info, now, uid)).lastrowid
            c.execute("insert into tokens(hash, player, created) values(?,?,?)", (secret_hash(t), i, now)); out = answer({"id": i}, t)
    for r in double: Worker.keep_best(None, c, r)
    h.send(*out)
def ask(c, ip, uid, ticket, name, j, old):
    """The user has an account, and this device has not shown a token for it."""
    r = c.execute("select * from requests where ticket=? and user_id=? and created>?", (secret_hash(ticket), uid, time.time() - ASK_DAYS * 86400)).fetchone()
    if r and r["denied"]: raise Bad("the owner of the server did not allow this device", 403)
    if r: return 202, {"code": r["code"], "ticket": ticket}
    LIMITS.hit(("ask", ip), 5, 86400); c.execute("delete from requests where created<?", (time.time() - ASK_DAYS * 86400,))
    if c.execute("select count(*) from requests where denied=0").fetchone()[0] >= MAX_ASK: raise Bad("too many devices wait for the owner of the server, try again later", 503)
    ticket = secrets.token_urlsafe(32); system = j.get("system") if j.get("system") in ("windows", "linux", "mac", "android") else ""
    while True:
        code = "".join(secrets.choice(CODE) for _ in range(6))
        if not c.execute("select 1 from requests where code=?", (code,)).fetchone(): break
    c.execute("insert into requests(code, user_id, name, system, old, ticket, created) values(?,?,?,?,?,?,?)", (code, uid, name, system, old, secret_hash(ticket), time.time()))
    print(f"request {code}: another device wants to use the account of {uid[:6]}... (cbf-admin requests)", flush=True); return 202, {"code": code, "ticket": ticket}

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
    if "userId" in j and not tie(c, p, user_id(j)): raise Bad("this account belongs to another user of the game", 409)      # mods before 1.5.7 do not say who plays
    old = c.execute("select * from runs where id=?", (rid,)).fetchone()
    if old:
        if old["player"] != p["id"]: raise Bad("this run was already uploaded by someone else")
        return h.send(200, status_json(c, old))
    eh = hashlib.sha256(ev[16:]).hexdigest()
    if inputs >= 4 and c.execute("select 1 from runs where level=? and version=? and events_hash=? and player<>?", (level, ver, eh, p["id"])).fetchone(): raise Bad("these inputs are a copy of another player's run")
    if c.execute("select count(*) from runs where status in ('queued','running')").fetchone()[0] > 200: raise Bad("the server is busy, try again later", 503)
    if c.execute("select count(*) from runs where player=? and status in ('queued','running')", (p["id"],)).fetchone()[0] >= 10: raise Bad("your earlier runs are still being checked", 429)
    if storage_full(): print("storage limit reached, run refused (CBF_MAX_DISK_MB)", flush=True); raise Bad("the server's storage is full, please tell the server owner", 503)
    lh = hashlib.sha256(lf).hexdigest()[:32] if lf else "none"; a = None
    if level.startswith(ADV):
        a = c.execute("select * from adv where id=? and version=? and deleted=0", (level, ver)).fetchone()
        if not a or a["hash"] != lh: raise Bad("this is not the current version of the level, download it again")
    name, info = clean_info(j); c.execute("update players set name=?, info=? where id=?", (name, info, p["id"])); rep = gzip.compress(rep, 6)
    with FILES:                                          # one at a time; the worker deletes level files nobody uses
        if c.execute("select 1 from runs where id=?", (rid,)).fetchone(): raise Bad("this run is already being uploaded", 429)
        if lf and not level_file(level, ver, lh).exists(): LIMITS.hit(("lvl", h.ip()), 60, 3600); level_file(level, ver, lh).write_bytes(lf)
        run_file(rid, ".events").write_bytes(ev); run_file(rid, ".replay.gz").write_bytes(rep)
        c.execute("insert or ignore into levels(level, version, hash, first_seen) values(?,?,?,?)", (level, ver, lh, time.time()))
        c.execute("insert into runs(id, player, level, version, claimed, status, level_hash, events_hash, ticks, inputs, created, client, level_name) values(?,?,?,?,?,'queued',?,?,?,?,?,?,?)", (rid, p["id"], level, ver, ms, lh, eh, ticks, inputs, time.time(), VALIDATOR.builds[j["gameHash"]] + " " + v[0], clean_text(j.get("levelName"), 48)))
    if a and a["network"]:                               # the run depends on other players, so it can not be replayed: it counts as it is, and the leaderboard says so
        c.execute("update runs set status='accepted', time=claimed, details='{\"by\": \"nobody\"}' where id=?", (rid,)); WORKER.keep_best(c, c.execute("select * from runs where id=?", (rid,)).fetchone()); return h.send(200, status_json(c, c.execute("select * from runs where id=?", (rid,)).fetchone()))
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
def score_board(h, c, q):
    """In the format of the game's own ranked leaderboard, so the game can read and show it. Without a generation: the one the player has most levels in, else the one most runs are in."""
    p = h.player(c, False); G = sorted({x["gen"] for x in marks().values()}); g = q.get("generation"); all_ = {}
    if g is not None and g not in map(str, G): raise Bad("no such generation", 404)
    if g is None:
        all_ = {x: scores(c, x) for x in G}; played = lambda x, me: sum(len(r["parts"]) for r in all_[x] if not me or p and r["player"] == p["id"])
        if not G: raise Bad("no levels give a playerscore", 404)
        g = max(G, key=lambda x: (played(x, True), played(x, False), -x))
    g = int(g); rows = all_.get(g) or scores(c, g)
    if "player" in q:                                    # what one score is made of: the same list, with levels in place of players
        i, r = next(((i, r) for i, r in enumerate(rows) if str(r["player"]) == q["player"]), (-1, None))
        if not r: raise Bad("this player has no score in this generation", 404)
        def part(l, x):
            t, record, s = r["parts"].get(l, (None, None, 0)); sec = lambda ms: f"{ms / 1000:.3f}"
            return dict(id=f"level-{l}", displayName=x["name"], clubName="no CBF run" if t is None else f"{sec(t)}, the record" if t == record else f"{sec(t)}, record {sec(record)}", country=0, playerIcon="default", skin="default", speedPoints=round(s, 3))
        return h.send(200, {"generation": g, "generations": len(G), "score": round(r["score"], 3), "position": i, "leaderboard": {"users": [part(l, x) for l, x in marks().items() if x["gen"] == g]}})
    i = next((i for i, r in enumerate(rows) if p and r["player"] == p["id"]), -1)
    def user(r): u = json.loads(r["info"]); return dict(id=f"cbf-{r['player']}", displayName=r["name"], clubName=f"{r['tier']}, {len(r['parts'])}/{r['levels']} levels", country=u.get("country", 0), playerIcon=u.get("playerIcon") or "default", skin=u.get("skin") or "default", speedPoints=round(r["score"], 3))
    h.send(200, {"generation": g, "generations": len(G), "score": round(rows[i]["score"], 3) if i >= 0 else 0, "position": i, "leaderboard": {"users": [user(r) for r in rows[:200]]}})
def get_replay(h, c, q):
    i = q.get("runId", ""); f = run_file(i, ".replay.gz") if ID.match(i) else None
    if not f or not c.execute("select 1 from runs r join players p on p.id=r.player where r.id=? and r.status='accepted' and p.banned=0", (i,)).fetchone() or not f.exists(): raise Bad("replay not found", 404)
    h.send(200, f.read_bytes(), "application/octet-stream")
def health(h, c, q): h.send(200, {"ok": True, "gameHash": VALIDATOR.game_hash, "queued": c.execute("select count(*) from runs where status in ('queued','running')").fetchone()[0], "engineRunning": VALIDATOR.alive()})
class AdminHandler(Handler):
    """For the panel. It can only be reached through a folder that belongs to this service's user."""
    def handle_any(self, method):
        self.close_connection = True; self.length = 0; c = None
        try:
            if method != "POST" or not 0 < int(self.headers.get("Content-Length", "0")) <= 4096: raise Bad("bad request")
            self.length = int(self.headers["Content-Length"]); j = obj(self.body(4096)); c = db(); admin_act(c, j); self.send(200, {"ok": True})
        except (Bad, ValueError) as e: self.fail(getattr(e, "code", 400), str(e))
        except Exception as e: print("admin error:", repr(e)[:300], flush=True); self.fail(500, "server error")
        finally:
            if c: c.close()
ROUTES = {("POST", "/v1/register"): register, ("POST", "/v1/runs"): submit, ("GET", "/v1/runs"): run_status, ("GET", "/v1/leaderboard"): board, ("GET", "/v1/me"): me, ("GET", "/v1/scores"): score_board, ("POST", "/v1/levels"): adv_upload, ("GET", "/v1/levels"): adv_list, ("GET", "/v1/levels/data"): adv_data, ("GET", "/v1/levels/picture"): adv_picture, ("POST", "/v1/levels/act"): adv_act, ("GET", "/v1/replay"): get_replay, ("GET", "/healthz"): health}
LIMITS = Limits(); STATS = Stats(); IN_USE = InUse(); FILES = threading.Lock(); STOPPING = threading.Event(); VALIDATOR = WORKER = None

def serve():
    global VALIDATOR, WORKER
    for d in ("runs", "levels", "jobs", "adv"): (DATA / d).mkdir(parents=True, exist_ok=True)
    setup_db().close()
    VALIDATOR = Validator(); WORKER = Worker(VALIDATOR); WORKER.start(); threading.Thread(target=STATS.loop, daemon=True).start()
    s = SocketServer(CFG["socket"], Handler) if CFG["socket"] else Server((CFG["host"], int(CFG["port"])), Handler)
    def bye(*_): STOPPING.set(); threading.Thread(target=s.shutdown).start()
    signal.signal(signal.SIGTERM, bye); signal.signal(signal.SIGINT, bye)
    print(f"ExoCBF server on {CFG['socket'] or CFG['host'] + ':' + CFG['port']}, game {VALIDATOR.game_hash[:12]}", flush=True)
    if CFG["admin_socket"]: threading.Thread(target=SocketServer(CFG["admin_socket"], AdminHandler).serve_forever, daemon=True).start()
    try: s.serve_forever()
    finally: VALIDATOR.stop()

def admin(a):
    c = setup_db(); show = lambda sql, *p: [print("  ".join(str(x) for x in r)) for r in c.execute(sql, p)]
    if a[0] == "runs": show("select r.id, r.level||'-'||r.version, coalesce(r.time, r.claimed), r.status, p.id, p.name, coalesce(r.error,'') from runs r join players p on p.id=r.player where ?='' or r.level=? order by r.level, r.time", *(a[1:2] or [""]) * 2)
    elif a[0] == "players": show("select id, coalesce(user_id, '(no user id yet)'), name, case banned when 1 then 'BANNED' else '' end, datetime(created,'unixepoch'), (select count(*) from tokens where player=players.id)||' devices' from players")
    elif a[0] == "requests":
        rows = c.execute("""select r.*, p.id player, p.name account, p.banned, (select count(*) from runs where player=p.id and status='accepted') runs, o.name old_name from requests r left join players p on p.user_id=r.user_id left join players o on o.id=r.old
          where r.denied=0 and r.created>? order by r.created""", (time.time() - ASK_DAYS * 86400,)).fetchall()
        for r in rows: print(f"{r['code']}  {r['name']}  {r['user_id']}  {datetime.fromtimestamp(r['created'], timezone.utc):%Y-%m-%d %H:%M} UTC  {r['system'] or 'unknown system'}\n        wants account {r['player']} ({r['account']}, {r['runs']} runs{', BANNED' if r['banned'] else ''})" + (f", has the token of account {r['old']} ({r['old_name']}), which would be joined with it" if r["old"] else ""))
        print("Anyone can name any user id. Ask the player for the code before you use: allow CODE" if rows else "no requests")
    elif a[0] in ("allow", "deny") and len(a) == 2:
        with alone(c):
            r = c.execute("select r.*, p.id player, p.name account from requests r join players p on p.user_id=r.user_id where r.code=? and r.denied=0 and r.created>?", (a[1].strip().upper(), time.time() - ASK_DAYS * 86400)).fetchone()
            if r and a[0] == "allow": c.execute("insert into tokens(hash, player, created) values(?,?,?)", (r["ticket"], r["player"], time.time())); c.execute("delete from requests where code=?", (r["code"],))
            elif r: c.execute("update requests set denied=1 where code=?", (r["code"],))
        print("no such request" if not r else f"done, this device can use account {r['player']} ({r['account']}, {r['user_id']}) now" if a[0] == "allow" else "done, this device is not allowed")
    elif a[0] == "logout" and len(a) == 2:
        with alone(c): n = c.execute("update players set token_hash='logged out '||id where id=?", (a[1],)).rowcount; c.execute("delete from tokens where player=?", (a[1],))
        print("done" if n else "no such player")
    elif a[0] == "levels": show("select l.level, l.version, l.hash, case l.pinned when 1 then 'PINNED' else '' end, (select count(distinct player) from runs r where r.level=l.level and r.version=l.version and r.level_hash=l.hash)||' players' from levels l")
    elif a[0] == "scores" and all(x.isdigit() for x in a[1:]):
        m = marks()
        for g in [int(a[1])] if len(a) > 1 else sorted({x["gen"] for x in m.values()}):
            rows = scores(c, g)
            if len(a) < 3: print(f"Generation {g}"); [print(f"{i + 1:3}. {p['score']:10.3f}  {p['tier']:2}  {len(p['parts']):2}/{p['levels']} levels  {p['firsts']:2} first  {p['name']}") for i, p in enumerate(rows)]; continue
            for p in rows:
                if p["player"] == int(a[2]): print(f"{p['name']}  {p['score']:.3f}  {p['tier']}"); [print(f"  {m[l]['name']:10} {t / 1000:8.3f}  record {w / 1000:7.3f}  {s:8.3f}") for l, (t, w, s) in p["parts"].items()]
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
