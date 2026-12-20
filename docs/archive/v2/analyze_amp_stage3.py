"""Spectral & harmonic analysis for V2 Amp stage 3 knobs, stage 5 replacements, and stage 2 gain sweeps.

Stdlib only. Reads:
  - runs/2026-12-19-v2/stage3-plan.tsv (74 Amp cases; excludes clipped s3_cln_knob40_1 and s3_hot_knob56_1)
  - runs/2026-12-19-v2/stage5-plan.tsv (unclipped replacements for CLN/HOT Output 100% + 0.75 anchors on S2_-36)
  - runs/2026-12-19-v2/raw/reference/amp_{0,1,2}_gain_*.wav and interp_amp{0,1,2}_gain_*.wav (S3.wav)
  - inputs/synthetic/segments.csv

Writes:
  - runs/2026-12-19-v2/metrics/amp-stage3-summary.csv

Run: python3 -I docs/gojira-measurements/v2/analyze_amp_stage3.py
"""
from pathlib import Path
import array
import csv
import math
import re
import struct

D = Path(__file__).parent
R = D / 'runs/2026-12-19-v2'
REF = R / 'raw/reference'
S = D / 'inputs/synthetic'
OUT = R / 'metrics/amp-stage3-summary.csv'

EXCLUDED_CLIPPED = {'s3_cln_knob40_1', 's3_hot_knob56_1', 's5_hot_output_1_S2m36'}

KNOB_MAP = {
    35: ('CLN', 'Bright'),
    36: ('CLN', 'Gain'),
    37: ('CLN', 'Bass'),
    38: ('CLN', 'Mid'),
    39: ('CLN', 'Treble'),
    40: ('CLN', 'Output'),
    41: ('RST', 'Gain'),
    42: ('RST', 'Bass'),
    43: ('RST', 'Mid'),
    44: ('RST', 'Treble'),
    45: ('RST', 'Master'),
    46: ('RST', 'Presence'),
    47: ('RST', 'Depth'),
    48: ('RST', 'Output'),
    49: ('HOT', 'Gain'),
    50: ('HOT', 'Bass'),
    51: ('HOT', 'Mid'),
    52: ('HOT', 'Treble'),
    53: ('HOT', 'Master'),
    54: ('HOT', 'Presence'),
    55: ('HOT', 'Depth'),
    56: ('HOT', 'Output'),
}

AMP_NAMES = {0: 'CLN', 1: 'RST', 2: 'HOT'}


def db(v):
    return 20.0 * math.log10(max(v, 1e-12))


