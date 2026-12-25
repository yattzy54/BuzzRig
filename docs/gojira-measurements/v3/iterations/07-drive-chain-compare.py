#!/usr/bin/env python3
# DEPRECATED (24-legacy-remove, R96): historical script referencing removed driveLayout/driveSel parameters.
"""Old build (driveLayout) against the chain: pedals alone, the old LEGACY pairs, 18 programs, factory state.

python3 07-drive-chain-compare.py BASE CANDIDATE DI.wav WORKDIR
A shift is found per case (whole samples); sound is compared from 50 ms, the start fade of the old STUDIO is not.
Programs with an LFO, a moving tail or SUB run on the clock, not on the signal: they never repeat exactly when the note moves. For them the
old build is also compared with itself, the input 22 samples earlier: that is what the same change of time does without any other change.
"""
import hashlib, itertools, pathlib, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from scipy.io import wavfile

base, cand, di, tmp = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]), pathlib.Path(sys.argv[4])
P = {"GRIT": "grindOn", "OD": "odOn", "DIRT": "drtOn", "FUZZ": "fuzzOn", "SAW": "hm2On"}
SEL = {"GRIT": 2, "OD": 0, "DIRT": 1, "FUZZ": 3, "SAW": 0}
sr0, x = wavfile.read(di)
x = x[: 12 * sr0]
for r in (44100, 48000, 96000): wavfile.write(tmp / f"in{r}.wav", r, x)  # another rate only relabels the DI

def render(exe, key, args, rate=48000, block=512, early=0):
    out = tmp / (hashlib.md5(repr((exe, key, args, rate, block, early)).encode()).hexdigest() + ".wav")
    r = subprocess.run([exe, "--in", tmp / (f"early{early}.wav" if early else f"in{rate}.wav"), "--out", out, "--block", str(block), "--bpm", "120", "--quiet", "--print-latency", *args],
                       capture_output=True, text=True, check=True)
    y = wavfile.read(out)[1].astype(np.float64); out.unlink()
    return y, int(r.stdout.split()[1])

def sets(*s): return [a for k in s for a in ("--set", k)]
def alone(*names, extra=()): return sets("odOn=0", *[P[n] + "=1" for n in names], *extra)
modes = {"GRIT Pre-EQ": ("GRIT", "grindMode=0"), "GRIT": ("GRIT", "grindMode=1"), "GRIT clean": ("GRIT", "grindMode=2", "grindSat=0"), "OD": ("OD",), "DIRT": ("DIRT",),
         "FUZZ Vintage": ("FUZZ", "fuzzMode=0"), "FUZZ Modern": ("FUZZ", "fuzzMode=1", "fuzzAmount=80"), "SAW": ("SAW", "hm2Drive=80")}
cases = []
for (name, m), (r, b), whole in itertools.product(modes.items(), ((48000, 512), (48000, 64), (44100, 512), (96000, 512)), (False, True)):
    old = [] if m[0] in ("GRIT", "OD", "DIRT") else sets("driveLayout=1", f"driveSel={SEL[m[0]]}")
    new = alone(m[0], extra=m[1:])
    pre = [] if whole else ["--all-off", "--set", "preFxSecOn=1"]
    cases.append((f"{name}{', whole rig' if whole else ''}", pre + old + new, pre + new, r, b))
for pair in (("GRIT", "OD"), ("GRIT", "DIRT"), ("OD", "DIRT"), ("GRIT", "OD", "DIRT")):
    cases.append((" + ".join(pair), alone(*pair, extra=("grindMode=1",)), alone(*pair, extra=("grindMode=1",)), 48000, 512))
cases += [(f"program {n}", ["--program", str(n)], ["--program", str(n)], 48000, 512) for n in range(18)]
cases += [("factory state", [], [], r, b) for r, b in ((48000, 64), (48000, 512), (44100, 512), (96000, 512))]

def run(c):
    name, a, b, r, bl = c
    (u, lu), (v, lv) = render(base, name + "a", a, r, bl), render(cand, name + "b", b, r, bl)
    lo, best = r // 20, None
    for s in range(0, 27):
        d = np.abs(v[lo + s:] - u[lo: len(u) - s]).max()
        if best is None or d < best[0]: best = (d, s)
    return name, r, bl, best, lu, lv, np.abs(u).max()

worst = 0
with ThreadPoolExecutor(5) as pool:
    for name, r, b, (d, s), lu, lv, pk in pool.map(run, cases):
        worst = max(worst, d)
        print(f"{name:24} {r} / {b:3}  shift {s:2}  max diff {d:.1e} ({20*np.log10(d/pk+1e-15):6.1f} dB of peak)  latency {lu} -> {lv}")
print("worst", worst, "cases", len(cases))

def thirds(y):
    S, f = (np.abs(np.fft.rfft(y[:, 0])) ** 2), np.fft.rfftfreq(len(y), 1 / 48000)
    return np.array([10 * np.log10(S[(f >= c / 2 ** (1 / 6)) & (f < c * 2 ** (1 / 6))].sum() + 1e-9) for c in 1000 * 2.0 ** (np.arange(-13, 13) / 3)])

wavfile.write(tmp / "early22.wav", 48000, np.concatenate([x[22:], x[:22] * 0]))
def far(a, b, s):  # b is s samples later
    lo, n = 2400, len(a) - 4800
    ta, tb = thirds(a[lo: n - 30]), thirds(b[lo + s: n - 30 + s])
    return 20 * np.log10(np.abs(a[lo: n - 30] - b[lo + s: n - 30 + s]).max() / np.abs(a).max()), np.abs(ta - tb)[ta > ta.max() - 50].max()
for n, s in ((2, 22), (5, 17), (6, 18), (9, 18), (11, 18), (13, 18), (14, 18), (15, 22), (16, 22), (17, 22)):
    a = ["--program", str(n)]
    u, v, e = render(base, "p", a)[0], render(cand, "p", a)[0], render(base, "p", a, early=22)[0]
    (d, t), (cd, ct) = far(u, v, s), far(e, u, 22)
    print(f"program {n:2}: old -> new, shift {s}: {d:6.1f} dB of peak, thirds {t:.3f} dB | old, note moved by 22: {cd:6.1f} dB, thirds {ct:.3f} dB")
