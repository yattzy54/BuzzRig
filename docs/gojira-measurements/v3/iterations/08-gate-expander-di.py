#!/usr/bin/env python3
"""08-gate-expander E6: Expander mode on real DI (A02), HOT amp + cab, reusing the 08-key-host window metrics unchanged.
Usage: python3 08-gate-expander-di.py WORKDIR RENDER_BIN docs/archive/v2/ab-verification/work/in
Criteria (fixed in 08-gate-expander.md before the run): sustained notes: 100 ms min >= -1 dB, p5 >= -0.5 dB, 5 ms p1 >= -3 dB;
pause with -60 dBFS noise: <= -8 dB and not worse than Legacy -58."""
import sys, importlib.util
from pathlib import Path
HERE = Path(__file__).parent
# 08-key-host-measure.py runs main() at import time; load it without that final call (file itself stays untouched).
import types
_src = (HERE / '08-key-host-measure.py').read_text().rstrip()
assert _src.endswith('\nmain()')
kh = types.ModuleType('kh'); kh.__file__ = str(HERE / '08-key-host-measure.py')
exec(compile(_src[:-len('main()')], kh.__file__, 'exec'), kh.__dict__)
SR = kh.SR
EXP = ['kgOn=1', 'kgMode=1']
def main():
    kh.prep(); a = kh.work / 'A02_20s.wav'; di = kh.hp120(kh.read_filtered(a, 'pan=mono|c0=c0')); p0, p1 = int(.3 * SR), int(2.8 * SR)
    ok = True
    for level, tag in ((-60, 'a'), (None, 'clean')):
        if level is None: src = a
        else: src = kh.work / 'A02_noisy_ex.wav'; kh.add_noise(a, src, level)
        ung = kh.run(f'ex_{tag}_ung', src, kh.AMP + kh.OFF); base = kh.rms_db(ung, p0, p1)
        print(f'== noise {level} dBFS' if level else '== clean DI', f'| ungated pause {base:.1f} dBFS')
        rows = {}
        for name, sets in (('legacy -58', kh.AMP + ['gateThresh=-58']), ('studio gate DI', kh.AMP + kh.OFF + kh.STU),
                           ('expander thr-42', kh.AMP + kh.OFF + EXP), ('expander thr-42 hold70', kh.AMP + kh.OFF + EXP + ['kgHold=70'])):
            y = kh.run(f'ex_{tag}_{name.replace(" ", "_")}', src, sets)
            pause = kh.rms_db(y, p0, p1) - base; d100 = kh.stats_play(y, ung, di, 100); d5 = kh.stats_play(y, ung, di, 5)
            rows[name] = (pause, min(d100), kh.pct(d100, 5), kh.pct(d5, 1), min(d5), len(d100), len(d5))
            print(f'   {name:24s} pause {pause:7.1f} dB | 100ms min {min(d100):6.2f} p5 {kh.pct(d100, 5):6.2f} N{len(d100)} | 5ms p1 {kh.pct(d5, 1):6.2f} min {min(d5):6.2f} N{len(d5)}')
        r = rows['expander thr-42']
        kh.verdict(f'E6 {tag}: expander keeps notes', r[1] >= -1.0 and r[2] >= -0.5 and r[3] >= -3.0, f'min {r[1]:.2f} p5 {r[2]:.2f} / 5ms p1 {r[3]:.2f}')
        if level is not None:
            kh.verdict('E6 pause suppression', r[0] <= -8.0 and r[0] <= rows['legacy -58'][0], f'{r[0]:.1f} dB vs legacy {rows["legacy -58"][0]:.1f}')
    print(f'{sum(o for _, o in kh.results)}/{len(kh.results)} PASS')
if __name__ == '__main__': main()
