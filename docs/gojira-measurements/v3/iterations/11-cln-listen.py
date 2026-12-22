#!/usr/bin/env python3
"""11-cln / 11-rust · слепые тройки для прослушивания из WAV, которые сохранил 11-cln-chain.py --keep.
usage: 11-cln-listen.py {cln|rst} WORKDIR OUTDIR   (OUTDIR не должен содержать прошлых файлов)
В папке три файла в случайном порядке: Gojira X, BuzzRig, BuzzRig с расчётным вариантом (фильтр поверх готового
рендера: участок после ограничителя усилителя линеен; это не сборка с правкой DSP). Ключ — key.csv."""
import csv, random, sys
from pathlib import Path
import numpy as np, soundfile as sf, pyloudnorm as pyln
from scipy.signal import fftconvolve, lfilter
SR = 48000
mode, W, OUT = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])


def bq(k, f, q, g=0):
    w = 2 * np.pi * f / SR; c, al, A = np.cos(w), np.sin(w) / (2 * q), 10 ** (g / 40); r = 2 * np.sqrt(A) * al
    if k == 'pk': return [1 + al * A, -2 * c, 1 - al * A], [1 + al / A, -2 * c, 1 - al / A]
    if k == 'lp': return [(1 - c) / 2] * 1, [1 + al, -2 * c, 1 - al]        # общий множитель (1+z^-1)^2 сокращён
    return ([A * ((A + 1) + (A - 1) * c + r), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - r)],
            [(A + 1) - (A - 1) * c + r, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - r])


VAR = {'cln': ([('lp', 6800, .75), ('lp', 7400, .70), ('pk', 460, 1.2, -3.5), ('pk', 2400, 1.5, 3.8), ('pk', 4300, 3, -5), ('hs', 5600, .8, -6)],
               [('lp', 5174, .75), ('lp', 4567, .70), ('pk', 1071, .93, -7.96), ('pk', 5000, .79, 10.57), ('pk', 3494, 3.44, -10), ('hs', 8030, .8, -15.64)]),
       'rst': ([('lp', 7800, .707)], [('lp', 12000, .707)])}[mode]
CLIPS = {'cln': [('A05', 0), ('B02', 20), ('A03', 30)], 'rst': [('A04', 0), ('B01', 0), ('B02', 0)]}[mode]


def cand(x):
    for (o, n) in zip(*VAR):
        (bo, ao), (bn, an) = bq(*o), bq(*n); x = lfilter(bn, an, lfilter(ao, bo, x, axis=0), axis=0)
    return x


def align(r, y):
    e = lambda x: np.sqrt(np.convolve(x.mean(1) ** 2, np.ones(48) / 48, 'same')); a, b = e(r), e(y); a, b = a - a.mean(), b - b.mean()
    n = len(a); c = fftconvolve(b, a[::-1]); m = 720; k = int(np.argmax(c[len(a) - 1 - m:len(a) + m])) - m
    return np.roll(y, -k, 0)


rnd = random.Random(f'11-{mode}'); key = []
for i, (di, t) in enumerate(CLIPS, 1):
    rd = lambda n: sf.read(W / f'{mode}_{di}_{n}_full.wav', always_2d=True)[0]
    g, b = rd('gojira'), rd('buzzrig'); n = min(len(g), len(b)); g, b = g[:n], b[:n]
    s = slice(t * SR, min(n, (t + 28) * SR)); v = {'Gojira X': g[s], 'BuzzRig f30991a': align(g, b)[s], 'BuzzRig + расчётный вариант': align(g, cand(b))[s]}
    lu = {k: pyln.Meter(SR).integrated_loudness(x) for k, x in v.items()}
    pk = max(np.abs(x).max() * 10 ** ((-23 - lu[k]) / 20) for k, x in v.items()); tgt = -23 - max(0, 20 * np.log10(pk) + 1)
    names = list(v); rnd.shuffle(names); d = OUT / f'{i:02d}-{di}'; d.mkdir(parents=True, exist_ok=False)
    for L, k in zip('XYZ', names):
        y = v[k] * 10 ** ((tgt - lu[k]) / 20); sf.write(d / f'{L}.wav', y, SR, subtype='PCM_24')
        key.append([d.name, L, k, f'{tgt - lu[k]:+.2f}', f'{pyln.Meter(SR).integrated_loudness(y):.2f}', f'{20 * np.log10(np.abs(y).max()):.1f}'])
with open(OUT / 'key.csv', 'x', newline='') as f: csv.writer(f).writerows([['folder', 'file', 'source', 'gain_db', 'lufs', 'peak_dbfs']] + key)
print(*key, sep='\n')
