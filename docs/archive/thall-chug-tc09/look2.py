import sys, json, numpy as np
from common9 import *
from gtrace import gtrace
import subprocess as sp, tempfile
P = json.loads(open(sys.argv[1]).read())
cases = [('di', DI, 119520), ('di', DI, 933120), ('di', DI, 1082400), ('di', DI, 1499520), ('di', DI, 1401120), ('di', DI, 356880), ('di', DI, 309360)]
def model(src, c):
    x = read_wav(src)[1][0]
    with tempfile.TemporaryDirectory() as td:
        i, o = f'{td}/i', f'{td}/o'; open(i, 'wb').write(x.astype('<f4').tobytes())
        sp.run([str(HERE / 'proto' / 'ducker'), i, o, str(c/100)] + [f'{k}={v}' for k, v in P.items() if k != 'audio'], check=True)
        return np.frombuffer(open(o, 'rb').read(), '<f4')
T = list(range(-10, 120, 4))
for c in (50, 100):
    cache = {}
    for ser, src, s in cases:
        if ser not in cache:
            x = read_wav(src)[1][0]; g, _ = gtrace(x, thall(src, c, ser)); cache[ser] = (g, model(src, c))
        g, m = cache[ser]; i = s // 48
        print(f'c{c} {ser} {s:8d} thall', ' '.join(f'{20*np.log10(max(g[i+t],1e-3)):4.0f}' for t in T))
        print(f'c{c} {ser} {s:8d} model', ' '.join(f'{20*np.log10(max((m[i+t]+m[i+t+1])/2,1e-3)):4.0f}' for t in T))
print('ms', ' '.join(f'{t:4d}' for t in T))
