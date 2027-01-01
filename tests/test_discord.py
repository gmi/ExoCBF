#!/usr/bin/env python3
"""The Discord tracker against a pretend Discord: which runs are posted, where, with which text, and what happens when Discord has problems.   usage: test_discord.py [texts|videos]   (needs no game)"""
import email, json, os, subprocess, sys, tempfile, threading, time, types
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent; T = Path(tempfile.mkdtemp()); D, G = T / "data", T / "game"; (G / "Exoracer_Data").mkdir(parents=True); D.mkdir(); sys.dont_write_bytecode = True
lv = lambda i, n, g, a=None: dict(id=i, name=n, group=g, authorDisplayName=a); M6, E5, S1 = "11111111-aaaa", "22222222-aaaa", "33333333-aaaa"
(G / "Exoracer_Data/resources.assets").write_bytes(b"\0junk{\1" + json.dumps(dict(tutorialLevels=[lv("t1", "Tutorial 1", "tutorial")], officialLevels=dict(generation1=dict(easyLevels=[lv(E5, "Easy 5", "generation_1")]), generation2=dict(mediumLevels=[lv(M6, "Medium 6", "generation_2")])),
    seasonLevels=dict(season2=[lv(S1, "F-4", "season_2", "Author")]), eventLevels=[])).encode() + b"\0more junk}")
got, answers = [], []
class Fake(BaseHTTPRequestHandler):
    def log_message(s, *a): pass
    def do_POST(s):
        raw = s.rfile.read(int(s.headers["Content-Length"])); kind = s.headers["Content-Type"]; film = None
        if kind.startswith("multipart/"):
            m = email.message_from_bytes(b"Content-Type: " + kind.encode() + b"\r\n\r\n" + raw); p = {x.get_param("name", header="content-disposition"): x for x in m.get_payload()}; raw = p["payload_json"].get_payload(decode=True); film = (p["files[0]"].get_filename(), p["files[0]"].get_payload(decode=True))
        b = json.loads(raw); b["film"] = film; code, out = answers.pop(0) if answers else (200, {})
        if code == 200: got.append((s.path.split("?")[0].rsplit("/", 1)[1], b["content"], b))
        o = json.dumps(out).encode(); s.send_response(code); s.send_header("Content-Length", str(len(o))); s.end_headers(); s.wfile.write(o)
srv = ThreadingHTTPServer(("127.0.0.1", 0), Fake); threading.Thread(target=srv.serve_forever, daemon=True).start(); P = srv.server_port
(T / "hooks.json").write_text(json.dumps({k: f"http://127.0.0.1:{P}/api/webhooks/1/{k}" for k in ("official", "other")}))
os.environ.update(CBF_DATA=str(D), CBF_GAME=str(G)); sys.path.insert(0, str(ROOT / "server")); import cbf_server as s
c = s.setup_db(); W = types.SimpleNamespace(tell=lambda i: s.Worker.tell(None, c, i), best=lambda r: s.Worker.keep_best(None, c, r)); (D / "runs").mkdir(); n = [0]
def player(name, banned=0): return c.execute("insert into players(name,token_hash,info,banned,created) values(?,?,'{}',?,0)", (name, name + str(time.time()), banned)).lastrowid
def run(p, level, ms, status="accepted", h="none", name=""):
    n[0] += 1; i = f"r{n[0]}"; c.execute("insert or ignore into levels(level,version,hash,first_seen) values(?,1,?,?)", (level, h, time.time()))
    c.execute("insert into runs(id,player,level,version,claimed,time,status,level_hash,events_hash,created,level_name) values(?,?,?,1,?,?,?,?,'',?,?)", (i, p, level, ms, ms, status, h, time.time(), name))
    W.best(c.execute("select * from runs where id=?", (i,)).fetchone()); W.tell(i)
