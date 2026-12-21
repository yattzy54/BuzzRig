#!/usr/bin/env python3
"""09-hq-stop-di-eval · stage 2: tail windows of Gojira X vs engines on the 09-hq-stop-di event file.
Usage: 09-hq-stop-di-eval.py DI_DIR WORK_DIR NAME=PITCH_CLI [NAME=PITCH_CLI ...] [live=SPLICE_CLI]
CLI name starting with 'live' is run as splice_cli; others as pitch_cli (Balanced, formant 65, mix 100 are CLI defaults).
Criterion fixed BEFORE tails were read (09-hq-stop-di.py docstring + this): per event d = engine - ref tail power (dB) in 15-60 ms
after t (lag 0, CLI and REAPER both PDC-compensated). PASS for an engine if, for tier A+B together and for each st separately,
p90(d) <= +6 dB and share(d > +6 dB) <= 10 %. Also reported: 60-100, 100-200 ms and the level relative to the engine's own 50 ms before t."""
import json, math, struct, subprocess, sys
from pathlib import Path
SR = 48000; STS = (-12, -5, 7)
di, work = Path(sys.argv[1]), Path(sys.argv[2]); work.mkdir(parents=True, exist_ok=True)
engines = [a.split('=', 1) for a in sys.argv[3:]]
ev = json.load(open(di / 'events.json'))

def rdf(p):
    d = Path(p).read_bytes(); i = 12
    while i < len(d):
        cid = d[i:i + 4]; sz = struct.unpack('<I', d[i + 4:i + 8])[0]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', d[i + 8:i + 24])
        if cid == b'data': return list(struct.unpack('<%df' % (sz // 4), d[i + 8:i + 8 + sz])[0::fmt[1]])
        i += 8 + sz + (sz & 1)

def mk(y):
    ps = [0.0]
    for v in y: ps.append(ps[-1] + v * v)
    return lambda a, b: 10 * math.log10((ps[int(b)] - ps[int(a)]) / max(1, int(b) - int(a)) + 1e-20)
W = [('15-60', 15, 60), ('60-100', 60, 100), ('100-200', 100, 200)]
res = {}
for st in STS:
    outs = {'ref': rdf(di / f'ev_{st:+d}.wav')}
    for nm, exe in engines:
        o = work / f'{nm}_{st}.wav'
        subprocess.run([exe, str(di / 'mono_events.wav'), str(o), str(st)], check=True, capture_output=True)
        outs[nm] = rdf(o)
    for nm, y in outs.items():
        d = mk(y)
        res[(nm, st)] = [(d(e['pos'] - .05 * SR, e['pos']), [d(e['pos'] + SR * a / 1000, e['pos'] + SR * b / 1000) for _, a, b in W]) for e in ev]
def q(v, p):
    v = sorted(v); return v[min(len(v) - 1, int(p * len(v)))]
idx = {'all': list(range(len(ev))), 'A': [i for i, e in enumerate(ev) if e['tier'] == 'A'], 'B': [i for i, e in enumerate(ev) if e['tier'] == 'B']}
print('events', {k: len(v) for k, v in idx.items()})
print('\nref tail dBFS median/p90/max, per st, tier all'); 
for st in STS:
    print(f' st {st:+d}', ' | '.join(f'{n}: {q([res[("ref", st)][i][1][j] for i in idx["all"]], .5):6.1f} {q([res[("ref", st)][i][1][j] for i in idx["all"]], .9):6.1f} {max(res[("ref", st)][i][1][j] for i in idx["all"]):6.1f}' for j, (n, _, _) in enumerate(W)))
print('\nd = engine - ref (dB): median / p90 / max / share>6dB, N')
for nm, _ in engines:
    for tier in ('all', 'A', 'B'):
        for st in STS + ('all',):
            sts = STS if st == 'all' else (st,); cells = []
            for j in range(len(W)):
                d = [res[(nm, s)][i][1][j] - res[('ref', s)][i][1][j] for s in sts for i in idx[tier]]
                cells.append(f'{q(d,.5):+6.1f} {q(d,.9):+6.1f} {max(d):+6.1f} {100*sum(v>6 for v in d)/len(d):5.1f}% N{len(d)}')
            ok = ''
            if tier == 'all' and True:
                d = [res[(nm, s)][i][1][0] - res[('ref', s)][i][1][0] for s in sts for i in idx[tier]]
                ok = ' PASS' if q(d, .9) <= 6 and sum(v > 6 for v in d) / len(d) <= .1 else ' FAIL'
            print(f'{nm:8} {tier:3} st {str(st):>3} | ' + ' | '.join(cells) + ok)
print('\nper-event 15-60 ms (tier, di, t_src, pre dBFS | ref | engines...) st=-12/-5/+7 -> d per engine')
for i, e in enumerate(ev):
    row = f'{e["tier"]} {e["di"]} {e["t_src"]:7.2f} pre{e["pre_db"]:6.1f} |'
    for st in STS:
        r = res[('ref', st)][i][1][0]; row += f' ref{r:6.1f}'
        for nm, _ in engines: row += f' {nm}{res[(nm, st)][i][1][0] - r:+6.1f}'
        row += ' |'
    print(row)
json.dump({f'{k[0]}_{k[1]}': v for k, v in res.items()}, open(work / 'res.json', 'w'))
