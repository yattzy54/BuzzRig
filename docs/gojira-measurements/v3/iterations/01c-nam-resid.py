#!/usr/bin/env python3
"""01c-nam diagnostic: residual after least-squares fit of the three test sines (dB re signal) of the
01c-nam.py renders. Run: python3 01c-nam-resid.py RUN_DIR   (RUN_DIR from 01c-nam.py).
Shows whether the resampled path (r*) adds distortion/block-boundary glitches beyond the control (c*)."""
import array, math, struct, sys
from pathlib import Path
w = Path(sys.argv[1])
F = (300.0, 700.0, 1500.0)


def left(p):
    with open(p, 'rb') as f:
        f.read(12)
        while h := f.read(8):
            t, s = struct.unpack('<4sI', h)
            if t == b'data':
                v = array.array('f', f.read(s)); return list(v[0::2])
            f.seek(s + s % 2, 1)


for sr in (48000, 44100, 96000):
    for blk in (64, 512, 1024):
        row = []
        for tag in 'cr':
            x = left(w / f'{tag}{sr}-{blk}.wav'); a, b = int(.6 * sr), int(1.5 * sr)
            rem = x[a:b]; tot = 0.0
            for f in F:
                s = sum(x[i] * math.sin(2 * math.pi * f * i / sr) for i in range(a, b)) * 2 / (b - a)
                c = sum(x[i] * math.cos(2 * math.pi * f * i / sr) for i in range(a, b)) * 2 / (b - a)
                for k, i in enumerate(range(a, b)):
                    rem[k] -= s * math.sin(2 * math.pi * f * i / sr) + c * math.cos(2 * math.pi * f * i / sr)
                tot += (s * s + c * c) / 2
            row.append(10 * math.log10(sum(v * v for v in rem) / len(rem) / tot + 1e-30))
        print(f'sr {sr} block {blk} residual dB re signal: control {row[0]:.1f} resampled {row[1]:.1f}')
