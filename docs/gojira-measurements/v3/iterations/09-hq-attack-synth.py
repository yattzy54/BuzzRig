#!/usr/bin/env python3
"""09-hq-attack: known-answer check of the classifier in 09-hq-attack-all.py.
Usage: 09-hq-attack-synth.py WORKDIR            synthetic plucks
       09-hq-attack-synth.py WORKDIR V2RUN_DIR  also damage the real candidates written by `09-hq-attack-all.py run`"""
import sys, array, csv, importlib.util, math, random, struct
from pathlib import Path

sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location('hqa', Path(__file__).resolve().with_name('09-hq-attack-all.py'))
hqa = importlib.util.module_from_spec(spec); spec.loader.exec_module(hqa)
W = Path(sys.argv[1]).resolve()
rg = hqa.load_regress(W)
SR = 48000


def wav(name, notes):
    """notes: (start_s, amplitude). Each note = 200/1400/3100 Hz partials, 1.5 ms attack, tau 90 ms."""
    random.seed(1)
    n = SR * 4
    x = [1e-4 * random.uniform(-1, 1) for _ in range(n)]
    for t0, a in notes:
        s = int(round(t0 * SR))
        for i in range(s, n):
            t = (i - s) / SR
            if t > 1.0: break
            e = a * min(1.0, t / 0.0015) * math.exp(-t / 0.09)
            x[i] += e * sum(k * math.sin(2 * math.pi * f * t) for f, k in ((200, .6), (1400, .3), (3100, .2)))
    p = W / f'synth-{name}.wav'
    raw = array.array('f', x).tobytes()
    p.write_bytes(struct.pack('<4sI4s4sIHHIIHH4sI', b'RIFF', 36 + len(raw), b'WAVE', b'fmt ', 16, 3, 1, SR, SR * 4, 4, 32,
                              b'data', len(raw)) + raw)
    return rg.di_features(str(p))['bb_db']


def verdict(bi, br, bc, o, med_ref=0.0, med_cand=0.0):
    m = hqa.measure(bi, br, bc, o)
    m['def_ref'], m['def_cand'] = med_ref - m['g_ref'], med_cand - m['g_cand']
    return hqa.classify(m), m


times = [0.5, 1.0, 1.5, 2.0, 2.5]
clean = [(t, .3) for t in times]
# (name, candidate notes, input notes, expected class of the attack at 1.5 s)
legato = clean[:2] + [(1.44, .3), (1.5, .12)] + clean[3:]
cases = [('clean', clean, clean, 'window'),
         ('early8', [(t - .008, a) for t, a in clean], clean, 'window'),
         ('late5', clean[:2] + [(1.505, .3)] + clean[3:], clean, 'window'),
         ('late10', clean[:2] + [(1.510, .3)] + clean[3:], clean, 'defect/late'),
         ('late20', clean[:2] + [(1.520, .3)] + clean[3:], clean, 'defect/late'),
         ('removed', clean[:2] + clean[3:], clean, 'defect/level'),
         ('minus9dB', clean[:2] + [(1.5, .3 * 10 ** (-9 / 20))] + clean[3:], clean, 'defect/level'),
         ('legato-clean', legato, legato, 'weak contrast')]
ok = 0
for name, cn, inn, want in cases:
    bi, bc = wav(name + '-in', inn), wav(name, cn)
    got, m = verdict(bi, bi, bc, 1500 - 1)
    ok += got == want
    print(f"synth {name:13s} expect {want:14s} got {got:14s} in_rise {m['in_rise']:.1f} lag "
          f"{'-' if m['lag_cand'] is None else round(m['lag_cand'], 2)} deficit {m['def_cand']:.1f}")
print(f'synth {ok}/{len(cases)}')

if len(sys.argv) > 2:
    v2 = Path(sys.argv[2])
    tot, hit = {}, {}
    for f in sorted(W.glob('tr_*.csv')):
        case = f.stem
        bi, br, bc = (rg.di_features(str(p))['bb_db'] for p in
                      (W / f'{case}-in.wav', v2 / f'raw/reference/{case}.wav', W / f'{case}.wav'))
        rows = list(csv.DictReader(open(f)))
        for r in rows:
            # only attacks with a clear input step and an unflagged candidate can carry a known damage
            if r['cls'] != 'window' or float(r['in_rise']) < hqa.WEAK_DB or not r['lag_cand']:
                continue
            o = int(r['t_ms'])
            gap = lambda s: float(r[f'def_{s}'])
            med = {s: gap(s) + max(x[max(o - 15, 0):o + 45]) - max(bi[o:o + 30]) for s, x in (('ref', br), ('cand', bc))}
            a, b = o - 15, o + 70
            floor = bc[a - 1]
            damaged = {'late10': bc[:a] + [floor] * 10 + bc[a:b - 10] + bc[b:],
                       'removed': bc[:a] + [floor - .05 * i for i in range(b - a)] + bc[b:]}
            for name, x in damaged.items():
                got = verdict(bi, br, x, o, med['ref'], med['cand'])[0]
                tot[name] = tot.get(name, 0) + 1
                hit[name] = hit.get(name, 0) + got.startswith('defect')
    for name in tot:
        print(f'real-signal {name}: flagged as defect {hit[name]}/{tot[name]}')
