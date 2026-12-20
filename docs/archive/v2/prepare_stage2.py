"""Stage 2 plan: interpolation points 37/68 % (mono) and the full Stereo set.

Only creates NEW files: stage2-plan.tsv and a few stereo synthetic inputs
(S7s_*, S8s_*). Existing plans, inputs and logs are not touched.
Run:  python3 -I prepare_stage2.py
"""
from pathlib import Path
import array, csv, random, math, wave

D = Path(__file__).parent
S = D / 'inputs/synthetic'
R = D / 'runs/2026-12-19-v2'
SR = 48000
INT32 = 2147483647
db = lambda v: 10 ** (v / 20)


def save_stereo(name, left, right):
    data = array.array('i', [0]) * (2 * len(left))
    data[::2] = left
    data[1::2] = right
    p = S / (name + '.wav')
    with wave.open(str(p), 'wb') as w:
        w.setparams((2, 4, SR, 0, 'NONE', 'not compressed'))
        w.writeframes(data.tobytes())
    return p


# ---------------------------------------------------------------- inputs
def make_inputs():
    """Stereo noise (12 s) and stereo impulses with a long tail (40 s)."""
    amp = db(-18) * INT32
    n = 12 * SR
    lead, tail = SR, 2 * SR
    def noise(seed):
        rng = random.Random(seed)
        x = array.array('i', [0]) * (lead + n + tail)
        for i in range(n):
            x[lead + i] = round(rng.uniform(-amp, amp))
        return x
    a, b = noise(571), noise(572)
    zero = array.array('i', [0]) * len(a)
    neg = array.array('i', (-v for v in a))
    save_stereo('S7s_L', a, zero)
    save_stereo('S7s_R', zero, a)
    save_stereo('S7s_LR', a, a)
    save_stereo('S7s_anti', a, neg)
    save_stereo('S7s_indep', a, b)  # decorrelated L/R, seeds 571/572
    # impulses -12 dBFS, 1 s lead-in, 40 s total
    total = 40 * SR
    imp = round(db(-12) * INT32)
    def impulse(l, r):
        L = array.array('i', [0]) * total
        Rr = array.array('i', [0]) * total
        L[SR], Rr[SR] = l * imp, r * imp
        return L, Rr
    for name, lr in (('L', (1, 0)), ('R', (0, 1)), ('LR', (1, 1)), ('anti', (1, -1))):
        save_stereo('S8s_' + name, *impulse(*lr))


# ---------------------------------------------------------------- plan
rows = []
seen_ids = set()
for f, col in (('plan.csv', 'case'), ('stereo-plan.tsv', 'case'), ('extra-plan.tsv', 'case')):
    p = R / f
    if p.exists():
        with p.open(newline='') as fh:
            for row in csv.DictReader(fh, delimiter=',' if f.endswith('csv') else '\t'):
                seen_ids.add(row[col])


def inp(name):
    return str((S / (name + '.wav')).resolve())


def add(case, mode, block, input_name, params, family='', x='', ref_lo='', ref_hi='', x_lo='', x_hi='', bpm=120):
    if case in seen_ids:
        return
    seen_ids.add(case)
    enc = ';'.join(f'{i}={v:.9g}' for i, v in sorted(params.items()))
    rows.append([case, block, inp(input_name), enc, 1, mode, bpm, family, x, ref_lo, ref_hi, x_lo, x_hi])


G = (0, .25, .5, .75, 1)
POINTS = {.37: (.25, .5), .68: (.5, .75)}  # neighbours on the existing grid


def fmt(v):
    return ('%g' % v)


def interp(family, block, input_name, make_params, ref_id, x_values=(.37, .68), nb=None):
    """ref_id(v) -> case id on the existing grid for grid value v (or None).
    nb optionally overrides the neighbour grid values: {x: (lo, hi)}."""
    for x in x_values:
        lo, hi = (nb or POINTS)[x]
        rl, rh = (ref_id(lo), ref_id(hi)) if ref_id else ('', '')
        add(f'interp_{family}_{fmt(x)}', 'mono', block, input_name, make_params(x),
            family, x, rl, rh, lo, hi)


