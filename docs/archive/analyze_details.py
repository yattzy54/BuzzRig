"""Additional impulse, dynamic and comparison metrics from measured files."""
from analyze import *
import tempfile

def load(name):
    p=D/'raw'/f'{name}.wav'
    return decode(p if p.exists() else p.with_suffix('.flac'))
def records():
    for path in sorted(D.glob('runs*.tsv')):
        yield from csv.DictReader(path.open(),delimiter='\t')
def put(writer,*values): writer.writerow(map(fmt,values))
def main():
    rows=[r for r in records() if r['status']=='ok']; base=load('baseline'); dynamic=decode(D/'dynamic.wav')
    with (D/'impulse-response.csv').open('w',newline='') as af,(D/'impulse-peaks.csv').open('w',newline='') as pf,(D/'dynamic-metrics.csv').open('w',newline='') as df,(D/'level-response.csv').open('w',newline='') as lf:
        ac,pc,dc,lc=map(csv.writer,(af,pf,df,lf))
        ac.writerow(['case','channel','frequency_hz','relative_gain_db','phase_rad','kind'])
        pc.writerow(['case','channel','impulse','peak_rank','delay_samples','delay_ms','amplitude_dbfs','signed_amplitude'])
        dc.writerow(['case','segment','input_rms_dbfs','output_rms_dbfs','gain_db','peak_dbfs','crest_db','onset_ms_relative','tail_rms_dbfs'])
        lc.writerow(['case','input_level_peak_dbfs','output_fundamental_dbfs','gain_db','harmonic_residual_vs_peak_db','channel'])
        n=32768
        def irfft(x):
            sig=list(segment(x,.45,.99)); return fft(sig+[0.]*(n-len(sig)))
        ref=[irfft(x) for x in base]
        stereo_ref=irfft(load('stereo_baseline')[0])
        for row in rows:
            name=row['case']; src=row['probe']; l,r=load(name)
            if src=='dynamic.wav':
                zones=[(f'level_{v}dB',.5+j,.5+j+.6) for j,v in enumerate([-80,-65,-50,-35,-20,-6])]+[('chord',7,10),('palm_mutes',10,12),('glide',12,14)]
                for label,start,end in zones:
                    inp=segment(dynamic[0],start,end); out=segment(l,start,end); peak=max(map(abs,out)); rate=rms(out); threshold=max(peak*.1,1e-6)
                    onset=next((i for i,v in enumerate(out) if abs(v)>threshold),-1)
                    put(dc,name,label,db(rms(inp)),db(rate),db(rate)-db(rms(inp)),db(peak),db(peak/max(rate,1e-12)),onset/SR*1000 if onset>=0 else float('nan'),db(rms(segment(l,end,min(end+.2,16)))))
                continue
            if src=='spectrum.wav':
                for j,level in enumerate([.01,.1,.7]):
                    for channel,x in [('L',l),('R',r)]:
                        p,amp,res=peak_metrics(x,16.5+j+.25); put(lc,name,db(level),amp,amp-db(level),res,channel)
            if src!='probe.wav' and src!='spectrum.wav': continue
            # List dominant, distinct impulse peaks. A 1ms refractory grouping avoids counting adjacent samples as events.
            zones=[(.5,.74,'left'),(.75,.99,'right')] if src=='spectrum.wav' else [(.5,.99,'dual_mono')]
            for st,en,label in zones:
                for ch,x in [('L',l),('R',r)]:
                    data=list(segment(x,st-.04,en)); origin=round(.04*SR); work=list(map(abs,data))
                    for rank in range(1,9):
                        k=max(range(len(work)),key=work.__getitem__)
                        if work[k]<1e-5: break
                        put(pc,name,ch,label,rank,k-origin,(k-origin)/SR*1000,db(data[k]),data[k])
                        for j in range(max(0,k-48),min(len(work),k+49)): work[j]=0
            # Linear/snapshot response curves; amplitude ratio and phase relative to baseline.
            if src=='probe.wav' and name.startswith(('baseline','eq_','cab_','cabknob_','cabmic','stereo_cab_verified_','phaser_','chorus_','doubler_')):
                kind='LTI candidate' if name.startswith(('baseline','eq_','cab_','cabknob_','cabmic','stereo_cab_verified_')) else 'time-varying snapshot'
                for k,x in enumerate((l,r)):
                    h=irfft(x)
                    reference=stereo_ref if name.startswith('stereo_cab_verified_') else ref[k]
                    for j in range(0,121):
                        f=20*2**(j/12); b=min(n//2-1,round(f*n/SR)); ratio=h[b]/reference[b] if abs(reference[b])>1e-12 else 0j
                        put(ac,name,'LR'[k],b*SR/n,db(abs(ratio)),cmath.phase(ratio),kind)
            print(name,flush=True)
if __name__=='__main__': main()
