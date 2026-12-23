#!/usr/bin/env python3
"""Check phase dependence at fixed amplitude, with an identical time shift for both tones.
python3 21-hm2-phase.py WORK capture   # uses 21-hm2-auhost.mm as WORK/host
python3 21-hm2-phase.py WORK measure   # after 21-hm2-compare.py has built WORK/cli
"""
import runpy
import subprocess
import sys
from pathlib import Path

import numpy as np

work = Path(sys.argv[1]).resolve()
rate = 48000
size = rate // 4
# Drive, tones (Hz), combined peak setting (dBFS), line to measure (Hz).
cases = [(.1, (4000,), -6, 8000), (.5, (1500,), -14, 3000),
         (.5, (3000, 3700), -20, 6700), (.5, (440, 560), -40, 1000)]
offsets = np.arange(17) / 16  # one sample inclusive, last is a periodicity check


def signal(tones, level):
    t = np.arange(size)
    window = np.minimum(1, np.minimum(t, t[::-1]) / (.003 * rate))
    phase = (t + offsets[:, None]) * (2 * np.pi / rate)
    waves = sum(np.sin(f * phase) for f in tones)
    return (waves * window * 10**(level / 20) / len(tones)).ravel().astype('<f4')


def ratios(y, tones, line, lag):
    end = size - rate // 100 + lag
    frames = y.reshape(len(offsets), size)[:, end - rate // 10:end]
    spec = abs(np.fft.rfft(frames.astype(float)))
    return spec[:, line // 10] / spec[:, np.array(tones) // 10].max(axis=1)


jobs = [(signal(tones, level), dict(drive=d)) for d, tones, level, _ in cases]
if sys.argv[2] == 'capture':
    capture = runpy.run_path(str(Path(__file__).with_name('21-hm2-capture.py')))
    for i, y in enumerate(capture['run'](jobs)):
        y.tofile(work / f'phase-{i}.ref')
elif sys.argv[2] == 'measure':
    for i, ((x, _), (d, tones, level, line)) in enumerate(zip(jobs, cases)):
        src, out = work / 'phase.in', work / 'phase.out'
        src.write_bytes(x.tobytes())
        manifest = work / 'phase.jobs'
        manifest.write_text(f'{rate} {d} .5 .5 .5 {src} {out}\n')
        subprocess.run([work / 'cli', manifest], check=True)
        a = ratios(np.fromfile(work / f'phase-{i}.ref', '<f4'), tones, line, 16)
        b = ratios(np.fromfile(out, '<f4'), tones, line, 4)
        print(d, tones, level, line, f'AU {a.min():.5f}..{a.max():.5f}, '
              f'core {b.min():.5f}..{b.max():.5f}, maximum error {max(abs(a-b)):.5f}, '
              f'endpoint errors {abs(a[0]-a[-1]):.6f}, {abs(b[0]-b[-1]):.6f}')
else:
    sys.exit('Specify capture or measure')