# --- 37 / 68 % points, mono --------------------------------------------
for st_mode in range(3):
    interp(f'wow{st_mode}_pedal', 'WOW', 'S2_wow',
           lambda x, m=st_mode: {7: 1, 8: 1, 9: x, 10: 1, 11: m / 2},
           lambda v, m=st_mode: f'wow_{m}_{round(v * 100):03d}' if v in (.25, .5, .75) else None)
    interp(f'wow{st_mode}_mix', 'WOW', 'S2_wow',
           lambda x, m=st_mode: {7: 1, 8: 1, 9: .75, 10: x, 11: m / 2},
           lambda v, m=st_mode: f'wow_{m}_mix_{fmt(v)}')
for voice in (13, 14, 15):
    interp(f'oct{voice}', 'OCT', 'S2_-18',
           lambda x, vv=voice: {7: 1, 12: 1, 13: 0, 14: 0, 15: 0, vv: x},
           lambda v, vv=voice: f'oct_{vv}_{fmt(v)}')
interp('phaser_rate', 'Phaser', 'S7_noise', lambda x: {16: 1, 25: 1, 26: x}, lambda v: f'phaser_{fmt(v)}')
for i in (28, 29, 30, 31):
    for noise in ('S7_noise', 'S7_tone'):
        interp(f'chorus{i}_{noise}', 'Chorus', noise,
               lambda x, ii=i: {16: 1, 27: 1, 28: .5, 29: .5, 30: .5, 31: 1, ii: x},
               lambda v, ii=i, nn=noise: f'chorus_{ii}_{fmt(v)}_{nn}')
# doubler ids are in ms; spread = (ms-3)/17. Neighbours: 9/12 ms for .37, 12/16 ms for .68
DBL = {9: 6 / 17, 12: 9 / 17, 16: 13 / 17}
for x, (a, b) in ((.37, (9, 12)), (.68, (12, 16))):
    add(f'interp_doubler_spread_{fmt(x)}', 'mono', 'Doubler', 'S7_noise', {5: 1, 6: x}, 'doubler_spread', x,
        f'doubler_{a}', f'doubler_{b}', DBL[a], DBL[b])
interp('gate_thr', 'Gate', 'S6_-60_220', lambda x: {2: 1, 3: x}, None)
for a, b, blk in ((17, 18, 'OD'), (21, 22, 'DRT')):
    OB = {.37: (0, .5), .68: (.5, 1)}
    interp(f'{blk}_dist', blk, 'S3', lambda x, a=a, b=b: {16: 1, a: 1, b: x, b + 1: .5, b + 2: .5},
           lambda v, a=a: f'pedal_{a}_{fmt(v)}_0.5', nb=OB)
    interp(f'{blk}_level', blk, 'S3', lambda x, a=a, b=b: {16: 1, a: 1, b: .25, b + 1: x, b + 2: .5},
           lambda v, a=a: f'pedal_{a}_0.25_level_{fmt(v)}')
    interp(f'{blk}_tone', blk, 'S3', lambda x, a=a, b=b: {16: 1, a: 1, b: .5, b + 1: .5, b + 2: x},
           lambda v, a=a: f'pedal_{a}_0.5_{fmt(v)}', nb=OB)
eq = {34: 1, 83: 1, 108: 1, **{i: .5 for i in range(109, 118)}, 118: 0, 119: 1}
for i in range(109, 118):
    interp(f'eq{i}', 'EQ', 'S1', lambda x, ii=i: {**eq, ii: x}, None)
for i in (118, 119):
    interp(f'eq{i}', 'EQ', 'S1', lambda x, ii=i: {**eq, ii: x}, lambda v, ii=i: f'eq_{ii}_{fmt(v)}')
dly = {120: 1, 121: 1, 122: 1, 123: .5, 124: .5, 125: .295781821, 127: 0, 128: 0, 130: 0, 131: 0}
for i in (122, 123, 124, 127, 128):
    interp(f'delay{i}', 'Delay', 'S8',
           lambda x, ii=i: {**dly, 123: 0 if ii == 122 else .5, ii: x},
           lambda v, ii=i: f'delay_{ii}_{fmt(v)}')
rev = {120: 1, 132: 1, 133: 1, 134: 0, 135: .5, 136: 0, 137: 1}
for sh in (0, 1):
    interp(f'reverb{sh}_decay', 'Shimmer' if sh else 'Reverb', 'S8',
           lambda x, s=sh: {**rev, 134: s, 135: x}, lambda v, s=sh: f'reverb_{s}_{fmt(v)}')
