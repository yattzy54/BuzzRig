"""10-wow-fix: checks beyond the sine sweep, base against candidate.

    python3 10-wow-fix-di.py WORKDIR BASE_RENDER CANDIDATE_RENDER DI.wav     (scipy and numpy)

static  pedal at rest, WOW off and MIDI-free default: SHA-256 of the rendered files, blocks 64 / 512 / 4096
DI      pedal_tri150 over the first 20 s of the DI, five modes. Click = 1 ms energy above 6 kHz at least 12 dB over the
        loudest such window of the reference within +-20 ms, and above -60 dBFS. The reference is the candidate at block 64
        led along the glide of the block under test, because the pitch, hence the level above 6 kHz, must be the same.
heel    the pedal comes back to 0 % and stays there, 24 start phases of the note: how often the 5 ms level (10 ms for Sub)
        falls below -3 dB in the 100 ms after it, in the base at block 64 and in the candidate at 64 and 512
pitch   Octave, sine: |cents| p95 against the candidate's own law (linear glide over one block + 5 ms smoothing), limit 15
"""
import hashlib, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from scipy.io import wavfile
from scipy.ndimage import maximum_filter1d
from scipy.signal import butter, hilbert, sosfilt

work, BASE, CAND, DI = sys.argv[1:5]
os.makedirs(work, exist_ok=True)
MODES = [('Blade', 24), ('Octave', 12), ('Fatso', -12), ('Sub', -24), ('Fifth', 7)]
SR = 48000


def env(points): return ','.join(f'{t:.6f}:{v}:{h}' for t, v, h in points)
def tri(t0, k): return [(0, 0, 1)] + [(t0 + 0.15 * i, 100 * (i % 2), 0) for i in range(k + 1)]


def render(binary, wav, block, args, keep=False):
    out = f'{work}/{abs(hash((binary, wav, block, tuple(args))))}.wav'
    subprocess.run([binary, '--in', wav, '--out', out, '--block', str(block), '--all-off', '--quiet', *args], check=True, capture_output=True)
    if keep: r = hashlib.sha256(open(out, 'rb').read()).hexdigest()
    else: r = wavfile.read(out)[1][:, 0].astype(np.float64)
    os.remove(out)
    return r


def wow(mode, *more): return ['--set', 'pitchSecOn=1', '--set', 'wowOn=1', '--set', f'wowMode={mode}', '--set', 'wowMix=100', *more]
def put(name, sr, x): wavfile.write(f'{work}/{name}', sr, np.repeat(x.astype(np.float32)[:, None], 2, 1)); return f'{work}/{name}'


sr, x = wavfile.read(DI)
print(f'DI {os.path.basename(DI)} {sr} Hz SHA-256 {hashlib.sha256(open(DI, "rb").read()).hexdigest()}')
x = (x[:, 0] if x.ndim > 1 else x).astype(np.float64) / (1.0 if x.dtype.kind == 'f' else np.iinfo(x.dtype).max)
di = put('di.wav', sr, x[:20 * sr])
pool = ThreadPoolExecutor(5)

rest = [(f'{n} pedal {p}', wow(m, '--set', f'wowPedal={p}')) for m, (n, _) in enumerate(MODES) for p in (0, 50, 100)]
rest += [('Octave pedal 50 mix 50', ['--set', 'pitchSecOn=1', '--set', 'wowOn=1', '--set', 'wowPedal=50', '--set', 'wowMix=50']),
         ('Octave mix 0->100', wow(1, '--set', 'wowPedal=100', '--automate-env', 'wowMix=0:0:0,10:100:0')), ('WOW off', ['--set', 'pitchSecOn=1'])]
jobs = [(l, a, b) for l, a in rest for b in (64, 512, 4096)]
same = list(pool.map(lambda j: render(BASE, di, j[2], j[1], True) == render(CAND, di, j[2], j[1], True), jobs))
print(f'static: {sum(same)}/{len(same)} files identical', [j[0::2] for j, s in zip(jobs, same) if not s])

hp = butter(4, 6000, 'high', fs=sr, output='sos'); w = sr // 1000


