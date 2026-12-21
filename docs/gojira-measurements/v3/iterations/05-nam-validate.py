#!/usr/bin/env python3
"""M2/I1 regression, using isolated buzzrig_nam_probe and local NAM files.
Run from repo root: python3 .../05-nam-validate.py PROBE NEW_OUTDIR
Exit 1 on failed criterion. No external Python dependencies.
"""
import hashlib
import json
from pathlib import Path
import subprocess
import sys

probe = Path(sys.argv[1]).resolve()
out = Path(sys.argv[2]).resolve()
out.mkdir(parents=True)
pool = Path.home() / 'Library/Soundshed Guitar/data/v1/resources/content/factory-archives/Preset-Pack-Vol.-1'
models = {hashlib.sha256(p.read_bytes()).hexdigest(): p for p in sorted(pool.glob('*.nam'))}
assert models, 'Local reference models missing'
root = Path('docs/archive/v2/ab-verification/work/in')
inputs = {}
for sr, block in ((44100, 64), (48000, 512), (96000, 1024)):
    for tag in ('A01', 'B02'):
        dest = out / f'{tag}-{sr}.wav'
        subprocess.run(['ffmpeg', '-v', 'error', '-ss', '6' if tag == 'A01' else '10', '-i', str(root / f'DI_{tag}.wav'), '-t', '1', '-ar', str(sr), '-ac', '1', '-c:a', 'pcm_f32le', str(dest)], check=True)
        inputs[sr, block, tag] = dest

good = next(iter(models.values()))
raw = good.read_bytes()
j = json.loads(raw)
bad = {'empty': b'', 'garbage': b'invalid data', 'truncated': raw[:len(raw)//2]}
for name, changes in {
    'future': {'version': '99.0.0'}, 'short': {'weights': j['weights'][:len(j['weights'])//2]},
    'extra': {'weights': j['weights']+[0.0]*50}, 'nan': {'weights': [float('nan')]*len(j['weights'])},
    'huge': {'weights': [1e30]*len(j['weights'])}, 'unknown': {'architecture': 'NoSuchNet'},
}.items():
    bad[name] = json.dumps(j | changes).encode()
bad['missing_architecture'] = json.dumps({k: v for k, v in j.items() if k != 'architecture'}).encode()
for name, weight in [('linear_huge', 1e30), ('linear_overflow', 1e39)]:
    bad[name] = json.dumps({'version':'0.5.4','architecture':'Linear','config':{'receptive_field':1,'bias':False},'weights':[weight], 'sample_rate':48000}).encode()
paths = {}
for name, data in bad.items():
    p = out / f'{name}.nam'
    p.write_bytes(data)
    paths[name] = p
paths['missing'] = out / 'missing.nam'
paths['directory'] = out / 'directory.nam'
paths['directory'].mkdir()

rows = []

def check(name, model, invalid, inp, block, pending=False):
    prefix = out / f'{name}_'
    p = subprocess.run([str(probe), 'bad', '--model', str(model), '--bad', str(invalid), '--in', str(inp), '--block', str(block), '--out-prefix', str(prefix), '--pending', str(int(pending))], capture_output=True, text=True)
    kv = dict(line.split('\t', 1) for line in p.stdout.splitlines() if '\t' in line)
    a, b = [Path(str(prefix) + n + '.wav') for n in ('bad_after', 'good_only')]
    same = a.exists() and b.exists() and a.read_bytes() == b.read_bytes()
    ok = p.returncode == 0 and kv.get('good_load_error') == '' and kv.get('bad_threw') == '0' and kv.get('slot_kept_path') == '1' and not kv.get('bad_load_error', '<none').startswith('<none') and same
    row = {'case': name, 'pass': ok, 'same': same, 'output_sha256': hashlib.sha256(b.read_bytes()).hexdigest() if b.exists() else None, 'error': kv.get('bad_load_error'), 'returncode': p.returncode}
    rows.append(row)
    print(name, 'PASS' if ok else 'FAIL', row['error'], flush=True)

for name, path in paths.items():
    check(name, good, path, inputs[48000,512,'A01'], 512)
for (sr, block, tag), inp in inputs.items():
    for h, model in models.items():
        check(f'valid-{h[:8]}-{sr}-{tag}', model, paths['missing'], inp, block)
    check(f'huge-pending-{sr}-{tag}', good, paths['huge'], inp, block, pending=True)
    check(f'huge-active-{sr}-{tag}', good, paths['huge'], inp, block)
(out / 'results.json').write_text(json.dumps(rows, indent=2))
print(f'{sum(r["pass"] for r in rows)}/{len(rows)} PASS')
sys.exit(any(not r['pass'] for r in rows))
