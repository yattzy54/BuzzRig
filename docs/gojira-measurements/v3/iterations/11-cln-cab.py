#!/usr/bin/env python3
"""11-cln-cab · новый кабинет Clean: сверка с услышанным вариантом и слепые тройки.
usage: 11-cln-cab.py curve                       АЧХ фильтров: выбранные против расчётного варианта 11-cln
       11-cln-cab.py heard BASE_RUN NEW_RUN      рендеры 11-cln-chain.py --keep прежней и новой сборки:
                                                 «прежняя + расчётный фильтр» (это слышал владелец) против новой
       11-cln-cab.py listen BASE_RUN NEW_RUN OUT тройки X/Y/Z: прежний кабинет, новый из сборки, Gojira X; ключ в OUT/key.csv, на экран не выводится
       11-cln-cab.py old BASE CANDIDATE DI WORK   две сборки buzzrig_render: проекты прежней сборки, прочие кабинеты и программы побитно
Окружение: numpy, scipy, soundfile, pyloudnorm."""
import csv, random, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np, soundfile as sf, pyloudnorm as pyln
from scipy.signal import fftconvolve, lfilter
SR = 48000
TH = [80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000]
OLD = [('lp', 6800, .75), ('lp', 7400, .70), ('pk', 460, 1.2, -3.5), ('pk', 2400, 1.5, 3.8), ('pk', 4300, 3, -5), ('hs', 5600, .8, -6)]
HEARD = [('lp', 5174, .75), ('lp', 4567, .70), ('pk', 1071, .93, -7.96), ('pk', 5000, .79, 10.57), ('pk', 3494, 3.44, -10), ('hs', 8030, .8, -15.64)]
NEW = [('lp', 4850, 1.25), ('lp', 4850, 1.25), ('pk', 1040, 1.06, -7.7), ('pk', 3510, 3.85, -9.5), ('hs', 8800, .8, -15.0)]


def bq(k, f, q, g=0, sr=SR):
    w = 2 * np.pi * f / sr; c, al, A = np.cos(w), np.sin(w) / (2 * q), 10 ** (g / 40); r = 2 * np.sqrt(A) * al
    if k == 'pk': return [1 + al * A, -2 * c, 1 - al * A], [1 + al / A, -2 * c, 1 - al / A]
    if k == 'lp': return [(1 - c) / 2, 1 - c, (1 - c) / 2], [1 + al, -2 * c, 1 - al]
    return ([A * ((A + 1) + (A - 1) * c + r), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - r)],
            [(A + 1) - (A - 1) * c + r, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - r])


def response(filters, f, sr=SR):
    z = np.exp(-2j * np.pi * f / sr); h = np.ones_like(z)
    for x in filters:
        b, a = bq(*x, *((0,) if len(x) == 3 else ()), sr); h = h * np.polyval(b[::-1], z) / np.polyval(a[::-1], z)
    return 20 * np.log10(abs(h))


def heard(x):                       # как в 11-cln-listen.py: (1+z^-1)^2 обеих пар LPF сокращены
    for o, n in zip(OLD, HEARD):
        (bo, ao), (bn, an) = bq(*o), bq(*n)
        if o[0] == 'lp': bo, bn = bo[:1], bn[:1]
        x = lfilter(bn, an, lfilter(ao, bo, x, axis=0), axis=0)
    return x


def lufs(x): return pyln.Meter(SR).integrated_loudness(x)


def spec(x):
    m = x.mean(1); f = np.fft.rfftfreq(8192, 1 / SR); w = np.hanning(8192); acc = np.zeros(len(f)); n = 0
    for i in range(0, len(m) - 8192, 4096): acc += np.abs(np.fft.rfft(m[i:i + 8192] * w)) ** 2; n += 1
    return np.array([10 * np.log10(acc[(f >= b * 2 ** (-1 / 6)) & (f < b * 2 ** (1 / 6))].sum() / n + 1e-30) for b in TH])


def align(r, y):
    e = lambda x: np.sqrt(np.convolve(x.mean(1) ** 2, np.ones(48) / 48, 'same')); a, b = e(r), e(y); a, b = a - a.mean(), b - b.mean()
    n = len(a); c = fftconvolve(b, a[::-1]); m = 720; k = int(np.argmax(c[n - 1 - m:n + m])) - m
    return np.roll(y, -k, 0)


def rd(run, di, name): return sf.read(Path(run) / f'cln_{di}_{name}.wav', always_2d=True)[0]


mode = sys.argv[1]
if mode == 'curve':
    f = np.geomspace(80, 10000, 800); lo = f <= 6300
    for sr in (44100, 48000, 96000):
        d = response(NEW, f, sr) - response(HEARD, f); d -= d[lo].mean()
        print(f'{sr}: 80-6300 Гц max {abs(d[lo]).max():.2f} RMS {np.sqrt(np.mean(d[lo] ** 2)):.2f}; 6,3-10 кГц max {abs(d[~lo]).max():.2f} дБ')
elif mode == 'heard':
    print(f'{"":14s} dLU  RMS  max(80-6300) ' + ' '.join(f'{b:>5}' for b in TH))
    for di in ('A03', 'B02', 'A05'):
        for part in ('ampcab', 'full'):
            a, b = heard(rd(sys.argv[2], di, f'buzzrig_{part}')), rd(sys.argv[3], di, f'buzzrig_{part}'); old = rd(sys.argv[2], di, f'buzzrig_{part}')
            d = spec(b) - spec(a) - (lufs(b) - lufs(a)); j = d[:-1]
            print(f'{di} {part:7s} {lufs(b) - lufs(old):+5.2f} {np.sqrt(np.mean(j ** 2)):5.2f} {abs(j).max():5.2f}        ' + ' '.join(f'{v:+5.1f}' for v in d))
