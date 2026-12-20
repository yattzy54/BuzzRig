#!/usr/bin/env python3
"""Пять контрольных цепочек: ΔLUFS и 1/3-окт. разница против Gojira X (метод amp-level/amp_level.py) + вариант ampcab.
Read-only для V2 и ab-verification.

usage: chain_eval.py BIN WORKDIR TAG [--hot-cab] [--only chain,...] [--set id=v ...]
  По умолчанию (с 20.12, fixes/pedal-rust-cab.md) Cab A/B = встроенный пресет по Gojira «Cab Type» (58 → mapping.csv
  `_cab_preset` → regress.map_case → `--cab-preset`): CLN/RST/HOT = пресет 0/1/2.
  --hot-cab : старое поведение — Cab по умолчанию (Hot, пресет 2) во всех цепочках. --cab-map принимается и ничего не меняет.
Пишет pedal-lows/metrics-TAG.csv: d_lufs, spec_rms, oct_*, t_* (1/3 окт. 63 Гц…8 кГц после LUFS-выравнивания).
"""
import csv, sys
from pathlib import Path
import numpy as np, soundfile as sf

HERE = Path(__file__).resolve().parent
AB = HERE.parent / 'ab-verification'
sys.path.insert(0, str(AB))
import chains_ab as C  # noqa: E402

args = sys.argv[1:]
BIN, W, TAG = Path(args[0]), Path(args[1]), args[2]
rest = args[3:]
HOT_CAB = '--hot-cab' in rest
ONLY = None
EXTRA = []
i = 0
while i < len(rest):
    if rest[i] == '--only':
        ONLY = rest[i + 1].split(','); i += 2
    elif rest[i] == '--set':
        EXTRA += ['--set', rest[i + 1]]; i += 2
    else:
        i += 1
W.mkdir(parents=True, exist_ok=True)
C.BIN = BIN
OCT = [63, 125, 250, 500, 1000, 2000, 4000, 8000]
TH = [63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000]


def spec(x, bands, frac):
    f = np.fft.rfftfreq(8192, 1 / C.SR); acc = np.zeros(len(f)); n = 0; w = np.hanning(8192)
    for i in range(0, len(x) - 8192, 4096):
        acc += np.abs(np.fft.rfft(x[i:i + 8192] * w)) ** 2; n += 1
    acc /= max(n, 1)
    return np.array([10 * np.log10(acc[(f >= b * 2 ** -frac) & (f < b * 2 ** frac)].sum() + 1e-30) for b in bands])


def metrics(ref, cand):
    k, corr = C.lag_ms(ref, cand); cand = C.shift(cand, k)
    n = min(len(ref), len(cand)); ref, cand = ref[:n], cand[:n]
    lr, lc = C.lufs(ref), C.lufs(cand)
    g = 10 ** (-(lc - lr) / 20)
    bd = spec(cand.mean(1) * g, OCT, .5) - spec(ref.mean(1), OCT, .5)
    td = spec(cand.mean(1) * g, TH, 1 / 6) - spec(ref.mean(1), TH, 1 / 6)
    third = C.band_db(cand.mean(1) * g) - C.band_db(ref.mean(1))
    return dict(lufs_ref=lr, lufs_cand=lc, d_lufs=lc - lr, spec_rms=float(np.sqrt(np.mean(third ** 2))),
                peak_cand_dbfs=20 * np.log10(np.abs(cand).max() + 1e-12), lag_ms=k / C.SR * 1000, corr=corr,
                **{f'oct_{b}': v for b, v in zip(OCT, bd)}, **{f't_{b}': v for b, v in zip(TH, td)})


rows = []
for c in C.load_cases():
    if ONLY and c['chain'] not in ONLY:
        continue
    tag = f"{c['chain']}_{c['input']}"
    di = C.IN / f"DI_{c['input']}.wav"
    ref = C.load(c['ref_full'])
    ours = dict(c['ours'])
    if HOT_CAB:
        ours.pop('_extra_args', None)
    fx, amp = C.split(ours)
    # Drive WOW before the nonlinear DRT and amp stages, including intermediate pitches.
    automation = ['--automate-env', C.R._wa_env_arg(c['automation'])] if c['chain'] == 'pedal' else []
    out = W / f'full_{tag}.wav'
    C.br(di, out, ours, EXTRA + automation)
    full = C.load(out)
    out.unlink()
    rows.append(dict(chain=c['chain'], input=c['input'], variant='full', **metrics(ref, full)))
    line = f"{tag:22s} full ΔLUFS {rows[-1]['d_lufs']:+6.2f} spec {rows[-1]['spec_rms']:.2f}"
    gfx = C.REA / f'goj_fx_{tag}.wav'
    if c['chain'] in ('low_rhythm', 'pedal', 'wide_rhythm') and gfx.exists():
        out = W / f'ampcab_{tag}.wav'
        tmp = out.with_suffix('.in.wav')
        sf.write(tmp, C.load(gfx).astype(np.float32), C.SR, subtype='FLOAT')
        C.br(tmp, out, C.fixed_path_params(amp), EXTRA); tmp.unlink()
        y = C.load(out); out.unlink()
        rows.append(dict(chain=c['chain'], input=c['input'], variant='ampcab', **metrics(ref, y)))
        line += f" | ampcab ΔLUFS {rows[-1]['d_lufs']:+6.2f} spec {rows[-1]['spec_rms']:.2f}"
    r = [x for x in rows if x['chain'] == c['chain'] and x['input'] == c['input']]
    for x in r:
        line += f"\n    {x['variant']:6s} " + ' '.join(f"{b}:{x[f't_{b}']:+5.1f}" for b in (63, 80, 100, 125, 160, 200, 250, 500, 1000, 2000, 4000))
    print(line, flush=True)

with open(HERE / f'metrics-{TAG}.csv', 'w', newline='') as f:
    w = csv.DictWriter(f, list(rows[0].keys())); w.writeheader()
    for r in rows:
        w.writerow({k: (f'{v:.2f}' if isinstance(v, float) else v) for k, v in r.items()})
