"""Stage 3 plan: Cab microphones (L and R), position x distance grid, remaining Amp knobs. All mono-mode cases.

Needs runs/2026-12-19-v2/mic-types.tsv (made by discover-mics.lua). Writes runs/2026-12-19-v2/stage3-plan.tsv
in the same format as stage2-plan.tsv, so capture-stage2.lua can render it (set PLAN there).
'Custom IR' slots are skipped: their content is user data and unknown.
Run:  python3 -I prepare_stage3.py
"""
from pathlib import Path
import csv, re

D = Path(__file__).parent
S = D / 'inputs/synthetic'
R = D / 'runs/2026-12-19-v2'

mics = {}   # param -> [(name, mid_norm)]
with (R / 'mic-types.tsv').open() as f:
    for row in csv.DictReader(f, delimiter='\t'):
        p = int(row['param'])
        if p == 58 or row['name'] == 'Custom IR':
            continue
        mics.setdefault(p, []).append((row['name'], round((float(row['first_norm']) + float(row['last_norm'])) / 2, 4)))

rows = []
seen = set()


def inp(n):
    return str((S / (n + '.wav')).resolve())


def add(case, block, input_name, params):
    assert case not in seen, case
    seen.add(case)
    rows.append([case, block, inp(input_name), ';'.join(f'{i}={v:.9g}' for i, v in sorted(params.items())),
                 1, 'mono', 120, '', '', '', '', '', ''])


slug = lambda s: re.sub(r'[^a-z0-9]+', '', s.lower())
AMP = ('cln', 'rst', 'hot')

for amp in range(3):
    # microphones, left path only / right path only, impulse input
    for name, v in mics[60 + amp]:
        add(f's3_micL_{AMP[amp]}_{slug(name)}', 'Cab', 'S1',
            {33: 0, 34: amp / 2, 57: 1, 58: amp / 2, 59: 1, 60 + amp: v, 63: .3, 64: 0, 65: .5, 66: .5, 67: 0, 71: 0})
    for name, v in mics[72 + amp]:
        add(f's3_micR_{AMP[amp]}_{slug(name)}', 'Cab', 'S1',
            {33: 0, 34: amp / 2, 57: 1, 58: amp / 2, 59: 0, 71: 1, 72 + amp: v, 75: .3, 76: 0, 77: .5, 78: .5, 79: 0})
    # position x distance with the default mic (Dynamic 57), left path
    for pos in (0, .25, .5, .75, 1):
        for dist in (0, .5, 1):
            add(f's3_pos{pos:g}_dist{dist:g}_{AMP[amp]}', 'Cab', 'S1',
                {33: 0, 34: amp / 2, 57: 1, 58: amp / 2, 59: 1, 60 + amp: 0, 63: pos, 64: dist, 65: .5, 66: .5, 67: 0, 71: 0})

# remaining amp knobs (gain is in the stage 2 interpolation set)
knobs = {0: ((36, 40), (37, 38, 39, 40)), 1: ((41, 48), (42, 43, 44, 45, 46, 47, 48)), 2: ((49, 56), (50, 51, 52, 53, 54, 55, 56))}
for amp, ((lo, hi), idxs) in knobs.items():
    base = {32: 1, 33: 0, 34: amp / 2, **{i: .5 for i in range(lo, hi + 1)}}
    for i in idxs:
        for v in (0, .25, .75, 1):
            add(f's3_{AMP[amp]}_knob{i}_{v:g}', 'Amp', 'S2_-18', {**base, i: v})
base = {32: 1, 33: 0, 34: 0, **{i: .5 for i in range(36, 41)}}
for v in (0, 1):
    add(f's3_cln_bright_{v}', 'Amp', 'S2_-18', {**base, 35: v})

head = ['case', 'block', 'input', 'params', 'repeat', 'mode', 'bpm', 'family', 'x', 'ref_lo', 'ref_hi', 'x_lo', 'x_hi']
with (R / 'stage3-plan.tsv').open('w', newline='') as f:
    w = csv.writer(f, delimiter='\t')
    w.writerow(head)
    w.writerows(rows)
print(len(rows), 'cases ->', R / 'stage3-plan.tsv')
print({k: len(v) for k, v in mics.items()})
