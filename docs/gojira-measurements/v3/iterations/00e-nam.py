#!/usr/bin/env python3
"""00e-nam · M2 inventory of the BuzzRig NAM amp path (NamAmpEngine) against NAM Core on the same .nam files.

Run from the repository root:  uv run --with numpy --with scipy python3 -I docs/gojira-measurements/v3/iterations/00e-nam.py OUTDIR
OUTDIR must not exist. Needs build/buzzrig_nam_probe (cmake --build build --target buzzrig_nam_probe).
Models are read from the local Soundshed factory pack; they are NOT copied anywhere and no weights enter the repository.

CRITERIA (fixed before the first run, see 00e-nam.md; not changed afterwards). Reference for every check below is NAM Core
running the same file at the same block size (one instance, double precision), times the loudness scale the engine documents
(-18 dB target, clamp +-24 dB; 1 when the model has no loudness). 48 kHz inputs, block 512, models with 48 kHz rate.
  A1  offline reload: a 2nd engine loading the same file renders bit-identical output (maxDiff == 0)
  B1  neutral transparency (Gain/Bass/Mid/Treble/Presence/Depth/Master 5, Output 0 dB): residual vs reference <= -40 dB rms
  B2  neutral transparency: |H1| (Welch, coherence >= 0.9) within +-0.5 dB, 1/3-octave bands 63 Hz..10 kHz  (20..63 Hz info)
  C1  broadband level: rms(neutral)/rms(raw) equals the documented loudness scale within +-0.5 dB
  D1  Gain law: for Gain 0/2.5/7.5/10 the output equals NAM Core fed input*10^((g-5)*2.6/20) x loudness scale, residual <= -40 dB
  D2  Master/Output law: Master 0 / 10 = neutral -14 / +14 dB; Output -12 / +6 dB; residual <= -40 dB
  D3  normalizeNam off: output equals raw NAM Core, residual <= -40 dB
  E1  stereo: L of a stereo pass == mono pass of L and R == mono pass of R, bit-exact (no cross-talk, no shared state)
  F1  reset isolation: after eng.reset() a render of B equals a render of B on a fresh engine (maxDiff == 0)
  G1  CPU (M9): engine stereo p99 block time <= 70 % of the block duration at 48 kHz / 512 (also reported at 44.1 and 96 kHz)
  I1  failed load (empty, garbage, truncated, missing key, future version, short weights, directory, missing path): no crash,
      non-empty error, slot keeps the previous model, output afterwards bit-identical to an engine that never saw the bad file
  J1  no network: the render under a sandbox profile denying network is bit-identical to the normal one
Info only (no verdict): load time, file size, CPU vs raw core, input/output level metadata, bright switch effect,
20..63 Hz response, absolute output level.
"""
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

import numpy as np
from scipy import signal
from scipy.io import wavfile

ROOT = Path.cwd()
PROBE = ROOT / 'build' / 'buzzrig_nam_probe'
POOL = Path.home() / 'Library/Soundshed Guitar/data/v1/resources/content/factory-archives/Preset-Pack-Vol.-1'
DI = ROOT / 'docs/archive/v2/ab-verification/work/in'
SR = 48000
SKIP = 12000  # 0.25 s: settling of the wrapper filters
TARGET_DB = -18.0

out = Path(sys.argv[1])
out.mkdir(parents=True)


def rd(p):
    sr, x = wavfile.read(p)
    x = np.asarray(x, np.float64)
    return sr, (x if x.ndim == 1 else x.T)


def wr(p, x, sr):
    wavfile.write(p, sr, np.asarray(x, np.float32))


def db(x):
    return 20 * np.log10(max(x, 1e-30))


def rms(x):
    return float(np.sqrt(np.mean(np.square(x))))


def resid_db(y, ref):
    n = min(len(y), len(ref))
    y, ref = y[SKIP:n], ref[SKIP:n]
    return db(rms(y - ref) / max(rms(ref), 1e-30))


def run_probe(args, env=None, sandbox=False):
    cmd = [str(PROBE)] + args
    if sandbox:
        cmd = ['sandbox-exec', '-p', '(version 1)(allow default)(deny network*)'] + cmd
    p = subprocess.run(cmd, capture_output=True, text=True, errors='replace', env=env)
    kv = {}
    for line in p.stdout.splitlines():
        if '\t' in line:
            k, v = line.split('\t', 1)
            kv[k] = v
    return p.returncode, kv, p.stderr


def third_octave_bands():
    c = 1000 * 2 ** (np.arange(-12, 11) / 3)  # ~63 Hz .. ~10 kHz
    return [(f / 2 ** (1 / 6), f * 2 ** (1 / 6), f) for f in c if 56 <= f <= 11300]


