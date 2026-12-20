import numpy as np
from common9 import *
from gtrace import gtrace, split
x = thall(NAT, 0, 'nat'); y = thall(NAT, 100, 'nat')
g, e = gtrace(x, y)
lp, hp = split(x)
T = [0, 1, 2, 3, 4, 5, 7, 10, 15, 20, 30, 50, 75, 100, 150, 200, 300, 400, 500, 700, 1000, 1500, 2000, 2800]
print('ms        ', ' '.join(f'{t:5d}' for t in T))
for n, s, _ in nat_events():
    i0 = s // 48
    print(f'{n:10s} G ', ' '.join(f'{g[i0+t]:5.2f}' for t in T))
    print(f'{"":10s} LdB', ' '.join(f'{10*np.log10(np.mean(lp[s+t*48:s+t*48+480]**2)+1e-20):5.0f}' for t in T))
    print(f'{"":10s} HdB', ' '.join(f'{10*np.log10(np.mean(hp[s+t*48:s+t*48+480]**2)+1e-20):5.0f}' for t in T))
