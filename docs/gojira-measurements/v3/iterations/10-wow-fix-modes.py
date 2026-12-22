"""10-wow-fix: pedal_tri150 in all five WOW modes, base against candidate (buzzrig_render, sine 200 Hz, -18 dBFS, 48 kHz).

    python3 10-wow-fix-modes.py WORKDIR BASE_RENDER CANDIDATE_RENDER

Criteria B1 and C of 10-wow-offline.py, unchanged: |x[n]-x[n-1]| <= 1.15 * steepest slope of a sine at the highest
frequency of the mode; RMS of 5 ms windows >= -3 dB; for Sub (50 Hz) 10 ms, half a period, since a shorter window sees the
wave itself (-4.4 dB on a steady sine). The span is 0.4 s .. 7.9 s; `sweep` is the time the pedal moves plus 20 ms, `end` the rest at
0 % after it, whose dip depends on the phase of the note (heel statistics in 10-wow-fix-di.py).
"""
import os, struct, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np

SR, F0, A, DUR = 48000, 200.0, 10 ** (-18 / 20), 8.0
MODES = [('Blade +24', 24), ('Octave +12', 12), ('Fatso -12', -12), ('Sub -24', -24), ('Fifth +7', 7)]
BLOCKS = [64, 512, 1024, 4096, 8192]
work, BINS = sys.argv[1], {'base': sys.argv[2], 'cand': sys.argv[3]}
os.makedirs(work, exist_ok=True)
n = int(SR * DUR)


def write_wav(path, sig):
    d = np.repeat(sig.astype('<f4'), 2).tobytes()
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 36 + len(d)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, 2, SR, SR * 8, 8, 32)
                + b'data' + struct.pack('<I', len(d)) + d)


def read_wav(path):
    raw = open(path, 'rb').read(); pos = 12
    while raw[pos:pos + 4] != b'data': pos += 8 + struct.unpack('<I', raw[pos + 4:pos + 8])[0]
    size = struct.unpack('<I', raw[pos + 4:pos + 8])[0]
    return np.frombuffer(raw[pos + 8:pos + 8 + size], dtype='<f4').reshape(-1, 2)[:, 0].astype(np.float64)


tri = [(0, 0, 1)] + [(1.0 + 0.15 * k, 100 * (k % 2), 0) for k in range(41)]   # 0..100 in 150 ms, 1..7 s
ENV = ','.join(f'{t:.6f}:{v}:{h}' for t, v, h in tri)
write_wav(f'{work}/sine.wav', A * np.sin(2 * np.pi * F0 * np.arange(n) / SR))


def run(job):
    who, mode, block = job
    out = f'{work}/{who}_{mode}_{block}.wav'
    subprocess.run([BINS[who], '--in', f'{work}/sine.wav', '--out', out, '--block', str(block), '--all-off', '--quiet', '--set', 'pitchSecOn=1',
                    '--set', 'wowOn=1', '--set', f'wowMode={mode}', '--set', 'wowMix=100', '--set', 'wowPedal=0', '--automate-env', 'wowPedal=' + ENV],
                   check=True, capture_output=True)
    y = read_wav(out)[:n]; os.remove(out)
    bound = 1.15 * A * 2 * np.pi * F0 * max(1.0, 2 ** (MODES[mode][1] / 12)) / SR
    d = np.abs(np.diff(y)); w = int((0.010 if MODES[mode][1] == -24 else 0.005) * SR)
    e = 10 * np.log10(np.maximum(np.convolve(y ** 2, np.ones(w) / w, 'valid'), 1e-30) / (A * A / 2))
    a, m, b = int(0.4 * SR), int(7.02 * SR), int(7.9 * SR)
    return job, dict(n=int((d[a:m] > bound).sum()), x=d[a:m].max() / bound * 1.15, rms=e[a:m].min(), n2=int((d[m:b] > bound).sum()), rms2=e[m:b].min())


jobs = [(w, m, b) for w in BINS for m in range(5) for b in BLOCKS]
with ThreadPoolExecutor(5) as ex: res = dict(ex.map(run, jobs))
print(f'{"mode":12}{"block":>6} | sweep: violations, max slope, min RMS dB  base -> cand | end: violations, min RMS dB  base -> cand | sweep, end')
bad = [0, 0]
for m, (name, _) in enumerate(MODES):
    for b in BLOCKS:
        p, q = res['base', m, b], res['cand', m, b]
        fail = [q['n'] > 0 or q['rms'] < -3, q['n2'] > 0 or q['rms2'] < -3]
        bad = [a + f for a, f in zip(bad, fail)]
        print(f'{name:12}{b:6} | {p["n"]:4} -> {q["n"]:3}  x{p["x"]:.2f} -> x{q["x"]:.2f}  {p["rms"]:6.2f} -> {q["rms"]:6.2f} | {p["n2"]:3} -> {q["n2"]:3}  {p["rms2"]:6.2f} -> {q["rms2"]:6.2f}  | {" ".join("FAIL" if f else "PASS" for f in fail)}')
total = len(MODES) * len(BLOCKS)
print(f'candidate: sweep {total - bad[0]}/{total}, end {total - bad[1]}/{total} PASS')
