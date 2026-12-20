import sys, json, numpy as np
sys.argv = ['fit.py', '50,100', '0']
exec(open('fit.py').read().split("KEYS =")[0])
p = dict(tf=0.002, tsa=0.010, tsr=0.100, k=1.0, th=-50, rg=17, dpp=0.88, t0=0.025, lam=46, tsm=0.010, fdet=226)
name = sys.argv_name if hasattr(sys, 'argv_name') else 'di'
for c in (50, 100):
    gm = run(p, name, c); gd, ok = ref[(name, c)]
    n = min(len(gm), len(gd))
    # print 4 s worth at 20 ms resolution from 2 s
    for st in (2000, 9000, 20000):
        print(f'c{c} t={st}ms thall:', ' '.join(f'{gd[st+i]:4.0f}' if ok[st+i] else '   .' for i in range(0, 1000, 20)))
        print(f'c{c} t={st}ms model:', ' '.join(f'{gm[st+i]:4.0f}' for i in range(0, 1000, 20)))
