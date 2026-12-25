#!/usr/bin/env python3
# DEPRECATED (24-legacy-remove, R96): historical script referencing removed driveLayout/driveSel parameters.
"""Loudness of the drive pedals of BuzzRig at their defaults, for the constant gain of HM-2 (21-hm2).

python3 21-hm2-level.py RENDER WORKDIR DI_A01.wav DI_B01.wav     # numpy, scipy; integrated LUFS (BS.1770-4)
The output of the DRIVE section alone (Amp, EQ, Cab, Post-FX off), the whole default rig (HOT) and the same with CLEAN.
"""
import hashlib, pathlib, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter

render, work, dis = sys.argv[1], pathlib.Path(sys.argv[2]), sys.argv[3:]
work.mkdir(parents=True, exist_ok=True)
studio = ["driveLayout=1"]
pedals = {"none": ["odOn=0"], "OD": ["driveSel=0", "odOn=1"], "DRT": ["driveSel=1", "drtOn=1"], "GRIND": ["driveSel=2", "grindOn=1"],
          "FUZZ": ["driveSel=3", "fuzzOn=1"], "HM-2": ["odOn=1", "hm2On=1"]}
points = {"drive": ["ampSecOn=0", "eqSecOn=0", "cabSecOn=0", "postFxSecOn=0"], "rig": [], "rig-clean": ["ampChannel=0"]}

def lufs(x, fs):
    assert fs == 48000
    y = lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585], x, axis=0)
    y = lfilter([1, -2, 1], [1, -1.99004745483398, 0.99007225036621], y, axis=0)
    n, hop = int(0.4 * fs), int(0.1 * fs)
    c = np.vstack([np.zeros(y.shape[1]), np.cumsum(y * y, axis=0)])
    p = np.array([np.sum(c[i + n] - c[i]) / n for i in range(0, len(y) - n, hop)])
    p = p[p > 10 ** ((-70 + 0.691) / 10)]
    p = p[p > 0.1 * p.mean()]
    return -0.691 + 10 * np.log10(p.mean())

def run(job):
    di, point, name = job
    out = work / f"{pathlib.Path(di).stem}-{point}-{name}.wav"
    args = [a for s in studio + pedals[name] + points[point] for a in ("--set", s)]
    r = subprocess.run([render, "--in", di, "--out", out, "--block", "512", "--quiet", *args], capture_output=True, text=True)
    if r.returncode:
        return None
    fs, x = wavfile.read(out)
    x = x / 1.0 if x.dtype.kind == 'f' else x / float(np.iinfo(x.dtype).max)
    x = x.reshape(len(x), -1)
    out.unlink()
    return lufs(x, fs), 20 * np.log10(np.abs(x).max() + 1e-12)

print("render", hashlib.sha256(open(render, "rb").read()).hexdigest()[:8], *(pathlib.Path(d).stem + " " + hashlib.sha256(open(d, "rb").read()).hexdigest()[:8] for d in dis))
jobs = [(d, p, n) for p in points for d in dis for n in pedals]
with ThreadPoolExecutor(4) as pool:
    got = dict(zip(jobs, pool.map(run, jobs)))
for p in points:
    diffs = []
    for d in dis:
        row = {n: got[d, p, n] for n in pedals}
        four = [row[n][0] for n in ("OD", "DRT", "GRIND", "FUZZ")]
        print(p, pathlib.Path(d).stem, "  ".join(f"{n} {v[0]:.2f} LUFS / {v[1]:.1f} dBFS" if v else f"{n} --" for n, v in row.items()), f"  mean of four {np.mean(four):.2f}")
        if row["HM-2"]:
            diffs.append(row["HM-2"][0] - np.mean(four))
            print(f"   HM-2 minus mean {diffs[-1]:+.2f} dB; range of the four {min(four):.2f} .. {max(four):.2f}")
    if diffs:
        print(f"{p}: HM-2 minus mean, average of the DIs {np.mean(diffs):+.2f} dB")
