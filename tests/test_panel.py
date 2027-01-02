#!/usr/bin/env python3
"""Tries to get past the panel's login, and checks what the panel gives away. Starts its own panel with made-up data. usage: test_panel.py"""
import http.client, json, os, re, signal, socket, sqlite3, subprocess, sys, tempfile, threading, time
from urllib.parse import urlencode
R = os.path.dirname(os.path.abspath(__file__)) + "/../server"; T = tempfile.TemporaryDirectory(); D = T.name; PW = "correct horse battery"; N = 0; fails = 0
os.makedirs(D + "/g"); open(D + "/g/GameAssembly.dll", "wb").write(b"x"); [os.makedirs(f"{D}/d/{x}") for x in ("runs", "levels")]
E = dict(os.environ, CBF_DATA=D + "/d", CBF_GAME=D + "/g", CBF_TRUST_PROXY="1", CBF_PANEL_HASH=D + "/hash", CBF_PANEL_SERVER=D + "/none", CBF_PANEL_CGROUP=D, CBF_PANEL_PORT="18788", PYTHONDONTWRITEBYTECODE="1"); os.environ.update(E); sys.dont_write_bytecode = True; sys.path.insert(0, R)
import cbf_server as s
c = s.setup_db(); c.execute("insert into players(id,name,token_hash,info,created) values(1,'</script><b>x','SECRETHASH','{}',1)"); c.execute("insert into runs(id,player,level,version,claimed,time,status,level_hash,events_hash,created) values('r',1,'L',1,1,1,'accepted','none','EVENTHASH',?)", (time.time(),)); c.execute("update players set user_id='user-1'"); [c.execute("insert into requests(code,user_id,name,system,ticket,denied,created) values(?,'user-1','new device','linux',?,?,?)", (k, "TICKETHASH" + k, x, time.time() - y)) for k, x, y in (("ABCDEF", 0, 60), ("DENIED", 1, 60), ("TOOOLD", 0, 8 * 86400))]; json.dump(dict(hours={}, refused={}, problems=[], written=time.time()), open(D + "/d/stats.json", "w"))
def check(name, good, info=""):
    global fails; fails += not good; print("ok  " if good else "FAIL", name, info)
def start(): p = subprocess.Popen([sys.executable, R + "/cbf_panel.py", "serve"], env=E, stdout=open(D + "/log", "a"), stderr=subprocess.STDOUT); [time.sleep(.05) for _ in range(100) if not up()]; return p
def up():
    try: socket.create_connection(("127.0.0.1", 18788), timeout=1).close(); return True
    except OSError: return False
def req(m, path, body=None, cookie=None, ip=None, **h):
    global N; N += 1; k = http.client.HTTPConnection("127.0.0.1", 18788, timeout=20); h = {a.replace("_", "-"): b for a, b in h.items()}; h["X-Forwarded-For"] = ip or f"10.2.{N // 250}.{N % 250}"
    if cookie: h["Cookie"] = cookie
    if body is not None and not isinstance(body, bytes): body = urlencode(body).encode()
    k.request(m, path, body, h); r = k.getresponse(); b = r.read().decode("utf-8", "replace"); k.close(); return r.status, b, r.headers
