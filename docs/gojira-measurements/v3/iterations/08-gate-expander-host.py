"""08-gate-expander E8 · installed AU / VST3 BuzzRig in REAPER (separate -newinst, offline render): Expander mode vs the offline renderer.

    uv run --with numpy python3 08-gate-expander-host.py WORKDIR RENDER_BIN

Same input (1 kHz staircase -70..-20 dBFS peak, 0.5 s per step) through the plug-in in REAPER and through buzzrig_render with identical
parameters (Studio Gate on, Gate Mode = Expander / Gate). Criterion (fixed in 08-gate-expander.md): per-level gain within +-0.5 dB of the
offline render, and the Expander curve differs from Gate mode (kgMode is really automatable). Host helper code comes from 08-key-host-host.py.
"""
import os, subprocess, sys, time, types
from pathlib import Path
import numpy as np
HERE = Path(__file__).parent
src = (HERE / '08-key-host-host.py').read_text().rstrip(); assert src.endswith('\nmain()')
h = types.ModuleType('h'); h.__file__ = str(HERE / '08-key-host-host.py'); exec(compile(src[:-len('main()')], h.__file__, 'exec'), h.__dict__)
work = os.path.abspath(sys.argv[1]); RENDER = sys.argv[2]; os.makedirs(work, exist_ok=True)
SR = h.SR; LEVELS = [-70, -60, -50, -45, -40, -30, -20]; SEG = 0.5; h.DUR = SEG * len(LEVELS) + 0.5
h.PARAMSETS = {'exp': {'Studio Gate': 1.0, 'Gate Mode': 1.0}, 'gate': {'Studio Gate': 1.0}}
t = np.arange(int(SR * h.DUR)) / SR; x = np.zeros(len(t), np.float32)
for k, lv in enumerate(LEVELS):
    m = (t >= 0.25 + k * SEG) & (t < 0.25 + (k + 1) * SEG); x[m] = (10 ** (lv / 20) * np.sin(2 * np.pi * 1000 * t[m])).astype(np.float32)
h.write_wav(os.path.join(work, 'stair.wav'), x)

def gains(y, lat):
    out = []
    for k in range(len(LEVELS)):
        a = int((0.25 + k * SEG + 0.3) * SR); b = int((0.25 + (k + 1) * SEG - 0.02) * SR)
        out.append(20 * np.log10(np.sqrt(np.mean(y[a + lat:b + lat].astype(np.float64) ** 2)) / np.sqrt(np.mean(x[a:b].astype(np.float64) ** 2))))
    return np.array(out)

def offline(name, sets):
    out = os.path.join(work, f'off_{name}.wav')
    subprocess.run([RENDER, '--in', os.path.join(work, 'stair.wav'), '--out', out, '--all-off'] + [a for s in sets for a in ('--set', s)], check=True, capture_output=True)
    return gains(h.read_wav(out), 58)

def main():
    chunks, pins = h.template(work)
    off = {'exp': offline('exp', ['kgOn=1', 'kgMode=1']), 'gate': offline('gate', ['kgOn=1'])}
    print('levels dBFS        ' + ' '.join(f'{l:7d}' for l in LEVELS))
    for k, v in off.items(): print(f'offline {k:4s}      ' + ' '.join(f'{g:7.2f}' for g in v))
    fails = 0; res = {}
    for fid, _ in h.FORMATS:
        for ps in ('exp', 'gate'):
            out = os.path.join(work, f'{fid}_{ps}.wav'); rpp = os.path.join(work, f'{fid}_{ps}.rpp')
            if os.path.exists(out): os.remove(out)
            open(rpp, 'w').write(h.project(out, chunks[f'{fid}_{ps}'], 2, os.path.join(work, 'stair.wav'), None))
            r = subprocess.run([h.REAPER_BIN, '-newinst', '-nosplash', '-renderproject', rpp], capture_output=True, text=True, timeout=120)
            if r.returncode != 0 or not os.path.exists(out): raise RuntimeError(f'render failed {fid} {ps}: {r.stderr}')
            res[(fid, ps)] = gains(h.read_wav(out), 0)     # REAPER compensates the PDC itself
            print(f'{fid:5s} {ps:4s}         ' + ' '.join(f'{g:7.2f}' for g in res[(fid, ps)]))
        for ps in ('exp', 'gate'):
            d = float(np.max(np.abs(res[(fid, ps)] - off[ps])))
            ok = d <= 0.5; fails += 0 if ok else 1
            print(f"{'PASS' if ok else 'FAIL'}  {fid} {ps}: host vs offline max |dB diff| {d:.3f} (limit 0.5)")
        dd = float(np.max(np.abs(res[(fid, 'exp')] - res[(fid, 'gate')]))); ok = dd > 3.0; fails += 0 if ok else 1
        print(f"{'PASS' if ok else 'FAIL'}  {fid}: kgMode changes the curve in the host (max |exp-gate| {dd:.1f} dB > 3)")
    print('ALL PASS' if fails == 0 else f'{fails} FAIL'); sys.exit(1 if fails else 0)
main()
