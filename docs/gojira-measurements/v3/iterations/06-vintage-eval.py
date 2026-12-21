#!/usr/bin/env python3
"""06-vintage · compare FuzzVintage (candidate) with Rabea X Vintage (reference CSVs from 00e-vintage and 06-vintage-ref).

Run from the repository root (add --modern for the Modern voicing):
  uv run --offline --with numpy python3 docs/gojira-measurements/v3/iterations/06-vintage-eval.py <fuzz_test binary> <new work dir> [--baseline]
Probes are regenerated with the original drivers (same input SHA-256 as the reference captures), rendered through
`buzzrig_fuzz_vintage_test --render` and analysed with the reference analysis code. --baseline renders with bypass=1
(what BuzzRig does today: no Fuzz module) to quantify the state before the change.
Criteria are the ones written in 06-vintage.md before the first candidate measurement.
"""
import csv, importlib.util, math, subprocess, sys
from pathlib import Path
import numpy as np

HERE = Path(__file__).parent
def load(name, file):
    spec = importlib.util.spec_from_file_location(name, HERE/file); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
e00 = load('e00', '00e-vintage.py'); base = e00.base
ref06 = load('ref06', '06-vintage-ref.py')
MODERN = '--modern' in sys.argv      # compare mode=1 with Rabea X Modern (06-modern-ref*.csv, 00e-modern-*.csv); same criteria as Vintage
if MODERN: sys.argv.remove('--modern')
TAG = 'modern' if MODERN else 'vintage'
BIN, WORK = sys.argv[1], Path(sys.argv[2]).resolve(); WORK.mkdir(parents=True, exist_ok=True)
BASELINE = '--baseline' in sys.argv
results = []   # (id, description, value, limit, passed)

def render(src, name, sr, **kw):
    out = WORK/f'{name}.wav'
    args = [BIN, '--render', str(src), str(out)] + [f'{k}={v}' for k, v in kw.items()]
    if MODERN: args.append('mode=1')
    if BASELINE: args.append('bypass=1')
    subprocess.run(args, check=True)
    return base.read_wav(out)[1]

def level_db(pct):  # Rabea Level knob (percent) -> dB, from the identified (L/50)^2.5 law
    return 50*math.log10(pct/50) if pct > 0 else -99
def knob(case):
    d = dict(fuzz=50, bass=0.0, treble=0.0, level=0.0)
    for key in ('fuzz', 'bass', 'treble', 'level'):
        if case.startswith(key):
            p = float(case[len(key):])
            if key == 'fuzz': d['fuzz'] = p
            elif key == 'level': d['level'] = level_db(p)
            else: d[key] = (p/100-0.5)*24
    return d

def rows_csv(path, **flt):
    with open(HERE/path) as f:
        return [r for r in csv.DictReader(f) if all(r[k] == v for k, v in flt.items())]
def fv(r, k):
    try: return float(r[k])
    except (KeyError, ValueError, TypeError): return None

def add(i, desc, value, limit, ok=None):
    ok = (value <= limit) if ok is None else ok
    results.append((i, desc, value, limit, bool(ok)))

# ---------- A. sweep probe (06-vintage-ref): response per knob ----------
x, segs = ref06.build()
sweep_src = WORK/'sweep.wav'; base.write_wav_f32(sweep_src, x, x, 48000)
def sweep_metrics(y):
    out = {}
    for meta, s, n in segs:
        if meta[0] == 'long': continue
        f, level = meta
        seg = y[s+round(.1*48000): s+round(.2*48000)]
        dc, amps = ref06.fit(seg, f)
        out[(f, level)] = dict(gain=20*np.log10(max(amps[0], 1e-12))-level, h2=20*np.log10(max(amps[1], 1e-12)/amps[0]) if len(amps) > 1 else None,
                                h3=20*np.log10(max(amps[2], 1e-12)/amps[0]) if len(amps) > 2 else None)
    return out
def sweep_ref(csvname, case):
    return {(int(r['f']), int(r['level'])): r for r in rows_csv(csvname, case=case) if not r['f'].startswith('long')}
def compare_sweep(csvname, case, label, tol_small, tol_clip):
    kn = knob(case); y = render(sweep_src, f'sw_{case}', 48000, **kn)
    cand, ref = sweep_metrics(y), sweep_ref(csvname, case)
    errs = {lv: [cand[k]['gain']-float(ref[k]['gain_db']) for k in ref if k[1] == lv] for lv in (-84, -12)}
    ms, mc = max(abs(np.array(errs[-84]))), max(abs(np.array(errs[-12])))
    add(f'V4.{label}.small', f'{case} gain error −84 dBFS, 26 freq (max |Δ| dB)', ms, tol_small)
    add(f'V4.{label}.clip', f'{case} gain error −12 dBFS, 26 freq (max |Δ| dB)', mc, tol_clip)
    return ms, mc

