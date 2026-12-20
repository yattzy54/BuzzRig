#!/usr/bin/env python3
"""01c-ref: lag of OCT -12/-24 voices vs the direct voice, reference (archived v2 REAPER renders of
Archetype Gojira X, S2_-18, oct_13/14/15_1 = Direct/Oct1/Oct2 alone) and BuzzRig (same input, same notes).
Per note (12 notes, start 1.0+2i s): envelope-correlation lag (2 ms smoothed |x|, window [-20,+150] ms
around the note start, +-30 ms search) and 5 % onset difference. Usage: 01c-ref.py RENDERER RUN_DIR"""
import math, subprocess, sys, wave
from pathlib import Path
ROOT = Path(__file__).resolve().parents[4]
V2 = ROOT / 'docs/archive/v2'
REF = V2 / 'runs/2026-12-19-v2/raw/reference'
INP = V2 / 'inputs/synthetic/S2_-18.wav'
exe, work = sys.argv[1], Path(sys.argv[2]); work.mkdir(parents=True, exist_ok=False)
SR = 48000
HZ = (41.2, 55, 61.74, 73.42, 82.41, 110, 147, 220, 440, 880, 1760, 3520)
def read(p):
    w = wave.open(str(p)); n = w.getnframes(); b = w.readframes(n); ch = w.getnchannels(); sw = w.getsampwidth()
    return [int.from_bytes(b[i*ch*sw:i*ch*sw+sw], 'little', signed=True) / 2**(8*sw-1) for i in range(n)]  # left channel
def env(x, a, b):
    k = int(0.002 * SR); seg = [abs(v) for v in x[a-k:b]]; acc = 0.0; out = []
    for i, v in enumerate(seg):
        acc += v
        if i >= k: acc -= seg[i-k]; out.append(acc / k)
    return out
def lag(d, v, t0):
    a, b = t0 - int(0.02*SR), t0 + int(0.15*SR)
    ed, ev = env(d, a, b), env(v, a, b)
    nd = math.sqrt(sum(e*e for e in ed)) or 1; nv = math.sqrt(sum(e*e for e in ev)) or 1
    def c(l):
        return (sum(ed[i]*ev[i+l] for i in range(len(ed)-l)) if l >= 0 else sum(ed[i-l]*ev[i] for i in range(len(ed)+l))) / (nd*nv)
    best, bl = -1, 0
    for l in range(-1440, 1441, 16):
        s = c(l)
        if s > best: best, bl = s, l
    for l in range(bl-16, bl+17):
        s = c(l)
        if s > best: best, bl = s, l
    return bl
def onset(x, t0, frac=0.05):
    e = env(x, t0 - int(0.02*SR), t0 + int(0.4*SR)); m = max(e) or 1
    return next(i for i, v in enumerate(e) if v > frac*m) - int(0.02*SR)
def bz(name, d, o1, o2):
    out = work / f'{name}.wav'
    cmd = [exe, '--in', str(INP), '--out', str(out), '--all-off', '--block', '512', '--quiet',
           '--set', 'pitchSecOn=1', '--set', 'octOn=1', '--set', f'octDry={d}', '--set', f'oct1={o1}', '--set', f'oct2={o2}']
    subprocess.run(cmd, check=True, capture_output=True)
    return read(out)
def split(x):
    return x
sets = {'ref': tuple(split(read(REF / f'oct_{k}_1.wav')) for k in (13, 14, 15))}
sets['buzz'] = tuple(split(bz(n, *lv)) for n, lv in (('dry', (100, 0, 0)), ('oct1', (0, 100, 0)), ('oct2', (0, 0, 100))))
print('note_hz  ref_lag1 ref_lag2 | buzz_lag1 buzz_lag2 | ref_on1 ref_on2 | buzz_on1 buzz_on2   (samples, voice minus direct)')
rows = []
for i, hz in enumerate(HZ):
    t0 = SR + 2*i*SR  # note start (approx; fade-in begins ~16 samples later)
    r = []
    for key in ('ref', 'buzz'):
        d, o1, o2 = sets[key]
        r += [lag(d, o1, t0), lag(d, o2, t0)]
    for key in ('ref', 'buzz'):
        d, o1, o2 = sets[key]
        r += [onset(o1, t0) - onset(d, t0), onset(o2, t0) - onset(d, t0)]
    rows.append(r)
    print(f'{hz:7} {r[0]:8} {r[1]:8} | {r[2]:9} {r[3]:9} | {r[4]:7} {r[5]:7} | {r[6]:8} {r[7]:8}', flush=True)
