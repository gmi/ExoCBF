#!/usr/bin/env python3
"""The simulator in front of the real game: which one is asked, in what order, and that it can never say yes by mistake. Uses small stand-ins for the simulator and the game, so nothing else is needed."""
import gzip, importlib.util, json, os, pathlib, sys, tempfile, time
T = pathlib.Path(tempfile.mkdtemp()); S = T / "sim"; S.mkdir(); G = T / "game"; G.mkdir(); (G / "GameAssembly.dll").write_bytes(b"x")
os.environ.update(CBF_DATA=str(T / "data"), CBF_GAME=str(G), CBF_SIM=str(S))
spec = importlib.util.spec_from_file_location("srv", pathlib.Path(__file__).resolve().parent.parent / "server/cbf_server.py"); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
m.DATA = T / "data"; m.GAME = G; m.CFG["sim"] = str(S); [(m.DATA / d).mkdir(parents=True, exist_ok=True) for d in ("runs", "levels", "jobs")]
bad = 0
def ok(name, c):
    global bad; bad += not c; print("ok  " if c else "FAIL", name)
class Game:
    game_hash = "abc"; asked = 0; answer = (dict(time=5000), dict(loaded=True))
    def replay(self, *a): Game.asked += 1; return Game.answer[0], dict(Game.answer[1])
    def stop(self): pass
m.VALIDATOR = Game(); GOOD = dict(loaded=True, ticks=300, claimedTicks=300, unusedInputs=0, differences=0, firstDifference=-1, badRevives=0, replayEndedBeforeFinish=False, time=5000)
def sim(system, script): p = S / f"sim-{system}"; p.write_text("#!/bin/bash\n" + script); p.chmod(0o755)
def says(system, d, code=0, when=""): sim(system, (f'[[ "$*" == *"{when}"* ]] || {{ echo \'{json.dumps(dict(GOOD, time=1))}\'; exit 0; }}\n' if when else "") + f"echo '{json.dumps(d)}'; exit {code}")
def gone(*s): [(S / f"sim-{x}").unlink(missing_ok=True) for x in s]
run = dict(id="r1", level="l", version=1, level_hash="none", claimed=5000, ticks=300, client="android 1.5.4"); m.run_file("r1", ".events").write_bytes(b"E"); m.run_file("r1", ".replay.gz").write_bytes(gzip.compress(b"R"))
w = m.Worker(m.VALIDATOR)
def check(**k): Game.asked = 0; w.sim = m.Simulator(); s, e, t, d = w.check(dict(run, **k)); return s, Game.asked, d
(S / "GAME").write_text("abc\n"); YES = dict(loaded=True, time=5000)
says("android", GOOD); says("windows", dict(unsupported="no"), 3)
s, a, d = check(); ok("valid for the player's system: the game is not asked", s == "accepted" and a == 0 and d["by"] == "simulator" and d["system"] == "android")
says("android", dict(unsupported="a script"), 3); says("windows", GOOD); s, a, d = check(); ok("the player's system can not say: the Windows version decides", a == 0 and d["system"] == "windows")
says("windows", dict(unsupported="a script"), 3); s, a, d = check(); ok("nobody can say: the game decides, accepted", s == "accepted" and a == 1 and d["by"] == "game" and "a script" in d["simulator"])
says("android", GOOD, 0, "--order 2"); s, a, d = check(); ok("valid with another order", a == 0 and d["order"] == 2)
sim("android", "o=${@: -1}; if [ $o = 9 ]; then echo '%s'; else echo '%s'; fi" % (json.dumps(GOOD), json.dumps(dict(GOOD, time=77777)).replace("77777", "1'$o'")))
s, a, d = check(); ok("every order gives something else: it goes on", a == 0 and d["order"] == 9)
says("android", GOOD, 0, "--order 9"); s, a, d = check(); ok("the order makes no difference: it stops early", a == 1)
gone("windows")
for name, x in dict(slower=dict(time=5002), early=dict(replayEndedBeforeFinish=True), notime=dict(time=0), unused=dict(unusedInputs=1), revive=dict(badRevives=1), difference=dict(differences=1), shorter=dict(ticks=299), other_length=dict(claimedTicks=299, ticks=299), not_loaded=dict(loaded=False)).items():
    says("android", dict(GOOD, **x)); s, a, d = check(); ok(f"not good enough ({name}): the game is asked", a == 1 and d["by"] == "game")
for name, x in dict(crash="kill -SEGV $$", silent="exit 0", nonsense="echo '{'; exit 0", list="echo '[]'; exit 0", empty="echo '{}'; exit 0", error=f"echo '{json.dumps(GOOD)}'; exit 1", unsure=f"echo '{json.dumps(GOOD)}'; exit 3", text="echo '\"yes\"'", words=f"echo '{json.dumps(dict(GOOD, time='5000'))}'", half=f"echo '{json.dumps({k: v for k, v in GOOD.items() if k != 'differences'})}'").items():
    sim("android", x); s, a, d = check(); ok(f"broken answer ({name}): the game is asked", a == 1)
sim("android", "while :; do :; done"); t = time.time(); s, a, d = check(); ok(f"endless loop is stopped ({time.time() - t:.0f} s)", a == 1 and time.time() - t < 20)
says("android", GOOD); (S / "GAME").write_text("another version\n"); s, a, d = check(); ok("another game version: the game is asked", a == 1)
(S / "GAME").unlink(); s, a, d = check(); ok("no version file: the game is asked", a == 1); (S / "GAME").write_text("abc")
ok("unknown system: no file outside the folder is started", check(client="../../bin/x 1")[1] == 1)
gone("android"); s, a, d = check(); ok("no simulator at all: everything as before", s == "accepted" and a == 1)
says("android", dict(GOOD, time=1)); Game.answer = (dict(time=1), dict(loaded=True)); s, a, d = check(); ok("refused by both: rejected, after three tries in the game", s == "rejected" and a == 3)
ok("no files are left", not list((m.DATA / "jobs").iterdir())); print("all good" if not bad else f"{bad} failures"); sys.exit(bool(bad))