# V1 centre small-signal
ms, mc = compare_sweep(f'06-{TAG}-ref.csv', 'center', 'center', 1.5, 1.5)
for c in ('fuzz0', 'fuzz25', 'fuzz75', 'fuzz100'): compare_sweep(f'06-{TAG}-ref.csv', c, 'fuzz', 2.0, 2.0)
for c in ('bass0', 'bass100'): compare_sweep(f'06-{TAG}-ref.csv', c, 'bass', 1.0, 1.5)
for c in ('treble0', 'treble25', 'treble75', 'treble100'): compare_sweep(f'06-{TAG}-ref.csv', c, 'treble', 1.5, 2.0)
held = HERE/f'06-{TAG}-ref-heldout.csv'
if held.exists():
    for c in ('fuzz12.5', 'fuzz37.5', 'fuzz62.5', 'fuzz87.5'): compare_sweep(f'06-{TAG}-ref-heldout.csv', c, 'fuzz-heldout', 2.5, 2.5)
    for c in ('bass12.5', 'bass37.5', 'bass62.5', 'bass87.5'): compare_sweep(f'06-{TAG}-ref-heldout.csv', c, 'bass-heldout', 1.5, 2.0)
    for c in ('treble12.5', 'treble37.5', 'treble62.5', 'treble87.5'): compare_sweep(f'06-{TAG}-ref-heldout.csv', c, 'treble-heldout', 2.0, 2.5)

# ---------- B. 00e probes ----------
def probe_cases(sr, linear):
    src = WORK/f'probe_{sr}{"_lin" if linear else ""}.wav'
    xx, sg = e00.probe(sr, src, linear)
    return src, xx, sg
def cand_rows(sr, linear, case='center'):
    src, xx, sg = probe_cases(sr, linear)
    y = render(src, f'e00_{sr}_{"lin" if linear else "main"}_{case}', sr, **knob(case))
    return {s[0]: e00.metrics(xx, y, sr, s) for s in sg}
def ref_rows(csvname, sr, case):
    return {r['segment']: r for r in rows_csv(csvname, sr=str(sr), case=case)}

main48 = cand_rows(48000, False); r_main = ref_rows(f'00e-{TAG}-metrics.csv', 48000, 'center')
lin48 = cand_rows(48000, True);   r_lin = ref_rows(f'00e-{TAG}-linear.csv', 48000, 'center')
levels = [-60, -48, -36, -30, -24, -18, -12, -6]
d_rms = [main48[f'200_{l}']['output_rms_db']-fv(r_main[f'200_{l}'], 'output_rms_db') for l in levels]
add('V2.a', '200 Hz output RMS vs input level −60…−6 (max |Δ| dB)', max(map(abs, d_rms)), 1.5)
d_thd = [main48[f'200_{l}']['thd_db']-fv(r_main[f'200_{l}'], 'thd_db') for l in levels[1:]]
add('V5.a', '200 Hz THD H2–H9, levels −48…−6 (max |Δ| dB)', max(map(abs, d_thd)), 3.0)
n_ok = 0
for l in levels[1:]:
    c, r = main48[f'200_{l}'], r_main[f'200_{l}']
    n_ok += abs(c['h2_dbc']-fv(r, 'h2_dbc')) <= 6 and abs(c['h3_dbc']-fv(r, 'h3_dbc')) <= 6
add('V5.b', 'levels −48…−6 where both H2 and H3 are within 6 dB (need ≥ 5 of 7)', n_ok, 5, n_ok >= 5)
crest = lambda row: row['peak_db']-row['output_rms_db']
d_cr = [crest(main48[f'200_{l}'])-(fv(r_main[f'200_{l}'], 'peak_db')-fv(r_main[f'200_{l}'], 'output_rms_db')) for l in levels[1:]]
add('V5.c', '200 Hz crest factor, levels −48…−6 (max |Δ| dB)', max(map(abs, d_cr)), 2.0)
# V3 clean range
d3 = [lin48[f'200_{l}']['output_rms_db']-fv(r_lin[f'200_{l}'], 'output_rms_db') for l in (-84, -72, -60)]
t3 = [lin48[f'200_{l}']['thd_db']-fv(r_lin[f'200_{l}'], 'thd_db') for l in (-84, -72, -60)]
add('V3.a', 'Fuzz 50 %, 200 Hz −84/−72/−60 dBFS output RMS (max |Δ| dB)', max(map(abs, d3)), 1.5)
add('V3.b', 'same, THD (max |Δ| dB)', max(map(abs, t3)), 4.0)
# V1 linear response (-90 dBFS, nine frequencies)
d1 = [lin48[f'response_{f}']['fund_gain_db']-fv(r_lin[f'response_{f}'], 'fund_gain_db') for f in (50, 60, 100, 180, 400, 1000, 3000, 6000, 10000)]
add('V1.a', '−90 dBFS response, 9 frequencies 50 Hz…10 kHz (max |Δ| dB)', max(map(abs, d1)), 1.5)
# V8 plucks
d8 = []
for note in ('51.913', '55', '61.735'):
    for lv in ('-30', '-18'):
        c, r = lin48[f'pluck_{note}_{lv}'], r_lin[f'pluck_{note}_{lv}']
        for w in ('0_0.02', '0.02_0.1', '0.1_0.3'): d8.append(c[f'output_rms_{w}']-fv(r, f'output_rms_{w}'))
