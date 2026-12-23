#!/usr/bin/env python3
"""00d-chug-research: blind triples (X/Y/Z in random order) of three processors at about equal tightening:
Thall Chug 100, BuzzRig Advanced Chug 100, own prototype R 100. BuzzRig BUZZ amp (built-in) + default cab after each.
usage: uv run --with numpy --with scipy --with soundfile --with pyloudnorm python 00d-chug-research-listen.py WORK RENDERER DI_DIR OUTDIR
OUTDIR must not exist. Nothing about the order is printed; the answers are in OUTDIR/key.csv."""
import csv, secrets, subprocess as sp, sys, tempfile
from pathlib import Path
import numpy as np, soundfile as sf, pyloudnorm as pyln
SR = 48000
W, R, DI, OUT = (Path(p) for p in sys.argv[1:5])
CLIPS = [('B01', 0), ('A02', 0), ('A03', 30), ('B02', 20)]
PROTO = 'law=R fdet=800 slowA=80 slowR=60 rel=25 rhold=120 thr=6 range=12 depth=60'.split()
OUT.mkdir(parents=True)
rnd = secrets.SystemRandom(); key = []


def amp(x, td):
    i, o = td / 'i.wav', td / 'o.wav'; sf.write(i, np.repeat(x.astype('<f4')[:, None], 2, 1), SR, subtype='FLOAT')
    sp.run([str(R), '--all-off', '--in', str(i), '--out', str(o), '--quiet', '--compensate-latency', '--set', 'ampSecOn=1', '--set', 'cabSecOn=1',
            '--set', 'ampUseNam=0', '--set', 'ampChannel=3'], check=True, stdout=sp.DEVNULL)
    return sf.read(o, always_2d=True)[0]


for n, (di, t) in enumerate(CLIPS, 1):
    with tempfile.TemporaryDirectory() as td:
        td = Path(td); x = sf.read(DI / f'DI_{di}.wav', always_2d=True)[0][:, 0]
        (td / 'x').write_bytes(x.astype('<f4').tobytes()); sp.run([W / 'proto', td / 'x', td / 'y', *PROTO], check=True)
        v = {'Thall Chug 100': np.load(W / f'r/thall/{di}_c100.npy'), 'BuzzRig Advanced Chug 100': np.load(W / f'r/adv/{di}_c100.npy'),
             'прототип R 100': np.frombuffer((td / 'y').read_bytes(), '<f4')}
        v = {k: amp(y, td)[t * SR:(t + 28) * SR] for k, y in v.items()}
    m = pyln.Meter(SR); lu = {k: m.integrated_loudness(y) for k, y in v.items()}
    pk = max(np.abs(y).max() * 10 ** ((-23 - lu[k]) / 20) for k, y in v.items()); tgt = -23 - max(0, 20 * np.log10(pk) + 1)
    names = list(v); rnd.shuffle(names); d = OUT / f'{n:02d}-{di}'; d.mkdir(); got = []
    for L, k in zip('XYZ', names):
        y = v[k] * 10 ** ((tgt - lu[k]) / 20); sf.write(d / f'{L}.wav', y, SR, subtype='PCM_24'); got.append(m.integrated_loudness(y))
        key.append([d.name, L, k, f'{tgt - lu[k]:+.2f}', f'{got[-1]:.2f}', f'{20 * np.log10(np.abs(y).max()):.1f}'])
    print(d.name, len(y) / SR, 's, loudness spread', round(max(got) - min(got), 3), 'LU, target', round(tgt, 2))
with open(OUT / 'key.csv', 'x', newline='') as f: csv.writer(f).writerows([['folder', 'file', 'source', 'gain_db', 'lufs', 'peak_dbfs']] + key)