def h1(ref, y):
    n = min(len(ref), len(y))
    f, pxx = signal.welch(ref[SKIP:n], SR, nperseg=8192)
    _, pyy = signal.welch(y[SKIP:n], SR, nperseg=8192)
    _, pxy = signal.csd(ref[SKIP:n], y[SKIP:n], SR, nperseg=8192)
    coh = np.abs(pxy) ** 2 / np.maximum(pxx * pyy, 1e-60)
    return f, pxy / np.maximum(pxx, 1e-60), coh


def band_dev(ref, y, lo_f, hi_f):
    f, H, coh = h1(ref, y)
    devs = []
    for a, b, c in third_octave_bands():
        if not (lo_f <= c <= hi_f):
            continue
        m = (f >= a) & (f < b) & (coh >= 0.9)
        if m.sum() >= 2:
            devs.append((c, float(np.median(20 * np.log10(np.abs(H[m]))))))
    return devs


# ---------------------------------------------------------------- inputs
inputs = {}
for name, f, t0, t1 in (('A01', 'DI_A01.wav', 6, 14), ('B02', 'DI_B02.wav', 10, 18)):
    sr, x = rd(DI / f)
    assert sr == SR
    seg = x[0][t0 * SR:t1 * SR] if x.ndim > 1 else x[t0 * SR:t1 * SR]
    p = out / f'in_{name}.wav'
    wr(p, seg, SR)
    inputs[name] = (p, hashlib.sha256(p.read_bytes()).hexdigest())
