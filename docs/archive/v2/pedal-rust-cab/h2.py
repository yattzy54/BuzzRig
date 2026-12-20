import csv, subprocess, sys
import numpy as np, soundfile as sf
from pathlib import Path
SYN = Path('/Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/docs/archive/v2/inputs/synthetic'); SR = 48000
BIN = sys.argv[1]
seg = [(int(r['start_sample']), int(r['end_sample']), r['description']) for r in csv.DictReader(open(SYN / 'segments.csv')) if r['input'] == 'S3' and r['description'].startswith('[')]
for d, f, l in ((0, 5, 5), (5, 5, 5), (10, 5, 5), (10, 0, 5), (2.5, 5, 10), (7.5, 5, 10)):
    out = f'w/h2.wav'
    subprocess.run([BIN, '--in', str(SYN / 'S3.wav'), '--out', out, '--all-off', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'drtOn=1',
                    '--set', f'drtDist={d}', '--set', f'drtFilter={f}', '--set', f'drtLevel={l}'], check=True)
    x = sf.read(out, always_2d=True)[0][:, 0]
    worst = []
    for a, b, dd in seg:
        f0 = float(dd[1:dd.index(']')])
        if f0 not in (220.0, 1000.0): continue
        m = (a + b) // 2; y = x[m - SR // 4:m + SR // 4]; t = np.arange(len(y)) / SR
        A = lambda fr: 2 * abs(np.mean(y * np.hanning(len(y)) * np.exp(-2j * np.pi * fr * t)))
        h2 = 20 * np.log10(A(2 * f0) / A(f0) + 1e-20)
        worst.append((h2, dd))
    worst.sort(); print(d, f, l, [(round(h, 1), s) for h, s in worst[-3:]])
