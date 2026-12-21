#!/usr/bin/env python3
"""07-s4-tone · knob-law probe. Usage (repo root): python3 -I 07-s4-tone.py REF_DIR(s4tone) WORK_DIR INPUT_WAV
For each reference Tone/Filter position (0, .25, .5, .75, 1 at Dist .5, Level .5) compare the S4 fundamental response (offset removed,
1/6-oct 65 Hz-8 kHz, archive S4Drive measurement) with BuzzRig Tone/Filter swept 0..10 step 0.5; report same-position fr_rms,
best-matching position and its fr_rms, plus the reference's own span of curves. Renders with build/buzzrig_render, block 512."""
import importlib.util, math, statistics, subprocess, sys
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve()
args = sys.argv[1:]
sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG)
m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A; LEAD = 72000
ref_dir, work, inp = Path(args[0]), Path(args[1]), args[2]
work.mkdir(parents=True, exist_ok=True)


def fr(l):
    F, IN = m._s4_input()
    rows = m._s4_split(m._s4_power(l), F)
    bins = {}
    for (f, ef, *_), ie in zip(rows, IN):
        if 65 <= f <= 8000 and ef > 0 and ie[1] > 0:
            bins.setdefault(round(6 * math.log2(f / 65)), []).append(10 * math.log10(ef / ie[1]))
    return {b: statistics.median(v) for b, v in bins.items()}


def cmp(a, b):
    d = [a[k] - b[k] for k in sorted(a) if k in b]
    off = statistics.median(d)
    return off, math.sqrt(sum((x - off) ** 2 for x in d) / len(d)), max(abs(x - off) for x in d)


def render(pedal, knob, out):
    sets = (['odOn=1', 'odDrive=5', 'odLevel=5', f'odTone={knob:g}'] if pedal == '17' else
            ['drtOn=1', 'drtDist=5', 'drtLevel=5', f'drtFilter={knob:g}'])
    cmd = ['build/buzzrig_render', '--in', inp, '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0',
           '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1']
    for s in sets + ['chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1']:
        cmd += ['--set', s]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)


for pedal, label in (('17', 'OD Tone'), ('21', 'DRT Filter')):
    ours = {}
    for k in range(0, 21):
        knob = k / 2
        out = work / f'{pedal}_{knob:g}.wav'
        render(pedal, knob, out)
        ours[knob] = fr(A.decode(out)[0])
    refs = {}
    for t in (0, 0.25, 0.5, 0.75, 1):
        f = A.decode(ref_dir / f'tone_{pedal}_{t:g}_S4_-18_r1.wav')[0][LEAD:]
        refs[t] = fr(f)
    print(f'## {label} (Dist/Drive 5, Level 5; ref position t -> BuzzRig nominal 10t)')
    print('ref_t\tnominal\tsame_off\tsame_rms\tsame_max\tbest_pos\tbest_off\tbest_rms\tbest_max')
    for t, r in refs.items():
        nom = 10 * t
        o, rms, mx = cmp(ours[nom], r)
        best = min(ours, key=lambda k: cmp(ours[k], r)[1])
        bo, brms, bmx = cmp(ours[best], r)
        print(f'{t:g}\t{nom:g}\t{o:+.2f}\t{rms:.2f}\t{mx:.2f}\t{best:g}\t{bo:+.2f}\t{brms:.2f}\t{bmx:.2f}')
    ts = list(refs)
    print('ref span (rms between ref curves 0 vs 1 / .5 vs 0 / .5 vs 1):', ' / '.join(f'{cmp(refs[a], refs[b])[1]:.2f}' for a, b in ((0, 1), (0.5, 0), (0.5, 1))))
    print('ours span (same pairs, nominal 0/5/10):', ' / '.join(f'{cmp(ours[10 * a], ours[10 * b])[1]:.2f}' for a, b in ((0, 1), (0.5, 0), (0.5, 1))))
    print('ref curve @0, .5, 1 (dB re dry, bins 65..8k by 1/6 oct): ')
    for t in (0, 0.5, 1):
        print('  ref', t, ' '.join(f'{65 * 2 ** (b / 6):.0f}:{refs[t][b]:+.1f}' for b in sorted(refs[t])[::4]))
    for knob in (0, 5, 10):
        print('  ours', knob, ' '.join(f'{65 * 2 ** (b / 6):.0f}:{ours[knob][b]:+.1f}' for b in sorted(ours[knob])[::4]))
    print()
