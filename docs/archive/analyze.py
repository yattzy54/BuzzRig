"""Analyze reference renders. Python stdlib + ffmpeg; no numerical dependencies."""
from pathlib import Path
import array, csv, cmath, ctypes, math, os, subprocess, statistics
D=Path(__file__).parent
SR=48000
native=None
if os.environ.get('GOJIRA_FFT_LIB'):
    native=ctypes.CDLL(os.environ['GOJIRA_FFT_LIB'])
    native.fft_real.argtypes=[ctypes.POINTER(ctypes.c_double),ctypes.POINTER(ctypes.c_double),ctypes.c_int]
    native.tone_amplitude.argtypes=[ctypes.POINTER(ctypes.c_float),ctypes.c_int,ctypes.c_double]
    native.tone_amplitude.restype=ctypes.c_double

def decode(path):
    p=subprocess.run(['ffmpeg','-v','error','-i',str(path),'-f','f32le','-acodec','pcm_f32le','-ac','2','-ar',str(SR),'-'],capture_output=True,check=True)
    a=array.array('f'); a.frombytes(p.stdout); return a[::2],a[1::2]
def db(x): return 20*math.log10(max(abs(x),1e-12))
def rms(x): return math.sqrt(sum(v*v for v in x)/max(1,len(x)))
def segment(x,a,b): return x[round(a*SR):round(b*SR)]
def fft(x):
    n=len(x)
    if native:
        inp=(ctypes.c_double*n)(*x); out=(ctypes.c_double*(2*n))()
        native.fft_real(inp,out,n)
        return [complex(out[2*i],out[2*i+1]) for i in range(n)]
    z=list(map(complex,x)); j=0
    for i in range(1,n):
        bit=n>>1
        while j&bit: j^=bit; bit>>=1
        j^=bit
        if i<j: z[i],z[j]=z[j],z[i]
    m=2
    while m<=n:
        roots=[cmath.exp(-2j*math.pi*k/m) for k in range(m//2)]
        for start in range(0,n,m):
            for k,w in enumerate(roots):
                a=z[start+k]; b=z[start+k+m//2]*w
                z[start+k]=a+b; z[start+k+m//2]=a-b
        m*=2
    return z
N=16384
window=[.5-.5*math.cos(2*math.pi*i/(N-1)) for i in range(N)]
def peak_metrics(x,start):
    s=x[round(start*SR):round(start*SR)+N]
    if len(s)<N: return (0,-240,-240)
    p=[abs(v)**2 for v in fft([v*w for v,w in zip(s,window)])[:N//2]]
    k=max(range(2,len(p)-1),key=p.__getitem__)
    a,b,c=[math.log(max(p[t],1e-30)) for t in (k-1,k,k+1)]
    offset=.5*(a-c)/(a-2*b+c) if a-2*b+c else 0
    power=sum(p[max(1,k-3):k+4]); rest=max(sum(p[1:])-power,1e-30)
    return ((k+offset)*SR/N,db(2*math.sqrt(p[k])/sum(window)),10*math.log10(rest/max(power,1e-30)))
def amplitude(x,f,start,end):
    if f<1 or f>=SR/2: return float('nan')
    seg=segment(x,start,end); n=len(seg); omega=2*math.pi*f/SR
    if native:
        data=(ctypes.c_float*n).from_buffer(seg)
        return native.tone_amplitude(data,n,omega)
    # Hann-weighted coherent projection at the requested frequency (independent of FFT bin).
    return 2*abs(sum(v*(.5-.5*math.cos(2*math.pi*i/(n-1)))*complex(math.cos(omega*i),-math.sin(omega*i)) for i,v in enumerate(seg)))/((n-1)/2)
def correlation(l,r):
    a=sum(x*x for x in l); b=sum(x*x for x in r)
    return sum(x*y for x,y in zip(l,r))/max(math.sqrt(a*b),1e-20)
def fmt(v): return f'{v:.6g}' if isinstance(v,float) else v

def main():
    rows=[]
    for file in sorted(D.glob('runs*.tsv')):
        rows.extend(csv.DictReader(file.open(),delimiter='\t'))
    rows=[row for row in rows if row['probe'] not in ('dynamic.wav','tail.wav')]
    probes={n:decode(D/n) for n in ('probe.wav','spectrum.wav','probe44100.wav','probe96000.wav')}
    with (D/'metrics.csv').open('w',newline='') as mf,(D/'tone-response.csv').open('w',newline='') as tf,(D/'impulse-events.csv').open('w',newline='') as pf:
        metrics=csv.writer(mf); tones=csv.writer(tf); pulses=csv.writer(pf)
        metrics.writerow(['case','peak_dbfs','rms_tones_dbfs','rms_chord_or_sweep_dbfs','rms_noise_or_levels_dbfs','stereo_correlation','side_mid_db','tail_rms_dbfs','silence_rms_dbfs','reported_pdc_samples','samples'])
        tones.writerow(['case','input_hz','expected_hz','dominant_hz','cents_error','input_peak_dbfs','output_expected_peak_dbfs','gain_db','dominant_peak_dbfs','residual_vs_peak_db','channel'])
        pulses.writerow(['case','channel','region','peak_sample_from_input','peak_delay_ms','peak_dbfs','first_above_minus60db_sample','rms_dbfs'])
        for row in rows:
            if row['status']!='ok': continue
            name=row['case']; src=row['probe']; path=D/'raw'/f'{name}.wav'
            if not path.exists(): path=path.with_suffix('.flac')
            if not path.exists(): continue
            l,r=decode(path); a,b=probes[src]; spec=src=='spectrum.wav'
            params=dict(v.split('=',1) for v in row['settings'].split(';') if '=' in v)
            trans=float(params['4'].split()[0]); ratio=2**(trans/12)
            q1,q2=(1,16.5) if spec else (1,4.5)
            ls,rs=segment(l,q1,q2),segment(r,q1,q2)
            mid=[(x+y)/2 for x,y in zip(ls,rs)]; side=[(x-y)/2 for x,y in zip(ls,rs)]
            tail=(19.5,20) if spec else (8,10)
            metrics.writerow(map(fmt,[name,db(max(max(map(abs,l)),max(map(abs,r)))),db(rms(ls)),db(rms(segment(l,4.5,5.5) if not spec else segment(l,1,16.5))),db(rms(segment(l,5.5,6.5) if not spec else segment(l,16.5,19.5))),correlation(ls,rs),db(rms(side)/max(rms(mid),1e-12)),db(rms(segment(l,*tail))),db(rms(segment(l,0,.4))),row['pdc'],len(l)]))
            freqs=[20*2**(j/3) for j in range(31)] if spec else [82,110,220,440,880,1760,3520]
            for j,f in enumerate(freqs):
                start=1+j*.5; expected=f*ratio
                input_amp=amplitude(a,f,start+.1,start+.44)
                for channel,x in [('L',l),('R',r)]:
                    out_amp=amplitude(x,expected,start+.1,start+.44)
                    peak,peak_db,residual=peak_metrics(x,start+.1) if not spec or 'transpose' in name else (float('nan'),float('nan'),float('nan'))
                    cents=1200*math.log2(peak/expected) if peak>0 else float('nan')
                    tones.writerow(map(fmt,[name,f,expected,peak,cents,db(input_amp),db(out_amp),db(out_amp)-db(input_amp),peak_db,residual,channel]))
            regions=[(.5,.74,'left_impulse'),(.75,.99,'right_impulse')] if spec else [(.5,.99,'dual_mono_impulse')]
            for start,end,label in regions:
                for ch,x in [('L',l),('R',r)]:
                    s=segment(x,start,end); k=max(range(len(s)),key=lambda i:abs(s[i])); first=next((i for i,v in enumerate(s) if abs(v)>0.001),-1)
                    pulses.writerow(map(fmt,[name,ch,label,k,k/SR*1000,db(s[k]),first,db(rms(s))]))
            print(name,flush=True)
if __name__=='__main__': main()
