"""Cab Position x Distance grid (stage 3): gain, spectral centroid and tone change per amp (stdlib only).

Reuses the functions of analyze_mics.py (everything above its 'cases = sorted(' line), so both use the same IR
extraction and 1/3-octave bands. Reference for tone: s3_micL_<amp>_dynamic57 (Position 0.3, Distance 0).
Output: metrics/positions.csv. Run:  python3 -I analyze_positions.py
"""
from pathlib import Path
import csv

here = Path(__file__).parent
src = (here / 'analyze_mics.py').read_text().split('cases = sorted(')[0]
exec(compile(src, 'analyze_mics_functions', 'exec'))

def diff(a, b):
    """(mean level offset, RMS tone difference after removing it, worst band deviation, worst band Hz)"""
    d = [x - y for x, y in zip(a, b)]
    m = sum(d) / len(d)
    t = [x - m for x in d]
    worst = max(range(len(t)), key=lambda i: abs(t[i]))
    return m, math.sqrt(sum(x * x for x in t) / len(t)), t[worst], BANDS[worst]


POS = (0, .25, .5, .75, 1)
DIST = (0, .5, 1)
rows, res = [], {}
for amp in AMPS:
    ref = analyse(REF / f's3_micL_{amp}_dynamic57.wav')
    for pos in POS:
        for dist in DIST:
            r = analyse(REF / f's3_pos{pos:g}_dist{dist:g}_{amp}.wav')
            res[(amp, pos, dist)] = r
            off, rms, mx, fx = diff(r['bands'], ref['bands'])
            rows.append({'amp': amp, 'position': pos, 'distance': dist, 'gain_db': round(r['gain_db'], 2),
                         'centroid_hz': round(r['centroid_hz']), 'ir_ms_to_-60dB': round(r['ir_ms'], 1),
                         'level_vs_ref_db': round(off, 2), 'tone_rms_vs_ref_db': round(rms, 2),
                         'tone_max_vs_ref_db': round(mx, 2), 'tone_max_at_hz': round(fx)})
with (OUT / 'positions.csv').open('w', newline='') as f:
    w = csv.DictWriter(f, list(rows[0]))
    w.writeheader(); w.writerows(rows)
print(len(rows), 'cases -> ', OUT / 'positions.csv')
for amp in AMPS:
    print(f'\n{amp.upper()}  gain dB | centroid Hz   (rows: position, columns: distance 0 / 0.5 / 1)')
    for pos in POS:
        print(f'  pos {pos:<5g}', '   '.join(f'{res[(amp, pos, d)]["gain_db"]:7.2f} | {res[(amp, pos, d)]["centroid_hz"]:5.0f}' for d in DIST))
