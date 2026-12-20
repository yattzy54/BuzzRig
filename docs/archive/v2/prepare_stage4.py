"""Stage 4 plan: real DI (A01-B02) with SPEC-V2 chains that were not rendered yet, long-tail variants, Transpose on B01/B02.

Reads DI paths from runs/2026-12-19-v2/di-items.tsv and chain settings from plan.csv (identical parameters as the
already rendered chains), writes runs/2026-12-19-v2/stage4-plan.tsv (column 'tail' = seconds of silence appended to the
item so that Apply FX keeps the natural decay; the DI files themselves are not copied or modified).
Run:  python3 -I prepare_stage4.py
"""
from pathlib import Path
import csv, re

D = Path(__file__).parent
R = D / 'runs/2026-12-19-v2'

di = {}
with (R / 'di-items.tsv').open() as f:
    for row in csv.DictReader(f, delimiter='\t'):
        di[row['name'][:3]] = row['path']          # 'A01' .. 'B02'
assert len(di) == 8, di.keys()
old = {r['case']: r for r in csv.DictReader((R / 'plan.csv').open())}
chain = lambda name: old[name]['requested_parameters']

rows = []


def add(case, block, key, params, tail=0):
    rows.append([case, block, di[key], params, 1, 'mono', 120, '', '', '', '', '', '', tail])


# 1) chains of SPEC section 7 that were only rendered for some of their inputs
add('s4_chain_low_rhythm_B01', 'Chain', 'B01', chain('chain_low_rhythm_A01'))
add('s4_chain_pedal_B02', 'Chain', 'B02', chain('chain_pedal_A04'))
add('s4_chain_clean_stereo_B02', 'Chain', 'B02', chain('chain_clean_stereo_A03'))
add('s4_chain_space_B02', 'Chain', 'B02', chain('chain_space_A04'))
add('s4_chain_wide_rhythm_B01', 'Chain', 'B01', chain('chain_wide_rhythm_A06'))
# 2) the same time-based chains with their natural tail (the earlier Apply FX renders keep ~1 s only)
for key, name, src in (('A03', 'clean_stereo', 'chain_clean_stereo_A03'), ('B02', 'clean_stereo', 'chain_clean_stereo_A03'),
                       ('A04', 'space', 'chain_space_A04'), ('B02', 'space', 'chain_space_A04')):
    add(f's4_chain_{name}_{key}_tail', 'Chain', key, chain(src), tail=20 if name == 'space' else 10)
# 3) Transpose on the independent B takes (A01-A06 were rendered earlier)
for key in ('B01', 'B02'):
    for st in (-12, -5, 7):
        add(f's4_transpose_{st:+03d}_{key}', 'Transpose', key, f'4={(st + 12) / 24:.9g}')

head = ['case', 'block', 'input', 'params', 'repeat', 'mode', 'bpm', 'family', 'x', 'ref_lo', 'ref_hi', 'x_lo', 'x_hi', 'tail']
with (R / 'stage4-plan.tsv').open('w', newline='') as f:
    w = csv.writer(f, delimiter='\t')
    w.writerow(head)
    w.writerows(rows)
print(len(rows), 'cases ->', R / 'stage4-plan.tsv')
