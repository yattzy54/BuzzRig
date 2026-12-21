#!/usr/bin/env python3
"""09-hq-stop-di · stage 1: build stop-event segment file from all 8 real DI and capture Archetype Gojira X on it.
Usage (repo root): python3 09-hq-stop-di.py OUT_DIR
Pre-registered (before any tail was looked at; input-only detector):
  tier A (strict, as in 09-hq-stop-ref): 50 ms RMS before t >= -60 dBFS, next 10 blocks of 20 ms all <= pre-15 dB.
  tier B (relaxed, because strict gives N=8 < 30 on the whole corpus): next 5 blocks of 20 ms (100 ms) all <= pre-10 dB.
  Events closer than 300 ms are merged. Tier A events are a subset of tier B only if they also satisfy B; report A and B separately.
Segment = DI[t-0.6 s, t+0.5 s] (5 ms fade-in), 1.0 s digital silence between segments, 1.5 s lead. Same file for every engine.
Same REAPER state as 09-hq-stop-ref.py (only Pitch Section on, Transpose -12/-5/+7)."""
import csv, json, sys, subprocess, wave
from pathlib import Path
src = open(Path(__file__).with_name('09-hq-stop-ref.py')).read()
exec(src.split('def main():')[0].split('def sha(p):')[0] + 'def sha(p):\n    return hashlib.sha256(Path(p).read_bytes()).hexdigest()\n')
PRE, POST, GAP = 0.6, 0.5, 1.0
out = Path(sys.argv[1]).resolve(); out.mkdir(parents=True, exist_ok=True)

def load(p):
    w = wave.open(p); sr, ch, sw, n = w.getframerate(), w.getnchannels(), w.getsampwidth(), w.getnframes(); b = w.readframes(n); w.close()
    assert sr == SR and ch == 1 and sw == 3
    return [int.from_bytes(b[i:i + 3], 'little', signed=True) / 2 ** 23 for i in range(0, len(b), 3)]

def events(x, nb, dr):
    ps = [0.0]
    for v in x: ps.append(ps[-1] + v * v)
    d = lambda a, b: 10 * math.log10((ps[int(b)] - ps[int(a)]) / max(1, int(b) - int(a)) + 1e-20)
    ev = []; last = -10 ** 9; t = int(.05 * SR); h = int(.01 * SR)
    while t < len(x) - int(.5 * SR):
        pre = d(t - .05 * SR, t)
        if pre >= -60 and t - last > .3 * SR and all(d(t + k * .02 * SR, t + (k + 1) * .02 * SR) <= pre - dr for k in range(nb)):
            ev.append(t); last = t
        t += h
    return ev

rows = list(csv.reader(open('docs/archive/v2/runs/2026-12-19-v2/di-items.tsv'), delimiter='\t'))[1:]
seq = [0.0] * int(LEAD * SR); man = []
for r in rows:
    nm = r[1].split(' ')[0]; x = load(r[2])
    A = set(events(x, 10, 15)); B = events(x, 5, 10)
    for t in sorted(A | set(B)):
        a = t - int(PRE * SR)
        if a < 0: continue
        seg = x[a:t + int(POST * SR)]; fi = int(.005 * SR)
        for i in range(fi): seg[i] *= i / fi
        man.append({'di': nm, 't_src': t / SR, 'tier': 'A' if t in A else 'B', 'pos': len(seq) + int(PRE * SR), 'pre_db': 10 * math.log10(sum(v * v for v in x[t - int(.05 * SR):t]) / int(.05 * SR) + 1e-20)})
        seq += seg + [0.0] * int(GAP * SR)
seq += [0.0] * int(0.5 * SR)
json.dump(man, open(out / 'events.json', 'w'), indent=1)
print('events', len(man), 'A', sum(m['tier'] == 'A' for m in man), 'B', sum(m['tier'] == 'B' for m in man), 'dur', len(seq) / SR, flush=True)
DUR = len(seq) / SR
mono = out / 'mono_events.wav'; wr(mono, [seq]); inp = out / 'in_events.wav'; wr(inp, [seq, seq])
base = params()
for st in STS:
    state = {i: v[0] for i, v in base.items()}
    for i in OFF: state[i] = 0
    state[0] = state[1] = 0.5
    state.update({16: 1, 7: 1, 4: (st + 12) / 24})
    proj, wav = out / f'ev_{st:+d}.rpp', out / f'ev_{st:+d}.wav'
    proj.write_text(rpp(inp, wav, state, base).replace(f'RENDER_RANGE 1 0 {globals()["DUR"]:.3f}', f'RENDER_RANGE 1 0 {DUR:.3f}').replace(f'LENGTH {globals()["DUR"]:.3f}', f'LENGTH {DUR:.3f}'))
    for attempt in (1, 2, 3):
        wav.unlink(missing_ok=True)
        subprocess.run([REAPER, '-newinst', '-nosplash', '-renderproject', str(proj)], capture_output=True, text=True, timeout=900)
        if wav.exists(): break
    if not wav.exists(): sys.exit(f'render failed {st}')
    print(st, 'ok', sha(wav)[:12], flush=True)
print('input_sha256', sha(inp))
