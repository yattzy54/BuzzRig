import csv, numpy as np
from common9 import *
from gtrace import gtrace
x = read_wav(HERE/'inputs/probes2.wav')[1][0]
rows = {r['probe']: int(r['start']) for r in csv.DictReader(open(HERE/'inputs/probes2.csv'))}
T = list(range(0, 300, 10))
print('ms      ', ' '.join(f'{v:4d}' for v in T))
for c in (10, 25, 50, 75, 100):
    y = thall(HERE/'inputs/probes2.wav', c, 'probes2'); g, _ = gtrace(x, y)
    for p in ('click-18', 'click-35', 'click-40', 'click-45'):
        o = rows[p]//48 + 300
        print(f'c{c:3d} {p:9s}', ' '.join(f'{20*np.log10(max(g[o+v],1e-3)):4.0f}' for v in T))
