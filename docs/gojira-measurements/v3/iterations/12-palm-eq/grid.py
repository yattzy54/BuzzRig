import sys, numpy as np, subprocess
from evalpalm import analyse
from dyn import seg
rows=[]
for tune,src,dsrc in [('0 st','post','dyn0'),('-12 st','postm12','dynm12')]:
    for thr in (5,8,11,14):
        ex=[f'thr={thr}']
        _,dev=analyse(src,f'g_{tune}_{thr}',['A02','A03','A01','B02'],ex)
        _,ho=analyse(src,f'g_{tune}_{thr}',['A04','A06','B01'],ex)
        d=seg(dsrc,f'gd_{tune}_{thr}',ex)
        m=lambda a:np.median(a) if len(a) else float('nan')
        print(f'{tune:7s} thr {thr:2d} | dev mute {m(dev["mute"]):5.2f} open {m(dev["open"]):5.2f} | hold mute {m(ho["mute"]):5.2f} open {m(ho["open"]):5.2f} | synth chord {d["chord 7-10s"]:5.2f} palm {d["palm mutes 10-12s"]:5.2f}')
