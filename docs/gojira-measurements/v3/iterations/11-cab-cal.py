#!/usr/bin/env python3
"""11-cab-cal: уровни и нагрузка DYNAMICS на входе CAB.
Режим effect описан у функции ниже.
levels <render> <DI> <workdir> <nam_dir> : встроенные усилители и все модели, NORM вкл/выкл, DI -12/0/+12 дБ.
Вход CAB = рендер с --all-off, секция AMP, CAB выключен. Нагрузка считается по формуле CabDynamics."""
import glob, hashlib, json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter

SCALE = 0.46

def load_of(x):
    """CabDynamics::excite(), x: [n, 2] на 48 кГц."""
    peak = np.abs(x).max(axis=1) * SCALE
    a, r = -np.expm1(-1 / (48000 * 0.006)), -np.expm1(-1 / (48000 * 0.095))
    env, out = 0.0, np.empty(len(peak))
    for i, p in enumerate(peak.tolist()):
        env += (a if p > env else r) * (p - env)
        e = max(0.0, env - 0.012)
        out[i] = e / (e + 0.085)
    return out

def db(v): return 20 * np.log10(max(float(v), 1e-12))

def one(render, di, work, tag, args):
    out = os.path.join(work, tag + '.wav')
    subprocess.run([render, '--in', di, '--out', out, '--all-off', '--set', 'ampSecOn=on', '--set', 'outputGain=-24',
                    '--quiet'] + args, check=True, capture_output=True)
    _, x = wavfile.read(out)
    os.remove(out)
    x = x.astype(float) * 10 ** (24 / 20)
    L = load_of(x)
    return dict(rms=db(np.sqrt(np.mean(x ** 2))), peak=db(np.abs(x).max()), mean=float(L.mean()),
                p50=float(np.percentile(L, 50)), p95=float(np.percentile(L, 95)), max=float(L.max()))

def levels(render, di, work, nam_dir):
    os.makedirs(work, exist_ok=True)
    rate, d = wavfile.read(di)
    d = d.astype(np.float32) / (32768.0 if d.dtype == np.int16 else 1.0)
    assert rate == 48000
    short = os.path.join(work, 'di.wav')
    wavfile.write(short, rate, d[:rate * 10])
    print('DI SHA-256', hashlib.sha256(open(di, 'rb').read()).hexdigest(), 'render', hashlib.sha256(open(render, 'rb').read()).hexdigest()[:16])
    jobs = []
    for lvl in (-12, 0, 12):
        for ch in range(4):
            jobs.append((('built-in', ch, 'on', lvl), ['--set', f'ampChannel={ch}', '--set', 'ampUseNam=off', '--set', f'inputGain={lvl}']))
        for f in sorted(glob.glob(os.path.join(nam_dir, '**', '*.nam'), recursive=True)):
            if os.path.basename(f).startswith('._'):
                continue
            meta = json.load(open(f)).get('metadata') or {}
            for norm in ('on', 'off'):
                jobs.append((('nam', os.path.basename(f), norm, lvl, meta.get('loudness')),
                             ['--nam', '1=' + f, '--set', 'ampChannel=1', '--set', f'ampNormNam={norm}', '--set', f'inputGain={lvl}']))
    with ThreadPoolExecutor(5) as pool:
        res = list(pool.map(lambda j: (j[1][0], one(render, short, work, f'r{j[0]}', j[1][1])), enumerate(jobs)))
    os.remove(short)
    json.dump(res, open(os.path.join(work, 'levels.json'), 'w'))
    print('| Группа | NORM | DI, дБ | n | RMS, dBFS (мин / мед / макс) | пик, макс | нагрузка средняя | p95 нагрузки |')
    print('|---|---|---|---|---|---|---|---|')
    def three(rows, k, f='{:.2f}'):
        v = [r[k] for r in rows]
        return ' / '.join(f.format(q) for q in (min(v), np.median(v), max(v)))
    for kind in ('built-in', 'nam'):
        for norm in ('on', 'off'):
            for lvl in (-12, 0, 12):
                rows = [r for k, r in res if k[0] == kind and k[2] == norm and k[3] == lvl]
                if rows:
                    print(f"| {kind} | {norm} | {lvl:+d} | {len(rows)} | {three(rows, 'rms', '{:.1f}')} | {max(r['peak'] for r in rows):.1f} | {three(rows, 'mean')} | {three(rows, 'p95')} |")