def read_wav_mono(path):
    b = Path(path).read_bytes()
    assert b[:4] == b'RIFF' and b[8:12] == b'WAVE', f'not a WAV: {path}'
    pos, fmt, data = 12, None, None
    while pos + 8 <= len(b):
        cid, sz = b[pos:pos + 4], struct.unpack('<I', b[pos + 4:pos + 8])[0]
        body = b[pos + 8:pos + 8 + sz]
        if cid == b'fmt ':
            tag, ch, rate, _, _, bits = struct.unpack('<HHIIHH', body[:16])
            if tag == 0xFFFE and len(body) >= 26:
                tag = struct.unpack('<H', body[24:26])[0]
            fmt = (tag, ch, rate, bits)
        elif cid == b'data':
            data = body
            break
        pos += 8 + sz + (sz & 1)
    tag, ch, rate, bits = fmt
    if tag == 3 and bits == 32:
        a = array.array('f')
        a.frombytes(data[:len(data) // 4 * 4])
        scale = 1.0
    elif tag == 1 and bits == 24:
        n = len(data) // 3
        a = array.array('i', (int.from_bytes(data[3 * i:3 * i + 3], 'little', signed=True) for i in range(n)))
        scale = 8388608.0
    elif tag == 1 and bits == 32:
        a = array.array('i')
        a.frombytes(data[:len(data) // 4 * 4])
        scale = 2147483648.0
    elif tag == 1 and bits == 16:
        a = array.array('h')
        a.frombytes(data[:len(data) // 2 * 2])
        scale = 32768.0
    else:
        raise ValueError(f'Unsupported WAV format {fmt} in {path}')
    return rate, [v / scale for v in a[0::ch]]


def load_segments():
    segs = {}
    with (S / 'segments.csv').open() as f:
        for r in csv.DictReader(f):
            inp = r['input']
            desc = r['description']
            if not desc.startswith('['):
                continue
            m = re.match(r'^\[([\d.]+)\]\s*(-?\d+)\s*dBFS$', desc)
            if not m:
                continue
            segs.setdefault(inp, []).append((
                float(m.group(1)),
                int(m.group(2)),
                int(r['start_sample']),
                int(r['end_sample']),
            ))
    return segs


def hann_weights(n):
    denom = max(n - 1, 1)
    return [0.5 - 0.5 * math.cos(2.0 * math.pi * i / denom) for i in range(n)]


_HANN_CACHE = {}


def get_hann(n):
    w = _HANN_CACHE.get(n)
    if w is None:
        w = hann_weights(n)
        _HANN_CACHE[n] = (w, sum(w))
    return _HANN_CACHE[n]


def tone_amp(x, sr, hz):
    n = len(x)
    w, wsum = get_hann(n)
    twopi = 2.0 * math.pi * hz / sr
    c = 0.0
    s = 0.0
    for i, v in enumerate(x):
        vw = v * w[i]
        ang = twopi * i
        c += vw * math.cos(ang)
        s += vw * math.sin(ang)
    return 2.0 * math.hypot(c, s) / max(wsum, 1e-12)


def seg_rms(x):
    return math.sqrt(sum(v * v for v in x) / max(len(x), 1))


def harmonics_220(seg, sr):
    # Use steady 0.5s (or full segment if shorter)
    sub = seg[:min(len(seg), sr // 2)]
    f1 = tone_amp(sub, sr, 220.0)
    hs = [tone_amp(sub, sr, 220.0 * h) for h in range(2, 11)]
    even = math.sqrt(sum(hs[i] ** 2 for i in range(0, 9, 2)))  # H2, H4, H6, H8, H10
    odd = math.sqrt(sum(hs[i] ** 2 for i in range(1, 9, 2)))   # H3, H5, H7, H9
    thd = math.sqrt(sum(v * v for v in hs)) / max(f1, 1e-12)
    denom = max(f1, 1e-12)
    return {
        'f1_220_dbfs': db(f1),
        'thd_220_db': db(thd),
        'even_220_dbc': db(even / denom),
        'odd_220_dbc': db(odd / denom),
        'h2_220_dbc': db(hs[0] / denom),
        'h3_220_dbc': db(hs[1] / denom),
        'h4_220_dbc': db(hs[2] / denom),
        'h5_220_dbc': db(hs[3] / denom),
        'centroid_h': (
            sum((220.0 * (i + 1)) * (a * a) for i, a in enumerate([f1] + hs))
            / max(sum(a * a for a in ([f1] + hs)), 1e-30)
        ),
    }


def analyze_s2(sr, x, s2_segs):
    # Power-weighted centroid across all 12 S2 tone segments (41.2..3520 Hz)
    total_pow = 0.0
    w_freq = 0.0
    band_rms = {}
    h220 = None
    all_steady_sq = 0.0
    all_steady_n = 0
    for hz, _lvl, st, en in s2_segs:
        seg = x[st + sr // 2: en - sr // 20]  # steady 0.95s
        rms = seg_rms(seg)
        p = rms * rms
        total_pow += p
        w_freq += hz * p
        all_steady_sq += sum(v * v for v in seg)
        all_steady_n += len(seg)
        if abs(hz - 82.41) < 0.1:
            band_rms[82] = db(rms)
        elif abs(hz - 220.0) < 0.1:
            band_rms[220] = db(rms)
            h220 = harmonics_220(seg, sr)
        elif abs(hz - 880.0) < 0.1:
            band_rms[880] = db(rms)
        elif abs(hz - 3520.0) < 0.1:
            band_rms[3520] = db(rms)
    centroid = w_freq / max(total_pow, 1e-30)
    overall_rms = math.sqrt(all_steady_sq / max(all_steady_n, 1))
    return overall_rms, band_rms, h220, centroid


def analyze_s3(sr, x, s3_segs):
    # Extract -18 dBFS band RMS (nearest freq match), harmonics at 220 Hz -18 dBFS,
    # and compression from -36 to -6 dBFS at 220 Hz.
    band_rms = {}
    h220 = None
    rms_220_m36 = None
    rms_220_m6 = None
    for hz, lvl, st, en in s3_segs:
        seg = x[st + sr // 2: en - 240]  # last 0.5s
        rms = seg_rms(seg)
        if lvl == -18:
            if abs(hz - 55.0) < 0.5:
                band_rms[82] = db(rms)  # 55 Hz proxy (no 82 Hz in S3; closest low band)
            elif abs(hz - 220.0) < 0.5:
                band_rms[220] = db(rms)
                h220 = harmonics_220(seg, sr)
            elif abs(hz - 1000.0) < 0.5:
                band_rms[880] = db(rms)  # 1000 Hz proxy (closest mid band in S3)
            elif abs(hz - 4000.0) < 0.5:
                band_rms[3520] = db(rms)  # 4000 Hz proxy (closest high band in S3)
        if abs(hz - 220.0) < 0.5:
            if lvl == -36:
                rms_220_m36 = db(rms)
            elif lvl == -6:
                rms_220_m6 = db(rms)
    comp = ''
    if rms_220_m36 is not None and rms_220_m6 is not None:
        comp = round((rms_220_m6 - rms_220_m36) - 30.0, 2)
    overall_rms = seg_rms(x)
    # Use harmonic-weighted centroid at 220 Hz -18 dBFS for S3
    centroid = h220['centroid_h'] if h220 else 0.0
    return overall_rms, band_rms, h220, centroid, comp


def parse_stage3_meta(case):
    m = re.match(r'^s3_cln_bright_([01])$', case)
    if m:
        return 'CLN', 'Bright', float(m.group(1))
    m = re.match(r'^s3_(cln|rst|hot)_knob(\d+)_([\d.]+)$', case)
    if m:
        amp, idx = KNOB_MAP[int(m.group(2))]
        return amp, idx, float(m.group(3))
    raise ValueError(f'Unexpected stage3 case name: {case}')


def build_case_list():
    cases = []
    # 1. Stage 3 Amp cases (74 in plan, exclude 2 clipped)
    with (R / 'stage3-plan.tsv').open() as f:
        for r in csv.DictReader(f, delimiter='\t'):
            if r['block'] != 'Amp':
                continue
            c = r['case']
            if c in EXCLUDED_CLIPPED:
                continue
            amp, knob, val = parse_stage3_meta(c)
            cases.append((c, 'stage3', amp, knob, val, 'S2_-18'))

    # 2. Stage 5 unclipped replacements + 0.75 anchors on S2_-36
    s5_defs = [
        ('s5_cln_output_0.75_S2m36', 'stage5_replacement', 'CLN', 'Output', 0.75, 'S2_-36'),
        ('s5_cln_output_1_S2m36', 'stage5_replacement', 'CLN', 'Output', 1.0, 'S2_-36'),
        ('s5_hot_output_0.75_S2m36', 'stage5_replacement', 'HOT', 'Output', 0.75, 'S2_-36'),
        ('s5_hot_output_1_S2m36_ingain025', 'stage5_replacement', 'HOT', 'Output', 1.0, 'S2_-36'),
    ]
    for item in s5_defs:
        assert item[0] not in EXCLUDED_CLIPPED
        cases.append(item)

    # 3. Stage 1/2 Gain sweeps on S3.wav (15 grid + 6 interp = 21 cases)
    for ch in (0, 1, 2):
        amp = AMP_NAMES[ch]
        for g in ('0', '0.25', '0.5', '0.75', '1'):
            cases.append((f'amp_{ch}_gain_{g}', 'stage2_gain', amp, 'Gain', float(g), 'S3'))
        for g in ('0.37', '0.68'):
            cases.append((f'interp_amp{ch}_gain_{g}', 'stage2_gain', amp, 'Gain', float(g), 'S3'))
    return cases


def r2(v):
    return '' if v == '' else round(float(v), 2)


def main():
    segs = load_segments()
    cases = build_case_list()
    rows = []
    bad_vals = 0

    for case, source, amp, knob, val, inp in cases:
        wav_path = REF / f'{case}.wav'
        if not wav_path.exists():
            raise FileNotFoundError(f'Missing reference WAV: {wav_path}')
        sr, x = read_wav_mono(wav_path)
        peak = max(abs(v) for v in x)
        comp = ''
        if inp in ('S2_-18', 'S2_-36'):
            overall_rms, band_rms, h220, centroid = analyze_s2(sr, x, segs[inp])
        else:
            overall_rms, band_rms, h220, centroid, comp = analyze_s3(sr, x, segs['S3'])

        row = {
            'case': case,
            'source': source,
            'amp': amp,
            'knob': knob,
            'value': val,
            'input': inp,
            'peak_dbfs': r2(db(peak)),
            'rms_dbfs': r2(db(overall_rms)),
            'rms_82hz_db': r2(band_rms.get(82, '')),
            'rms_220hz_db': r2(band_rms.get(220, '')),
            'rms_880hz_db': r2(band_rms.get(880, '')),
            'rms_3520hz_db': r2(band_rms.get(3520, '')),
            'f1_220_dbfs': r2(h220['f1_220_dbfs']),
            'thd_220_db': r2(h220['thd_220_db']),
            'even_220_dbc': r2(h220['even_220_dbc']),
            'odd_220_dbc': r2(h220['odd_220_dbc']),
            'h2_220_dbc': r2(h220['h2_220_dbc']),
            'h3_220_dbc': r2(h220['h3_220_dbc']),
            'h4_220_dbc': r2(h220['h4_220_dbc']),
            'h5_220_dbc': r2(h220['h5_220_dbc']),
            'centroid_hz': round(centroid),
            'comp_36_to_6_db': comp,
        }
        for k, v in row.items():
            if isinstance(v, float) and not math.isfinite(v):
                bad_vals += 1
        rows.append(row)

    cols = list(rows[0].keys())
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with OUT.open('w', newline='') as f:
        w = csv.DictWriter(f, cols)
        w.writeheader()
        w.writerows(rows)

    print(f'Wrote {len(rows)} rows -> {OUT} (non-finite={bad_vals})')
    by_src = {}
    for r in rows:
        by_src[r['source']] = by_src.get(r['source'], 0) + 1
    print('Counts by source:', by_src)
    present_cases = {r['case'] for r in rows}
    for exc in sorted(EXCLUDED_CLIPPED):
        assert exc not in present_cases, f'Clipped case leaked: {exc}'
    print('Verified excluded clipped cases:', sorted(EXCLUDED_CLIPPED))

    print('\n=== Per-Channel Knob Effect Summary (0 -> 100% deltas) ===')
    for amp in ('CLN', 'RST', 'HOT'):
        print(f'\n[{amp}]')
        sub = [r for r in rows if r['amp'] == amp]
        knobs = sorted({r['knob'] for r in sub})
        for knob in knobs:
            krows = sorted([r for r in sub if r['knob'] == knob and r['source'] != 'stage5_replacement'],
                           key=lambda r: r['value'])
            if not krows:
                continue
            lo = krows[0]
            hi = krows[-1]
            # Use 0.25 -> 1.0 for Gain if 0 is silent
            if knob == 'Gain' and len(krows) >= 2 and lo['value'] == 0.0:
                lo = next(r for r in krows if r['value'] == 0.25)
            d82 = hi['rms_82hz_db'] - lo['rms_82hz_db']
            d220 = hi['rms_220hz_db'] - lo['rms_220hz_db']
            d880 = hi['rms_880hz_db'] - lo['rms_880hz_db']
            d3520 = hi['rms_3520hz_db'] - lo['rms_3520hz_db']
            dcent = hi['centroid_hz'] - lo['centroid_hz']
            dthd = hi['thd_220_db'] - lo['thd_220_db']
            print(
                f"  {knob:<9s} ({lo['value']:4.2f}->{hi['value']:4.2f}, {lo['input']:<6s}): "
                f"d82={d82:+6.1f} d220={d220:+6.1f} d880={d880:+6.1f} d3520={d3520:+6.1f} dB | "
                f"cent {lo['centroid_hz']:4d}->{hi['centroid_hz']:4d} ({dcent:+5d} Hz) | "
                f"THD {lo['thd_220_db']:6.1f}->{hi['thd_220_db']:6.1f} ({dthd:+5.1f} dB) | "
                f"even/odd@hi {hi['even_220_dbc']:5.1f}/{hi['odd_220_dbc']:5.1f}"
            )
        # Also print Stage 5 Output replacements if present
        s5 = [r for r in sub if r['source'] == 'stage5_replacement']
        if s5:
            for r in s5:
                print(
                    f"  Output*   ({r['value']:4.2f}, S2_-36, {r['case']}): "
                    f"peak={r['peak_dbfs']:6.2f} rms={r['rms_dbfs']:6.2f} "
                    f"THD={r['thd_220_db']:6.1f} even/odd={r['even_220_dbc']:5.1f}/{r['odd_220_dbc']:5.1f}"
                )

    print('\n=== Gain Compression (S3, -36 -> -6 dBFS @ 220 Hz, 0 = linear) ===')
    for amp in ('CLN', 'RST', 'HOT'):
        grows = sorted([r for r in rows if r['amp'] == amp and r['source'] == 'stage2_gain'],
                       key=lambda r: r['value'])
        parts = [f"g={r['value']:.2f}: {r['comp_36_to_6_db']:+.1f}dB" for r in grows]
        print(f"  {amp}: " + ' | '.join(parts))


if __name__ == '__main__':
    main()
