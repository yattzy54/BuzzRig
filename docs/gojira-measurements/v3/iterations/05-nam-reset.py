#!/usr/bin/env python3
"""05-nam-reset · NamAmpEngine::reset() must return the NAM state to "freshly loaded".

Run from the repository root (needs build/buzzrig_nam_probe, local Soundshed pool, local DI):
  uv run --with numpy --with scipy python3 -I docs/gojira-measurements/v3/iterations/05-nam-reset.py run OUTDIR
  uv run --with numpy --with scipy python3 -I docs/gojira-measurements/v3/iterations/05-nam-reset.py compare BASE_OUTDIR CAND_OUTDIR
OUTDIR must not exist. Models are read in place and never copied.

CRITERIA (fixed before the first baseline run; not changed afterwards). 12 unique models x inputs
{A01 48k 8 s, B02 48k 8 s, A01 44.1k 4 s, A01 96k 4 s}; the last two put the stream resampler (host != model rate) in the path.
Reference = a fresh engine (load + silent prime) rendering the same input. All maxima are bit-exact (== 0), no tolerance.
  R1  mono: render A, reset(), render B  ==  fresh render of B
  R2  stereo (both NAM instances): same as R1 with two different channels
  R3  silence after A + reset() == silence of a fresh engine (no ringing of the old phrase)
  R4  reset(); reset(); render == fresh render (idempotent, reset on a fresh engine changes nothing)
  R5  reset() keeps the model slot and the reported resampler latency
  X1  (compare) the fresh-engine render (neutral_fresh.wav) of the candidate is byte-identical to the baseline (reset must not
      change the normal path)
Diagnostic added after the first X1 result (not part of the pre-registered criteria): R7 reset engine vs an engine that never
processed anything, after the 15 ms load fade-in (0.3 s silent lead-in, compared from 0.15 s): maxDiff <= -120 dBFS expected.
Info only: R6 reset() duration on the control thread.
"""
import hashlib
import json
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


def rd(p):
    sr, x = wavfile.read(p)
    x = np.asarray(x, np.float64)
    return sr, (x if x.ndim == 1 else x[:, 0] if x.shape[1] <= 2 and x.shape[0] > x.shape[1] else x[0])


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def run(out):
    out.mkdir(parents=True)
    inputs = {}
    for name, f, t0, t1 in (('A01', 'DI_A01.wav', 6, 14), ('B02', 'DI_B02.wav', 10, 18)):
        sr, x = wavfile.read(DI / f)
        x = np.asarray(x, np.float64)
        x = x if x.ndim == 1 else x[:, 0]
        p = out / f'in_{name}.wav'
        wavfile.write(p, sr, x[t0 * sr:t1 * sr].astype(np.float32))
        inputs[name] = p
    sr, x = wavfile.read(DI / 'DI_A01.wav')
    x = np.asarray(x, np.float64)
    x = (x if x.ndim == 1 else x[:, 0])[6 * sr:10 * sr]
    for sr2 in (44100, 96000):
        p = out / f'in_A01_{sr2}.wav'
        wavfile.write(p, sr2, signal.resample_poly(x, sr2 // 300, sr // 300).astype(np.float32))
        inputs[f'A01_{sr2}'] = p
    models = {}
    for f in sorted(POOL.glob('*.nam')):
        models.setdefault(sha(f), f)
    res = {}
    for h, f in models.items():
        for iname, ip in inputs.items():
            pre = out / f'{h[:8]}_{iname}_'
            p = subprocess.run([str(PROBE), 'reset', '--model', str(f), '--in', str(ip), '--out-prefix', str(pre)],
                               capture_output=True, text=True, errors='replace')
            kv = dict(l.split('\t', 1) for l in p.stdout.splitlines() if '\t' in l)
            kv['rc'] = p.returncode
            kv['fresh_sha'] = sha(str(pre) + 'neutral_fresh.wav') if Path(str(pre) + 'neutral_fresh.wav').exists() else ''
            res[f'{h[:8]}/{iname}'] = kv
            for n in ('r1_after', 'r1_fresh', 'neutral_fresh'):
                Path(f'{pre}{n}.wav').unlink(missing_ok=True)
    (out / 'results.json').write_text(json.dumps(res, indent=1))
    report(res)


def report(res):
    crit = {'R1': 'R1_mono_maxdiff', 'R2': 'R2_stereo_maxdiff', 'R3': 'R3_silence_maxdiff', 'R4': 'R4_idempotent_maxdiff'}
    tot = {}
    worst = {}
    for key, kv in res.items():
        for c, k in crit.items():
            ok = kv.get('rc') == 0 and k in kv and float(kv[k]) == 0.0
            tot.setdefault(c, [0, 0])[0] += ok
            tot[c][1] += 1
            if k in kv:
                v = float(kv[k])
                if v > worst.get(c, (0, ''))[0]:
                    worst[c] = (v, key)
        if 'R7_never_processed_maxdiff' in kv:
            v = float(kv['R7_never_processed_maxdiff'])
            tot.setdefault('R7', [0, 0])[0] += v <= 1e-6
            tot['R7'][1] += 1
            if v > worst.get('R7', (0, ''))[0]:
                worst['R7'] = (v, key)
        ok = kv.get('rc') == 0 and kv.get('R5_model_kept') == '1'
        tot.setdefault('R5', [0, 0])[0] += ok
        tot['R5'][1] += 1
    for c, (a, b) in tot.items():
        w = worst.get(c)
        print(f'{c}: {a}/{b} PASS' + (f'   worst maxDiff={w[0]:.3g} FS ({20*np.log10(max(w[0],1e-30)):.1f} dBFS) at {w[1]}' if w else ''))
    ms = [float(kv['R6_reset_ms_p50']) for kv in res.values() if 'R6_reset_ms_p50' in kv]
    mx = [float(kv['R6_reset_ms_max']) for kv in res.values() if 'R6_reset_ms_max' in kv]
    if ms:
        print(f'R6 reset() ms: median of p50 = {np.median(ms):.2f}, worst max = {max(mx):.2f}')


def compare(a, b):
    ra = json.loads((Path(a) / 'results.json').read_text())
    rb = json.loads((Path(b) / 'results.json').read_text())
    bad = [k for k in ra if ra[k].get('fresh_sha') != rb.get(k, {}).get('fresh_sha')]
    print(f'X1 fresh-engine render byte-identical base vs candidate: {len(ra) - len(bad)}/{len(ra)} PASS')
    for k in bad[:10]:
        print('  differs:', k)
    for tag, r in (('BASE', ra), ('CAND', rb)):
        print('---', tag)
        report(r)


if __name__ == '__main__':
    if sys.argv[1] == 'run':
        run(Path(sys.argv[2]))
    else:
        compare(sys.argv[2], sys.argv[3])
