#!/usr/bin/env python3
"""ExoCBF video maker: films runs that took first place, for the Discord tracker.

The server leaves a job (videos/NUMBER.json) for every such run. This service leaves videos/NUMBER.mp4, or NUMBER.no if that did not work. If there is a folder "video" next to
this file, with a program that draws runs by itself, that is tried first. Otherwise, and for runs it can not draw, the game's own replay viewer is filmed, under Wine and without a graphics card. The tracker posts the video and deletes it. It has no network.

  cbf_video.py serve                  wait for jobs
  cbf_video.py film JOB.json OUT.mp4  film one job (--draw: only with the video simulator)
Settings: CBF_VIDEOS (the folder with the jobs), CBF_DATA (this service's own folder, not the server's), CBF_GAME, CBF_VIDEO_PORT.  Needs wine, xvfb, ffmpeg and Mesa.
"""
import base64, json, os, re, resource, signal, struct, subprocess, sys, tempfile, time
from pathlib import Path
import cbf_server as s

VIDEOS = Path(os.environ.get("CBF_VIDEOS", "/var/lib/exo-cbf/videos")); W, H, SECONDS, MAX_BYTES = 1280, 720, 15, 9_900_000      # Discord takes 10 MB
KEEP, TOO_OLD = 3600, 500; LOOKS = ("skin", "gliderSkin", "hookSkin", "trail", "secondaryTrail")

class Draw:
    """The video simulator: a C++ program that draws a run like the game does, in a few seconds. It is not part of this repository. It refuses what it can not draw exactly."""
    dir = Path(os.environ.get("CBF_DRAW", str(Path(__file__).resolve().parent / "video")))
    def film(self, job, out, game_hash):
        """Returns None, or why it did not work."""
        exe, pack = self.dir / "exovid", self.dir / "exo.pack"
        if not exe.is_file() or not pack.is_file(): return "not installed"
        try: known = (self.dir / "GAME").read_text().split()
        except OSError: known = []
        if game_hash not in known: return "made for another version of the game"
        with tempfile.TemporaryDirectory(dir=s.DATA) as t:
            t = Path(t); (t / "replay").write_bytes(base64.b64decode(job["replay"])); (t / "events").write_bytes(b"CBFE" + struct.pack("<III", 1, 0, 0)); level = "-"      # the picture follows the replay, the key times are not needed
            if job["file"]: level = str(t / "level"); Path(level).write_bytes(base64.b64decode(job["file"]))
            looks = ",".join(f"{k}={v}" for k in LOOKS if (v := str(job["looks"].get(k) or "default")) and re.fullmatch(r"[A-Za-z0-9_.-]{1,60}", v))
            def limits(): resource.setrlimit(resource.RLIMIT_AS, (3 << 30, 3 << 30)); resource.setrlimit(resource.RLIMIT_CORE, (0, 0)); resource.setrlimit(resource.RLIMIT_FSIZE, (MAX_BYTES * 2, MAX_BYTES * 2))
            p = subprocess.Popen([str(exe), "--level", level, "--id", f"{job['level']}-{job['version']}", "--game", str(s.GAME), "--pack", str(pack), "--events", str(t / "events"), "--replay", str(t / "replay"), "--time", str(job["time"]), "--looks", looks,
                                  "--size", f"{W}x{H}", "--out", str(t / "o.mp4")], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env={"PATH": os.environ.get("PATH", "/usr/bin"), "LANG": "C"}, cwd=t, preexec_fn=limits, start_new_session=True)
            try: text = p.communicate(timeout=90)[0].decode("utf-8", "replace").strip()
            except subprocess.TimeoutExpired: return "took too long"
            finally:
                try: os.killpg(p.pid, signal.SIGKILL)                     # ffmpeg belongs to it
                except ProcessLookupError: pass
                p.wait()
            if p.returncode: return (text.splitlines() or [""])[-1][:160] or f"stopped with {p.returncode}"
            f = t / "o.mp4"
            if not f.is_file() or not 10_000 < f.stat().st_size < MAX_BYTES: return "the video has a wrong size"
            out.write_bytes(f.read_bytes()); return None

