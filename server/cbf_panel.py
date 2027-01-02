#!/usr/bin/env python3
"""ExoCBF panel: a web page with a password that shows how the leaderboard server is doing. It reads the databases itself; what can be changed for the advanced levels is changed by the server, which
is asked through a socket that only its own user can reach.

  cbf_panel.py serve        run it. It listens on a socket file (CBF_PANEL_SOCKET) or on localhost (CBF_PANEL_PORT, for tests)
  cbf_panel.py password     set the password (run as root). Everyone is logged out
"""
import getpass, hashlib, hmac, http.client, json, mmap, os, re, secrets, shutil, signal, socket, sqlite3, sys, threading, time
from http.cookies import SimpleCookie
from pathlib import Path
from urllib.parse import parse_qs, urlparse
import cbf_server as s

CFG = {k: os.environ.get("CBF_PANEL_" + k.upper(), v) for k, v in dict(socket="", port="8788", hash="/etc/exo-cbf/panel.hash", server="/run/exo-cbf/http.sock", admin="/run/exo-cbf-admin/admin.sock", cgroup="/sys/fs/cgroup/system.slice/exo-cbf.service", secure="1").items()}
DAY = 86400; STAY = 30 * DAY; COOKIE = "__Host-cbf" if CFG["secure"] == "1" else "cbf"
PAGE = Path(__file__).with_name("panel.html")

# ---- password and sessions ---------------------------------------------------------------------------------------------
def scrypt(pw, salt): return hashlib.scrypt(pw.encode(), salt=salt, n=2**15, r=8, p=1, maxmem=64 << 20).hex()
def stored():
    try: t = Path(CFG["hash"]).read_text().strip()
    except OSError: return None
    return t if re.fullmatch(r"scrypt:[0-9a-f]{32}:[0-9a-f]{128}", t) else None
def right(pw):
    """One at a time: each check takes 32 MB and about 0.1 s on purpose."""
    t = stored(); _, salt, want = (t or "scrypt:" + "0" * 32 + ":" + "0" * 128).split(":")
    with CHECK: got = scrypt(pw[:200], bytes.fromhex(salt))
    return hmac.compare_digest(got, want) and t is not None
CHECK = threading.Lock(); SESSIONS = {}; SL = threading.Lock(); LIMITS = s.Limits(); IN_USE = s.InUse()
def login():
    k = secrets.token_urlsafe(32)
    with SL:
        now = time.time()
        for x in [x for x, v in SESSIONS.items() if v[0] < now]: del SESSIONS[x]
        while len(SESSIONS) >= 50: del SESSIONS[min(SESSIONS, key=lambda x: SESSIONS[x][0])]
        SESSIONS[hashlib.sha256(k.encode()).hexdigest()] = (now + STAY, stored())
    return k
def session(cookie):
    """The key of a valid session. A new password ends all of them, because each remembers which one it was made with."""
    try: k = SimpleCookie(cookie or "").get(COOKIE)
    except Exception: return None
    h = hashlib.sha256(k.value.encode()).hexdigest() if k else None
    with SL: v = SESSIONS.get(h)
    return h if v and v[0] > time.time() and v[1] == stored() and v[1] else None

# ---- names of the built-in levels, from the server's own copy of the game ------------------------------------------------
def level_names():
    out = {}
    for f in ("resources.assets", "sharedassets0.assets"):
        try:
            with open(s.GAME / "Exoracer_Data" / f, "rb") as h, mmap.mmap(h.fileno(), 0, access=mmap.ACCESS_READ) as m:
                for x in re.finditer(rb'"id":\s*"([0-9a-f-]{36})",\s*"version":\s*\d+,\s*"name":\s*"([^"\\]{1,60})"', m):
                    g = re.search(rb'"group":\s*"([a-z]+)_(\d+)"', m[x.end():x.end() + 600]); n = x[2].decode("utf-8", "replace"); word = {"generation": "Gen", "season": "Season"}.get(g[1].decode()) if g else None
                    if x[1].decode() not in out or word: out[x[1].decode()] = f"{word} {int(g[2])} {n}" if word else n
        except (OSError, ValueError): pass
    return out
NAMES = {}

