"""TC-09 helpers: renders (BuzzRig, Thall AU host), band filters, onset-aligned envelopes."""
import sys
from pathlib import Path
import numpy as np
from scipy import signal

HERE = Path(__file__).resolve().parent
GM = HERE.parent
sys.path.insert(0, str(GM / 'thall-chug-tc07'))
sys.path.insert(0, str(GM / 'thall-chug-tc06'))
from common import SR, read_wav, write_wav, render  # noqa: E402
import measure  # noqa: E402

DI = GM / 'thall-chug/inputs/tc02_di.wav'
NAT = GM / 'thall-chug-tc05/inputs/tc05_natural.wav'
WORK = HERE / 'work'; WORK.mkdir(exist_ok=True)
BANDS = {'sub_20_60': (20, 60), 'low_60_120': (60, 120), 'body_120_250': (120, 250),
         'atk_1k_5k': (1000, 5000)}


def bp_fft(x, lo, hi):
    """TC-07 filter: zero-phase, 4th-order Butterworth magnitude edges."""
    n = 1 << int(np.ceil(np.log2(len(x) + 8192)))
    X = np.fft.rfft(x, n); f = np.fft.rfftfreq(n, 1 / SR)
    m = 1 / np.sqrt(1 + (lo / np.maximum(f, 1e-3)) ** 8) / np.sqrt(1 + (f / hi) ** 8)
    return np.fft.irfft(X * m, n)[:len(x)]


def bp_causal(x, lo, hi, order=4):
    """Causal Butterworth band-pass (minimum phase: no pre-ringing into the onset)."""
    sos = signal.butter(order, [lo, hi], btype='band', fs=SR, output='sos')
    return signal.sosfilt(sos, x)


def thall(src, c, tag):
    p = WORK / f'thall_{tag}_c{c:03d}.wav'
    if not p.exists():
        measure.ref_render(src, p, c, str(HERE / 'thall_host'))
    return read_wav(p)[1][0]


def buzz(renderer, src, c, tag, extra=()):
    """BuzzRig render; RENDERER may also be 'proto:params.json' (TC-09 ducker prototype)."""
    renderer = str(renderer)
    if renderer.startswith('proto:'):
        import json, subprocess as sp, tempfile
        params = json.loads(Path(renderer[6:]).read_text()); params['audio'] = 1
        x = read_wav(src)[1][0]
        with tempfile.TemporaryDirectory() as td:
            i, o = Path(td) / 'i.f32', Path(td) / 'o.f32'
            i.write_bytes(x.astype('<f4').tobytes())
            sp.run([PROTO, str(i), str(o), str(c / 100)] + [f'{k}={v}' for k, v in params.items()], check=True)
            return np.frombuffer(o.read_bytes(), '<f4').astype(float)
    p = WORK / f'buzz_{tag}_c{c:03d}.wav'
    return render(renderer, src, p, chug=c, extra=['--compensate-latency', *extra])[0]


PROTO = str(HERE / 'proto' / 'ducker_a')


def di_events():
    return [(n, s, e) for n, s, e in measure.onsets(DI)]


def nat_events():
    import csv
    ev = []
    for r in csv.DictReader(open(GM / 'thall-chug-tc05/inputs/natural_slots.csv')):
        if r['slot'].startswith('nat_'):
            s = int(float(r['start_s']) * SR); ev.append((r['slot'], s, s + 3 * SR))
    return ev


def win_db(y, a, b):
    return 10 * np.log10(np.mean(y[a:b] ** 2) + 1e-20)
