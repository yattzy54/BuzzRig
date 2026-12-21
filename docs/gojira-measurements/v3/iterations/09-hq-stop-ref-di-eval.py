#!/usr/bin/env python3
"""09-hq-stop-ref-di-eval · hard-stop tails of Gojira X, HQ base, HQ candidate and Live on real DI.
Usage: 09-hq-stop-ref-di-eval.py REFDI_DIR BASE_PITCH_CLI CAND_PITCH_CLI SPLICE_CLI WORK_DIR
Stop events are found in the input DI (before any processing): 50 ms RMS before t >= -60 dBFS and the following 200 ms
(20 ms blocks, first block included) all <= pre - 15 dB (first try, -50/-25, found 0 events on all three DI; relaxed on the input alone, no tail was looked at); events closer than 300 ms are merged (first kept). Pre-registered
before looking at the tails. Output tail windows (ms after t, lag 0 for all engines: CLI and REAPER PDC compensate) are
reported as absolute dBFS and as dB re the engine's own 50 ms before t. Stdlib only."""
import math, struct, subprocess, sys, wave
from pathlib import Path
SR = 48000; LEAD = 1.5; STS = (-12, -5, 7)
refdi, bbase, bcand, bsplice, work = Path(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4], Path(sys.argv[5]); work.mkdir(parents=True, exist_ok=True)

def rdf(p, ch=0):
    d = Path(p).read_bytes(); i = 12
    while i < len(d):
        cid = d[i:i + 4]; sz = struct.unpack('<I', d[i + 4:i + 8])[0]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', d[i + 8:i + 24])
        if cid == b'data': return list(struct.unpack('<%df' % (sz // 4), d[i + 8:i + 8 + sz])[ch::fmt[1]])
        i += 8 + sz + (sz & 1)

def db(y, a, b):
    a = int(a); b = int(b); s = y[a:b]
    return 10 * math.log10(sum(v * v for v in s) / max(1, len(s)) + 1e-20)

def stops(x):
    out = []; last = -10 ** 9; h = int(0.01 * SR); n = len(x)
    t = int(0.05 * SR)
    while t < n - int(0.2 * SR):
        pre = db(x, t - 0.05 * SR, t)
        if pre >= -60 and t - last > 0.3 * SR and all(db(x, t + k * 0.02 * SR, t + (k + 1) * 0.02 * SR) <= pre - 15 for k in range(10)):
            out.append(t); last = t
        t += h
    return out

W = [('15-60', 15, 60), ('60-100', 60, 100), ('100-200', 100, 200)]
res = {}
for name in ('A01', 'A02', 'B02'):
    x = rdf(refdi / f'mono_{name}.wav'); ev = stops(x); print(name, 'stops:', len(ev), flush=True)
    for st in STS:
        outs = {'ref': rdf(refdi / f'{name}_{st:+d}.wav')[int(LEAD * SR):]}
        for tag, exe in (('hqbase', bbase), ('hqcand', bcand), ('live', bsplice)):
            o = work / f'{tag}_{name}_{st}.wav'
            subprocess.run([exe, str(refdi / f'mono_{name}.wav'), str(o), str(st)], check=True, capture_output=True)
            outs[tag] = rdf(o)
        for tag, y in outs.items():
            res[(tag, name, st)] = [(db(y, t - 0.05 * SR, t), [db(y, t + SR * a / 1000, t + SR * b / 1000) for _, a, b in W]) for t in ev]
def q(v, p):
    v = sorted(v); return v[min(len(v) - 1, int(p * len(v)))]
print('\nabsolute tail level dBFS (median / p90 / max over stops), and delta engine - ref per stop (median / p90 / max)')
print('engine  DI  st  N | ' + ' | '.join(f'{n:^34}' for n, _, _ in W))
for name in ('A01', 'A02', 'B02'):
    for st in STS:
        for tag in ('ref', 'hqbase', 'hqcand', 'live'):
            r = res[(tag, name, st)]; rr = res[('ref', name, st)]; cells = []
            if not r: continue
            for j in range(len(W)):
                a = [v[1][j] for v in r]
                if tag == 'ref': cells.append(f'{q(a,.5):6.1f} {q(a,.9):6.1f} {max(a):6.1f}' + ' ' * 14)
                else:
                    d = [v[1][j] - w[1][j] for v, w in zip(r, rr)]
                    cells.append(f'{q(a,.5):6.1f} {q(a,.9):6.1f} {max(a):6.1f}  d {q(d,.5):+5.1f} {q(d,.9):+5.1f} {max(d):+5.1f}')
            print(f'{tag:7} {name} {st:+3d} {len(r):2d} | ' + ' | '.join(cells))
print('\naggregate over all DI x st x stops: share of stops where engine tail > ref tail + 6 dB, per window')
for tag in ('hqbase', 'hqcand', 'live'):
    c = []
    for j in range(len(W)):
        tot = 0; bad = 0
        for name in ('A01', 'A02', 'B02'):
            for st in STS:
                for v, w in zip(res[(tag, name, st)], res[('ref', name, st)]):
                    tot += 1; bad += v[1][j] > w[1][j] + 6
        c.append(f'{100 * bad / max(1, tot):5.1f}% ({bad}/{tot})')
    print(f'{tag:7}', ' | '.join(c))