# effect <base> <new> <DI> <workdir> <nam_dir> : полный тракт с CAB, DYNAMICS 0/30/60/100 %, база против кандидата.
MODELS = ['MZERO-DRIVE', 'RHYTHM #2', '73 Twin N555', 'Low_Gain_V1']

def effect(base, new, di, work, nam_dir):
    os.makedirs(work, exist_ok=True)
    _, d = wavfile.read(di)
    d = d.astype(np.float32) / (32768.0 if d.dtype == np.int16 else 1.0)
    short = os.path.join(work, 'di.wav')
    wavfile.write(short, 48000, d[:48000 * 10])
    files = [f for m in MODELS for f in glob.glob(os.path.join(nam_dir, '**', f'*{m}*.nam'), recursive=True)
             if not os.path.basename(f).startswith('._')][:len(MODELS)]
    sources = [(f'built-in {c}', 'on', ['--set', f'ampChannel={c}', '--set', 'ampUseNam=off']) for c in range(4)]
    for f in files:
        loud = (json.load(open(f)).get('metadata') or {}).get('loudness')
        name = f'{os.path.basename(f)[-28:-4]} ({loud:.1f})'
        sources += [(name, n, ['--nam', '1=' + f, '--set', 'ampChannel=1', '--set', f'ampNormNam={n}']) for n in ('on', 'off')]

    def render(exe, tag, args):
        out = os.path.join(work, tag + '.wav')
        subprocess.run([exe, '--in', short, '--out', out, '--all-off', '--set', 'ampSecOn=on', '--set', 'cabSecOn=on',
                        '--set', 'outputGain=-24', '--quiet'] + args, check=True, capture_output=True)
        _, x = wavfile.read(out)
        os.remove(out)
        return x.astype(float)

    def case(j):
        i, (name, norm, args), lvl = j
        row = dict(name=name, norm=norm, lvl=lvl)
        common = args + ['--set', f'inputGain={lvl}']
        dry = None
        for a in (0, 30, 60, 100):
            y = {k: render(e, f'{i}{lvl}{k}{a}', common + ['--set', f'cabDynamics={a}']) for k, e in (('b', base), ('n', new))}
            row[f'same{a}'] = bool(np.array_equal(y['b'], y['n']))
            if a == 0:
                dry = y
                continue
            for k in y:
                rms = lambda v: db(np.sqrt(np.mean(v ** 2)))
                row[f'{k}{a}'] = (rms(y[k]) - rms(dry[k]), db(np.abs(y[k]).max()) - db(np.abs(dry[k]).max()),
                                  rms(y[k] - dry[k]) - rms(dry[k]))
        return row

    jobs = [(i, s, lvl) for i, s in enumerate(sources) for lvl in (-12, 0, 12)]
    with ThreadPoolExecutor(5) as pool:
        rows = list(pool.map(case, jobs))
    os.remove(short)
    print('Изменение RMS против 0 %, дБ: 30 / 60 / 100 %; в скобках пик и разность с 0 % (дБ к сигналу) при 100 %.')
    print('| Источник (loudness) | NORM | DI, дБ | база | кандидат | WAV равны |')
    print('|---|---|---|---|---|---|')
    for r in rows:
        cell = lambda k: ' / '.join(f"{r[k + str(a)][0]:+.2f}" for a in (30, 60, 100)) + f" ({r[k + '100'][1]:+.1f}, {r[k + '100'][2]:.0f})"
        same = ''.join('=' if r[f'same{a}'] else '≠' for a in (0, 30, 60, 100))
        print(f"| {r['name']} | {r['norm']} | {r['lvl']:+d} | {cell('b')} | {cell('n')} | {same} |")

if __name__ == '__main__':
    dict(levels=levels, effect=effect)[sys.argv[1]](*sys.argv[2:])