def setpw(p): return subprocess.run([sys.executable, R + "/cbf_panel.py", "password"], env=E, input=p + "\n", capture_output=True, text=True)
P = start(); x = req("POST", "/login", {"password": ""}); check("no password set: nobody gets in", x[0] == 503 and not x[2].get("Set-Cookie"))
check("short password is refused", setpw("short").returncode != 0 and not os.path.exists(D + "/hash")); check("password set", setpw(PW).returncode == 0); check("the file holds no plain password", PW not in open(D + "/hash").read() and os.stat(D + "/hash").st_mode & 0o7 == 0)
a = req("GET", "/"); check("without login only the login page", a[0] == 200 and "type=\"password\"" in a[1] and "/api/state" not in a[1] and "<script" not in a[1]); check("no data without login", req("GET", "/api/state")[:2] == (401, "{}"))
H = a[2]; check("safety headers", "default-src 'none'" in H["Content-Security-Policy"] and "frame-ancestors 'none'" in H["Content-Security-Policy"] and H["Cache-Control"] == "no-store" and H["X-Frame-Options"] == "DENY" and "noindex" in H["X-Robots-Tag"])
check("a new code for each page's scripts", re.search("nonce-([^']+)", H["Content-Security-Policy"])[1] != re.search("nonce-([^']+)", req("GET", "/")[2]["Content-Security-Policy"])[1])
check("wrong passwords", all(req("POST", "/login", {"password": p})[0] == 401 for p in ("", "wrong", PW + " ", PW.upper(), "x" * 3000))); check("form without a password", req("POST", "/login", b"")[0] == 401); check("odd bytes", req("POST", "/login", b"password=%ff%00\xff&password=2")[0] == 401)
tries = [req("POST", "/login", {"password": f"guess{i}"}, ip="9.9.9.9")[0] for i in range(8)]; check("guessing stops after 5 tries", tries == [401] * 5 + [429] * 3, tries); check("also with the right password then", req("POST", "/login", {"password": PW}, ip="9.9.9.9")[0] == 429); check("a made-up address in front does not help", req("POST", "/login", {"password": PW}, ip="1.2.3.4, 9.9.9.9")[0] == 429)
check("login from another site's page is refused", req("POST", "/login", {"password": PW}, Sec_Fetch_Site="cross-site")[0] == 403)
g = req("POST", "/login", {"password": PW}); C = g[2]["Set-Cookie"]; ck = C.split(";")[0]; check("right password", g[0] == 303 and g[2]["Location"] == "/"); check("cookie is protected", all(w in C for w in ("HttpOnly", "Secure", "SameSite=Strict", "Path=/")) and ck.startswith("__Host-"))
p = req("GET", "/", cookie=ck); st = req("GET", "/api/state", cookie=ck); check("logged in: page and data", "/api/state" in p[1] and st[0] == 200 and json.loads(st[1])["runs"][0]["name"] == "</script><b>x"); check("open requests are listed, denied and old ones are not", [(q["code"], q["user_id"], q["player"], q["account"]) for q in json.loads(st[1])["requests"]] == [("ABCDEF", "user-1", 1, "</script><b>x")] and "TICKETHASH" not in st[1] and "cbf-admin allow" in p[1]); check("names are not in the page's code", "<b>x" not in p[1]); check("no secrets in the data", "SECRETHASH" not in st[1] and "EVENTHASH" not in st[1] and "token" not in st[1])
check("server down is reported", not json.loads(st[1])["up"] and any(q["level"] == "critical" for q in json.loads(st[1])["problems"]))
check("made-up and changed cookies", all(req("GET", "/api/state", cookie=q)[0] == 401 for q in ("__Host-cbf=x", ck[:-1] + ("a" if ck[-1] != "a" else "b"), "__Host-cbf=", "=;;\"", "cbf=" + ck.split("=")[1])))
odd = [req("GET", q, cookie=ck)[0] for q in ("/hash", "/../hash", "/panel.html", "/api/state/", "/login")] + [req("POST", "/api/state", b"", cookie=ck)[0], req("DELETE", "/", cookie=ck)[0]]; check("other addresses and methods", odd == [404] * 6 + [501] and req("GET", "//api/state")[0] == 401, odd)
check("hidden second request", req("GET", "/", b"GET /api/state HTTP/1.1\r\n\r\n", cookie=ck)[0] == 400); check("huge form", req("POST", "/login", b"password=" + b"x" * 100000)[0] == 413)
check("pictures of levels: only with a login, and no other files", req("GET", "/api/picture/cbfad000-0000-0000-0000-000000000000-1.png")[0] == 401 and [req("GET", "/api/picture/" + q, cookie=ck)[0] for q in ("cbfad000-0000-0000-0000-000000000000-1.png", "../cbf.sqlite", "..%2f..%2fcbf.sqlite", "cbfad000-/../../../etc/passwd-1.png")] == [404] * 4)
J = dict(Content_Type="application/json"); act = lambda b=b'{"do":"ban","player":1}', **h: req("POST", "/api/act", b, **h)[0]
check("changes: not without login", act(**J) == 401 and act(cookie="__Host-cbf=x", **J) == 401); check("changes: not from another site", act(cookie=ck, Sec_Fetch_Site="cross-site", **J) == 403 and act(cookie=ck, Sec_Fetch_Site="same-site", **J) == 403); check("changes: not from a form", act(cookie=ck, Content_Type="text/plain") == 403 and act(cookie=ck) == 403)
check("changes: nonsense and too much", act(b"[]", cookie=ck, **J) == 400 and act(b"{", cookie=ck, **J) == 400 and act(b"{" + b" " * 5000 + b"}", cookie=ck, **J) == 413 and req("GET", "/api/act", cookie=ck)[0] == 404); check("changes: the server does not answer", act(cookie=ck, **J) == 400 and c.execute("select banned from players where id=1").fetchone()[0] == 0)
before = c.execute("select count(*) from runs").fetchone()[0]; import cbf_panel; d = cbf_panel.db(); ro = False
try: d.execute("delete from runs")
except sqlite3.OperationalError: ro = True
check("the panel can not write to the database", ro and before == 1)
t0 = time.time(); out = []; L = [threading.Thread(target=lambda i=i: out.append(req("POST", "/login", {"password": "x"}, ip=f"7.7.7.{i}")[0])) for i in range(40)]; [x.start() for x in L]; [x.join() for x in L]; peak = int(re.search(r"VmHWM:\s+(\d+)", open(f"/proc/{P.pid}/status").read())[1]) // 1024; check("40 logins at once", peak < 130 and out.count(401) == 40, f"{time.time() - t0:.1f} s, at most {peak} MB")
ck2 = req("POST", "/login", {"password": PW})[2]["Set-Cookie"].split(";")[0]; req("POST", "/logout", b"", cookie=ck2); check("logout ends the session", req("GET", "/api/state", cookie=ck2)[0] == 401 and req("GET", "/api/state", cookie=ck)[0] == 200)
setpw("another good password"); check("a new password logs everyone out", req("GET", "/api/state", cookie=ck)[0] == 401 and req("POST", "/login", {"password": PW})[0] == 401 and req("POST", "/login", {"password": "another good password"})[0] == 303)
P.send_signal(signal.SIGTERM); check("stops when asked", P.wait(5) is not None); log = open(D + "/log").read(); check("passwords are not in the log", PW not in log and "guess" not in log and "Traceback" not in log); print("FAILED:" if fails else "all good,", fails, "failures"); sys.exit(bool(fails))