for i in (133, 136, 137):
    interp(f'reverb{i}', 'Reverb', 'S8', lambda x, ii=i: {**rev, ii: x}, lambda v, ii=i: f'reverb_{ii}_{fmt(v)}')
interp('transpose_cents', 'Transpose', 'S2_-18', lambda x: {4: x}, None)  # -3.12 st / +4.32 st
for amp, gain, out in ((0, 36, 40), (1, 41, 48), (2, 49, 56)):
    base = {32: 1, 33: 0, 34: amp / 2, **{i: .5 for i in range(gain, out + 1)}}
    interp(f'amp{amp}_gain', 'Amp', 'S3', lambda x, b=base, g=gain: {**b, g: x},
           lambda v, aa=amp: f'amp_{aa}_gain_{fmt(v)}')

# --- Stereo set --------------------------------------------------------
make_inputs()
KINDS = ('L', 'R', 'LR', 'anti')
noise_blocks = [
    ('Transpose', {4: (-5 + 12) / 24}),
    ('Gate', {2: 1, 3: (-60 + 90) / 80}),
    ('WOW', {7: 1, 8: 1, 9: .5, 10: 1, 11: 0}),
    ('OCT', {7: 1, 12: 1, 13: 1, 14: 0, 15: 0}),
    ('Phaser', {16: 1, 25: 1, 26: .5}),
    ('Chorus', {16: 1, 27: 1, 28: .5, 29: .5, 30: .5, 31: 1}),
    ('Doubler', {5: 1, 6: .176470588}),
    ('OD', {16: 1, 17: 1, 18: .5, 19: .5, 20: .5}),
    ('DRT', {16: 1, 21: 1, 22: .5, 23: .5, 24: .5}),
]
for blk, params in noise_blocks:
    for k in KINDS + ('indep',):
        add(f'stereo_{blk.lower()}_{k}_noise', 'stereo', blk, f'S7s_{k}', params)
for k in KINDS:
    add(f'stereo_eq_flat_{k}', 'stereo', 'EQ', f'S1_{k}', eq)
    for sh in (0, 1):
        add(f'stereo_reverb{sh}_{k}', 'stereo', 'Shimmer' if sh else 'Reverb', f'S8s_{k}', {**rev, 134: sh})
    for amp, gain, out in ((0, 36, 40), (1, 41, 48), (2, 49, 56)):
        base = {32: 1, 33: 0, 34: amp / 2, **{i: .5 for i in range(gain, out + 1)}}
        cab = {33: 0, 34: amp / 2, 57: 1, 58: amp / 2, 59: 1, 60 + amp: 0, 63: .3, 64: 0, 65: .5, 66: .5, 67: 0, 71: 0}
        add(f'stereo_amp{amp}_{k}', 'stereo', 'Amp', f'S1_{k}', base)
        add(f'stereo_cab{amp}_{k}', 'stereo', 'Cab', f'S1_{k}', cab)
        add(f'stereo_ampcab{amp}_{k}', 'stereo', 'Amp/Cab', f'S1_{k}', {**base, **cab})

def parse(enc):
    return {int(i): round(float(v), 6) for i, v in (kv.split('=') for kv in enc.split(';') if kv)}


old = {}
with (R / 'plan.csv').open(newline='') as fh:
    for r in csv.DictReader(fh):
        old.setdefault((Path(r['input']).name, tuple(sorted(parse(r['requested_parameters']).items()))), r['case'])
exist = {k[1] for k in old.items()}
ids_old = set(old.values())
for r in rows:
    for col, xv in ((9, 11), (10, 12)):
        if r[col] and r[col] not in ids_old:
            p = parse(r[3])
            key = [i for i, v in p.items() if abs(v - r[8]) < 1e-9][0]
            p[key] = round(r[xv], 6)
            r[col] = old.get((Path(r[2]).name, tuple(sorted(p.items()))), '')

head = ['case', 'block', 'input', 'params', 'repeat', 'mode', 'bpm', 'family', 'x', 'ref_lo', 'ref_hi', 'x_lo', 'x_hi']
out = R / 'stage2-plan.tsv'
with out.open('w', newline='') as f:
    w = csv.writer(f, delimiter='\t')
    w.writerow(head)
    w.writerows(rows)
n_m = sum(1 for r in rows if r[5] == 'mono')
print(f'{len(rows)} cases: {n_m} mono interpolation, {len(rows) - n_m} stereo -> {out}')
