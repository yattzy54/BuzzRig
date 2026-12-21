# usage: stereo.py file.wav tail_start_sec : RMS L/R (dBFS) and L/R correlation, whole file and tail. float32/pcm16 WAV, no numpy.
import sys, struct, math, array
def rd(p):
    b = open(p,'rb').read(); i = 12; fmt=None
    while i < len(b):
        cid, sz = b[i:i+4], struct.unpack('<I', b[i+4:i+8])[0]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', b[i+8:i+24])
        if cid == b'data':
            a = array.array('f'); a.frombytes(b[i+8:i+8+sz//4*4]); return fmt, a
        i += 8 + sz + (sz & 1)
fmt, a = rd(sys.argv[1]); sr = fmt[2]; L = a[0::2]; R = a[1::2]
def st(s, e):
    l, r = L[s:e], R[s:e]; n = len(l)
    sl = sum(x*x for x in l)/n; sr_ = sum(x*x for x in r)/n; c = sum(x*y for x, y in zip(l, r))/n
    db = lambda v: 10*math.log10(v+1e-30)
    return f"L {db(sl):7.2f} dB  R {db(sr_):7.2f} dB  corr {c/math.sqrt(sl*sr_+1e-30):6.3f}"
t = int(float(sys.argv[2])*sr)
print("all ", st(0, len(L))); print("tail", st(t, len(L)))
