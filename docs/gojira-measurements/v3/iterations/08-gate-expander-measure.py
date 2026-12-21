#!/usr/bin/env python3
"""08-gate-expander E1-E4: Expander mode of Studio Gate vs Zuul probes (criteria fixed in 08-gate-expander.md before the run).
Usage: uv run --with numpy python3 08-gate-expander-measure.py RENDER_BIN ZREF_DIR OUT_DIR"""
import sys, subprocess, importlib.util
from pathlib import Path
import numpy as np
RENDER, ZREF, OUT = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]); OUT.mkdir(parents=True, exist_ok=True)
HERE = Path(__file__).parent
def load(name, f, argv):
    old = sys.argv; sys.argv = argv
    s = importlib.util.spec_from_file_location(name, HERE / f); m = importlib.util.module_from_spec(s); s.loader.exec_module(m); sys.argv = old; return m
br = load('br', '08-zuul-ref-br.py', ['x', RENDER, str(ZREF), str(OUT)])
tm = load('tm', '08-zuul-ref-tm.py', ['x', str(ZREF)])
fq = load('fq', '08-zuul-ref-freq.py', ['x', str(ZREF), RENDER, str(OUT)])
SR = 48000; res = []
def verdict(n, ok, d): res.append((n, ok)); print(f"{'PASS' if ok else 'FAIL'}  {n}  [{d}]")
EXP = lambda T, **kw: {'kgOn': 1, 'kgMode': 1, 'kgThresh': T, 'kgHpf': 20, 'kgRange': -90, **kw}

def gain_at(g, d, lvl):  # interpolate staircase gain (up sweep) at arbitrary level
    xs = br.up; ys = [g[(d, l)] for l in xs]; return float(np.interp(lvl, xs, ys))

# ---- E1 static
x = np.load(ZREF / 'static_x.npy'); inp = ZREF / 'static_t0_in.wav'
print('E1 static (1 kHz): thr | cross-up | cross-down | hyst | gain@-10')
e1 = True
for T in (-70, -60, -50, -40):
    y = br.render(inp, f'ex_static_{T}', EXP(T)); g = br.static_gains(x, y)
    u3, d3 = br.cross(g, 'up', -3), br.cross(g, 'down', -3); h = abs(u3 - d3); g10 = g[('up', -10)]
    print(f'  {T:4d} | {u3:7.1f} | {d3:7.1f} | {h:5.2f} | {g10:+.3f}')
    e1 &= h <= 0.5 and abs(g10) <= 0.05 and abs(u3 - T) <= 0.5
verdict('E1 static law', e1, 'hyst<=0.5, |g(-10)|<=0.05, |cross-T|<=0.5')
# ---- E2 shape vs Zuul
zs = br.c  # placeholder to keep import alive
zst = load('zs', '08-zuul-ref-static.py', ['x', str(ZREF)])
e2 = True
for p, cross_db in ((35, -52.3), (65, -41.4)):
    gz = zst.gains(p); y = br.render(inp, f'ex_e2_{p}', EXP(cross_db)); gb = br.static_gains(x, y)
    row = []
    for off in (10, 20, 30):
        lvl = cross_db - off; a = gain_at(gz, 'up', lvl); b = gain_at(gb, 'up', lvl); row.append((off, a, b)); e2 &= abs(a - b) <= 3.0 or lvl < -90
    print(f'E2 Zuul {p}%: ' + ' | '.join(f'-{o} dB: Zuul {a:6.1f} Exp {b:6.1f}' for o, a, b in row))
verdict('E2 curve shape vs Zuul', e2, 'within +-3 dB at crossing-10/-20/-30')
# ---- E3 frequency (HPF 20, default hold)
print('E3 open level vs freq (dBFS): ' + ' '.join(f'{f}Hz' for f in fq.FREQS))
e3 = True
for p, T in ((35, -52.3), (65, -41.4)):
    row = fq.run(f'exp{p}', p, EXP(T)); print(f'  thr {T}: ' + ' '.join(f'{v:7.1f}' for v in row)); e3 &= (max(row) - min(row)) <= 2.0
verdict('E3 frequency flatness', e3, 'spread <= 2 dB')
# ---- E4 timing (Hold 70, Release 25)
e4 = True
for p, T in ((35, -52.3), (65, -41.4)):
    xx = np.load(ZREF / f'timing_t{p}_x.npy'); out = OUT / f'ex_tm_{p}.wav'
    sets = EXP(T, kgHold=70, kgRelease=25)
    subprocess.run([RENDER, '--in', str(ZREF / f'timing_t{p}_in.wav'), '--out', str(out), '--all-off'] + [a for k, v in sets.items() for a in ('--set', f'{k}={v}')], check=True, capture_output=True)
    yy = tm.c.read_wav(str(out))[1].astype(np.float64); rows = tm.metrics(xx, yy, 58); tm.show(f'Expander thr{T}', rows)
    for bl, cl, att, t1, fall in rows:
        e4 &= att[2] >= -1 and 10 <= fall <= 40 and (bl >= 100 or 40 <= t1 <= 120)
verdict('E4 timing', e4, 'open<=1 ms, fall 10-40 ms, hold(5/20 ms bursts) 40-120 ms')
print(f'{sum(o for _, o in res)}/{len(res)} PASS')
