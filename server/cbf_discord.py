#!/usr/bin/env python3
"""ExoCBF Discord tracker: posts runs that reached the top 10 of a level.

The server writes a note for every such run (table "news"). This service reads the notes and posts them, official levels (generation 1 to 3) to one webhook and
everything else to another. It can only read the server's data. Only the Python standard library is used.

  cbf_discord.py serve                    run the tracker
  cbf_discord.py setup                    give both webhooks the tracker's name and picture
  cbf_discord.py show                     print the messages for the newest runs, without posting

The file with the webhooks (CBF_DISCORD) looks like this:  {"official": "https://discord.com/api/webhooks/...", "other": "https://discord.com/api/webhooks/..."}
"""
import base64, http.client, json, os, re, sqlite3, sys, time
from pathlib import Path
from urllib.parse import urlparse

DATA, GAME = Path(os.environ.get("CBF_DATA", "/var/lib/exo-cbf")), Path(os.environ.get("CBF_GAME", "/opt/exo-cbf/game"))
HOOKS = Path(os.environ.get("CBF_DISCORD", "/etc/exo-cbf/discord.json")); STATE = Path(os.environ.get("CBF_DISCORD_STATE", "/var/lib/exo-cbf-discord/last"))
NAME, PICTURE = "ExoCBF Runs", Path(__file__).with_name("discord.png"); MAX_AGE = 86400

def level_names(game=GAME):
    """id -> (is it official, name), from the level list inside the game."""
    b = (game / "Exoracer_Data/resources.assets").read_bytes(); i = b.find(b'"tutorialLevels"'); i = b.rfind(b"{", 0, i) if i >= 0 else -1
    if i < 0: raise RuntimeError("no level list in the game's files")
    j = json.JSONDecoder().raw_decode(b[i:i + (4 << 20)].decode("utf-8", "replace"))[0]; out = {}
    def add(x, official, name): out[x["id"]] = (official, name)
    for g, kinds in j["officialLevels"].items():
        for l in kinds.values():
            for x in l: add(x, True, "G" + re.search(r"\d+", x["group"])[0] + " " + x["name"])
    for x in j["tutorialLevels"] + j["eventLevels"]: out.setdefault(x["id"], (False, x["name"]))
    for l in j["seasonLevels"].values():
        for x in l: out.setdefault(x["id"], (False, x["name"] + (" by " + x["authorDisplayName"] if x.get("authorDisplayName") else "")))
    return out

def safe(t):
    """Player and level names are typed by strangers: no formatting, no links, no mentions."""
    t = re.sub(r"([\\`*_~|>#\[\]()\-])", r"\\\1", t); return re.sub(r"(?<=[\w/:])([.:@])(?=[\w/])", "\\1\u200b", t).replace("@", "@\u200b")
def sec(ms): return f"{ms / 1000:.3f}"
def message(n, names):
    official, level = names.get(n["level"], (False, n["level_name"] or "community level " + n["level"][:8])); who, level, t = f"**{safe(n['player'])}**", f"**{safe(level)}**", f"**{sec(n['time'])}**"
    if n["rank"] == 1 and n["best"] is None: text = f"{who} set the first time on {level} with {t}"
    elif n["rank"] == 1: text = f"{who} beat the world record on {level} with {t}!!! (WR -{sec(n['best'] - n['time'])})"
    else: text = f"{who} took position **{n['rank']}** on {level} with {t} (WR +{sec(n['time'] - n['best'])})"
    return official, text

class Gone(Exception): pass
def call(method, url, data):
    """Returns the seconds to wait before the next message. OSError: try again later. Gone: this webhook does not accept the message."""
    u = urlparse(url); c = (http.client.HTTPSConnection if u.scheme == "https" else http.client.HTTPConnection)(u.hostname, u.port, timeout=15)
    try:
        c.request(method, u.path + ("?wait=true" if method == "POST" else ""), json.dumps(data).encode(), {"Content-Type": "application/json", "User-Agent": "DiscordBot (ExoCBF, 1)"}); r = c.getresponse(); b = r.read()
    except http.client.HTTPException as e: raise OSError(repr(e))
    finally: c.close()
    if r.status == 429:
        try: w = float(json.loads(b).get("retry_after", 5))
        except (ValueError, AttributeError): w = 5
        time.sleep(min(max(w, 1), 600)); raise OSError("Discord asked to wait")
    if r.status >= 500: raise OSError(f"Discord answers {r.status}")
    if r.status >= 400: raise Gone(f"Discord answers {r.status}: {b[:200].decode('utf-8', 'replace')}")
    return 1.0 if r.getheader("X-RateLimit-Remaining") == "0" else 0.3

def hooks():
    h = json.loads(HOOKS.read_text())
    for k in ("official", "other"):
        u = urlparse(h[k])
        if not (u.scheme == "https" and u.hostname in ("discord.com", "discordapp.com") and u.path.startswith("/api/webhooks/")) and not (os.environ.get("CBF_DISCORD_TEST") and u.hostname == "127.0.0.1"): raise SystemExit(f"{HOOKS}: {k} is not a Discord webhook")
    return h
def news(after):
    c = sqlite3.connect(f"file:{DATA}/cbf.sqlite?mode=ro", uri=True, timeout=10); c.row_factory = sqlite3.Row
    try: return c.execute("select * from news where id>? order by id limit 20", (after,)).fetchall()
    finally: c.close()
def newest():
    c = sqlite3.connect(f"file:{DATA}/cbf.sqlite?mode=ro", uri=True, timeout=10)
    try: return c.execute("select coalesce(max(id),0) from news").fetchone()[0]
    finally: c.close()

def serve():
    h, names = hooks(), level_names(); wait = 0
    def save(i): n = STATE.with_suffix(".new"); n.write_text(str(i)); n.replace(STATE)
    while True:
        try: last = int(STATE.read_text()) if STATE.exists() else None; last = newest() if last is None else last; save(last); break      # the first start posts nothing old
        except sqlite3.Error as e: print("waiting for the server's data:", e, flush=True); time.sleep(10)
    print(f"tracker ready, {sum(o for o, _ in names.values())} official levels, {len(names)} known", flush=True)
    while True:
        try:
            for n in news(last):
                if time.time() - n["created"] < MAX_AGE:
                    official, text = message(n, names); pause = 0.3
                    try: pause = call("POST", h["official" if official else "other"], dict(content=text, username=NAME, allowed_mentions=dict(parse=[]), flags=4)); print("posted:", text, flush=True)      # 4: no link previews
                    except Gone as e: print("not posted:", text, "|", e, flush=True)
                    time.sleep(pause)
                last = n["id"]; save(last)
            wait = 0
        except (OSError, sqlite3.Error) as e: wait = min(max(wait * 2, 5), 300); print(f"trying again in {wait} s:", e, flush=True)
        time.sleep(wait or 2)

def setup():
    for k, u in hooks().items(): call("PATCH", u, dict(name=NAME, avatar="data:image/png;base64," + base64.b64encode(PICTURE.read_bytes()).decode())); print(k, "done")
if __name__ == "__main__":
    a = sys.argv[1:] or [""]
    if a[0] == "serve": serve()
    elif a[0] == "setup": setup()
    elif a[0] == "show":
        m = level_names()
        for n in news(newest() - 20): o, t = message(n, m); print("official" if o else "other   ", t)
    else: sys.exit(__doc__)
