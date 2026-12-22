#!/usr/bin/env python3
"""11-cln / 11-rust: 11-cln-fit.py CLN.csv RST.csv (таблицы 11-cln-chain.py)."""
# Расчёт узких вариантов (не рендер): к измеренным Δ полос добавляется разница АЧХ биквадов new/old.
import numpy as np, csv, sys
from scipy.optimize import least_squares
SR=48000
TH=np.array([63,80,100,125,160,200,250,315,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000.]); J=(TH>=80)&(TH<=6300); FJ=TH>=80
def bq(k,f0,Q,g=0):
    w=2*np.pi*f0/SR;c,s=np.cos(w),np.sin(w);al=s/(2*Q);A=10**(g/40);r=2*np.sqrt(A)*al
    if k=='pk': return [1+al*A,-2*c,1-al*A],[1+al/A,-2*c,1-al/A]
    if k=='lp': return [(1-c)/2,1-c,(1-c)/2],[1+al,-2*c,1-al]
    if k=='hs': return [A*((A+1)+(A-1)*c+r),-2*A*((A-1)+(A+1)*c),A*((A+1)+(A-1)*c-r)],[(A+1)-(A-1)*c+r,2*((A-1)-(A+1)*c),(A+1)-(A-1)*c-r]
    if k=='ls': return [A*((A+1)-(A-1)*c+r),2*A*((A-1)-(A+1)*c),A*((A+1)-(A-1)*c-r)],[(A+1)+(A-1)*c+r,-2*((A-1)+(A+1)*c),(A+1)+(A-1)*c-r]
F=TH[:,None]*2**np.linspace(-1/6,1/6,9)[None]; Z=np.exp(-2j*np.pi*F/SR)
def H(fl):
    p=np.ones_like(F)
    for k,*a in fl:
        b,a_=bq(k,*a); p=p*abs((b[0]+b[1]*Z+b[2]*Z*Z)/(a_[0]+a_[1]*Z+a_[2]*Z*Z))**2
    return 10*np.log10(p.mean(1))
def rows(p):
    return {(r['di'],r['variant']):np.array([float(r[str(int(b))]) for b in TH]) for r in csv.DictReader(open(p))}
def show(n,v): print(f'{n:40s} RMS {np.sqrt(np.mean(v[J]**2)):.2f} max {abs(v[J]).max():.1f} | '+' '.join(f'{q:+5.1f}' for q in v))
def center(v): return v-v[J].mean()
def fit(name,old,train,free,x0,lo,hi,reg):
    mk=lambda x:free(x)
    def res(x):
        d=H(mk(x))-H(old); return np.concatenate([center(t+d)[FJ] for t in train]+[reg*(x-x0)/(hi-lo)])
    r=least_squares(res,x0,bounds=(lo,hi)); print('##',name,np.round(r.x,2)); return H(mk(r.x))-H(old)
def ab(p): return np.array(p,float)
C=rows(sys.argv[1]); D=['A03','B02','A05']
v='Amp Gojira -> наш Cab'
old=[('lp',6800,.75),('lp',7400,.70),('pk',460,1.2,-3.5),('pk',2400,1.5,3.8),('pk',4300,3,-5),('hs',5600,.8,-6)]
mk=lambda x:[('lp',x[11],.75),('lp',x[12],.70),('pk',x[0],x[1],x[2]),('pk',x[3],x[4],x[5]),('pk',x[6],x[7],x[8]),('hs',x[9],.8,x[10])]
dc=fit('CLN Cab preset0: mid f,Q,g | bite | notch | air f,g (обучение A03,B02)',old,[C[d,v] for d in D[:2]],mk,ab([460,1.2,-3.5,2400,1.5,3.8,4300,3,-5,5600,-6,6800,7400]),ab([350,.5,-12,1800,.6,0,3000,1,-10,4800,-16,4500,4500]),ab([1500,3,0,5000,3,12,5500,5,2,9000,0,9000,9000]),1.0)
for d in D: show(d+' '+v+' до',C[d,v]); show(d+' после (расчёт, центр)',center(C[d,v]+dc))
for d in D: show(d+' вся цепь до',C[d,'вся цепь']); show(d+' вся цепь, только Cab',center(C[d,'вся цепь']+dc))
v='наш Amp -> Cab Gojira'
olda=[('hs',2600,.707,3),('pk',930,.85,-5.5),('lp',7800,.707)]
mka=lambda x:[('hs',x[0],.707,x[1]),('pk',x[2],x[3],x[4]),('lp',x[5],.707)]
da=fit('CLN Amp: shelf f,g | mid f,Q,g | power LPF (обучение A03,B02)',olda,[C[d,v] for d in D[:2]],mka,ab([2600,3,930,.85,-5.5,7800]),ab([1500,0,400,.4,-10,7000]),ab([5000,9,1300,2,0,18000]),1.0)
for d in D: show(d+' '+v+' до',C[d,v]); show(d+' после (расчёт, центр)',center(C[d,v]+da))
for d in D: show(d+' вся цепь, Cab+Amp (расчёт)',center(C[d,'вся цепь']+dc+da))
R=rows(sys.argv[2])
for lp in (7800,10000,12000,16000):
    dr=H([('lp',lp,.707)])-H([('lp',7800,.707)])
    for d in ('A04','B01','B02'): show(f'RST power LPF {lp} {d} вся цепь',R[d,'вся цепь']+dr)
