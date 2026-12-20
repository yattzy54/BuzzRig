#!/usr/bin/env python3
"""01c-nam: delay added by the NAM sample-rate converter (host != model rate) vs reported PDC.

Run from the repo root: python3 .../01c-nam.py RENDERER NEW_RUN_DIR [BLOCKS e.g. 64,512,1024,37,333]
Control = Linear NAM model (single tap, 48 kHz, SupportsArbitrarySampleRate -> no resampler).
Test   = near-instantaneous LSTM (hidden 1, gates saturated, 0 model delay; not arbitrary-rate -> Lagrange
         up/down resampler path when host != 48 kHz). Same chain, same input, same settings.
Delay of test relative to control = -dphase/(2*pi*f) at 3 sine frequencies (steady window), in host samples.
Criterion (fixed before the first run): |measured extra delay - extra reported latency| <= 1 sample
for 44.1/48/96 kHz x blocks 64/512/1024 (control must itself report/measure the same latency), AND
residual after a 3-sine least-squares fit of the test path <= -50 dB re signal (the 48 kHz test path without any
resampler gives -56.4 dB, the LSTM's own nonlinearity; 6 dB margin for the Lagrange converter).
Extra block sizes from argv[3] are evaluated with the same criteria (diagnostic extension, not part of the
fixed 9-row set). Exit 1 on any violation.
"""
import cmath, json, math, subprocess, sys, wave, struct
from pathlib import Path

exe, work = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
work.mkdir(parents=True, exist_ok=False)
FREQS = (300.0, 700.0, 1500.0)
AMP = 0.01


def write_models():
    lin = work / 'ctl.nam'
    lin.write_text(json.dumps({'version': '0.5.4', 'metadata': {'loudness': -18}, 'architecture': 'Linear',
                               'config': {'receptive_field': 1, 'bias': False}, 'weights': [1.0],
                               'sample_rate': 48000}))
    big = 12.0
    w = [0.0, 0.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.0]  # W rows i,f,g,o x [x,h]; only g sees x
    w += [big, -big, 0.0, big]                # b
    w += [0.0, 0.0]                           # h0, c0
    w += [3.0, 0.0]                           # head weight, head bias
    lstm = work / 'rs.nam'
    lstm.write_text(json.dumps({'version': '0.5.4', 'metadata': {'loudness': -18}, 'architecture': 'LSTM',
                                'config': {'num_layers': 1, 'input_size': 1, 'hidden_size': 1},
                                'weights': w, 'sample_rate': 48000}))
    return lin, lstm


def write_input(path, sr):
    n = int(1.6 * sr)
    w = wave.open(str(path), 'wb'); w.setnchannels(2); w.setsampwidth(3); w.setframerate(sr)
    fr = bytearray()
    for i in range(n):
        v = sum(AMP * math.sin(2 * math.pi * f * i / sr) for f in FREQS)
        b = struct.pack('<i', int(v * 8388607))[:3]
        fr += b + b
    w.writeframes(bytes(fr)); w.close()


def read_left(path):
    """Renderer output: float32 WAV with a JUNK chunk; walk the chunks (same parser as 00b-od-drt.samples)."""
    import array
    with open(path, 'rb') as f:
        if f.read(12)[8:] != b'WAVE':
            raise ValueError(path)
        fmt = None
        while header := f.read(8):
            tag, size = struct.unpack('<4sI', header)
            if tag == b'fmt ':
                fmt = struct.unpack('<HH', f.read(4)); f.seek(size - 4 + size % 2, 1); continue
            if tag == b'data':
                assert fmt == (3, 2), fmt
                v = array.array('f', f.read(size))
                return list(v[0::2])
            f.seek(size + size % 2, 1)
    raise ValueError(path)


def phase(x, sr, f, a, b):
    s = sum(x[i] * cmath.exp(-2j * math.pi * f * i / sr) for i in range(a, b))
    return cmath.phase(s)


def render(inp, sr, block, nam, tag):
    out = work / f'{tag}.wav'
    cmd = [str(exe), '--in', str(inp), '--out', str(out), '--all-off', '--print-latency', '--quiet', '--alloc-check',
           '--block', str(block), '--nam', f'1={nam}', '--set', 'ampSecOn=1', '--set', 'ampUseNam=1',
           '--set', 'ampChannel=1', '--set', 'ampNormNam=0', '--set', 'ampOutput=0']
    r = subprocess.run(cmd, capture_output=True, text=True)
    t = r.stdout + r.stderr
    vals = dict(l.split('\t', 1) for l in t.splitlines() if l.count('\t') == 1)
    if r.returncode or 'latency_samples' not in vals:
        print(t[-800:]); raise SystemExit('render failed ' + tag)
    return out, int(vals['latency_samples']), vals.get('alloc_check_new_calls')


def residual_db(x, sr):
    a, b = int(0.6 * sr), int(1.5 * sr)
    rem = x[a:b]; tot = 0.0
    for f in FREQS:
        s_ = sum(x[i] * math.sin(2 * math.pi * f * i / sr) for i in range(a, b)) * 2 / (b - a)
        c_ = sum(x[i] * math.cos(2 * math.pi * f * i / sr) for i in range(a, b)) * 2 / (b - a)
        for k, i in enumerate(range(a, b)):
            rem[k] -= s_ * math.sin(2 * math.pi * f * i / sr) + c_ * math.cos(2 * math.pi * f * i / sr)
        tot += (s_ * s_ + c_ * c_) / 2
    return 10 * math.log10(sum(v * v for v in rem) / len(rem) / tot + 1e-30)


def main():
    blocks = tuple(int(v) for v in sys.argv[3].split(',')) if len(sys.argv) > 3 else (64, 512, 1024)
    ctl, rs = write_models()
    bad = 0
    for sr in (48000, 44100, 96000):
        inp = work / f'in{sr}.wav'; write_input(inp, sr)
        for block in blocks:
            oc, lc, ac = render(inp, sr, block, ctl, f'c{sr}-{block}')
            orr, lr, ar = render(inp, sr, block, rs, f'r{sr}-{block}')
            xc, xr = read_left(oc), read_left(orr)
            a, b = int(0.6 * sr), int(1.5 * sr)
            res = []
            for f in FREQS:
                d = phase(xr, sr, f, a, b) - phase(xc, sr, f, a, b)
                d = (d + math.pi) % (2 * math.pi) - math.pi
                res.append(-d / (2 * math.pi * f) * sr)
            meas = sum(res) / len(res)
            rep = lr - lc
            res_db = residual_db(xr, sr)
            ok = abs(meas - rep) <= 1.0 and res_db <= -50.0
            bad += not ok
            print(f'sr {sr} block {block} reported ctl {lc} test {lr} extra_reported {rep} '
                  f'measured_extra {meas:+.2f} smp ({", ".join(f"{r:+.2f}" for r in res)}) '
                  f'resid {res_db:.1f} dB allocs {ac}/{ar} {"PASS" if ok else "FAIL"}', flush=True)
    print('bad', bad)
    sys.exit(1 if bad else 0)


main()