env = dict(os.environ, CBF_DISCORD=str(T / "hooks.json"), CBF_DISCORD_STATE=str(T / "last"), CBF_DISCORD_TEST="1", PYTHONDONTWRITEBYTECODE="1")
def start(): return subprocess.Popen([sys.executable, "-u", str(ROOT / "server/cbf_discord.py"), "serve"], env=env, stdout=open(T / "log", "ab"), stderr=subprocess.STDOUT)
def wait(k, t=12):
    e = time.time() + t
    while len(got) < k and time.time() < e: time.sleep(.05)
    time.sleep(.5)
fails = 0
def check(what, ok, info=""): global fails; fails += not ok; print("ok  " if ok else "FAIL", what, info)
a, b, x = player("Runner One"), player("Runner Two"), player("cheater", 1)
def texts():
    run(a, M6, 6795); proc = start(); time.sleep(1.5); check("runs from before the first start are not posted", not got, got)
    run(a, M6, 6778); wait(1); check("world record", got[-1][:2] == ("official", "**Runner One** beat the world record on **G2 Medium 6** with **6.778**!!! (WR -0.017)"), got[-1][:2])
    run(b, M6, 6778); wait(2); check("same time, later", got[-1][:2] == ("official", "**Runner Two** took position **2** on **G2 Medium 6** with **6.778** (WR +0.000)"), got[-1][:2])
    run(b, E5, 9000); wait(3); check("first time on a level", got[-1][:2] == ("official", "**Runner Two** set the first time on **G1 Easy 5** with **9.000**"), got[-1][:2])
    run(a, S1, 5994); wait(4); check("season level goes to the other channel", got[-1][:2] == ("other", "**Runner One** set the first time on **F\\-4 by Author** with **5.994**"), got[-1][:2])
    run(a, "44444444-bbbb", 8000, h="ff", name="My level"); run(b, "44444444-bbbb", 8084, h="ff", name="My level"); wait(6); check("community level with its name", got[-1][:2] == ("other", "**Runner Two** took position **2** on **My level** with **8.084** (WR +0.084)"), got[-1][:2])
    run(a, "55555555-bbbb", 8000, h="ff"); wait(7); check("community level without a name", "**community level 55555555**" in got[-1][1], got[-1][1])
    k = len(got); run(x, M6, 1000); run(a, M6, 9999, "rejected"); run(a, M6, 7000); time.sleep(3); check("banned, refused and slower runs are not posted", len(got) == k, got[k:])
    for q in range(12): run(player(f"p{q}"), M6, 6900 + q)
    wait(k + 8); time.sleep(2); check("only the top 10", len(got) == k + 8 and "position **10**" in got[-1][1], (len(got) - k, got[-1][1]))
    evil = player("@everyone **x** https://a.b discord.gg/y"[:60]); run(evil, E5, 8000); wait(k + 9); t = got[-1][1]; check("nasty name", "@everyone" not in t and "https://" not in t and "discord.gg" not in t and "\\*\\*x" in t and got[-1][2]["allowed_mentions"] == {"parse": []}, ascii(t))
    k = len(got); answers[:] = [(429, {"retry_after": 1}), (500, {})]; run(player("patient"), E5, 7999); wait(k + 1, 25); check("posted once after a rate limit and an error", len(got) == k + 1 and "patient" in got[-1][1], got[k:][0][1] if got[k:] else "")
    answers[:] = [(404, {"message": "Unknown Webhook"})]; run(player("lost"), E5, 7998); time.sleep(3); run(player("next"), E5, 7997); wait(k + 2); check("a message Discord refuses does not stop the next one", "next" in got[-1][1], got[-1][1])
    proc.terminate(); proc.wait(); k = len(got); run(player("offline"), E5, 7996); c.execute("update news set created=created-100000 where player='offline'"); run(player("back"), E5, 7995); proc = start(); wait(k + 1); time.sleep(1)
    check("after a restart: nothing twice, nothing older than a day", len(got) == k + 1 and "back" in got[-1][1], [g[1] for g in got[k:]])
    proc.terminate(); proc.wait()