def hf(y): e = np.convolve(sosfilt(hp, y) ** 2, np.ones(w) / w, 'same'); return e
def clicks(y, ref):
    over = (y > 10 ** 1.2 * ref) & (y > 1e-6)
    return int((np.diff(np.flatnonzero(over), prepend=-10 ** 9) > sr // 200).sum()) if over.any() else 0


print('DI clicks: mode, then blocks 64 512 1024 4096 8192 as base/candidate')
pts = tri(0.5, 125); knots = ([p[0] for p in pts], [p[1] for p in pts])


def sweep(block, glide):
    if not glide: return ['--set', 'wowPedal=0', '--automate-env', 'wowPedal=' + env(pts)]
    t = np.arange(0, 20 * sr, block) / sr
    return ['--set', 'wowPedal=0', '--automate-env', 'wowPedal=' + env([(0, 0, 0)] + [(q + block / sr, v, 0) for q, v in zip(t, np.interp(t, *knots))])]


for m, (name, _) in enumerate(MODES):
    row = []
    for k in (64, 512, 1024, 4096, 8192):
        ref, a, b = pool.map(lambda j: hf(render(j[0], di, j[1], wow(m, *sweep(k, j[2])))), [(CAND, 64, True), (BASE, k, False), (CAND, k, False)])
        ref = maximum_filter1d(ref, 2 * int(0.02 * sr) + 1)
        row.append(f'{clicks(a, ref)}/{clicks(b, ref)}')
    print(f'  {name:7}', '  '.join(row))

print('heel: returns below -3 dB out of 24 (worst dB): base b64 | candidate b64 | candidate b512; 150 ms stroke, then 2 s stroke')
for m, (name, st) in enumerate(MODES):
    row = []
    for t1 in (0.15, 2.0):
        for b, k in ((BASE, 64), (CAND, 64), (CAND, 512)):
            def one(i):
                f = 200.0 + 0.37 * i
                n = int((1.6 + t1) * SR); wav = put(f'h{m}{t1}{k}{b == BASE}{i}.wav', SR, 0.126 * np.sin(2 * np.pi * f * np.arange(n) / SR))
                y = render(b, wav, k, wow(m, '--set', 'wowPedal=100', '--automate-env', f'wowPedal=0:100:0,1:100:0,{1 + t1}:0:0')); os.remove(wav)
                q = int(SR * (0.010 if st == -24 else 0.005)); e = np.convolve(y ** 2, np.ones(q) / q, 'valid')
                return 10 * np.log10(e[int((1.0 + t1) * SR):int((1.12 + t1) * SR)].min() / (0.126 ** 2 / 2))
            d = np.array(list(pool.map(one, range(24)))); row.append(f'{int((d < -3).sum()):2} ({d.min():6.2f})')
    print(f'  {name:7}', ' | '.join(row[:3]), ' || ', ' | '.join(row[3:]))

sine = put('sine.wav', SR, 0.126 * np.sin(2 * np.pi * 200 * np.arange(8 * SR) / SR)); pts = tri(1.0, 41)
for k in (64, 512, 1024, 4096, 8192):
    y = render(CAND, sine, k, wow(1, '--set', 'wowPedal=0', '--automate-env', 'wowPedal=' + env(pts)))[:8 * SR]
    tt = np.arange(0, 8 * SR, k) / SR; v = np.interp(tt, [p[0] for p in pts], [p[1] for p in pts])
    glide = np.interp(np.arange(8 * SR), np.concatenate([[-1], np.arange(len(v)) * k + k - 1]), np.concatenate([[0], v]))
    r, cur, a = np.empty(8 * SR), 1.0, 1 - np.exp(-1 / (0.005 * SR))
    for i, t in enumerate(2 ** (glide / 100)): cur += a * (t - cur); r[i] = cur
    f = np.convolve(np.diff(np.unwrap(np.angle(hilbert(y))), prepend=0) * SR / 2 / np.pi, np.ones(96) / 96, 'same')
    c = np.abs(1200 * np.log2(np.maximum(f, 1e-3) / 200 / r))[SR // 2:7 * SR]
    print(f'pitch b{k}: median {np.median(c):.1f}, p95 {np.percentile(c, 95):.1f} cents', 'PASS' if np.percentile(c, 95) <= 15 else 'FAIL')
