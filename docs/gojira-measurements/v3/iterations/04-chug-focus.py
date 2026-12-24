"""From root: python 04-chug-focus.py build-orch-m3/buzzrig_render > /tmp/focus.csv"""
from pathlib import Path
import csv
import hashlib
import subprocess
import sys
import tempfile

import numpy as np
from scipy import signal
from scipy.io import wavfile

base = Path('docs/archive/thall-chug-tc05/inputs')
source = base / 'tc05_chug_in.wav'
sr = 48000


def levels(path):
    rate, x = wavfile.read(path)
    assert rate == sr
    if x.ndim > 1:
        x = x[:, 0]
    if x.dtype.kind == 'i':
        x = x.astype(float) / 2**31  # scipy left-justifies PCM24
    rows = []
    with (base / 'chug_slots.csv').open() as slots:
        for slot in csv.DictReader(slots):
            start = round(float(slot['start_s']) * sr)
            y = x[start:start + sr // 2].astype(float)
            assert len(y) == sr // 2 and np.isfinite(y).all()

            def energy(lo, hi, ms):
                sos = signal.butter(4, [lo, hi], btype='bandpass', fs=sr, output='sos')
                return np.mean(signal.sosfilt(sos, y[:ms * 48])**2)

            t = np.arange(7200, 24000) / sr
            f0 = float(slot['f0'])
            fundamental = np.mean(y[7200:] * np.hanning(len(t)) * np.exp(-2j*np.pi*f0*t))
            rows.append([abs(fundamental)**2, energy(1000, 5000, 20), energy(60, 250, 120)])
    return 10*np.log10(np.maximum(rows, 1e-20))


with tempfile.TemporaryDirectory() as work:
    for path in (source, Path(sys.argv[1])):
        print(path, hashlib.sha256(path.read_bytes()).hexdigest(), file=sys.stderr)
    out = Path(work) / 'out.wav'
    writer = csv.writer(sys.stdout, lineterminator='\n')
    writer.writerow(['cut', 'focus', 'wide', 'slot', 'dF0', 'dAttack', 'dLow'])
    grid = [(cut, 145, 0) for cut in (85, 40, 55, 70)]
    grid += [(55, f, w) for f in (85, 110, 145, 180) for w in (0, 1) if (f, w) != (145, 0)]
    with (base / 'chug_slots.csv').open() as slots:
        names = [row['slot'] for row in csv.DictReader(slots)]
    for cut, focus, wide in grid:
        params = dict(engine=1, chug=75, low_cut=cut, focus_freq=focus, mode=wide,
                      out_trim=0, bypass=0, sub_mix=0)
        subprocess.run([sys.argv[1], '--all-off', '--in', source, '--out', out, '--quiet',
                        '--block', '512', '--compensate-latency',
                        *[v for k, n in params.items() for v in ('--set', f'chugAdv_{k}={n}')]],
                       check=True, stdout=subprocess.DEVNULL)
        result = levels(out)
        if cut == 85:
            control = result
        for name, changes in zip(names, result-control, strict=True):
            writer.writerow([cut, focus, wide, name, *np.round(changes, 5)])
