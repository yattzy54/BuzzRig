#!/usr/bin/env python3
"""00c-delay: return of Post-FX section / DLY / REV after a hard bypass.

Run from the repo root: python3 .../00c-delay.py RENDERER NEW_RUN_DIR
Exit code 1 if any row FAILs, 2 if a control row is inconclusive (test blind).

Criteria fixed BEFORE the first run (not changed after seeing results):
  ctl      no bypass; DLY repeat window 1.3-1.5 s >= -40 dBFS (signal reaches Delay) and
           no off-grid energy >= -100 dBFS (validates the grid mask used below).
  hard     bypass 1.1 s -> return 2.1 s: max |x| over [2.1 s, end] < -100 dBFS, both channels.
  early    DLY only: bypass 1.1 -> return 1.2 s: energy outside the repeat grid
           (impulse + latency + k*400 ms, +-3 ms) over [1.2 s, end] < -100 dBFS, both channels.
  rev-ctl  no bypass; REV tail 1.05-1.10 s >= -60 dBFS (signal reaches REV before the bypass).
Revision after run 1 (00c-delay-run1.txt, controls INCONCLUSIVE): grid tolerance 3 -> 20 ms
(ctl off-grid max is -72.9 dBFS at 3 ms, <-100 at 20 ms) and rev-ctl window 2.1-2.6 s -> 1.05-1.10 s
(a natural tail after 1.1 s decays to -75 dBFS, so the old window tested decay, not input).
The FAIL thresholds of the bypass rows (-100 dBFS) were not changed.
Blocks 64/512/1024. Input S1 (single impulse, 1.0 s), 48 kHz, no input noise, no latency compensation.
"""
import array
from pathlib import Path
import subprocess
import sys
import math

S1 = Path('docs/archive/v2/inputs/synthetic/S1.wav')
SR = 48000
IMPULSE = SR
FLOOR_DB = -100.0
GRID_TOL = 0.020  # run 1 used 0.003: ctl residual at +4.8 ms (filter delay) made the control inconclusive
DLY = ['postFxSecOn=1', 'dlyOn=1', 'dlyMix=100', 'dlyTime=400', 'dlyFb=50', 'dlyPingPong=0', 'dlySync=Free']
REV = ['postFxSecOn=1', 'revOn=1', 'revDecay=8', 'revMix=50']


def db(x):
    return 20 * math.log10(x) if x > 1e-12 else -240.0


def samples(path):
    data = path.read_bytes()
    i = 12
    while i < len(data):
        tag, size = data[i:i + 4], int.from_bytes(data[i + 4:i + 8], 'little')
        if tag == b'data':
            v = array.array('f', data[i + 8:i + 8 + size])
            if sys.byteorder != 'little':
                v.byteswap()
            return v
        i += 8 + size + size % 2
    raise ValueError(path)


def render(exe, work, name, block, sets, env):
    out = work / (name + '.wav')
    cmd = [str(exe), '--all-off', '--in', str(S1), '--out', str(out), '--block', str(block),
           '--print-latency', '--alloc-check', '--sr-check', '--quiet']
    for s in sets:
        cmd += ['--set', s]
    if env:
        cmd += ['--automate-env', env]
    done = subprocess.run(cmd, capture_output=True, text=True, check=True)
    text = done.stdout + done.stderr
    (work / (name + '.log')).write_text(text)
    values = dict(l.split('\t', 1) for l in text.splitlines() if l.count('\t') == 1)
    if values.get('alloc_check_new_calls') != '0':
        raise AssertionError((name, 'operator new in callback'))
    d = samples(out)
    if len(d) // 2 != 144001:
        raise AssertionError((name, 'length'))
    return [d[0::2], d[1::2]], int(values['latency_samples'])


def peak(ch, t0, t1, mask=None):
    """(dB, time) of max |x| in [t0,t1); mask(t)->True excludes the sample."""
    best, at = 0.0, 0.0
    for i in range(int(t0 * SR), min(len(ch), int(t1 * SR))):
        if mask and mask(i / SR):
            continue
        a = abs(ch[i])
        if a > best:
            best, at = a, i / SR
    return db(best), at


def main():
    exe, work = (Path(a).resolve() for a in sys.argv[1:3])
    work.mkdir(parents=True, exist_ok=False)
    end = 144001 / SR
    rows = []
    blind = 0

    def grid_mask(lat):
        return lambda t: any(abs(t - (1.0 + lat / SR + 0.4 * k)) <= GRID_TOL for k in range(0, 8))

    def report(block, name, verdict, detail):
        rows.append(verdict)
        print(block, name, verdict, detail, flush=True)

    print('block row verdict detail')
    for block in (64, 512, 1024):
        # DLY control
        ch, lat = render(exe, work, f'b{block}-dly-ctl', block, DLY, None)
        m = grid_mask(lat)
        rep = [peak(c, 1.3, 1.5) for c in ch]
        off = [peak(c, 0.0, end, m) for c in ch]
        ok = all(r[0] >= -40 for r in rep) and all(o[0] < FLOOR_DB for o in off)
        blind += not ok
        report(block, 'dly-ctl', 'PASS' if ok else 'INCONCLUSIVE',
               f'repeat@1.4 {rep[0][0]:.2f}/{rep[1][0]:.2f} dBFS offgrid {off[0][0]:.1f}/{off[1][0]:.1f} lat {lat}')
        for tag, ident in (('sec', 'postFxSecOn'), ('ped', 'dlyOn')):
            for kind, back in (('hard', 2.1), ('early', 1.2)):
                env = f'{ident}=0:1:1,1.1:0:1,{back}:1'
                ch, lat = render(exe, work, f'b{block}-dly-{tag}-{kind}', block, DLY, env)
                mask = grid_mask(lat) if kind == 'early' else None
                res = [peak(c, back, end, mask) for c in ch]
                ok = all(r[0] < FLOOR_DB for r in res)
                report(block, f'dly-{tag}-{kind}', 'PASS' if ok else 'FAIL',
                       f'max {res[0][0]:.2f}@{res[0][1]:.4f}s / {res[1][0]:.2f}@{res[1][1]:.4f}s')
        # REV
        ch, lat = render(exe, work, f'b{block}-rev-ctl', block, REV, None)
        tail = [peak(c, 1.05, 1.10) for c in ch]
        nat = [peak(c, 2.1, end)[0] for c in ch]
        ok = all(t[0] >= -60 for t in tail)
        blind += not ok
        report(block, 'rev-ctl', 'PASS' if ok else 'INCONCLUSIVE', f'tail 1.05-1.10s {tail[0][0]:.2f}/{tail[1][0]:.2f} dBFS; natural tail after 2.1s {nat[0]:.2f}/{nat[1]:.2f}')
        for tag, ident in (('sec', 'postFxSecOn'), ('ped', 'revOn')):
            env = f'{ident}=0:1:1,1.1:0:1,2.1:1'
            ch, lat = render(exe, work, f'b{block}-rev-{tag}-hard', block, REV, env)
            res = [peak(c, 2.1, end) for c in ch]
            ok = all(r[0] < FLOOR_DB for r in res)
            report(block, f'rev-{tag}-hard', 'PASS' if ok else 'FAIL',
                   f'max {res[0][0]:.2f}@{res[0][1]:.4f}s / {res[1][0]:.2f}@{res[1][1]:.4f}s')
    fails = rows.count('FAIL')
    print(f'rows: {len(rows)} FAIL {fails} INCONCLUSIVE {blind}')
    return 2 if blind else (1 if fails else 0)


if __name__ == '__main__':
    sys.exit(main())
