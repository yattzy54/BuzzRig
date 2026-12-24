#!/usr/bin/env python3
"""11-cab-96k: buzzrig_render of the base and of the candidate.

  11-cab-96k.py old  BASE CANDIDATE DI.wav IR.wav   projects of the base at 44.1/48/96 kHz: samples and saved state must be equal;
                                                    new instances at 44.1/48 kHz: samples must be equal
  11-cab-96k.py loud BASE CANDIDATE DI.wav IR.wav   LUFS-I at 48 and 96 kHz: cabinets, slots, ball, DYNAMICS, own IR, programs
  11-cab-96k.py rt   BASE CANDIDATE DI.wav IR.wav   44.1/48/96 kHz, blocks 1/64/512/4096: allocations, state, latency as in the base, no NaN
  11-cab-96k.py di   CANDIDATE FOLDER RATE          the four cabinets on seven DI: LUFS-I at RATE minus 48 kHz, alone and behind the amp
  11-cab-96k.py irs  BASE CANDIDATE FOLDER RATE OWN_IRS MICS   own IRs in slot A, RATE minus 48 kHz: MICS (a folder) on seven DI, alone and
                                                    behind the amp; OWN_IRS (a library) the middle file of every folder on A01, A04, B01, B02
Six more IR files after IR.wav (old, rt, loud) add the cases with own IRs in all slots.
Needs numpy, scipy, soundfile, pyloudnorm. The DI (48 kHz) is resampled for `loud`, only relabelled for `old`."""
import subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np, soundfile as sf, pyloudnorm as pyln
from scipy.signal import resample_poly

