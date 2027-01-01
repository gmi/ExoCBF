#!/usr/bin/env python3
"""The video maker with stand-ins for the two programs that make the picture: which one is asked, and what happens when one fails. Needs no game.   usage: test_video.py"""
import base64, gzip, json, os, subprocess, sys, tempfile, time
from pathlib import Path
T = Path(tempfile.mkdtemp()); R = Path(__file__).resolve().parent.parent; D, G, V, J = T / "data", T / "game", T / "video", T / "jobs"; [x.mkdir() for x in (D, G, V, J)]; (G / "GameAssembly.dll").write_bytes(b"x"); sys.dont_write_bytecode = True
os.environ.update(CBF_DATA=str(D), CBF_GAME=str(G), CBF_VIDEOS=str(J), CBF_DRAW=str(V)); sys.path.insert(0, str(R / "server")); import cbf_video as v, hashlib
bad = 0
def ok(name, c, info=""): global bad; bad += not c; print("ok  " if c else "FAIL", name, info)
class Game(v.Film):                                       # the real game, as far as this test needs it
    asked = []; answer = None
    def film(self, job, out, plain=False): Game.asked.append(plain); w = Game.answer(plain) if callable(Game.answer) else Game.answer; w or out.write_bytes(b"G" * 20000); return w
g = Game(); job = dict(run="r1", level="11111111-aaaa", version=2, time=6000, looks=dict(skin="siren", trail="../x y;rm"), file=base64.b64encode(b"LEVEL").decode(), replay=base64.b64encode(gzip.compress(b"REPLAY")).decode()); n = [0]
def prog(script): (V / "exovid").write_text("#!/bin/bash\n" + script); (V / "exovid").chmod(0o755)
GOOD = 'for a; do [ "$p" = --out ] && o=$a; p=$a; done; head -c 30000 /dev/zero > $o; echo "$*" > %s/args; cat %s > /dev/null' % (T, "/dev/null")
def make(j=job, raw=None):
    n[0] += 1; Game.asked = []; f = J / f"{n[0]}.json"; f.write_text(raw if raw is not None else json.dumps(j)); t = time.time(); v.make(g, f); m = J / f"{n[0]}.mp4"; assert not f.exists(); return ("drawn" if m.read_bytes()[:1] == b"\0" else "game") if m.exists() else "none" if (J / f"{n[0]}.no").exists() else "?", time.time() - t
h = hashlib.sha256(b"x").hexdigest(); (V / "exo.pack").write_bytes(b"p"); (V / "GAME").write_text(h); prog(GOOD)
r, _ = make(); a = (T / "args").read_text(); ok("the simulator draws it, the game is not asked", r == "drawn" and not Game.asked); ok("level, run time and skin are passed on", "--id 11111111-aaaa-2" in a and "--time 6000" in a and "skin=siren" in a); ok("strange names of skins are left out", "rm" not in a and "trail=" not in a, a.split("--looks ")[1][:60])
prog('echo "UNSUPPORTED snow"; exit 3'); ok("it can not draw this run: the game does it", make()[0] == "game" and Game.asked == [False])
for name, s in dict(crash="kill -SEGV $$", nothing="exit 0", tiny='for a; do [ "$p" = --out ] && o=$a; p=$a; done; echo x > $o', big='for a; do [ "$p" = --out ] && o=$a; p=$a; done; head -c 11000000 /dev/zero > $o').items(): prog(s); ok(f"it fails ({name}): the game does it", make()[0] == "game")
(V / "GAME").write_text("another"); prog(GOOD); ok("another version of the game: the game does it", make()[0] == "game"); (V / "GAME").write_text(h)
(V / "exo.pack").unlink(); ok("not installed: as before", make()[0] == "game"); (V / "exo.pack").write_bytes(b"p")
prog("exit 3"); Game.answer = lambda plain: None if plain else "unknown skin"; ok("the game fails with the skin: once more with the default one", make()[0] == "game" and Game.asked == [False, True])
Game.answer = "broken"; ok("both fail: a note for the tracker instead of a video", make()[0] == "none"); ok("a job that makes no sense", make(raw="{no")[0] == "none" and make(raw="[]")[0] == "none" and make(raw="{}")[0] == "none")
Game.answer = None; prog("sleep 100 & sleep 100"); real = subprocess.Popen.communicate; subprocess.Popen.communicate = lambda s, *a, timeout=None, **k: real(s, *a, timeout=3, **k); r, t = make(); subprocess.Popen.communicate = real; ok("it hangs: stopped, and the game does it", r == "game" and t < 15, f"{t:.0f} s"); time.sleep(.3); ok("nothing keeps running", subprocess.run(["pgrep", "-f", str(V)], capture_output=True).returncode == 1)
ok("no files are left behind", sorted(x.name for x in D.iterdir()) == [] and not list(J.glob("*.part")), os.listdir(D)); print("all good" if not bad else f"{bad} failures"); sys.exit(bool(bad))
