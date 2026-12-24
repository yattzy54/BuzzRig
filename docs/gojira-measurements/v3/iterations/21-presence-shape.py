"""21-presence-shape: Presence and Depth of RHYTHM against the reference RST. NumPy, SciPy, ffmpeg; no REAPER, no plugin builds.

python3 21-presence-shape.py ref WORK ARCHIVE HOST    render RST at the positions of KNOBS, those already in WORK are kept (HOST: 11-cln-auhost.mm compiled)
python3 21-presence-shape.py fit WORK                 fit the filters, print the table for NamAmpEngine.cpp
python3 21-presence-shape.py our WORK ARCHIVE AMP TAG [RATE] [CHANNEL]   render the built-in amp (AMP: 21-presence-shape.cpp linked with the engine)
python3 21-presence-shape.py compare WORK TAG [TAG]   curves of the reference and of the renders
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import numpy as np

SR = 48000
KNOBS = {'P': (0, 1.25, 2.5, 3.75, 5, 6.25, 7.5, 8.125, 8.75, 9.375, 10), 'D': (0, 1.25, 2.5, 3.75, 6.25, 7.5, 8.75, 10)} # D 5 = P 5
NODES = {'P': (0, 2.5, 7.5, 8.75, 10), 'D': (0, 2.5, 7.5, 10)} # fitted, 0 dB at 5; the other positions only check the interpolation
FIT, HELD = ('A01', 'A04', 'B01'), ('A02', 'A06', 'B02')
LEN = 10 * SR
THIRDS = np.array([80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000])
work = Path(sys.argv[2])


def stimulus(archive):
    parts = []
    for name in FIT + HELD:
        raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', archive / f'v2/ab-verification/work/in/DI_{name}.wav', '-af', 'pan=mono|c0=c0', '-ar', str(SR), '-f', 'f32le', '-'],
                             check=True, capture_output=True).stdout
        x = np.frombuffer(raw, '<f4').astype(float)
        energy = np.concatenate(([0], np.cumsum(x ** 2)))
        step = np.arange(0, max(len(x) - LEN, 1), SR // 4)
        start = int(step[np.argmax(energy[np.minimum(step + LEN, len(x))] - energy[step])])
        parts += [np.resize(x[start:start + LEN], LEN), np.zeros(SR)] # the loudest 10 s
    return np.concatenate(parts)


def settings(tag): return [(w, k) for w in KNOBS for k in KNOBS[w] if not (work / f'{tag}_{w}{k}.f32').exists()]
def knobs(which, k): return (k, 5) if which == 'P' else (5, k)


def ref(archive, host, kind='RST'):
    base = {}
    for line in (archive / 'parameters.tsv').read_text().splitlines()[1:]:
        c = line.split('\t')
        if int(c[0]) < 138: base[int(c[0])] = [c[1], float(c[2])]
    for i in (2, 5, 7, 8, 12, 16, 17, 21, 25, 27, 32, 33, 57, 83, 120, 121, 132): base[i][1] = 0
    for i in (0, 1, 4, *range(36, 57)): base[i][1] = .5
    x = stimulus(archive).astype('<f4').tobytes()
    def one(s):
        p, d = knobs(*s)
        v = {i: b[1] for i, b in base.items()} | ({32: 1, 34: .5, 46: p / 10, 47: d / 10} if kind == 'RST' else {32: 1, 34: 1, 54: p / 10, 55: d / 10})
        tsv = work / f'{kind}_{s[0]}{s[1]}.tsv'
        tsv.write_text(''.join(f'{i}\t{base[i][0]}\t{v[i]:.9g}\n' for i in sorted(v)))
        y = subprocess.run([host, tsv, '1'], input=x, capture_output=True, check=True).stdout
        tsv.unlink()
        np.frombuffer(y, '<f4')[::2].tofile(work / f'{kind}_{s[0]}{s[1]}.f32')
    with ThreadPoolExecutor(5) as pool: list(pool.map(one, settings(kind)))


def our(archive, amp, tag, rate=SR, channel=1):
    from scipy.signal import resample_poly
    g = np.gcd(rate, SR)
    x = stimulus(archive)
    if rate != SR: x = resample_poly(x, rate // g, SR // g)
    x = x.astype('<f4').tobytes()
    def one(s):
        p, d = knobs(*s)
        y = subprocess.run([amp, str(channel), 'new', '512', '5', str(p), str(d), '5', str(rate)], input=x, capture_output=True, check=True).stdout
        y = np.frombuffer(y, '<f4').astype(float)
        if rate != SR: y = resample_poly(y, SR // g, rate // g)
        y.astype('<f4').tofile(work / f'{tag}_{s[0]}{s[1]}.f32')
    with ThreadPoolExecutor(5) as pool: list(pool.map(one, settings(tag)))


def power(tag, which, k):
    """[recording, bin] power of the output; the position 5 is stored once"""
    y = np.fromfile(work / f'{tag}_{"P" if k == 5 else which}{k}.f32', '<f4').astype(float)
    return np.array([(abs(np.fft.rfft(np.lib.stride_tricks.sliding_window_view(y[i * (LEN + SR):][:LEN], 8192)[::2048] * np.hanning(8192), axis=1)) ** 2).sum(0)
                     for i in range(len(FIT + HELD))])


FREQ = np.fft.rfftfreq(8192, 1 / SR)
EDGES = [(FREQ >= b * 2 ** (-1 / 6)) & (FREQ < b * 2 ** (1 / 6)) for b in THIRDS]
def thirds(p): return 10 * np.log10(np.stack([p[..., e].sum(-1) for e in EDGES], -1) + 1e-30)
def curve(tag, which, k): return thirds(power(tag, which, k)) - thirds(power(tag, which, 5)) # [recording, third], dB


def biquad(kind, f, q, db, sr=SR):
    """|H|^2 of the filters of NamAmpEngine.cpp at FREQ"""
    A, w0 = 10 ** (db / 40), 2 * np.pi * f / sr
    c, alpha = np.cos(w0), np.sin(w0) / (2 * q)
    if kind == 'peak': b, a = (1 + alpha * A, -2 * c, 1 - alpha * A), (1 + alpha / A, -2 * c, 1 - alpha / A)
    else:
        s, r = 1 if kind == 'low' else -1, 2 * np.sqrt(A) * alpha
        b = (A * (A + 1 - s * (A - 1) * c + r), s * 2 * A * (A - 1 - s * (A + 1) * c), A * (A + 1 - s * (A - 1) * c - r))
        a = (A + 1 + s * (A - 1) * c + r, -s * 2 * (A - 1 + s * (A + 1) * c), A + 1 + s * (A - 1) * c - r)
    z = np.exp(-2j * np.pi * FREQ / sr)
    return abs((b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)) ** 2


# Start of the fit. Frequencies and Q are the same at every position, only the dB follow the knob.
SHAPES = {'P': (('low', 300, .6), ('peak', 3500, .6), ('high', 1500, .5)), 'D': (('low', 110, .7), ('low', 700, .5))}


def fit():
    from scipy.optimize import least_squares
    n = len(FIT)
    for which, shapes in SHAPES.items():
        m, nodes = len(shapes), NODES[which]
        r = len(nodes)
        flat = power('old', which, 5)[:n] # our own amp with the knobs at 5: its spectrum weighs the filter inside a third
        target = np.array([curve('RST', which, k)[:n].mean(0) for k in nodes])
        def model(p):
            out = []
            for db in p[2 * m:].reshape(r, m):
                h = np.ones(len(FREQ))
                for j, s in enumerate(shapes): h = h * biquad(s[0], np.exp(p[2 * j]), np.exp(p[2 * j + 1]), db[j])
                out.append((thirds(flat * h) - thirds(flat)).mean(0))
            return np.array(out)
        def cost(p):
            e = (model(p) - target).ravel()
            return np.concatenate((e, 3 * np.maximum(abs(e) - .3, 0), .02 * p[2 * m:]))
        q = least_squares(cost, np.concatenate((np.log([v for s in shapes for v in s[1:]]), np.zeros(m * r))),
                          bounds=(np.concatenate((np.tile(np.log([60, .35]), m), np.full(m * r, -20))), np.concatenate((np.tile(np.log([9000, 2]), m), np.full(m * r, 20))))).x
        e = model(q) - target
        print(which, [(s[0], round(float(np.exp(q[2 * j])), 1), round(float(np.exp(q[2 * j + 1])), 3)) for j, s in enumerate(shapes)])
        for i, k in enumerate(nodes): print(f'  knob {k:5}  dB', np.round(q[2 * m + m * i:][:m], 2).tolist(), f' worst {abs(e[i]).max():.2f} dB at {THIRDS[abs(e[i]).argmax()]} Hz')


def compare(*tags):
    n = len(FIT)
    print('dB against the knob at 5, mean of the recordings', *FIT)
    print(' ' * 20 + ''.join(f'{t:6d}' for t in THIRDS))
    for which in 'PD':
        for k in KNOBS[which]:
            if k == 5: continue
            r = curve('RST', which, k)
            print(f'{which} {k:5} {"RST":11s}' + ''.join(f'{v:6.1f}' for v in r[:n].mean(0)))
            for tag in tags:
                o = curve(tag, which, k)
                d = o - r
                print(f'{"":8s}{tag:11s}' + ''.join(f'{v:6.1f}' for v in o[:n].mean(0)) +
                      f'   off: fit {abs(d[:n].mean(0)).max():.2f}  held {abs(d[n:].mean(0)).max():.2f}  one held {abs(d[n:]).max():.2f}')


if __name__ == '__main__':
    a = sys.argv[3:]
    if sys.argv[1] == 'ref': ref(Path(a[0]), a[1], *a[2:])
    elif sys.argv[1] == 'fit': fit()
    elif sys.argv[1] == 'our': our(Path(a[0]), a[1], a[2], *map(int, a[3:]))
    elif sys.argv[1] == 'compare': compare(*a)
