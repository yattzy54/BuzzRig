#!/usr/bin/env python3
"""Amp/Cab level calibration vs Gojira X (SPEC-V2 §7 chains). Read-only for V2 and ab-verification data.

usage: amp_level.py BIN WORKDIR TAG
  * full   : our full chain (current mapping.csv via regress.map_case) vs reference full chain;
             «Педаль»: CLI has no automation -> full chain rendered at wowPedal 0 and 100 and spliced by the WOW envelope.
  * ampcab : Gojira effects-only render (REAPER, ab-verification/work/reaper/goj_fx_*) through OUR Amp+Cab
             vs reference full chain = pure Amp+Cab difference (low_rhythm, pedal, wide_rhythm).
Writes amp-level/metrics-TAG.csv (ΔLUFS, octave-band diffs after LUFS match)."""
import csv, sys
from pathlib import Path
import numpy as np, soundfile as sf

HERE = Path(__file__).resolve().parent
AB = HERE.parent / 'ab-verification'
sys.path.insert(0, str(AB))
import chains_ab as C  # noqa: E402

BIN, W, TAG = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
W.mkdir(parents=True, exist_ok=True)
C.BIN = BIN
OCT = [63, 125, 250, 500, 1000, 2000, 4000, 8000]


def oct_db(x):
    f = np.fft.rfftfreq(8192, 1 / C.SR); acc = np.zeros(len(f)); n = 0; w = np.hanning(8192)
    for i in range(0, len(x) - 8192, 4096):
        acc += np.abs(np.fft.rfft(x[i:i + 8192] * w)) ** 2; n += 1
    acc /= max(n, 1)
    return np.array([10 * np.log10(acc[(f >= b / 2 ** .5) & (f < b * 2 ** .5)].sum() + 1e-30) for b in OCT])


def envelope(auto, n):
    pts = [tuple(map(float, p.split(',')[:2])) for p in auto.split('|', 1)[1].split(';')]
    t = np.arange(n) / C.SR
    return np.interp(t, [p[0] for p in pts], [p[1] for p in pts])


def metrics(ref, cand):
    k, corr = C.lag_ms(ref, cand); cand = C.shift(cand, k)
    n = min(len(ref), len(cand)); ref, cand = ref[:n], cand[:n]
    lr, lc = C.lufs(ref), C.lufs(cand)
    g = 10 ** (-(lc - lr) / 20)
    bd = oct_db(cand.mean(1) * g) - oct_db(ref.mean(1))
    third = C.band_db(cand.mean(1) * g) - C.band_db(ref.mean(1))
    pk = 20 * np.log10(np.abs(cand).max() + 1e-12)
    return dict(lufs_ref=lr, lufs_cand=lc, d_lufs=lc - lr, spec_rms=float(np.sqrt(np.mean(third ** 2))),
                peak_cand_dbfs=pk, lag_ms=k / C.SR * 1000, corr=corr, **{f'oct_{b}': v for b, v in zip(OCT, bd)})


cases = C.load_cases()
rows = []
for c in cases:
    tag = f"{c['chain']}_{c['input']}"
    di = C.IN / f"DI_{c['input']}.wav"
    ref = C.load(c['ref_full'])
    ours = dict(c['ours'])
    fx, amp = C.split(ours)
    # full chain
    if c['chain'] == 'pedal':
        y = []
        for wp in (0, 100):
            p = dict(ours, wowPedal=wp); out = W / f'full_{tag}_wow{wp}.wav'
            C.br(di, out, p); y.append(C.load(out))
        n = min(len(y[0]), len(y[1])); a = envelope(c['automation'], n)[:, None]
        full = (1 - a) * y[0][:n] + a * y[1][:n]
        sf.write(W / f'full_{tag}.wav', full.astype(np.float32), C.SR, subtype='FLOAT')
    else:
        C.br(di, W / f'full_{tag}.wav', ours); full = C.load(W / f'full_{tag}.wav')
    rows.append(dict(chain=c['chain'], input=c['input'], variant='full', **metrics(ref, full)))
    # Gojira effects through our Amp+Cab
    gfx = C.REA / f'goj_fx_{tag}.wav'
    if c['chain'] in ('low_rhythm', 'pedal', 'wide_rhythm') and gfx.exists():
        out = W / f'ampcab_{tag}.wav'
        y = C.run_fixed(C.load(gfx), out, amp)
        rows.append(dict(chain=c['chain'], input=c['input'], variant='ampcab', **metrics(ref, y)))
    r = rows[-1] if rows[-1]['variant'] == 'ampcab' else None
    print(f"{tag:22s} full ΔLUFS {rows[-1 if r is None else -2]['d_lufs']:+6.2f}" + (f" | ampcab ΔLUFS {r['d_lufs']:+6.2f} spec {r['spec_rms']:.2f}" if r else ''), flush=True)

cols = list(rows[0].keys())
with open(HERE / f'metrics-{TAG}.csv', 'w', newline='') as f:
    w = csv.DictWriter(f, cols); w.writeheader()
    for r in rows:
        w.writerow({k: (f'{v:.2f}' if isinstance(v, float) else v) for k, v in r.items()})
