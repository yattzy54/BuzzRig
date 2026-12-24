#!/usr/bin/env python3
"""Level, peak and noise in a pause: each DRIVE pedal alone and all five, factory knobs, DRIVE section only and the factory rig.

python3 07-drive-chain-level.py RENDER DI.wav WORKDIR
Loudness: K-weighted, ungated, LUFS, 1..12 s of DI_A01. Noise: RMS of its pause, 45.0..46.5 s, gate off (the hiss of the DI is heard) and gate as in the factory state (-58 dB; --all-off has no gate).
The chain runs over the whole file, the pause follows the playing.
"""
import pathlib, subprocess, sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter

exe, di, tmp = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3])
P = {"GRIT": ("grindOn=1", "grindMode=1"), "OD": ("odOn=1",), "DIRT": ("drtOn=1",), "FUZZ": ("fuzzOn=1",), "SAW": ("hm2On=1",)}
K = (([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585]), ([1, -2, 1], [1, -1.99004745483398, 0.99007225036621]))

def measure(rig, pedals, gate):
    sets = ["odOn=0", *[s for p in pedals for s in P[p]], *([] if gate else GATE_OFF)]
    out = tmp / "level.wav"
    subprocess.run([exe, "--in", di, "--out", out, "--block", "512", "--quiet", *rig, *[a for s in sets for a in ("--set", s)]], check=True, capture_output=True)
    y = wavfile.read(out)[1].astype(np.float64); out.unlink()
    m, q = y[48000:12 * 48000], y[45 * 48000:int(46.5 * 48000)]
    k = m
    for b, a in K: k = lfilter(b, a, k, axis=0)
    db = lambda v: 10 * np.log10(v + 1e-20)
    return -0.691 + db((k ** 2).mean(0).sum()), db((m ** 2).mean()), 10 * np.log10(np.abs(m).max() ** 2), db((q ** 2).mean())

GATE_OFF = ["gateThresh=-96"]
for name, rig in (("DRIVE only", ["--all-off", "--set", "preFxSecOn=1"]), ("factory rig", [])):
    for pedals in ([], *[[p] for p in P], ["OD", "SAW"], ["OD", "DIRT"], list(P)):
        (l, r, p, g), n = measure(rig, pedals, True), measure(rig, pedals, False)[3]
        print(f"{name:12} {'+'.join(pedals) or 'none':28} {l:6.1f} LUFS  RMS {r:6.1f}  peak {p:6.1f} dBFS  pause {n:6.1f} dBFS{'' if '--all-off' in rig else f', factory gate {g:6.1f}'}", flush=True)