if sys.argv[1] == 'di':
    exe, folder, rate = str(Path(sys.argv[2]).resolve()), Path(sys.argv[3]), int(sys.argv[4])
    tmp = tempfile.TemporaryDirectory(dir=Path(exe).parent); T = Path(tmp.name); names = 'A01 A02 A03 A04 A06 B01 B02'.split()

    def one(job):
        k, d, amp = job; v = []
        y, _ = sf.read(folder / f'DI_{d}.wav', always_2d=True); y = y[5 * 48000:25 * 48000]
        for r in (48000, rate):
            i, o = T / f'{k}{d}{r}i.wav', T / f'{k}{d}{r}o.wav'
            sf.write(i, resample_poly(y, r // 300, 160, axis=0), r, subtype='FLOAT')
            subprocess.run([exe, '--in', i, '--out', o, '--quiet', *([] if amp else ['--all-off']), '--set', 'cabSecOn=1', '--set', 'cabAOn=1', '--set', 'cabBOn=0',
                            '--cab-preset', f'A={k}'], check=True, capture_output=True)
            v.append(pyln.Meter(r).integrated_loudness(sf.read(o, always_2d=True)[0])); i.unlink(); o.unlink()
        return v[1] - v[0]
    print(' ' * 14 + '  '.join(f'{n:>5}' for n in names))
    for amp in (False, True):
        for k in range(4):
            with ThreadPoolExecutor(5) as ex: v = list(ex.map(one, [(k, d, amp) for d in names]))
            print('amp + cab' if amp else 'cab      ', k, ' ', '  '.join(f'{q:+5.2f}' for q in v))
    sys.exit()

if sys.argv[1] == 'irs':
    b0, c0, folder, rate = str(Path(sys.argv[2]).resolve()), str(Path(sys.argv[3]).resolve()), Path(sys.argv[4]), int(sys.argv[5])
    tmp = tempfile.TemporaryDirectory(dir=Path(c0).parent); T = Path(tmp.name); alls = 'A01 A02 A03 A04 A06 B01 B02'.split()
    for d in alls:
        y, _ = sf.read(folder / f'DI_{d}.wav', always_2d=True); y = y[5 * 48000:17 * 48000]
        for r in (48000, rate): sf.write(T / f'{d}{r}.wav', resample_poly(y, r // 300, 160, axis=0), r, subtype='FLOAT')
    own = []
    for q in sorted(p for p in Path(sys.argv[6]).iterdir() if p.is_dir()):
        w = sorted(f for f in q.rglob('*') if f.suffix.lower() == '.wav' and not f.name.startswith('._'))
        if w: own.append(w[len(w) // 2])
    mics = sorted(f for f in Path(sys.argv[7]).glob('*.wav') if not f.name.startswith('._'))

    def one(job):
        f, d, amp, exe = job; v = []
        for r in (48000, rate):
            o = T / f'{abs(hash(job))}{r}.wav'
            subprocess.run([exe, '--in', T / f'{d}{r}.wav', '--out', o, '--quiet', '--warmup-sec', '0.2', *([] if amp else ['--all-off']), '--set', 'cabSecOn=1', '--set', 'cabAOn=1',
                            '--set', 'cabBOn=0', '--ir', f'A={f}'], check=True, capture_output=True)
            v.append(pyln.Meter(r).integrated_loudness(sf.read(o, always_2d=True)[0])); o.unlink()
        return v[1] - v[0]
    worst = bad = n = 0
    for title, files, dis, amps in (('microphones', mics, alls, (False, True)), ('library', own, ['A01', 'A04', 'B01', 'B02'], (False,))):
        for f in files:
            info = sf.info(f); was = one((f, 'A01', False, b0))
            with ThreadPoolExecutor(5) as ex: v = list(ex.map(one, [(f, d, a, c0) for a in amps for d in dis]))
            m = max(v, key=abs); n += len(v); bad += sum(abs(q) > 0.3 for q in v); worst = max(worst, abs(m))
            print(f'{title:12s} {info.samplerate:6d} {info.channels}ch {info.frames / info.samplerate * 1000:6.0f} ms  base A01 {was:+.2f}  worst {m:+.2f}  |', ' '.join(f'{q:+.2f}' for q in v), ' ', f.name, flush=True)
    print(f'{n} cases, above 0.3 LU: {bad}, worst {worst:.2f}')
    sys.exit(int(bad > 0))

mode, base, cand, di, ir = sys.argv[1], *(str(Path(a).resolve()) for a in sys.argv[2:6])
keep = tempfile.TemporaryDirectory(dir=Path(cand).parent); W = Path(keep.name)
x, sr = sf.read(di, always_2d=True); assert sr == 48000
x = x[5 * sr:({'old': 9, 'rt': 7}.get(mode, 20)) * sr]
INS = {}
for r, (up, down) in {44100: (147, 160), 48000: (1, 1), 96000: (2, 1)}.items():
    INS[r] = W / f'in{r}.wav'
    sf.write(INS[r], x if mode == 'old' else resample_poly(x, up, down, axis=0), r, subtype='FLOAT')

on = lambda s: [a for c in s for a in ('--set', f'cab{c}On=1')]
off = lambda s: [a for c in s for a in ('--set', f'cab{c}On=0')]
only = ['--all-off', '--set', 'cabSecOn=1']
CASES = {f'cabinet {k}': [*only, *on('A'), *off('B'), '--cab-preset', f'A={k}'] for k in range(4)}
CASES['A+B: 2+1'] = [*only, *on('AB'), '--cab-preset', 'A=2', '--cab-preset', 'B=1']
CASES['A+B: 0+3'] = [*only, *on('AB'), '--cab-preset', 'A=0', '--cab-preset', 'B=3']
six = [*only, *on('ABCDEF'), *(a for i, s in enumerate('ABCDEF') for a in ('--cab-preset', f'{s}={i % 4}'))]
CASES['six slots'] = six
CASES['six slots, ball'] = [*six, '--set', 'irBallOn=1', '--set', 'irBallRotation=70', '--set', 'irBallTilt=25']
CASES['A+B, DYNAMICS 100'] = [*CASES['A+B: 2+1'], '--set', 'cabDynamics=100']
CASES['own IR in A'] = [*only, *on('A'), *off('B'), '--ir', f'A={ir}']
CASES['own IR in A, 1 in B'] = [*only, *on('AB'), '--ir', f'A={ir}', '--cab-preset', 'B=1']
if len(sys.argv) == 12:
    files = [a for s, f in zip('ABCDEF', sys.argv[6:]) for a in ('--ir', f'{s}={Path(f).resolve()}')]
    CASES['six own IRs'] = [*only, *files, *on('ABCDEF')]
    CASES['six own IRs, ball, DYN'] = [*CASES['six own IRs'], '--set', 'irBallOn=1', '--set', 'irBallRotation=70', '--set', 'irBallTilt=25', '--set', 'cabDynamics=100']
    CASES['program 7, own IRs'] = ['--program', '7', *files[:4]]
CASES['new instance'] = []
CASES |= {f'program {n}': ['--program', str(n)] for n in range(18)}


def render(exe, name, args, rate, block=512, fixture=False):
    o, q = W / f'{name}.wav', W / f'{name}.xml'
    subprocess.run([exe, '--in', INS[rate], '--out', o, '--block', str(block), '--quiet', *args, *(['--fixture-out', q] if fixture else [])], check=True, capture_output=True)
    y, _ = sf.read(o, always_2d=True, dtype='float32'); o.unlink()
    return y, q


def old(job):
    i, (kind, name, rate, block) = job
    args = CASES[name]
    if kind == 'project':
        _, q = render(base, f'{i}p', args, rate, block, True); args = ['--fixture-in', q]
    a, b = render(base, f'{i}a', args, rate, block, True), render(cand, f'{i}b', args, rate, block, True)
    return kind, name, rate, block, np.array_equal(a[0], b[0]), kind != 'project' or a[1].read_bytes() == b[1].read_bytes()


if mode == 'old':
    jobs = [('project', n, r, b) for n in CASES for r, b in ((44100, 512), (48000, 64), (96000, 512), (96000, 4096))]
    jobs += [('new instance', n, r, 512) for n in CASES for r in (44100, 48000)]
    with ThreadPoolExecutor(5) as ex: res = list(ex.map(old, enumerate(jobs)))
    bad = [r for r in res if not (r[4] and r[5])]
    for kind in ('project', 'new instance'):
        rows = [r for r in res if r[0] == kind]; print(f'{kind}: equal {sum(r[4] and r[5] for r in rows)} of {len(rows)}')
    for r in bad: print('  DIFFERENT', *r)
    sys.exit(bool(bad))

if mode == 'rt':
    def rt(job):
        i, (name, rate, block) = job; got = []
        for k, exe in enumerate((base, cand)):
            o = W / f'{i}-{k}.wav'
            r = subprocess.run([exe, '--in', INS[rate], '--out', o, '--block', str(block), '--quiet', '--alloc-check', '--state-check', '--sr-check', '--print-latency', '--warmup-sec', '0.01' if block == 1 else '0.1', *CASES[name]],
                               check=True, capture_output=True, text=True)
            y = sf.read(o, dtype='float32')[0]; o.unlink()
            got.append((dict(l.split('\t')[:2] for l in r.stdout.splitlines() if l.count('\t') == 1), bool(np.isfinite(y).all() and np.abs(y).max() > 0)))
        c = got[1][0]; late = [{q: v for q, v in g.items() if 'latency' in q} for g, _ in got]
        ok = c['alloc_check_probe_active'] == '1' and c['alloc_check_new_calls'] == c['state_check_param_mismatch'] == c['state_check_slot_mismatch'] == '0'
        return name, rate, block, ok and late[0] == late[1] != {} and got[1][1], c
    jobs = [(n, r, b) for n in ('A+B, DYNAMICS 100', 'six slots, ball', *(('six own IRs, ball, DYN',) if 'six own IRs' in CASES else ()), 'own IR in A, 1 in B', 'program 0', 'program 15') for r in INS for b in (1, 64, 512, 4096)]
    with ThreadPoolExecutor(5) as ex: res = list(ex.map(rt, enumerate(jobs)))
    print(f'PASS {sum(r[3] for r in res)} of {len(res)}')
    for r in res:
        if not r[3]: print('  FAIL', *r)
    sys.exit(not all(r[3] for r in res))

lufs = lambda y, r: pyln.Meter(r).integrated_loudness(y.astype(float))
jobs = [(n, e, r) for n in CASES for e, r in ((base, 44100), (base, 48000), (base, 96000), (cand, 44100), (cand, 48000), (cand, 96000))]
with ThreadPoolExecutor(5) as ex:
    val = dict(zip(jobs, ex.map(lambda j: lufs(render(j[1], str(jobs.index(j)), CASES[j[0]], j[2])[0], j[2]), jobs)))
print(f'{"LUFS-I":22s} {"48 base":>8s} {"48 new":>8s} | against 48: 44.1 base, new; 96 base, new')
for n in CASES:
    b, c = ([val[n, e, r] for r in (44100, 48000, 96000)] for e in (base, cand))
    print(f'{n:22s} {b[1]:8.2f} {c[1]:8.2f} | {b[0] - b[1]:+6.2f} {c[0] - c[1]:+6.2f}  {b[2] - b[1]:+6.2f} {c[2] - c[1]:+6.2f}')