# ---- what the panel shows ----------------------------------------------------------------------------------------------
def db():
    """Read-only. When the server is stopped its helper files are gone, and the database can only be opened as a file that does not change."""
    for mode in ("mode=ro", "mode=ro&immutable=1"):
        try: c = sqlite3.connect(f"file:{s.DATA}/cbf.sqlite?{mode}", uri=True, timeout=5); c.row_factory = sqlite3.Row; c.execute("select count(*) from runs"); return c
        except sqlite3.OperationalError: pass
    return None
class Unix(http.client.HTTPConnection):
    where = "server"
    def connect(self): self.sock = socket.socket(socket.AF_UNIX); self.sock.settimeout(self.timeout); self.sock.connect(CFG[self.where])
def ask(j):
    """Asks the server to change something. Returns what went wrong, or an empty text."""
    c = Unix("localhost", timeout=10); c.where = "admin"
    try:
        c.request("POST", "/", json.dumps(j).encode()); r = c.getresponse(); b = r.read(4096)
        return "" if r.status == 200 else str(json.loads(b).get("error", "it did not work"))
    except (OSError, http.client.HTTPException, ValueError): return "the server does not answer"
    finally: c.close()
def rooms_db():
    f = Path(s.CFG["rooms_data"], "saves.sqlite")
    for mode in ("mode=ro", "mode=ro&immutable=1"):
        try: c = sqlite3.connect(f"file:{f}?{mode}", uri=True, timeout=5); c.row_factory = sqlite3.Row; c.execute("select count(*) from saves"); return c
        except sqlite3.OperationalError: pass
    return None
def advanced(c, o, p):
    """The levels of the advanced editor, the rooms that are open now, and what players have reported."""
    if not c.execute("select 1 from sqlite_master where name='adv'").fetchone(): return
    now = time.time(); rows = [dict(r) for r in c.execute("""select a.id, a.version, a.name, a.network, a.server, a.size, a.created, a.player, p.name author, p.banned, (select count(*) from adv_likes l where l.level=a.id) likes from adv a join players p on p.id=a.player
      where a.deleted=0 and a.version=(select max(version) from adv b where b.id=a.id and b.deleted=0) order by a.created desc limit 500""")]
    rep = {}
    for r in c.execute("select r.level, r.kind, r.text, r.created, p.name from adv_reports r left join players p on p.id=r.by order by r.id desc limit 500"): rep.setdefault(r["level"], []).append(dict(r))
    r = rooms_db(); use, lim = {}, {}; o["text_reports"], o["words"] = [], []
    if r:
        use = {x[0]: list(x)[1:] for x in r.execute("select level, sum(size*(player<>0)), sum(size*(player=0)), count(distinct nullif(player,0)) from saves group by level")}; lim = {x[0]: list(x)[1:] for x in r.execute("select level, player_kb, level_kb from limits")}
        o["text_reports"] = [dict(x) for x in r.execute("select id, level, player, name, text, created from reports order by id desc limit 100")]; o["words"] = [x[0] for x in r.execute("select word from words order by word")]; r.close()
    for x in rows: x["reports"] = rep.get(x["id"], []); x["saves"] = use.get(x["id"], [0, 0, 0]); x["picture"] = s.pic_file(x["id"], x["version"]).exists(); x["limits"] = lim.get(x["id"], [None, None])
    try: j = json.loads(Path(s.CFG["rooms_data"], "rooms.json").read_text())
    except (OSError, ValueError): j = {}
    o["rooms_up"] = now - j.get("written", 0) < 30; o["rooms"] = j.get("rooms", []) if o["rooms_up"] else []; o["adv"] = rows; names = {x["id"]: x["name"] for x in rows}
    for x in o["rooms"] + o["text_reports"]: x["title"] = names.get(x["level"], x["level"][:13])
    n = sum(len(x["reports"]) > 0 for x in rows) + len(o["text_reports"])
    if n: p("warning", f"{n} report{'s' if n > 1 else ''} about advanced levels or players' texts wait for you.")
    if rows and not o["rooms_up"]: p("serious", "The service for the rooms of advanced levels does not run. Players can not play together.")
def answers():
    c = Unix("localhost", timeout=3)
    try: c.request("GET", "/healthz"); return c.getresponse().status == 200
    except (OSError, http.client.HTTPException): return False
    finally: c.close()
def number(name, key=None):
    try: t = Path(CFG["cgroup"], name).read_text()
    except OSError: return None
    for l in t.split("\n"):
        w = l.split()
        if key is None and w and w[0].isdigit(): return int(w[0])
        if key and len(w) == 2 and w[0] == key: return int(w[1])
    return None
