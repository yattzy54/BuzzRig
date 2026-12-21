#!/usr/bin/env python3
"""07-drt-filter legacy/compat. Usage (repo root): python3 -I 07-drt-legacy.py BASE_RENDER CAND_RENDER NEW_WORK_DIR
L1 old build vs candidate on the same legacy v4 fixture (OD+DRT on): bit-identical; L2 candidate re-save keeps the old law (no
drtFilterLaw attribute) and re-opens bit-identical; L3 a fresh candidate instance writes drtFilterLaw=rc and its re-open is bit-identical to it;
L4 new law != legacy law (audible: max diff > -40 dBFS); inputs S1 and DI, blocks 64/512; --alloc-check and --state-check on every render."""
import array, hashlib, math, subprocess, sys
from pathlib import Path
IT = Path(__file__).resolve().parent
LEGACY = IT / '00b-od-drt-v4.xml'
S1 = Path('docs/archive/v2/inputs/synthetic/S1.wav'); DI = Path('docs/archive/v2/ab-verification/work/in/DI_A01.wav')
base, cand, work = (Path(a).resolve() for a in sys.argv[1:4]); work.mkdir(parents=True, exist_ok=False)
fails = 0
def sha(p): return hashlib.sha256(Path(p).read_bytes()).hexdigest()[:16]
def run(exe, name, src, block, opts):
    out = work / f'{name}.wav'
    cmd = [str(exe), '--in', str(src), '--out', str(out), '--block', str(block), '--warmup-sec', '0', '--alloc-check', '--state-check', '--quiet', *opts]
    r = subprocess.run(cmd, capture_output=True, text=True); txt = r.stdout + r.stderr
    if r.returncode or 'state_check: FAIL' in txt or 'alloc' in txt.lower() and 'FAIL' in txt: print('RENDER PROBLEM', name, txt[-400:]); sys.exit(2)
    return out
def maxdiff(a, b):
    def rd(p):
        d = Path(p).read_bytes(); i = d.index(b'data') + 8; return array.array('f', d[i:i + (len(d) - i) // 4 * 4]) if b'IEEE' in d[:40] or True else None
    x, y = rd(a), rd(b)
    if len(x) != len(y): return float('inf')
    return max((abs(p - q) for p, q in zip(x, y)), default=0.0)
def verdict(name, ok, detail=''):
    global fails; fails += not ok; print(('PASS' if ok else 'FAIL'), name, detail, flush=True)
for sname, src in (('S1', S1), ('DI', DI)):
    for block in (64, 512):
        t = f'{sname}-{block}'
        a = run(base, f'{t}-base', src, block, ['--fixture-in', str(LEGACY), '--fixture-out', str(work / f'{t}-base.xml')])
        b = run(cand, f'{t}-cand', src, block, ['--fixture-in', str(LEGACY), '--fixture-out', str(work / f'{t}-cand.xml')])
        verdict(f'L1 {t} old build == candidate on legacy fixture (sha256)', sha(a) == sha(b), f'{sha(a)} {sha(b)}')
        xml1 = (work / f'{t}-cand.xml').read_text()
        verdict(f'L2 {t} legacy re-save has no drtFilterLaw', 'drtFilterLaw' not in xml1)
        c = run(cand, f'{t}-reopen', src, block, ['--fixture-in', str(work / f'{t}-cand.xml'), '--fixture-out', str(work / f'{t}-cand2.xml')])
        verdict(f'L2 {t} re-opened legacy == original (sha256)', sha(c) == sha(a))
        verdict(f'L2 {t} second re-save still legacy', 'drtFilterLaw' not in (work / f'{t}-cand2.xml').read_text())
        sets = ['--all-off', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'drtOn=1', '--set', 'drtDist=4.2', '--set', 'drtFilter=3.7']
        n = run(cand, f'{t}-new', src, block, [*sets, '--fixture-out', str(work / f'{t}-new.xml')])
        verdict(f'L3 {t} fresh instance saves drtFilterLaw=rc', 'drtFilterLaw="rc"' in (work / f'{t}-new.xml').read_text())
        n2 = run(cand, f'{t}-new-reopen', src, block, ['--fixture-in', str(work / f'{t}-new.xml'), '--fixture-out', str(work / f'{t}-new2.xml')])
        verdict(f'L3 {t} re-opened new-law state == original (sha256)', sha(n) == sha(n2), f'{sha(n)} {sha(n2)}')
        verdict(f'L3 {t} new-law second re-save keeps rc', 'drtFilterLaw="rc"' in (work / f'{t}-new2.xml').read_text())
        verdict(f'L4 {t} new law audibly differs from legacy', maxdiff(a, n) > 0.01, f'maxdiff {maxdiff(a, n):.4f}')
print('FAILS', fails); sys.exit(1 if fails else 0)