def videos():
    # ---- first places with a video: this test plays the part of cbf_video.py
    V = D / "videos"; V.mkdir(); env.update(CBF_VIDEOS=str(V), CBF_VIDEO_WAIT="9"); MP4 = b"\0\0\0\x18ftypmp42" + bytes(range(256)) * 4000 + b"\r\n--exocbf\r\n"; import base64, gzip
    def film(who, level, ms, **k): (D / "runs" / f"r{n[0] + 1}.replay.gz").write_bytes(gzip.compress(b"NYA~" + who.encode())); run(player(who), level, ms, **k); return c.execute("select max(id) from news").fetchone()[0]
    proc = start(); time.sleep(1.5); k = len(got); i = film("star", E5, 7000); j = json.loads((V / f"{i}.json").read_text()); check("the server leaves a job with the replay", gzip.decompress(base64.b64decode(j["replay"])) == b"NYA~star" and j["level"] == E5 and j["time"] == 7000 and not j["file"], list(j))
    run(player("second"), E5, 7100); wait(k + 1); check("other messages do not wait for the video", len(got) == k + 1 and "second" in got[-1][1], [g[1] for g in got[k:]])
    time.sleep(2.5); check("the first place waits", len(got) == k + 1); (V / f"{i}.mp4").write_bytes(MP4); wait(k + 2); time.sleep(.5)
    check("message and video together, the same bytes", len(got) == k + 2 and "star" in got[-1][1] and got[-1][2]["film"] == ("G1-Easy-5-7-000.mp4", MP4), got[-1][1]); check("the video is deleted at once", not (V / f"{i}.mp4").exists(), os.listdir(V))
    i = film("nofilm", E5, 6999); (V / f"{i}.no").touch(); wait(k + 3); check("no video possible: posted without", "nofilm" in got[-1][1] and not got[-1][2]["film"] and not (V / f"{i}.no").exists())
    t0 = time.time(); i = film("slow", E5, 6998); wait(k + 4, 20); check("video takes too long: posted without", "slow" in got[-1][1] and not got[-1][2]["film"] and 8 < time.time() - t0 < 14, f"{time.time() - t0:.0f} s")
    answers[:] = [(413, {"message": "Request entity too large"})]; i = film("big", E5, 6997); (V / f"{i}.mp4").write_bytes(MP4); wait(k + 5); time.sleep(.5); check("Discord refuses the video: posted without, and deleted", "big" in got[-1][1] and not got[-1][2]["film"] and not (V / f"{i}.mp4").exists())
    answers[:] = [(500, {})]; i = film("again", E5, 6996); (V / f"{i}.mp4").write_bytes(MP4); wait(k + 6, 20); check("Discord has a problem: tried again, with the video", len(got) == k + 6 and "again" in got[-1][1] and got[-1][2]["film"])
    i = film("restart", E5, 6995); time.sleep(2.5); proc.terminate(); proc.wait(); (V / f"{i}.mp4").write_bytes(MP4); proc = start(); wait(k + 7); time.sleep(1); check("a restart while it waits: posted once", len(got) == k + 7 and "restart" in got[-1][1] and got[-1][2]["film"])
    i = film("../../../x y", "66666666-bbbb", 5000, h="ff", name="A/../<b> level"); check("the level file is missing: no job, the run still counts", not (V / f"{i}.json").exists()); (V / f"{i}.mp4").write_bytes(MP4); wait(k + 8); check("harmless file name", got[-1][2]["film"] and got[-1][2]["film"][0] == "A-b-level-5-000.mp4", got[-1][2]["film"] and got[-1][2]["film"][0])
    return proc
if "videos" not in sys.argv: texts()
proc = videos() if "texts" not in sys.argv else start(); proc.terminate(); proc.wait(); log = (T / "log").read_text(); check("the webhook address is not in the log", "webhooks" not in log); print("all good" if not fails else "FAILED:", fails, "failures"); sys.exit(bool(fails))
