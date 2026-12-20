import sys, numpy as np
from common9 import *
R = sys.argv[1]; tag = sys.argv[2] if len(sys.argv) > 2 else 'base'
W = [(0, 20), (20, 100), (100, 300), (300, 1000), (1000, 2900)]
for series, src, evs in [('nat', NAT, nat_events())]:
    o = {('thall', c): thall(src, c, series) for c in (0, 100)}
    o.update({('buzz', c): buzz(R, src, c, series + '_' + tag) for c in (0, 100)})
    for bk in ('sub_20_60', 'low_60_120', 'body_120_250'):
        b = {k: bp_causal(v, *BANDS[bk]) for k, v in o.items()}
        print(bk, 'windows ms', W)
        for n, s, e in evs:
            line = []
            for eng in ('thall', 'buzz'):
                line.append(eng + ' ' + ' '.join(f'{win_db(b[(eng,100)], s+a*48, s+z*48)-win_db(b[(eng,0)], s+a*48, s+z*48):6.1f}' for a, z in W))
            print(f'  {n:10s} L0 {win_db(b[("thall",0)], s+960, s+4800):6.1f} | ' + ' | '.join(line))
