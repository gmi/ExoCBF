#!/usr/bin/env python3
"""Keeps the times that the playerscore needs up to date: the record and place 150 of every official level on the normal leaderboard, from https://exostats.nl

Started once a day by a timer. It reads the front page, which has all records, and the 15 level pages it has not read for the longest time, slowly. So every level is
read about once a week, with 16 requests a day. If the site can not be reached or looks different, the old times stay.

  cbf_marks.py FILE [PAGES]      FILE: the copy to keep up to date. cbf_server.py reads it (CBF_MARKS)
"""
import gzip, json, os, re, sys, time, urllib.request
from pathlib import Path
SITE, PAUSE = os.environ.get("CBF_MARKS_SITE", "https://exostats.nl"), float(os.environ.get("CBF_MARKS_PAUSE", "5"))
WR = re.compile(r"/level/([0-9a-f-]{36})/v(\d+)'>[^<]*</a> WR (\d{1,4}\.\d{3}) ")
def place(page, n):
    m = re.search(rf"<a id={n} data-runid=[^>]*>[^<]*</a>\s*(?:<span[^>]*>[^<]*</span>)?\s*(\d{{1,4}}\.\d{{3}})s", page); return ms(m[1]) if m else None
def ms(t): return round(float(t) * 1000)
def get(path):
    with urllib.request.urlopen(urllib.request.Request(SITE + path, headers={"User-Agent": "playerscore-client/1", "Accept-Encoding": "gzip"}), timeout=60) as r:
        b = r.read(8 << 20); return (gzip.decompress(b) if r.headers.get("Content-Encoding") == "gzip" else b).decode("utf-8", "replace")
def main(file, pages=15):
    f = Path(file); new = json.loads(Path(__file__).with_name("marks.json").read_text())["levels"]
    try: old = json.loads(f.read_text())["levels"]
    except (OSError, ValueError, KeyError): old = {}
    L = {k: old[k] if old.get(k, {}).get("version") == x["version"] else x for k, x in new.items()}      # the list that came with the server says which levels there are
    found = {(l, int(v)): ms(t) for l, v, t in WR.findall(get("/"))}; n = 0
    for k, x in L.items():
        w = found.get((k, x["version"]))
        if w and w != x["wr"]: print(f"{x['name']} (generation {x['gen']}): record {x['wr']} -> {w}"); x["wr"] = w; x["t150"] = max(x["t150"], w)
    for k in sorted(L, key=lambda k: L[k].get("read", 0))[:int(pages)]:
        time.sleep(PAUSE); x = L[k]
        try: p = get(f"/level/{k}/v{x['version']}")
        except OSError as e: print("stopped:", repr(e)[:200]); break      # the site is busy or asks to wait: tomorrow
        x["read"] = int(time.time()); w, t = place(p, 1), place(p, 150)
        if not w or not t or not 0 < w <= t: print(f"{k}: no place 150 on the page"); continue
        if (w, t) != (x["wr"], x["t150"]): print(f"{x['name']} (generation {x['gen']}): {x['wr']}, {x['t150']} -> {w}, {t}")
        x.update(wr=w, t150=t); n += 1
    t = f.with_suffix(".new"); t.write_text(json.dumps({"levels": L})); t.replace(f); print(f"{len(found)} records and {n} level pages read"); return 0 if found else 1
if __name__ == "__main__": sys.exit(main(*sys.argv[1:3]) if len(sys.argv) > 1 else __doc__)
