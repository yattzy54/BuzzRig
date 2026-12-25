"""24-amp-levels: stereo LUFS-I, peaks in front of the output protection and true peak of every factory program.

python3 24-amp-levels.py BUZZRIG_RENDER WORK OUT.json [options]        needs numpy, scipy; 5 renders at once
  --programs 0,1,..   default: all
  --sets std,ind      std: A01 A04 B01 B02, 5-20 s, as recorded. ind: 11 MULTITRACKS DI, loudest 8 s, peak -6 dBFS
  --boost 0,1         0: the program as it is; 1: BOOST pressed
  --set id=value      extra parameters for every render (to try variants)
  --models            programs 7, 8, 32, 33 with the owner's NAM models and IR (default: empty slots)
python3 24-amp-levels.py --table BASE.json NEW.json                    markdown table base -> candidate

LUFS-I is BS.1770 with the energies of BOTH outputs summed (as 11-amp-review), mean over the DI of a set.
Every render runs at outputGain -18 dB, so softClip (knee 0.89) is never reached; the +18 dB are given back in the
numbers ("pre" = in front of the protection) and softClip, which has no memory, is applied here ("post").
The model LIMITER is off (default); "lim" is how far "pre" goes above its default ceiling of -1 dBFS.
Needs the local DI and models of the owner; nothing of them is written into the repository.
"""
import argparse, hashlib, json, os, subprocess, sys, threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter, resample_poly

MAIN = '/Volumes/yattzy/ReaperProjects/Pitch/'
STD = {d: MAIN + f'docs/archive/v2/ab-verification/work/in/DI_{d}.wav' for d in ('A01', 'A04', 'B01', 'B02')}
M = '/Volumes/yattzy/MULTITRACKS/'
IND = {
    'Immortal': 'NailtheMix_August2025_ImmortalDisfigurement_44k24b/20 - GTR DI L.wav',
    'Reflections': 'NailtheMix_August2025_Reflections_44k24b/20 - GTR DI L.wav',
    'Spiritbox20': 'NailtheMix_November2020_Spiritbox_44k24b_161bpm/09 GTR L DI.wav',
    'AlphaWolf': 'NailtheMix_December2025_AlphaWolf_44k24b/049 RHYTHM L DI.wav',
    'Polaris': 'NailtheMix_December2024_Polaris_44k24b_180bpm/48 L DI.wav',
    'Oceano': 'NailtheMix_December2022_Oceano_44k24b/36 gtr rthm a DI.wav',
    'LeftToSuffer': 'NailtheMix_June2023_LeftToSuffer_44k24b/16 Rtm Gtr DI.wav',
    'Architects': 'NailtheMix_June2017_Architects_44k24b/17 GTR DI.1.wav',
    'Loathe': 'Nail The Mix George Lever & Loathe TUTORiAL/19 Rhy DI Left.wav',
    'Spiritbox22': 'NailtheMix_February2022_Spiritbox_44k24b/10 GT RHY DI L.wav',
    'RobertJon': 'Robert Jon And The Wreck - Good Lovin Multitracks/Audio Files/47_GTR1 DI_01.wav',
}
NAM = '/Volumes/yattzy/NAM_2/'
IR = '/Volumes/yattzy/IpmulseResponse/BT-412-ORNG-PPC-G12M/48 kHz/57/412-ORNG-PPC-G12M_57_A_01_ON-AXIS.wav'
SR, KNEE, OUT_DB = 48000, 0.89, -18.0
KW = [([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, .73248077421585]),
      ([1, -2, 1], [1, -1.99004745483398, .99007225036621])]


def read(path):
    sr, x = wavfile.read(path)
    x = x.astype(np.float64) / (1 if x.dtype.kind == 'f' else np.iinfo(x.dtype).max)
    return sr, x


def lufs(y):  # BS.1770-4 integrated, stereo: the energies of the channels are summed
    z = 0
    for c in range(y.shape[1]):
        v = y[:, c]
        for b, a in KW:
            v = lfilter(b, a, v)
        step = SR // 10
        cs = np.concatenate([[0], np.cumsum(v * v)])
        at = np.arange(0, len(v) - 4 * step + 1, step)
        z = z + (cs[at + 4 * step] - cs[at]) / (4 * step)
    lk = -.691 + 10 * np.log10(z + 1e-20)
    gate = lk > -70
    return float(-.691 + 10 * np.log10(z[gate & (lk > -.691 + 10 * np.log10(z[gate].mean()) - 10)].mean()))


def db(x):
    return float(20 * np.log10(x + 1e-12))


def soft_clip(x):  # BuzzRigProcessor.cpp
    a = np.abs(x)
    return np.where(a <= KNEE, x, np.copysign(KNEE + (1 - KNEE) * np.tanh((a - KNEE) / (1 - KNEE)), x))


def inputs(work, sets):
    """name -> (set, wav of the fragment); a fragment is made once."""
    out = {}
    for s in sets:
        for name, path in (STD if s == 'std' else IND).items():
            f = work / f'in-{name}.wav'
            if not f.exists():
                sr, x = read(path if s == 'std' else M + path)
                x = x if x.ndim == 1 else x[:, 0]
                if s == 'std':
                    x = x[5 * sr:20 * sr]
                if sr != SR:
                    x = resample_poly(x, 160, 147)
                    assert sr == 44100
                if s == 'ind':  # the loudest 8 s, 5 ms fades, peak -6 dBFS
                    step = SR // 10
                    e = np.add.reduceat(x * x, np.arange(0, len(x), step))
                    i = int(np.convolve(e, np.ones(80), 'valid').argmax()) * step
                    x = x[i:i + 8 * SR].copy()
                    n = SR // 200
                    x[:n] *= np.linspace(0, 1, n)
                    x[-n:] *= np.linspace(1, 0, n)
                    x *= 10 ** (-6 / 20) / np.abs(x).max()
                wavfile.write(f, SR, x.astype(np.float32))
            out[name] = (s, f)
    return out