def collect():
    now = time.time(); up = answers(); o = dict(now=now, up=up, problems=[])
    try: st = json.loads((s.DATA / "stats.json").read_text())
    except (OSError, ValueError): st = {}
    live = up and now - st.get("written", 0) < 60
    day = [v for h, v in (st.get("hours") or {}).items() if str(h).isdigit() and int(h) > now // 3600 - 24 and isinstance(v, dict)]; o.update(simulator=[sum(v.get(k, 0) for v in day) for k in ("sim", "simno")])      # runs that were accepted without the game, and runs that needed it
    o.update(started=st.get("started") if live else None, engine=bool(live and st.get("engine")), game=str(st.get("game", ""))[:12], storage=st.get("storage", 0), storage_limit=st.get("storage_limit", 0), memory=number("memory.current"), memory_limit=number("memory.max"), cpu=number("cpu.stat", "usage_usec"), disk_free=shutil.disk_usage(s.DATA).free)
    H = st.get("hours", {}); h0 = int(now // 3600); o["hours"] = [dict(t=h * 3600, requests=H.get(str(h), {}).get("requests", 0), refused=H.get(str(h), {}).get("refused", 0)) for h in range(h0 - 47, h0 + 1)]
    o["refused"] = sorted(([k, v[0], v[1]] for k, v in st.get("refused", {}).items()), key=lambda x: -x[2])[:12]
    p = lambda level, text, t=None: o["problems"].append(dict(level=level, text=text, time=t)); c = db()
    if not up: p("critical", "The server does not answer. Players can not upload runs or see the leaderboard.")
    elif not live: p("warning", "The server answers, but has not written its numbers for a minute.")
    if not c: p("critical", "The database can not be read."); return o
    q = lambda sql, *a: c.execute(sql, a).fetchall(); cols = [r["name"] for r in q("pragma table_info(runs)")]; client = "r.client" if "client" in cols else "''"; seen = "p.seen" if "client" in cols else "0"
    o["counts"] = {r[0]: r[1] for r in q("select status, count(*) from runs group by status")}; o["day"] = {r[0]: r[1] for r in q("select status, count(*) from runs where created>? group by status", now - DAY)}
    d0 = int(now // DAY); days = {d: [0, 0, 0] for d in range(d0 - 13, d0 + 1)}
    for r in q("select cast(created/86400 as int) d, status, count(*) n from runs where created>=? group by d, status", (d0 - 13) * DAY):
        if r["d"] in days: days[r["d"]][{"accepted": 0, "superseded": 0, "rejected": 1, "failed": 2}.get(r["status"], 0)] += r["n"] if r["status"] not in ("queued", "running") else 0
    o["days"] = [dict(t=d * DAY, accepted=v[0], rejected=v[1], failed=v[2]) for d, v in days.items()]
    w = q("select count(*), min(created) from runs where status in ('queued','running')")[0]; o["waiting"] = w[0]; o["waiting_since"] = w[1]
    o["runs"] = [dict(r) for r in q(f"select r.id, r.created, r.level, r.version, coalesce(r.time, r.claimed) ms, r.status, r.error, {client} client, p.name, p.id player from runs r join players p on p.id=r.player order by r.created desc limit 100")]
    o["players"] = [dict(r) for r in q(f"""select p.id, p.name, p.banned, p.created, {seen} seen, count(r.id) runs, sum(r.status in ('accepted','superseded')) good, sum(r.status='accepted') boards, max(r.created) last
      from players p left join runs r on r.player=p.id group by p.id order by max(coalesce(max(r.created),0), {seen}, p.created) desc limit 200""")]
    o["requests"] = [dict(r) for r in q("select r.code, r.name, r.user_id, r.system, r.created, p.id player, p.name account, p.banned from requests r left join players p on p.user_id=r.user_id where r.denied=0 and r.created>? order by r.created desc", now - s.ASK_DAYS * DAY)] if q("select 1 from sqlite_master where name='requests'") else []
    o["player_count"] = q("select count(*) from players")[0][0]; o["active"] = q("select count(distinct player) from runs where created>?", now - 7 * DAY)[0][0]
    o["levels"] = [dict(r) for r in q("""select r.level, r.version, count(distinct r.player) players, min(r.time) best, count(*) runs from runs r join players p on p.id=r.player where r.status in ('accepted','superseded') and p.banned=0 group by r.level, r.version order by players desc, runs desc limit 15""")]
    two = q("""select level, version, count(distinct level_hash) n from runs where status in ('accepted','superseded') and level_hash<>'none' group by level, version having n>1 and not exists(select 1 from levels l where l.level=runs.level and l.version=runs.version and l.pinned=1)""")
    for r in o["runs"] + o["levels"]: r["title"] = NAMES.get(r["level"])
    for r in two[:5]: p("warning", f"Players have sent {r['n']} different files for level {r['level'][:8]}, version {r['version']}. The first one counts. Compare them with: cbf-admin levels")
    n = q("select count(*), max(created) from runs where status='failed' and created>?", now - 7 * DAY)[0]
    if n[0]: p("serious", f"{n[0]} run{'s' if n[0] > 1 else ''} could not be checked because of a server error in the last 7 days.", n[1])
    if w[0] and now - w[1] > 900: p("serious", f"The oldest run has been waiting for {int((now - w[1]) / 60)} minutes.")
    if o["storage_limit"] and o["storage"] > .8 * o["storage_limit"]: p("warning", f"Runs and levels use {o['storage'] * 100 // o['storage_limit']}% of the storage limit. At 100% new runs are refused.")
    if o["disk_free"] < 5 << 30: p("warning", f"Only {o['disk_free'] / 2**30:.1f} GB are free on the server.")
    g = st.get("refused", {}).get("your game version differs from the server's, update the game or ask the server owner to update")
    if g and now - g[1] < 2 * DAY: p("warning", f"{g[0]} upload{'s' if g[0] > 1 else ''} came from a version of Exoracer that the server does not know. There may be a game update.", g[1])
    for t, kind, text in [x for x in st.get("problems", []) if now - x[0] < 3 * DAY][-5:]: p("warning" if kind == "engine" else "serious", text if kind == "engine" else f"Error in a {'replay' if kind == 'replay' else 'request'}: {text}", t)
    advanced(c, o, p); c.close(); return o
CACHE = [0, None]; CL = threading.Lock()
def state():
    with CL:                                              # many open pages cost no more than one
        if time.time() - CACHE[0] > 3: CACHE[:] = [time.time(), json.dumps(collect()).encode()]
        return CACHE[1]

# ---- HTTP ------------------------------------------------------------------------------------------------------------
class Panel(s.Handler):
    def reply(self, code, body=b"", ctype="text/html; charset=utf-8", extra=(), nonce=""):
        self.send_response(code); h = self.send_header; h("Content-Type", ctype); h("Content-Length", str(len(body))); h("Connection", "close"); h("Cache-Control", "no-store"); h("X-Content-Type-Options", "nosniff"); h("X-Frame-Options", "DENY"); h("Referrer-Policy", "no-referrer"); h("X-Robots-Tag", "noindex, nofollow")
        h("Content-Security-Policy", f"default-src 'none'; style-src 'nonce-{nonce}'; script-src 'nonce-{nonce}'; connect-src 'self'; img-src 'self'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'"); h("Strict-Transport-Security", "max-age=31536000")
        for k, v in extra: h(k, v)
        self.end_headers(); self.wfile.write(body)
    def page(self, view, message="", code=200):
        n = secrets.token_urlsafe(16); t = PAGE.read_text(); a, b = ("login", "panel") if view == "login" else ("panel", "login"); t = re.sub(rf"<!--{b}-->.*?<!--/{b}-->", "", t, flags=re.S); self.reply(code, t.replace("{{nonce}}", n).replace("{{message}}", message).encode(), nonce=n)
    def go(self, where, *extra): self.reply(303, extra=[("Location", where), *extra])
    def cookie(self, v, age): return ("Set-Cookie", f"{COOKIE}={v}; Path=/; HttpOnly; SameSite=Strict; Max-Age={age}" + ("; Secure" if CFG["secure"] == "1" else ""))
    def handle_any(self, method):
        self.close_connection = True; self.length = 0; ip = self.ip(); inside = False
        try:
            IN_USE.enter(ip, 10); inside = True; path = urlparse(self.path).path; LIMITS.hit(("all", ip), 120, 60)
            if "Transfer-Encoding" in self.headers or (method != "POST" and self.headers.get("Content-Length", "0") != "0"): raise s.Bad("bad request")
            me = session(self.headers.get("Cookie"))
            if method == "GET" and path == "/": return self.page("panel" if me else "login")
            if method == "GET" and path == "/api/state": return self.reply(200, state(), "application/json") if me else self.reply(401, b"{}", "application/json")
            if method == "GET" and path.startswith("/api/picture/"):
                m = re.fullmatch(r"/api/picture/(cbfad000-[0-9a-f-]{27})-(\d{1,6})\.png", path)
                if not me: raise s.Bad("log in again", 401)
                try: return self.reply(200, s.pic_file(m[1], int(m[2])).read_bytes(), "image/png")
                except (TypeError, OSError): raise s.Bad("not found", 404)
            if method == "POST" and path == "/api/act":      # JSON from our own page only: another site can neither send this type nor the cookie
                if not me: raise s.Bad("log in again", 401)
                if self.headers.get("Sec-Fetch-Site", "same-origin") != "same-origin" or self.headers.get("Content-Type", "").split(";")[0] != "application/json": raise s.Bad("bad request", 403)
                try: self.length = int(self.headers.get("Content-Length", "-1"))
                except ValueError: self.length = -1
                if not 0 < self.length <= 4096: raise s.Bad("bad request", 413)
                e = ask(s.obj(self.body(4096))); CACHE[0] = 0; return self.reply(400 if e else 200, json.dumps({"error": e}).encode(), "application/json")
            if method == "POST" and path in ("/login", "/logout"):
                if self.headers.get("Sec-Fetch-Site", "same-origin") != "same-origin": raise s.Bad("bad request", 403)
                try: self.length = int(self.headers.get("Content-Length", "-1"))
                except ValueError: self.length = -1
                if not 0 <= self.length <= 4096: raise s.Bad("bad request", 413)
                f = parse_qs(self.body(4096).decode("utf-8", "replace"))
                if path == "/logout":
                    with SL: SESSIONS.pop(me, None)
                    return self.go("/", self.cookie("", 0))
                try: LIMITS.hit(("login", ip), 5, 900)
                except s.Bad: print(f"login blocked: too many tries from {ip}", flush=True); return self.page("login", "Too many tries. Wait 15 minutes.", 429)
                if not stored(): return self.page("login", "No password is set yet. Run cbf-panel-password on the server.", 503)
                if not right(f.get("password", [""])[0]): print(f"login failed from {ip}", flush=True); return self.page("login", "That password is not right.", 401)
                print(f"login from {ip}", flush=True); return self.go("/", self.cookie(login(), STAY))
            raise s.Bad("not found", 404)
        except s.Bad as e: self.quiet(e.code, str(e))
        except (BrokenPipeError, ConnectionResetError, TimeoutError): pass
        except Exception as e: print("panel error:", repr(self.path[:200]), repr(e)[:500], flush=True); self.quiet(500, "server error")
        finally:
            if inside: IN_USE.leave(ip)
    def quiet(self, code, text):
        try: self.reply(code, text.encode(), "text/plain; charset=utf-8")
        except OSError: pass

def serve():
    NAMES.update(level_names()); print(len(NAMES), "level names", flush=True)
    v = s.SocketServer(CFG["socket"], Panel) if CFG["socket"] else s.Server(("127.0.0.1", int(CFG["port"])), Panel)
    signal.signal(signal.SIGTERM, lambda *_: threading.Thread(target=v.shutdown).start()); print("ExoCBF panel on", CFG["socket"] or CFG["port"], "" if stored() else "(no password set yet)", flush=True); v.serve_forever()
def password():
    if sys.stdin.isatty():
        a = getpass.getpass("New password for the panel (at least 12 characters): ")
        if getpass.getpass("Again: ") != a: sys.exit("The two are not the same. Nothing was changed.")
    else: a = sys.stdin.readline().rstrip("\n")
    if len(a) < 12: sys.exit("Use at least 12 characters. Nothing was changed.")
    salt = secrets.token_bytes(16); f = Path(CFG["hash"]); n = f.with_suffix(".new"); n.touch(mode=0o640); os.chmod(n, 0o640)
    if os.geteuid() == 0: shutil.chown(n, "root", os.environ.get("CBF_USER", "exocbf"))
    n.write_text("scrypt:" + salt.hex() + ":" + scrypt(a, salt) + "\n"); n.replace(f); print("The password is set. Everyone has to log in again.")
if __name__ == "__main__": {"serve": serve, "password": password}.get((sys.argv[1:] or [""])[0], lambda: sys.exit(__doc__))()