elif mode == 'old':
    base, cand, di, work = sys.argv[2:6]; work = Path(work); work.mkdir(parents=True)
    x, sr = sf.read(di, always_2d=True, dtype='float32'); seg = x[5 * sr:15 * sr]; ins = {}
    for rate in (44100, 48000, 96000):                 # другая частота только меняет метку
        ins[rate] = work / f'in{rate}.wav'; sf.write(ins[rate], seg, rate, subtype='FLOAT')
    on = ['--set', 'cabSecOn=1', '--set', 'cabAOn=1', '--set', 'cabBOn=1']
    cabs = {'Clean в A': ['--cab-preset', 'A=0'], 'Clean в B': ['--cab-preset', 'B=0'], 'Clean в A и B': ['--cab-preset', 'A=0', '--cab-preset', 'B=0']}
    jobs = [('проект', n, on + a, b, r) for n, a in cabs.items() for b, r in ((64, 48000), (512, 48000), (512, 44100), (4096, 96000))]
    jobs += [('проект', f'программа {n}', ['--program', str(n)], 512, 48000) for n in range(18)]
    jobs += [('проект', f'кабинеты {k}', on + ['--cab-preset', f'A={k}', '--cab-preset', f'B={k}'], 512, 48000) for k in (1, 2, 3)]
    jobs += [('новый экземпляр', f'кабинеты {k}', on + ['--cab-preset', f'A={k}', '--cab-preset', f'B={k}'], 512, 48000) for k in (1, 2, 3)]
    jobs += [('новый экземпляр', 'по умолчанию', [], b, r) for b, r in ((64, 48000), (512, 48000), (512, 44100), (512, 96000))]
    jobs += [('новый экземпляр', f'программа {n}', ['--program', str(n)], 512, 48000) for n in range(18)]
    jobs += [('новый экземпляр', n, on + a, 512, 48000) for n, a in cabs.items()]

    def one(job):
        i, (kind, name, args, block, rate) = job; io = ['--in', str(ins[rate]), '--quiet', '--block', str(block)]; got = []
        if kind == 'проект':
            f = work / f'{i}.xml'; subprocess.run([base, *io, *args, '--out', str(work / f'{i}.wav'), '--fixture-out', str(f)], check=True, capture_output=True)
            args = ['--fixture-in', str(f)]
        for k, exe in enumerate((base, cand)):
            o, q = work / f'{i}-{k}.wav', work / f'{i}-{k}.xml'
            subprocess.run([exe, *io, *args, '--out', str(o), '--fixture-out', str(q)], check=True, capture_output=True)
            got.append((sf.read(o, dtype='float32')[0].tobytes(), q.read_text() if kind == 'проект' else '')); o.unlink()
        return kind, name, block, rate, got[0] == got[1], got[0][0] == got[1][0]
    with ThreadPoolExecutor(3) as ex: res = list(ex.map(one, enumerate(jobs)))
    for kind in ('проект', 'новый экземпляр'):
        rows = [r for r in res if r[0] == kind]; print(f'{kind}: звук и сохранённое состояние прежние {sum(r[4] for r in rows)} из {len(rows)}')
        for r in rows:
            if not r[4]: print('   отличие:', *r[1:4], '' if not r[5] else '(только состояние)')
else:
    base, new, out = sys.argv[2], sys.argv[3], Path(sys.argv[4]); rnd = random.SystemRandom(); key = []
    for i, (di, t) in enumerate([('A05', 0), ('B02', 20), ('A03', 30)], 1):
        g, o, y = rd(base, di, 'gojira_full'), rd(base, di, 'buzzrig_full'), rd(new, di, 'buzzrig_full')
        n = min(map(len, (g, o, y))); s = slice(t * SR, min(n, (t + 28) * SR))
        v = {'Gojira X': g[s], 'BuzzRig, прежний кабинет': align(g[:n], o[:n])[s], 'BuzzRig, новый кабинет из сборки': align(g[:n], y[:n])[s]}
        lu = {k: lufs(x) for k, x in v.items()}
        pk = max(np.abs(x).max() * 10 ** ((-23 - lu[k]) / 20) for k, x in v.items()); tgt = -23 - max(0, 20 * np.log10(pk) + 1)
        names = list(v); rnd.shuffle(names); d = out / f'{i:02d}-{di}'; d.mkdir(parents=True, exist_ok=False)
        for L, k in zip('XYZ', names):
            z = v[k] * 10 ** ((tgt - lu[k]) / 20); sf.write(d / f'{L}.wav', z, SR, subtype='PCM_24')
            key.append([d.name, L, k, f'{tgt - lu[k]:+.2f}', f'{lufs(z):.2f}', f'{20 * np.log10(np.abs(z).max()):.1f}'])
        got = [float(r[4]) for r in key if r[0] == d.name]
        print(d.name, f'{n and (s.stop - s.start) / SR:.0f} с, разброс громкости {max(got) - min(got):.2f} LU, пик до {max(float(r[5]) for r in key if r[0] == d.name)} dBFS')
    with open(out / 'key.csv', 'x', newline='') as f: csv.writer(f).writerows([['folder', 'file', 'source', 'gain_db', 'lufs', 'peak_dbfs']] + key)
