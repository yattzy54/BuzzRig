import numpy as np, csv
from common9 import *
from gtrace import gtrace, split
x = read_wav(DI)[1][0]; y = thall(DI, 100, 'di'); g, _ = gtrace(x, y)
gd = 20*np.log10(np.clip(g, 1e-4, None))
lp, hp = split(x)
segs = {}
for r in csv.DictReader(open(GM/'thall-chug/inputs/segments.csv')):
    if r['type'] == 'di': segs[r['name']] = (int(r['start_sample']), int(r['end_sample']))
print(segs)
def lvl(v, a, b): return 10*np.log10(np.mean(v[a:b]**2)+1e-20)
print('name start | minG0-100 G@50 | pk_in  lp_pre lp_post hp_pre hp_post')
for n, s, e in di_events():
    i = s//48
    mn = np.nanmin(gd[i:i+min(100, (e-s)//48)]); g50 = gd[i+50] if e-s > 50*48 else np.nan
    pre = (s-960, s-48); post = (s, s+480)
    print(f'{n:12s} {s:8d} | {mn:6.1f} {g50:6.1f} | {20*np.log10(np.max(np.abs(x[s:s+960]))):6.1f} '
          f'{lvl(lp,*pre):6.1f} {lvl(lp,*post):6.1f} {lvl(hp,*pre):6.1f} {lvl(hp,*post):6.1f}')
