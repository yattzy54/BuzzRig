#!/usr/bin/env python3
"""07-od-drive-lf (derived from 07-od-di.py) real-signal / worst-case check at LOW Drive (0, 1, 3) with LF (<130 Hz) rms delta added. Usage (repo root): python3 -I 07-od-di.py BASE_RENDER CAND_RENDER WORK_DIR
Real DI (DI_A01..B02) and loud synthetic (S2_-6) through OD only (Drive 2/5/10, Level 5, Tone 0/5/10), base vs candidate: peak dBFS, RMS dBFS,
rms delta (cand - base), finiteness, --alloc-check and --state-check on every candidate render, bit-identity of Tone-independent state
(OD off, candidate == base)."""
import array, hashlib, math, subprocess, sys
from pathlib import Path
base, cand, work = (Path(a).resolve() for a in sys.argv[1:4]); work.mkdir(parents=True, exist_ok=True)
IN = Path('docs/archive/v2/ab-verification/work/in'); SYN = Path('docs/archive/v2/inputs/synthetic')
files = [IN / f'DI_{n}.wav' for n in ('A01', 'A02', 'A03', 'A04', 'A06', 'B01', 'B02')] + [SYN / 'S2_-6.wav']
def render(exe, src, out, sets, check):
    cmd = [str(exe), '--in', str(src), '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', *sets]
    if check: cmd += ['--alloc-check', '--state-check']
    r = subprocess.run(cmd, capture_output=True, text=True); txt = r.stdout + r.stderr
    if r.returncode or 'FAIL' in txt: print('RENDER PROBLEM', out.name, txt[-300:]); sys.exit(2)
def rd(p):
    d = Path(p).read_bytes(); i = d.index(b'data') + 8; return array.array('f', d[i:i + (len(d) - i) // 4 * 4])
def lfrms(p):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(p), '-af', 'lowpass=f=130:poles=2', '-f', 'f32le', '-'], capture_output=True, check=True).stdout
    x = array.array('f'); x.frombytes(raw); return 20 * math.log10(max(math.sqrt(sum(v * v for v in x) / len(x)), 1e-9))
def stats(p):
    x = rd(p); pk = max(abs(v) for v in x); rms = math.sqrt(sum(v * v for v in x) / len(x)); fin = all(math.isfinite(v) for v in x)
    return 20 * math.log10(max(pk, 1e-9)), 20 * math.log10(max(rms, 1e-9)), fin
fails = 0
for src in files:
    sha_off = []
    for exe, tag in ((base, 'b'), (cand, 'c')):
        o = work / f'{src.stem}_{tag}_off.wav'; render(exe, src, o, ['--set', 'odOn=0'], tag == 'c'); sha_off.append(hashlib.sha256(o.read_bytes()).hexdigest())
    ok = sha_off[0] == sha_off[1]; fails += not ok; print(f'{src.stem:8s} OD off candidate == base (sha256): {"PASS" if ok else "FAIL"}')
    for drive in (0, 1, 3):
        for tone in (0, 5, 10):
            sets = ['--set', 'odOn=1', '--set', f'odDrive={drive}', '--set', 'odLevel=5', '--set', f'odTone={tone}']
            ob, oc = work / f'{src.stem}_b_{drive}_{tone}.wav', work / f'{src.stem}_c_{drive}_{tone}.wav'
            render(base, src, ob, sets, False); render(cand, src, oc, sets, True)
            pb, rb, fb = stats(ob); pc, rc, fc = stats(oc); ok = fb and fc and pc < 6.0 and abs(rc - rb) < 6.0; fails += not ok
            lb, lc = lfrms(ob), lfrms(oc)
            print(f'{src.stem:8s} Drive {drive:2d} Tone {tone:2d}  LF<130 base {lb:+6.1f} cand {lc:+6.1f} d_lf {lc - lb:+5.2f} dB', flush=True)
            print(f'{src.stem:8s} Drive {drive:2d} Tone {tone:2d}  base peak {pb:+6.1f} rms {rb:+6.1f} | cand peak {pc:+6.1f} rms {rc:+6.1f} | d_rms {rc - rb:+5.2f} dB  finite {fc}  {"PASS" if ok else "FAIL"}', flush=True)
print('FAILS', fails)
