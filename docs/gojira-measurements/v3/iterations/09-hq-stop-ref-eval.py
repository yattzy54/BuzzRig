#!/usr/bin/env python3
"""09-hq-stop-ref evaluation. Usage: 09-hq-stop-ref-eval.py REF_DIR BASE_PITCH_CLI CAND_PITCH_CLI SPLICE_CLI WORK_DIR
REF_DIR = output of 09-hq-stop-ref.py. Renders ours (HQ base, HQ candidate, Live) on the same per-note files, aligns every
output to the input by the first sample above 2 % of the note peak (reference: PDC + unreported latency), then prints the tail
(dB re 0.7-0.99 s of the same note) in windows after the stop. Stdlib only."""
import math, struct, subprocess, sys, wave
from pathlib import Path
SR = 48000; LEAD = 1.5; F0S = (82.4, 110, 196); STS = (-12, -5, 7)
ref, bbase, bcand, bsplice, work = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], Path(sys.argv[5])
LAG0 = len(sys.argv) > 6 and sys.argv[6] == 'nolag'  # alternative: no per-case alignment (CLI/REAPER already compensate PDC)
ref = Path(ref); work.mkdir(parents=True, exist_ok=True)

def rd(p, ch=0):
    w = wave.open(str(p)) if True else None
    n = w.getnframes(); nc = w.getnchannels(); sw = w.getsampwidth(); b = w.readframes(n); w.close()
    if sw == 2: v = struct.unpack('<%dh' % (n * nc), b); return [x / 32768 for x in v[ch::nc]]
    if sw == 3: return [int.from_bytes(b[3 * (i * nc + ch):3 * (i * nc + ch) + 3], 'little', signed=True) / 8388608 for i in range(n)]
    return list(struct.unpack('<%df' % (n * nc), b))[ch::nc]

def rdf(p, ch=0):  # float WAV written by the capture script / REAPER (format 3)
    data = Path(p).read_bytes(); i = 12; fmt = None
    while i < len(data):
        cid = data[i:i + 4]; sz = struct.unpack('<I', data[i + 4:i + 8])[0]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', data[i + 8:i + 24])
        if cid == b'data':
            nc = fmt[1]; bits = fmt[5]; raw = data[i + 8:i + 8 + sz]
            if fmt[0] == 3 or bits == 32: v = struct.unpack('<%df' % (len(raw) // 4), raw)
            elif bits == 16: v = [x / 32768 for x in struct.unpack('<%dh' % (len(raw) // 2), raw)]
            else: v = [int.from_bytes(raw[k:k + 3], 'little', signed=True) / 8388608 for k in range(0, len(raw), 3)]
            return list(v[ch::nc])
        i += 8 + sz + (sz & 1)

def wrmono(p, x):
    d = struct.pack('<%df' % len(x), *x)
    Path(p).write_bytes(b'RIFF' + struct.pack('<I', 36 + len(d)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, 1, SR, SR * 4, 4, 32) + b'data' + struct.pack('<I', len(d)) + d)

def env(x, k=96):
    out = []; acc = 0.0
    for i, v in enumerate(x):
        acc += abs(v)
        if i >= k: acc -= abs(x[i - k])
        out.append(acc / k)
    return out

def onset(x, a, b):  # first sample in [a,b) with |x| > 2 % of the window peak (input notes start with a step, no fade-in)
    seg = x[a:b]; m = max(abs(v) for v in seg)
    return next(i for i, v in enumerate(seg) if abs(v) > 0.02 * m) + a

def db(y, a, b):
    a = int(a); b = int(b); return 10 * math.log10(sum(v * v for v in y[a:b]) / max(1, b - a) + 1e-20)

WIN = [('0-5', 0, 5), ('5-15', 5, 15), ('15-60', 15, 60), ('30-60', 30, 60), ('60-100', 60, 100), ('100-200', 100, 200)]
def tail(y, f0i, inp):
    t_in = int(SR * (1.0 + (LEAD if inp == 'seq' else 0) + (2.0 * f0i if inp == 'seq' else 0)))  # stop sample of the input
    return t_in

rows = {}
inputs = {f: rdf(ref / f'in_{f}.wav') for f in F0S}
for st in STS:
    outs = {}
    for rep in (1, 2):
        y = rdf(ref / f'tr_{st:+d}_r{rep}.wav')
        outs[f'ref{rep}'] = ('seq', y)
    for f in F0S:
        for tag, exe, args in (('hqbase', bbase, []), ('hqcand', bcand, []), ('live', bsplice, [])):
            o = work / f'{tag}_{f}_{st}.wav'
            subprocess.run([exe, str(ref / f'in_{f}.wav'), str(o), str(st)], check=True, capture_output=True)
            outs[f'{tag}_{f}'] = ('note', rdf(o))
    for fi, f in enumerate(F0S):
        for name, (kind, y) in outs.items():
            if kind == 'seq': base0 = int(SR * (LEAD + 2.0 * fi))
            elif name.endswith(f'_{f}'): base0 = 0
            else: continue
            if kind == 'seq' and False: continue
            x_on = onset(inputs[f], 0, int(0.3 * SR))
            y_on = onset(y, base0, base0 + int(0.3 * SR)) - base0
            lag = y_on - x_on
            if LAG0: lag = 0
            t_stop = base0 + int(SR * 1.0) + lag
            lev = db(y, base0 + int(SR * 0.7) + lag, base0 + int(SR * 0.99) + lag)
            r = [db(y, t_stop + SR * a / 1000, t_stop + SR * b / 1000) - lev for _, a, b in WIN]
            rows[(name.split('_')[0] if kind == 'note' else name, f, st)] = (lag, r)
keys = sorted({k[0] for k in rows})
print('engine f0 st lag(smp) | ' + ' '.join(f'{n:>8}' for n, _, _ in WIN))
for st in STS:
    for f in F0S:
        for k in keys:
            if (k, f, st) in rows:
                lag, r = rows[(k, f, st)]
                print(f'{k:7} {f:5} {st:+3d} {lag:6d}    | ' + ' '.join(f'{v:8.1f}' for v in r))
print('\nworst case (max over 9 cases) per engine and window:')
for k in keys:
    print(f'{k:7}', ' '.join(f'{max(rows[(k, f, st)][1][j] for f in F0S for st in STS):8.1f}' for j in range(len(WIN))))
print('\ncount of cases with 15-60 ms <= -30 dB:')
for k in keys:
    print(k, sum(rows[(k, f, st)][1][2] <= -30 for f in F0S for st in STS), '/9')
