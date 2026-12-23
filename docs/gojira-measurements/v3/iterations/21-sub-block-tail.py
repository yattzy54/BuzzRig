#!/usr/bin/env python3
"""Tail of the SUB against the tail of the guitar after a gate closes, in the real processor (21-sub-block, S9 on DI).

python3 21-sub-block-tail.py RENDER WORKDIR DI.wav...            # numpy, scipy; no Amp, no Cab: the worst case
guitar = render at SUB 0 %; sub = render at SUB 100 % minus it; gain of the gate = guitar / the same render without a gate.
Closing: the gain falls below 0.5 after 50 ms above it. Tail of a signal: last sample above -50 dB of its peak in the 200 ms before
the closing, up to the next opening, at most 600 ms. Limits: Studio Gate 5 ms, regular GATE 15 ms (R27).
"""
import hashlib, pathlib, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from scipy.io import wavfile

render, work, dis = sys.argv[1], pathlib.Path(sys.argv[2]), sys.argv[3:]
work.mkdir(parents=True, exist_ok=True)
bare = [f"{s}=0" for s in ("preFxSecOn", "ampSecOn", "eqSecOn", "cabSecOn", "postFxSecOn", "doublerOn")]
gates = {"Studio Gate": (5.0, ["kgOn=1", "kgThresh=-30", "kgHold=12", "kgRelease=25"]), "GATE -58": (15.0, ["gateThresh=-58"]), "GATE -45": (15.0, ["gateThresh=-45"])}

def run(di, name, sets):
    out = work / f"{pathlib.Path(di).stem}-{name}.wav"
    subprocess.run([render, "--in", di, "--out", out, "--block", "512", "--quiet", *[a for s in bare + sets for a in ("--set", s)]], check=True, capture_output=True)
    fs, x = wavfile.read(out)
    out.unlink()
    x = x.reshape(len(x), -1)[:, 0]
    return fs, x.astype(float) / (1.0 if x.dtype.kind == "f" else float(np.iinfo(x.dtype).max))

def tails(di):
    rows = []
    fs, free = run(di, "free", ["gateThresh=-96"])
    for i, (gate, (limit, sets)) in enumerate(gates.items()):
        _, main = run(di, f"{i}m", sets)
        _, both = run(di, f"{i}s", sets + ["subLevel=100"])
        sub = both - main
        n = fs // 1000 * 2  # gain over 2 ms: the ratio of the peaks
        k = len(main) // n
        top = np.abs(free[:k * n]).reshape(k, n).max(1)
        gain = np.where(top > 1e-6, np.abs(main[:k * n]).reshape(k, n).max(1) / np.maximum(top, 1e-9), 0.0)
        is_open = gain >= 0.5
        diffs, open_ended = [], 0
        for b in range(25, k):
            if is_open[b] or not is_open[b - 25:b].all(): continue
            ahead = np.nonzero(is_open[b:])[0]
            c, end = b * n, min(len(main), b * n + int(0.6 * fs), (b + ahead[0]) * n if len(ahead) else len(main))
            last = []
            for v in (main, sub):
                lim = np.abs(v[c - fs // 5:c]).max() * 10 ** (-50 / 20)
                over = np.nonzero(np.abs(v[c:end]) > lim)[0]
                last.append(over[-1] + 1 if len(over) else 0)
            if last[0] >= end - c - 48:  # the guitar itself did not fall by 50 dB: says nothing
                open_ended += 1
                continue
            diffs.append(((last[1] - last[0]) * 1000 / fs, c / fs))
        rows.append((gate, limit, diffs, open_ended))
    return rows

print("render", hashlib.sha256(open(render, "rb").read()).hexdigest()[:8])
bad = 0
with ThreadPoolExecutor(3) as pool:
    for di, rows in zip(dis, pool.map(tails, dis)):
        for gate, limit, diffs, open_ended in rows:
            worst = max(diffs, default=(float("nan"), 0))
            fail = bool(diffs) and worst[0] > limit
            bad += fail
            verdict = "FAIL" if fail else "PASS" if diffs else "NOT TESTED"
            print(f"{verdict} {pathlib.Path(di).stem} {hashlib.sha256(open(di, 'rb').read()).hexdigest()[:8]} {gate}: worst {worst[0]:+.1f} ms at {worst[1]:.2f} s (limit {limit:.0f}), "
                  f"median {np.median([d for d, _ in diffs]) if diffs else float('nan'):+.1f}, closings {len(diffs)}, not decided {open_ended}")
sys.exit(bad != 0)
