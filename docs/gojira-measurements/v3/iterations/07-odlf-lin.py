# 07-od-drive-lf: linear small-signal model of the OD (wet HPF 380 + bump 740 Hz + 0.22 dry + Tone 0.5 knot), used to screen LF structures against the Gojira X Drive 0 S4_-36 capture (stdlib only)
import cmath, math, json, sys
FS=48000.0
def zf(f): return cmath.exp(-1j*2*math.pi*f/FS)
def hpf1(f,fc):
    K=math.tan(math.pi*fc/FS); z=zf(f); a=(1-K)/(1+K)
    return (1/(1+K))*(1-z)/(1-a*z)
def lpf1(f,fc):
    K=math.tan(math.pi*fc/FS); z=zf(f)
    return (K/(1+K))*(1+z)/(1-((1-K)/(1+K))*z)
def peak(f,f0,q,g):
    A=10**(g/40); w0=2*math.pi*f0/FS; al=math.sin(w0)/(2*q); c=math.cos(w0)
    b=[1+al*A,-2*c,1-al*A]; a=[1+al/A,-2*c,1-al/A]; z=zf(f)
    return (b[0]+b[1]*z+b[2]*z*z)/(a[0]+a[1]*z+a[2]*z*z)
BANDS=[150,400,1000,2400,5500]
KNOT5=([1.767,2.100,1.468,0.289,-0.690],1759.3,-0.001)
def tone5(f):
    g,lp,off=KNOT5; h=1
    for fb,gb in zip(BANDS,g): h*=peak(f,fb,1.0,gb)
    return h*lpf1(f,lp)*10**(off/20)
def ours(f,hpf=380.0,dry=0.22,hump=2.0,dryhp=None,gain=1.0):
    d=dry*(hpf1(f,dryhp) if dryhp else 1)
    w=gain*hpf1(f,hpf)*peak(f,740,0.9,hump)
    return (w+d)*tone5(f)
def db(x): return 20*math.log10(abs(x))