add('V8', 'low-string plucks G♯1/A1/B1, 18 RMS windows (max |Δ| dB)', max(map(abs, d8)), 2.0)
# V4 Fuzz grid RMS (00e rows)
dg = []
for c in ('fuzz0', 'fuzz25', 'fuzz75', 'fuzz100'):
    cr = cand_rows(48000, False, c); rr = ref_rows(f'00e-{TAG}-metrics.csv', 48000, c)
    for l in (-60, -48, -18): dg.append(cr[f'200_{l}']['output_rms_db']-fv(rr[f'200_{l}'], 'output_rms_db'))
add('V2.b', 'Fuzz 0/25/75/100 %, 200 Hz −60/−48/−18 dBFS output RMS (max |Δ| dB)', max(map(abs, dg)), 2.0)
# V7 DI
c, r = main48['di'], r_main['di']
add('V7.a', 'real DI (2 s), output RMS (|Δ| dB)', abs(c['output_rms_db']-fv(r, 'output_rms_db')), 1.5)
add('V7.b', 'real DI, peak (|Δ| dB)', abs(c['peak_db']-fv(r, 'peak_db')), 2.5)
add('V7.c', 'real DI, crest factor (|Δ| dB)', abs(crest(c)-(fv(r, 'peak_db')-fv(r, 'output_rms_db'))), 2.0)
di = {}
for k in ('fuzz0', 'fuzz100'):
    cr = cand_rows(48000, False, k); rr = ref_rows(f'00e-{TAG}-metrics.csv', 48000, k)
    di[k] = abs(cr['di']['output_rms_db']-fv(rr['di'], 'output_rms_db'))
add('V7.d', 'real DI at Fuzz 0 / 100 %, output RMS (max |Δ| dB)', max(di.values()), 2.0)
# V6 HF / aliasing at three rates
for sr in (44100, 48000, 96000):
    cm = cand_rows(sr, False) if sr != 48000 else main48; rm = ref_rows(f'00e-{TAG}-metrics.csv', sr, 'center')
    add(f'V6.a.{sr}', f'7310 Hz −12 dBFS fundamental gain ({sr} Hz) (|Δ| dB)', abs(cm['hf']['fund_gain_db']-fv(rm['hf'], 'fund_gain_db')), 2.0)
    add(f'V6.b.{sr}', f'7310 Hz −12 dBFS non-harmonic residual ({sr} Hz), reference {fv(rm["hf"], "nonharmonic_dbc"):.1f} dBc (dBc, limit −40)', cm['hf']['nonharmonic_dbc'], -40.0)
# informational: IMD, 1 kHz control
imd = [abs(main48['imd'][f'imd_{f}_dbc']-fv(r_main['imd'], f'imd_{f}_dbc')) for f in (200, 500, 1100, 1600, 2300, 2500)]
print('INFO IMD 700+900 Hz products |Δ| dB (200/500/1100/1600/2300/2500):', [round(v, 1) for v in imd])
print('INFO 1 kHz −24 dBFS fundamental gain cand/ref:', round(main48['1k_control']['fund_gain_db'], 2), fv(r_main['1k_control'], 'fund_gain_db'))
print('INFO 200 Hz per level H2 cand/ref:', [(l, round(main48[f"200_{l}"]["h2_dbc"], 1), round(fv(r_main[f"200_{l}"], "h2_dbc"), 1)) for l in levels])
print('INFO 200 Hz per level THD cand/ref:', [(l, round(main48[f"200_{l}"]["thd_db"], 1), round(fv(r_main[f"200_{l}"], "thd_db"), 1)) for l in levels])

w = max(len(r[1]) for r in results)
print()
for i, d, v, lim, ok in results:
    print(f'{"PASS" if ok else "FAIL"}  {i:14s} {d:{w}s}  {v:8.2f}  (limit {lim})')
print(f'\n{sum(r[4] for r in results)}/{len(results)} criteria PASS')
sys.exit(0)
