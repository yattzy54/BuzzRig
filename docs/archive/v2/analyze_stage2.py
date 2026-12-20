"""Screening metrics for stage 2 (stdlib only).

Reads runs/2026-12-19-v2/stage2-plan.tsv and the rendered WAVs in raw/reference.
Writes runs/2026-12-19-v2/metrics/stage2.csv        - per case peak/RMS per channel, L/R correlation, L<->R leakage
       runs/2026-12-19-v2/metrics/stage2-interp.csv - 37/68 % points vs. linear interpolation (in dB RMS) of the grid
                                                       neighbours; a large deviation marks a non-linear knob taper.
Whole-file RMS is only a first screen. Spectral / tail analysis still has to use the existing analyze_*.py.
Run:  python3 -I analyze_stage2.py
"""
from pathlib import Path
import array, csv, math, struct, sys

D = Path(__file__).parent
R = D / 'runs/2026-12-19-v2'
REF = R / 'raw/reference'
OUT = R / 'metrics'
OUT.mkdir(exist_ok=True)
FLOOR = -200.0


def read_wav(path):
    b = path.read_bytes()
    assert b[:4] == b'RIFF' and b[8:12] == b'WAVE', 'not a WAV'
    pos, fmt, data = 12, None, None
    while pos + 8 <= len(b):
        cid, size = b[pos:pos + 4], struct.unpack('<I', b[pos + 4:pos + 8])[0]
        body = b[pos + 8:pos + 8 + size]
        if cid == b'fmt ':
            tag, ch, rate, _, _, bits = struct.unpack('<HHIIHH', body[:16])
            if tag == 0xFFFE and len(body) >= 26:
                tag = struct.unpack('<H', body[24:26])[0]
            fmt = (tag, ch, rate, bits)
        elif cid == b'data':
            data = body
            break
        pos += 8 + size + (size & 1)
    tag, ch, rate, bits = fmt
    if tag == 3 and bits == 32:
        x = array.array('f'); x.frombytes(data[:len(data) // 4 * 4]); scale = 1.0
    elif tag == 1 and bits == 32:
        x = array.array('i'); x.frombytes(data[:len(data) // 4 * 4]); scale = 2147483648.0
    elif tag == 1 and bits == 16:
        x = array.array('h'); x.frombytes(data[:len(data) // 2 * 2]); scale = 32768.0
    elif tag == 1 and bits == 24:
        n = len(data) // 3
        x = array.array('i', (int.from_bytes(data[3 * i:3 * i + 3], 'little', signed=True) for i in range(n)))
        scale = 8388608.0
    else:
        raise ValueError(f'unsupported format {fmt}')
    return rate, ch, [x[c::ch] for c in range(ch)], scale


def stats(a, scale):
    peak = 0.0
    acc = 0.0
    bad = 0
    for v in a:
        f = v / scale
        if f != f or f in (math.inf, -math.inf):
            bad += 1
            continue
        peak = max(peak, abs(f)); acc += f * f
    rms = math.sqrt(acc / max(1, len(a)))
    d = lambda v: 20 * math.log10(v) if v > 1e-10 else FLOOR
    return d(peak), d(rms), bad, acc


def analyze(path):
    rate, ch, chans, scale = read_wav(path)
    st = [stats(c, scale) for c in chans]
    row = {'rate': rate, 'channels': ch, 'seconds': round(len(chans[0]) / rate, 3)}
    for name, s in zip(('L', 'R'), st[:2]):
        row[f'peak_{name}_db'] = round(s[0], 3); row[f'rms_{name}_db'] = round(s[1], 3)
    row['nan_inf'] = sum(s[2] for s in st)
    row['silent'] = int(all(s[1] <= -120 for s in st))
    if ch >= 2:
        l, r_ = chans[0], chans[1]
        num = sum(a * b for a, b in zip(l, r_)) / (scale * scale)
        den = math.sqrt(st[0][3] * st[1][3]) if st[0][3] > 0 and st[1][3] > 0 else 0
        row['corr_LR'] = round(num / den, 4) if den else ''
        row['lr_diff_db'] = round(st[1][1] - st[0][1], 3)
    return row


PLAN = sys.argv[1] if len(sys.argv) > 1 else 'stage2-plan.tsv'   # e.g. stage3-plan.tsv
TAG = PLAN.replace('-plan.tsv', '')
plan = list(csv.DictReader((R / PLAN).open(), delimiter='\t'))
cache = {}


def get(case):
    if case not in cache:
        p = REF / f'{case}.wav'
        cache[case] = analyze(p) if p.exists() else None
    return cache[case]


fields = ['case', 'mode', 'block', 'input', 'rate', 'channels', 'seconds', 'peak_L_db', 'peak_R_db',
          'rms_L_db', 'rms_R_db', 'corr_LR', 'lr_diff_db', 'nan_inf', 'silent']
done = missing = 0
with (OUT / f'{TAG}.csv').open('w', newline='') as f:
    w = csv.DictWriter(f, fields, extrasaction='ignore')
    w.writeheader()
    for r in plan:
        m = get(r['case'])
        if not m:
            missing += 1; continue
        done += 1
        w.writerow({'case': r['case'], 'mode': r['mode'], 'block': r['block'], 'input': Path(r['input']).name, **m})
print(f'{done} analysed, {missing} not rendered yet -> {OUT / f"{TAG}.csv"}')

rows = []
for r in plan:
    if r['mode'] != 'mono' or not r['ref_lo'] or not r['ref_hi']:
        continue
    m, lo, hi = get(r['case']), get(r['ref_lo']), get(r['ref_hi'])
    if not (m and lo and hi):
        continue
    x, xl, xh = float(r['x']), float(r['x_lo']), float(r['x_hi'])
    t = (x - xl) / (xh - xl)
    for ch in ('L', 'R'):
        a, b, v = lo[f'rms_{ch}_db'], hi[f'rms_{ch}_db'], m[f'rms_{ch}_db']
        if min(a, b, v) <= -120:
            continue
        exp = a + t * (b - a)
        rows.append({'case': r['case'], 'family': r['family'], 'channel': ch, 'x': x, 'ref_lo': r['ref_lo'],
                     'ref_hi': r['ref_hi'], 'rms_lo_db': a, 'rms_hi_db': b, 'rms_measured_db': v,
                     'rms_linear_expected_db': round(exp, 3), 'deviation_db': round(v - exp, 3)})
with (OUT / f'{TAG}-interp.csv').open('w', newline='') as f:
    w = csv.DictWriter(f, list(rows[0]) if rows else ['case'])
    w.writeheader(); w.writerows(rows)
bad = sorted(rows, key=lambda r: -abs(r['deviation_db']))[:10]
print(f'{len(rows)} interpolation comparisons -> {OUT / f"{TAG}-interp.csv"}')
for r in bad:
    print(f"  {r['case']:<40} {r['channel']} dev {r['deviation_db']:+.2f} dB")
