#!/usr/bin/env python3
"""01c: alignment of the OCT -12 / -24 voices with the OCT dry channel (Mix 0, WOW pedal off).

Run from the repo root: python3 .../01c.py RENDERER NEW_RUN_DIR [SR] [OFFSET_SAMPLES]
Input: stereo 24-bit burst (harmonics of 220 Hz, 1 ms attack, 400 ms) at 1.0 s.
For each config the dry channel (octDry=100, oct1=oct2=0) and each voice alone (that voice 100, others 0)
are rendered. Lag = argmax cross-correlation of 2 ms-smoothed rectified envelopes in
[burst-20 ms, burst+250 ms] (voice vs dry); positive = voice later than dry.
Criterion (fixed before the first run): |lag| <= 1 ms for every voice, both channels identical,
blocks 64/512/1024, HQ off/on, WOW off/on. Exit code 1 on any violation.
"""
import itertools
import math
from pathlib import Path
import struct
import subprocess
import sys
import wave

exe, work = Path(sys.argv[1]), Path(sys.argv[2])
SR = int(sys.argv[3]) if len(sys.argv) > 3 else 48000
work.mkdir(parents=True, exist_ok=False)
OFF = int(sys.argv[4]) if len(sys.argv) > 4 else 0  # burst start offset, samples (repeatability)
T0 = SR + OFF  # burst start (1.0 s + OFF)
TOL_S = 0.001


def write_input(path):
    n = int(2.5 * SR)
    w = wave.open(str(path), 'wb')
    w.setnchannels(2); w.setsampwidth(3); w.setframerate(SR)
    fr = bytearray()
    blen = int(0.4 * SR)
    for i in range(n):
        v = 0.0
        j = i - T0
        if 0 <= j < blen:
            env = min(1.0, j / (0.001 * SR)) * min(1.0, (blen - j) / (0.02 * SR))
            t = j / SR
            v = env * sum(math.sin(2 * math.pi * 220.0 * h * t) / h for h in range(1, 21)) * 0.12
        b = struct.pack('<i', int(v * 8388607))[:3]
        fr += b + b
    w.writeframes(bytes(fr)); w.close()


def read(path):
    w = wave.open(str(path))
    n, ch, sw = w.getnframes(), w.getnchannels(), w.getsampwidth()
    d = w.readframes(n)
    out = [[], []]
    for i in range(n):
        for c in range(ch):
            o = (i * ch + c) * sw
            out[c].append(int.from_bytes(d[o:o + sw], 'little', signed=True) / 2 ** (8 * sw - 1))
    return out


def envelope(x, a, b):
    k = max(1, int(0.002 * SR))
    seg = [abs(v) for v in x[a - k:b]]
    acc, out, run = 0.0, [], []
    for i, v in enumerate(seg):
        acc += v
        if i >= k:
            acc -= seg[i - k]
        if i >= k:
            out.append(acc / k)
    return out


def best_lag(dry, voice):
    a, b = T0 - int(0.02 * SR), T0 + int(0.25 * SR)
    ed, ev = envelope(dry, a, b), envelope(voice, a, b)
    maxlag = int(0.03 * SR)
    best, bl = -1.0, 0
    nd = math.sqrt(sum(v * v for v in ed)) or 1.0
    nv = math.sqrt(sum(v * v for v in ev)) or 1.0
    # coarse then fine search
    def corr(l):
        if l >= 0:
            return sum(ed[i] * ev[i + l] for i in range(0, len(ed) - l)) / (nd * nv)
        return sum(ed[i - l] * ev[i] for i in range(0, len(ed) + l)) / (nd * nv)
    for l in range(-maxlag, maxlag + 1, 8):
        c = corr(l)
        if c > best: best, bl = c, l
    for l in range(bl - 8, bl + 9):
        c = corr(l)
        if c > best: best, bl = c, l
    return bl, best


def peak(x):
    return max(range(len(x)), key=lambda i: abs(x[i]))


def render(name, block, hq, wow, levels):
    out = work / (name + '.wav')
    sets = dict(pitchHq=hq, pitchSecOn=1, wowOn=wow, wowMix=0, octOn=1,
                octDry=levels[0], oct1=levels[1], oct2=levels[2])
    cmd = [str(exe), '--in', str(inp), '--out', str(out), '--all-off', '--block', str(block),
           '--print-latency', '--alloc-check', '--quiet']
    for k, v in sets.items():
        cmd += ['--set', f'{k}={v}']
    r = subprocess.run(cmd, capture_output=True, text=True, check=True)
    text = r.stdout + r.stderr
    vals = dict(l.split('\t', 1) for l in text.splitlines() if l.count('\t') == 1)
    assert vals.get('alloc_check_new_calls') == '0', (name, 'operator new')
    return read(out), int(vals['latency_samples'])


inp = work / 'burst.wav'
write_input(inp)
bad = 0
print('sr', SR, 'criterion |lag| <= %d samples (1 ms)' % int(TOL_S * SR))
print('hq wow block voice lat_reported lag_L lag_R corr peak_dry peak_voice verdict')
for hq, wow, block in itertools.product((0, 1), (0, 1), (64, 512, 1024)):
    tag = f'hq{hq}-wow{wow}-b{block}'
    dry, lat = render(tag + '-dry', block, hq, wow, (100, 0, 0))
    for vname, lv in (('oct1', (0, 100, 0)), ('oct2', (0, 0, 100))):
        v, lat2 = render(f'{tag}-{vname}', block, hq, wow, lv)
        assert lat2 == lat
        lags = [best_lag(dry[c], v[c]) for c in (0, 1)]
        ok = all(abs(l[0]) <= TOL_S * SR for l in lags) and lags[0][0] == lags[1][0]
        bad += not ok
        print(hq, wow, block, vname, lat, lags[0][0], lags[1][0], '%.3f' % lags[0][1],
              peak(dry[0][T0:T0 + 4000]), peak(v[0][T0:T0 + 4000]), 'PASS' if ok else 'FAIL', flush=True)
print('bad', bad)
sys.exit(1 if bad else 0)