class Film(s.Validator):
    """A second game next to the server's, with a picture (see "video mode" in mod/src/main.cpp)."""
    screen = ["xvfb-run", "-a", "-s", f"-screen 0 {W}x{H}x24 -nolisten tcp +extension GLX"]; args = ["-screen-width", str(W), "-screen-height", str(H), "-screen-fullscreen", "0"]
    def __init__(self): super().__init__(); self.port = int(os.environ.get("CBF_VIDEO_PORT", "18797")); self.pipe = s.DATA / "pipe"
    def env(self): return dict(super().env(), EXO_CBF_VIDEO="Z:" + str(self.pipe).replace("/", "\\"), LIBGL_ALWAYS_SOFTWARE="1", GALLIUM_DRIVER="llvmpipe", __GLX_VENDOR_LIBRARY_NAME="mesa", LP_NUM_THREADS="3")
    def film(self, job, out, plain=False):
        """Returns None, or why it did not work. plain: with the default skin."""
        with self.lock:
            if self.runs >= 30: self.stop()
            self.pipe.unlink(missing_ok=True); os.mkfifo(self.pipe, 0o600); self.start(); self.runs += 1; lp = self.level_path(job["level"], job["version"]); ff = None; ok = False
            try:
                lp.parent.mkdir(parents=True, exist_ok=True); lp.unlink(missing_ok=True)
                if job["file"]: lp.write_bytes(base64.b64decode(job["file"]))
                ff = subprocess.Popen(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", f"{W}x{H}", "-r", "60", "-i", str(self.pipe), "-t", str(SECONDS), "-vf", "vflip,format=yuv420p",
                                       "-c:v", "libx264", "-preset", "veryfast", "-crf", "21", "-maxrate", "4500k", "-bufsize", "6000k", "-movflags", "+faststart", "-f", "mp4", str(out)], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, env=self.env())
                user = dict(id="cbf", displayName="cbf", **{k: "default" if plain else str(job["looks"].get(k) or "default") for k in LOOKS})
                body = json.dumps(dict(run=dict(id=job["run"], user=user, levelId=job["level"], levelVersion=job["version"], time=job["time"], lapTimes=[]), replayData=job["replay"]))
                try: code, answer = self.call("POST", "/validateReplay", body, 150)
                except OSError as e: return "the game did not answer: " + type(e).__name__
                if code != 200: return f"the game answered {code}"
                n = json.loads(answer).get("time", 0)
                if not n: return "the game could not film it, see cbf.log"
                if ff.wait(60): return "ffmpeg failed"
                if not 10_000 < out.stat().st_size < MAX_BYTES: return f"the video has {out.stat().st_size} bytes"
                ok = True; return None
            except (ValueError, OSError, subprocess.TimeoutExpired) as e: return repr(e)[:200]
            finally:
                if ff and ff.poll() is None: ff.kill(); ff.wait()
                lp.unlink(missing_ok=True); self.pipe.unlink(missing_ok=True); self.used = time.time()
                if not ok: self.stop(); out.unlink(missing_ok=True)

def make(film, f):
    out, part = f.with_suffix(".mp4"), f.with_suffix(".part"); t = time.time(); why = ""
    try:
        job = json.loads(f.read_text())
        if t - f.stat().st_mtime > TOO_OLD: why = "it waited too long"
        else:
            no = Draw().film(job, part, film.game_hash); how = "drawn"
            if no: why = film.film(job, part); how = f"filmed in the game ({no})"
            if why and time.time() - t < 200: print(f"{f.stem}: {why}, once more with the default skin", flush=True); why = film.film(job, part, plain=True)
    except (OSError, ValueError, KeyError, TypeError, RuntimeError, subprocess.SubprocessError) as e: why = repr(e)[:200]
    if why: part.unlink(missing_ok=True); f.with_suffix(".no").touch(); print(f"{f.stem}: no video, {why}", flush=True)
    else: size = part.stat().st_size; part.replace(out); print(f"{f.stem}: {job['level'][:8]} {job['time'] / 1000:.3f} s {how} in {time.time() - t:.1f} s, {size / 1e6:.1f} MB", flush=True)
    f.unlink(missing_ok=True)
def serve():
    for d in ("jobs", "run"): (s.DATA / d).mkdir(parents=True, exist_ok=True)
    film = Film(); signal.signal(signal.SIGTERM, lambda *_: sys.exit(0));       # so that the game is closed below
    try:
        if not (film.prefix / "system.reg").exists(): film.start(); film.stop()          # takes half a minute, so not with the first job
        print("video maker ready", flush=True)
        while True:
            for f in sorted(VIDEOS.glob("*.json"), key=lambda x: int(x.stem) if x.stem.isdigit() else 0): make(film, f)
            for f in VIDEOS.iterdir():                                  # left behind, for example because the tracker is switched off
                try:
                    if f.suffix != ".json" and time.time() - f.stat().st_mtime > KEEP: f.unlink()
                except FileNotFoundError: pass
            film.idle(); time.sleep(1)
    finally: film.stop()
if __name__ == "__main__":
    a = [x for x in sys.argv[1:] if x != "--draw"]
    if a == ["serve"]: serve()
    elif a[:1] == ["film"] and len(a) == 3:
        (s.DATA / "jobs").mkdir(parents=True, exist_ok=True); x = Film()
        try: j = json.loads(Path(a[1]).read_text()); print(Draw().film(j, Path(a[2]), x.game_hash) if "--draw" in sys.argv else x.film(j, Path(a[2])) or "done")
        finally: x.stop()
    else: sys.exit(__doc__)
