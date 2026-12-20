"""Spectral comparison of Cab microphones (stage 3, stdlib only).

Input : raw/reference/s3_micL_<amp>_<mic>.wav and s3_micR_<amp>_<mic>.wav (impulse S1 through the cab path).
Output: metrics/mics-spectrum.csv  - 1/3-octave gain (dB re. input impulse) per case
        metrics/mics-summary.csv   - per case: broadband gain, spectral centroid, IR length (to -60 dB), difference to
                                     Dynamic 57 of the same amp/side (RMS and max over bands), L-path vs R-path difference
Run:  python3 -I analyze_mics.py
The impulse response is the first N=16384 samples from the input impulse position (1 s), mean of both channels.
Custom IR slots were not rendered. Results describe the measured instance only (Mono input, Pan C, Position 0.3, Distance 0).
"""
from pathlib import Path
import cmath, csv, math, struct, array

D = Path(__file__).parent
R = D / 'runs/2026-12-19-v2'
REF = R / 'raw/reference'
OUT = R / 'metrics'
SR = 48000
N = 16384
IMP_POS = SR                       # S1.wav: 1 s of silence, then the impulse
AMP_IN = 10 ** (-18 / 20)          # S1 impulse level, -18 dBFS
AMPS = ('cln', 'rst', 'hot')
BANDS = [1000 * 2 ** (k / 3) for k in range(-13, 14)]   # ~50 Hz ... 16 kHz


def read_wav(path):
    b = path.read_bytes()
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
    assert rate == SR, f'{path.name}: {rate} Hz'
    if tag == 3 and bits == 32:
        x = array.array('f'); x.frombytes(data[:len(data) // 4 * 4]); scale = 1.0
    elif tag == 1 and bits == 24:
        x = array.array('i', (int.from_bytes(data[i:i + 3], 'little', signed=True) for i in range(0, len(data) // 3 * 3, 3)))
        scale = 8388608.0
    elif tag == 1 and bits == 32:
        x = array.array('i'); x.frombytes(data[:len(data) // 4 * 4]); scale = 2147483648.0
    else:
        raise ValueError(fmt)
    chans = [x[c::ch] for c in range(ch)]
    n = min(len(c) for c in chans)
    return [sum(c[i] for c in chans) / (ch * scale) for i in range(IMP_POS, min(n, IMP_POS + N))]


_tw = [cmath.exp(-2j * math.pi * k / N) for k in range(N // 2)]


def fft(x):
    n = N
    a = list(x) + [0.0] * (n - len(x))
    j = 0
    for i in range(1, n):          # bit reversal
        bit = n >> 1
        while j & bit:
            j ^= bit; bit >>= 1
        j ^= bit
        if i < j:
            a[i], a[j] = a[j], a[i]
    size = 2
    while size <= n:
        half, step = size // 2, n // size
        for start in range(0, n, size):
            for k in range(half):
                u, v = a[start + k], a[start + k + half] * _tw[k * step]
                a[start + k], a[start + k + half] = u + v, u - v
        size *= 2
    return a


def analyse(path):
    ir = read_wav(path)
    spec = fft(ir)
    power = [abs(spec[k]) ** 2 / AMP_IN ** 2 for k in range(N // 2)]
    hz = SR / N
    bands = []
    for fc in BANDS:
        lo, hi = fc / 2 ** (1 / 6), fc * 2 ** (1 / 6)
        sel = [power[k] for k in range(max(1, int(lo / hz)), min(N // 2, int(hi / hz) + 1))]
        bands.append(10 * math.log10(sum(sel) / len(sel)) if sel and sum(sel) > 0 else -200.0)
    total = sum(power[1:]) or 1e-30
    centroid = sum(k * hz * power[k] for k in range(1, N // 2)) / total
    gain = 10 * math.log10(total / (N // 2) + 1e-30)
    peak = max(abs(v) for v in ir) or 1e-30
    last = 0
    for i, v in enumerate(ir):
        if abs(v) >= peak * 1e-3:
            last = i
    return {'bands': bands, 'gain_db': gain, 'centroid_hz': centroid, 'ir_ms': 1000 * last / SR}


cases = sorted(p.stem for p in REF.glob('s3_mic[LR]_*.wav'))
res = {c: analyse(REF / f'{c}.wav') for c in cases}
print(len(res), 'cases analysed')

with (OUT / 'mics-spectrum.csv').open('w', newline='') as f:
    w = csv.writer(f)
    w.writerow(['case'] + [f'{fc:.0f}Hz' for fc in BANDS])
    for c, r in res.items():
        w.writerow([c] + [round(v, 2) for v in r['bands']])


def diff(a, b):
    d = [x - y for x, y in zip(a, b)]
    # remove broadband level offset so that the figure describes tone, not gain
    m = sum(d) / len(d)
    t = [x - m for x in d]
    worst = max(range(len(t)), key=lambda i: abs(t[i]))
    return m, math.sqrt(sum(x * x for x in t) / len(t)), t[worst], BANDS[worst]


rows = []
for c, r in res.items():
    _, side, amp, mic = c.split('_', 3)
    ref = res.get(f's3_mic{side[-1]}_{amp}_dynamic57')
    other = res.get(f's3_mic{"R" if side[-1] == "L" else "L"}_{amp}_{mic}')
    row = {'case': c, 'amp': amp, 'path': side[-1], 'mic': mic, 'gain_db': round(r['gain_db'], 2),
           'centroid_hz': round(r['centroid_hz']), 'ir_ms_to_-60dB': round(r['ir_ms'], 1)}
    if ref and c != ref and ref is not r:
        off, rms, mx, fx = diff(r['bands'], ref['bands'])
        row.update({'level_vs_d57_db': round(off, 2), 'tone_rms_vs_d57_db': round(rms, 2),
                    'tone_max_vs_d57_db': round(mx, 2), 'tone_max_at_hz': round(fx)})
    if other:
        off, rms, mx, fx = diff(r['bands'], other['bands'])
        row.update({'tone_rms_vs_other_path_db': round(rms, 2)})
    rows.append(row)
cols = ['case', 'amp', 'path', 'mic', 'gain_db', 'centroid_hz', 'ir_ms_to_-60dB', 'level_vs_d57_db',
        'tone_rms_vs_d57_db', 'tone_max_vs_d57_db', 'tone_max_at_hz', 'tone_rms_vs_other_path_db']
with (OUT / 'mics-summary.csv').open('w', newline='') as f:
    w = csv.DictWriter(f, cols)
    w.writeheader()
    w.writerows(rows)

for amp in AMPS:
    print(f'\n{amp.upper()} (left path; tone difference to Dynamic 57 after level removal)')
    print(f'{"mic":<18}{"gain":>7}{"centroid":>10}{"IR ms":>7}{"level":>7}{"tone rms":>10}{"max dB@Hz":>14}{"L vs R":>8}')
    for r in rows:
        if r['amp'] == amp and r['path'] == 'L':
            print(f'{r["mic"]:<18}{r["gain_db"]:>7}{r["centroid_hz"]:>10}{r["ir_ms_to_-60dB"]:>7}'
                  f'{r.get("level_vs_d57_db", ""):>7}{r.get("tone_rms_vs_d57_db", ""):>10}'
                  f'{str(r.get("tone_max_vs_d57_db", "")) + "@" + str(r.get("tone_max_at_hz", "")):>14}'
                  f'{r.get("tone_rms_vs_other_path_db", ""):>8}')