# resampled copies for CPU at 44.1 / 96 kHz (A01, 4 s)
for sr2 in (44100, 96000):
    sr, x = rd(DI / 'DI_A01.wav')
    seg = x[0][6 * SR:10 * SR]
    y = signal.resample_poly(seg, sr2 // 300, SR // 300)
    p = out / f'in_A01_{sr2}.wav'
    wr(p, y, sr2)
    inputs[f'A01_{sr2}'] = (p, hashlib.sha256(p.read_bytes()).hexdigest())

models = {}
for f in sorted(POOL.glob('*.nam')):
    h = hashlib.sha256(f.read_bytes()).hexdigest()
    models.setdefault(h, f)  # drop byte-identical duplicates
print(f'models: {len(models)} unique of {len(list(POOL.glob("*.nam")))}')

verdicts = {}  # (model_short, criterion) -> (PASS/FAIL, detail)
rows = []


def put(m, crit, ok, detail):
    verdicts[(m, crit)] = ('PASS' if ok else 'FAIL', detail)


def rdmono(p):
    return rd(p)[1]


for h, f in models.items():
    short = h[:8]
    meta = json.loads(f.read_bytes())
    md = meta.get('metadata', {})
    info = {'sha': h, 'bytes': f.stat().st_size, 'arch': meta.get('architecture'), 'version': meta.get('version'),
            'sr_field': meta.get('sample_rate'), 'loudness': md.get('loudness'), 'in_dbu': md.get('input_level_dbu'),
            'out_dbu': md.get('output_level_dbu'), 'gear': md.get('gear_type')}
    layers = meta.get('config', {}).get('layers') or meta.get('config', {}).get('layers_configs') or []
    info['layers'] = len(layers)
    info['channels'] = layers[0].get('channels') if layers and isinstance(layers[0], dict) else None
    info['weights'] = len(meta.get('weights', []))
    for iname in ('A01', 'B02'):
        ip, _ = inputs[iname]
        pre = str(out / f'{short}_{iname}_')
        rc, kv, err = run_probe(['run', '--model', str(f), '--in', str(ip), '--out-prefix', pre])
        if rc != 0:
            put(short, f'run_{iname}', False, f'probe rc={rc} {err[:120]} {kv}')
            continue
        info['kv_' + iname] = kv
        raw = rdmono(pre + 'raw.wav')
        neu = rdmono(pre + 'neutral.wav')
        has_l = kv['has_loudness'] == '1'
        loud = float(kv['loudness_db'])
        sc_db = float(np.clip(TARGET_DB - loud, -24, 24)) if has_l else 0.0
        sc = 10 ** (sc_db / 20)
        ref = raw * sc
        # A1
        n2 = rdmono(pre + 'neutral2.wav')
        put(short, f'A1/{iname}', np.array_equal(neu, n2), f'maxDiff={np.max(np.abs(neu - n2)):.3g}')
        # B1/B2
        r = resid_db(neu, ref)
        put(short, f'B1/{iname}', r <= -40, f'resid={r:.1f} dB')
        devs = band_dev(ref, neu, 63, 10000)
        worst = max((abs(d) for _, d in devs), default=None)
        put(short, f'B2/{iname}', worst is not None and worst <= 0.5,
            f'worst={worst if worst is None else round(worst, 3)} dB over {len(devs)} bands')
        lo = band_dev(ref, neu, 20, 62)
        info[f'lowband_{iname}'] = [(round(c), round(d, 2)) for c, d in lo]
        # C1
        lvl = db(rms(neu[SKIP:]) / rms(raw[SKIP:]))
        put(short, f'C1/{iname}', abs(lvl - sc_db) <= 0.5, f'measured={lvl:.2f} dB expected={sc_db:.2f} dB')
        info[f'level_raw_{iname}'] = round(db(rms(raw[SKIP:])), 2)
        info[f'level_neutral_{iname}'] = round(db(rms(neu[SKIP:])), 2)
        # D1
        d1 = {}
        for tag in ('g0', 'g25', 'g75', 'g10'):
            y = rdmono(pre + tag + '.wav')
            rr = rdmono(pre + 'raw' + tag + '.wav') * sc
            d1[tag] = resid_db(y, rr)
        put(short, f'D1/{iname}', max(d1.values()) <= -40, ' '.join(f'{k}={v:.1f}' for k, v in d1.items()))
        # D2
        d2 = {}
        for tag, gdb in (('m0', -14.0), ('m10', 14.0), ('ob_m12', -12.0), ('ob_p6', 6.0)):
            y = rdmono(pre + tag + '.wav')
            d2[tag] = resid_db(y, neu * 10 ** (gdb / 20))
        put(short, f'D2/{iname}', max(d2.values()) <= -40, ' '.join(f'{k}={v:.1f}' for k, v in d2.items()))
        # D3
        d3 = resid_db(rdmono(pre + 'nonorm.wav'), raw)
        put(short, f'D3/{iname}', d3 <= -40, f'resid={d3:.1f} dB')
        # E1
        st = rd(pre + 'stereo.wav')[1]
        my = rdmono(pre + 'monoY.wav')
        e1 = np.array_equal(st[0], neu) and np.array_equal(st[1], my)
        put(short, f'E1/{iname}', e1, f'maxDiffL={np.max(np.abs(st[0] - neu)):.3g} maxDiffR={np.max(np.abs(st[1] - my)):.3g}')
        # F1
        ba, bf = rdmono(pre + 'b_after_a.wav'), rdmono(pre + 'b_fresh.wav')
        diff = np.abs(ba - bf)
        nz = np.nonzero(diff > 0)[0]
        last = int(nz[-1]) if len(nz) else -1
        put(short, f'F1/{iname}', len(nz) == 0,
            f'maxDiff={diff.max():.3g} ({db(diff.max()):.1f} dBFS) first-diff-samples differing={len(nz)} last@{last} ({last / SR * 1000:.0f} ms)')
        # bright (info)
        br = rdmono(pre + 'bright.wav')
        info[f'bright_dev_{iname}'] = round(resid_db(br, neu), 1)
        # G1
        budget = float(kv['block_budget_us'])
        p99 = float(kv['cpu_engine_stereo_p99_load_pct'])
        put(short, f'G1/{iname}', p99 <= 70.0, f'p99={p99:.2f} % (p50 {float(kv["cpu_engine_stereo_p50_us"]):.0f} us, '
            f'core p50 {float(kv["cpu_core_mono_p50_us"]):.0f} us, max {float(kv["cpu_engine_stereo_max_us"]):.0f} us)')
    # CPU at 44.1 / 96 kHz (resampler path), info + G1
    for k2 in ('A01_44100', 'A01_96000'):
        ip, _ = inputs[k2]
        rc, kv, err = run_probe(['run', '--model', str(f), '--in', str(ip), '--out-prefix', str(out / f'{short}_{k2}_')])
        if rc == 0:
            p99 = float(kv['cpu_engine_stereo_p99_load_pct'])
            put(short, f'G1/{k2}', p99 <= 70.0, f'p99={p99:.2f} % p50={float(kv["cpu_engine_stereo_p50_us"]):.0f} us '
                f'resamplerLatency={kv["resampler_latency"]} load_ms={kv["load_ms_1"]}')
        else:
            put(short, f'G1/{k2}', False, f'probe rc={rc} {err[:100]}')
    # J1: network-denied sandbox, A01
    ip, _ = inputs['A01']
    pre = str(out / f'{short}_net_')
    rc, kv, err = run_probe(['run', '--model', str(f), '--in', str(ip), '--out-prefix', pre], sandbox=True)
    if rc == 0:
        a = rdmono(pre + 'neutral.wav')
        b = rdmono(str(out / f'{short}_A01_neutral.wav'))
        put(short, 'J1', np.array_equal(a, b), f'maxDiff={np.max(np.abs(a - b)):.3g}')
    else:
        put(short, 'J1', False, f'sandbox probe rc={rc} {err[:100]}')
    rows.append((short, f.name, info))

# ---------------------------------------------------------------- I1 bad files (one good model, several bad files)
good_h = next(iter(models))
good = models[good_h]
raw_bytes = good.read_bytes()
bad_dir = out / 'bad'
bad_dir.mkdir()
j = json.loads(raw_bytes)
cases = {}
cases['empty'] = b''
cases['garbage'] = os.urandom(5000)
cases['truncated_half'] = raw_bytes[:len(raw_bytes) // 2]
jj = dict(j); jj.pop('architecture'); cases['missing_architecture'] = json.dumps(jj).encode()
jj = dict(j); jj['version'] = '99.0.0'; cases['future_version'] = json.dumps(jj).encode()
jj = dict(j); jj['weights'] = jj['weights'][:len(jj['weights']) // 2]; cases['short_weights'] = json.dumps(jj).encode()
jj = dict(j); jj['weights'] = jj['weights'] + [0.0] * 50; cases['extra_weights'] = json.dumps(jj).encode()
jj = dict(j); jj['weights'] = [float('nan')] * len(jj['weights']); cases['nan_weights'] = json.dumps(jj).encode()
jj = dict(j); jj['weights'] = [1e30] * len(jj['weights']); cases['huge_weights'] = json.dumps(jj).encode()
jj = dict(j); jj['architecture'] = 'NoSuchNet'; cases['unknown_architecture'] = json.dumps(jj).encode()
ip, _ = inputs['A01']
bad_paths = {}
for k, b in cases.items():
    p = bad_dir / f'{k}.nam'
    p.write_bytes(b)
    bad_paths[k] = p
(bad_dir / 'a_directory.nam').mkdir()
bad_paths['directory'] = bad_dir / 'a_directory.nam'
bad_paths['missing_path'] = bad_dir / 'does_not_exist.nam'
bad_rows = []
for k, p in bad_paths.items():
    pre = str(out / f'bad_{k}_')
    rc, kv, err = run_probe(['bad', '--model', str(good), '--bad', str(p), '--in', str(ip), '--out-prefix', pre])
    if rc != 0 or 'bad_load_error' not in kv:
        bad_rows.append((k, 'CRASH/ABORT', f'rc={rc} {err[-120:].strip()}'))
        continue
    a = rdmono(pre + 'bad_after.wav')
    b = rdmono(pre + 'good_only.wav')
    same = np.array_equal(a, b)
    accepted = kv['bad_load_error'].startswith('<none')
    ok = (not accepted) and kv['bad_threw'] == '0' and kv['slot_kept_path'] == '1' and same
    bad_rows.append((k, 'PASS' if ok else 'FAIL',
                     f'error="{kv["bad_load_error"][:90]}" threw={kv["bad_threw"]} slotKept={kv["slot_kept_path"]} sameAudio={same}'))

# ---------------------------------------------------------------- report
(out / 'results.json').write_text(json.dumps({'models': [(s, n, i) for s, n, i in rows],
                                              'verdicts': {f'{m}|{c}': v for (m, c), v in verdicts.items()},
                                              'bad': bad_rows, 'inputs': {k: v[1] for k, v in inputs.items()}}, indent=1, default=str))
crits = sorted({c.split('/')[0] for _, c in verdicts})
print('\n== per-criterion summary (PASS/total over model x input) ==')
for c in crits:
    items = [(m, k, v) for (m, k), v in verdicts.items() if k.split('/')[0] == c]
    npass = sum(v[0] == 'PASS' for _, _, v in items)
    print(f'{c}: {npass}/{len(items)}')
print('\n== FAIL details ==')
for (m, c), (v, d) in sorted(verdicts.items()):
    if v == 'FAIL':
        print(f'{m} {c}: {d}')
print('\n== bad files ==')
for r in bad_rows:
    print(*r)
print('\n== inventory ==')
for s, n, i in rows:
    print(s, n[:50], {k: v for k, v in i.items() if not k.startswith('kv_') and not k.startswith('lowband')})
    kv = i.get('kv_A01', {})
    print('   ', {k: kv[k] for k in ('load_ms_1', 'load_ms_2', 'load_ms_3', 'has_loudness', 'loudness_db', 'expected_sr',
                                      'core_has_input_level', 'core_input_level_dbu', 'core_has_output_level', 'core_output_level_dbu',
                                      'core_prewarm_samples') if k in kv})