def model_args(program):
    channel, model, ir = {7: (2, 'VA S100 OD G5 (B6 M3 T6 P6 D5).nam', False),
                          8: (3, 'MESA DUAL RECTIFIER 2025/3. MESA DUAL RECTIFIER 2025 _ RHYTHM #3.nam', True),
                          32: (0, '1973 Fender Twin Reverb/*N676*', False),
                          33: (2, 'VA S100 OD G5 (B6 M3 T6 P6 D5).nam', True)}[program]
    path = sorted(Path(NAM).glob(model))[0] if '*' in model else Path(NAM + model)
    return ['--nam', f'{channel}={path}'] + (['--ir', f'A={IR}'] if ir else [])


def render(render_bin, work, job):
    program, name, path, boost, extra = job
    o = work / f'o-{os.getpid()}-{threading.get_ident()}-{program}-{name}-{boost}.wav'
    args = [render_bin, '--in', str(path), '--out', str(o), '--program', str(program), '--block', '512', '--compensate-latency',
            '--quiet', '--set', f'outputGain={OUT_DB}', *extra] + (['--set', 'boostOn=1'] if boost else [])
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f'{program} {name}: {r.stderr[-600:]}')
    sr, y = read(o)
    o.unlink()
    assert sr == SR and y.ndim == 2
    pre = y * 10 ** (-OUT_DB / 20)
    post = soft_clip(pre)
    return {'lufs': lufs(post), 'pre': db(np.abs(pre).max()), 'post': db(np.abs(post).max()),
            'tp': db(np.abs(resample_poly(post, 4, 1, axis=0)).max()), 'tppre': db(np.abs(resample_poly(pre, 4, 1, axis=0)).max()),
            'over': int((np.abs(pre) > KNEE).sum()), 'lim': max(0.0, db(np.abs(pre).max()) + 1.0)}


def summary(rows):
    return {'lufs': float(np.mean([r['lufs'] for r in rows.values()])), 'over': sum(r['over'] for r in rows.values()),
            **{k: max(r[k] for r in rows.values()) for k in ('pre', 'post', 'tp', 'tppre', 'lim')}, 'di': rows}


def table(base, new):
    a, b = json.load(open(base)), json.load(open(new))
    keys = [k for k in a['results'] if k in b['results']]
    for cond in sorted({c for k in keys for c in a['results'][k]}):
        print(f'\n### {cond}\n\n| № | Программа | LUFS-I | Δ | пик до защиты, dBFS | dBTP | отсчётов > 0,89 | LIMITER, дБ |')
        print('|---:|---|---:|---:|---:|---:|---:|---:|')
        for k in keys:
            if cond not in a['results'][k] or cond not in b['results'][k]:
                continue
            x, y = a['results'][k][cond], b['results'][k][cond]
            print(f"| {k} | {b['names'][k]} | {x['lufs']:.2f} → {y['lufs']:.2f} | {y['lufs'] - x['lufs']:+.2f} | {x['pre']:.2f} → {y['pre']:.2f} "
                  f"| {x['tp']:.2f} → {y['tp']:.2f} | {x['over']} → {y['over']} | {x['lim']:.2f} → {y['lim']:.2f} |")


def main():
    if sys.argv[1] == '--table':
        return table(*sys.argv[2:4])
    ap = argparse.ArgumentParser()
    ap.add_argument('render'); ap.add_argument('work', type=Path); ap.add_argument('out')
    ap.add_argument('--programs'); ap.add_argument('--sets', default='std,ind'); ap.add_argument('--boost', default='0,1')
    ap.add_argument('--models', action='store_true'); ap.add_argument('--jobs', type=int, default=5)
    ap.add_argument('--set', action='append', default=[])
    a = ap.parse_args()
    a.work.mkdir(parents=True, exist_ok=True)
    src = (Path(__file__).parents[4] / 'src/buzzrig/BuzzRigProcessor.cpp').read_text()
    import re
    names = re.findall(r'\n        \{"([^"]+)", G::', src)
    programs = [int(p) for p in a.programs.split(',')] if a.programs else ([7, 8, 32, 33] if a.models else list(range(len(names))))
    di = inputs(a.work, a.sets.split(','))
    boosts = [int(v) for v in a.boost.split(',')]
    jobs = [(p, n, f, bo, (model_args(p) if a.models else []) + [x for v in a.set for x in ('--set', v)]) for p in programs for bo in boosts for n, (_, f) in di.items()]
    with ThreadPoolExecutor(a.jobs) as ex:
        done = list(ex.map(lambda j: render(a.render, a.work, j), jobs))
    results = {}
    for (p, n, _, bo, _), r in zip(jobs, done):
        cond = di[n][0] + ('+boost' if bo else '')
        results.setdefault(str(p), {}).setdefault(cond, {})[n] = r
    results = {p: {c: summary(rows) for c, rows in conds.items()} for p, conds in results.items()}
    sha = {n: hashlib.sha256(Path(STD[n] if s == 'std' else M + IND[n]).read_bytes()).hexdigest()[:12] for n, (s, _) in di.items()}
    json.dump({'names': {str(p): names[p] for p in programs}, 'sha256': sha, 'results': results}, open(a.out, 'w'), ensure_ascii=False)
    for p in programs:
        print(p, names[p], ' | '.join(f"{c} {v['lufs']:.2f} pre {v['pre']:.2f} over {v['over']}" for c, v in results[str(p)].items()))


if __name__ == '__main__':
    main()
