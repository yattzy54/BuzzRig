from analyze import *
from analyze_details import records,load,put

def main():
    with (D/'tail-decay.csv').open('w',newline='') as f,(D/'tail-summary.csv').open('w',newline='') as g,(D/'rate-verification.csv').open('w',newline='') as h:
        w=csv.writer(f); summary=csv.writer(g); rates=csv.writer(h)
        w.writerow(['case','channel','time_after_impulse_sec','window_rms_dbfs','schroeder_energy_db'])
        summary.writerow(['case','channel','first_above_peak_minus20dB_ms','peak_dbfs','t20_extrapolated_rt60_sec','tail_end_minus60dB_sec','strongest_8_separated_peak_times_ms'])
        rates.writerow(['case','source_rate_hz','render_rate_hz','render_bits_per_raw_sample','render_length_sec','reported_pdc_samples'])
        for row in records():
            if row['status']!='ok': continue
            n=row['case']; src=row['probe']
            if n.startswith('rate_'):
                path=D/'raw'/f'{n}.wav';path=path if path.exists() else path.with_suffix('.flac')
                out=subprocess.check_output(['ffprobe','-v','error','-select_streams','a:0','-show_entries','stream=sample_rate,bits_per_raw_sample,duration','-of','csv=p=0',str(path)],text=True).strip().split(',')
                put(rates,n,src.removeprefix('probe').removesuffix('.wav'),out[0],out[2],out[1],row['pdc']);continue
            if src!='tail.wav':continue
            l,r=load(n)
            for ch,x in zip('LR',(l,r)):
                y=segment(x,.5,18.5); peak=max(map(abs,y)); k=max(range(len(y)),key=lambda i:abs(y[i])); first=next((i for i,v in enumerate(y) if abs(v)>max(peak*.1,1e-7)),-1)
                window=round(.05*SR); power=[sum(v*v for v in y[j:j+window]) for j in range(0,len(y),window)]; total=sum(power); cumsum=0; edc=[]
                for j,p in enumerate(power):
                    e=10*math.log10(max((total-cumsum)/max(total,1e-30),1e-24)); edc.append(e);put(w,n,ch,j*.05,db(math.sqrt(p/window)),e);cumsum+=p
                points=[(j*.05,e) for j,e in enumerate(edc) if -25<=e<=-5]; rt=float('nan')
                if len(points)>3:
                    mt=statistics.mean(t for t,e in points); me=statistics.mean(e for t,e in points); slope=sum((t-mt)*(e-me) for t,e in points)/max(sum((t-mt)**2 for t,e in points),1e-20)
                    if slope<0:rt=-60/slope
                end=next((j*.05 for j,e in enumerate(edc) if e<=-60),float('nan'))
                # Local peaks, separated by 75ms, ordered by time after selection.
                work=list(map(abs,y)); taps=[]
                for j in range(8):
                    at=max(range(len(work)),key=work.__getitem__)
                    if work[at]<max(peak*.001,1e-6): break
                    taps.append(at/SR*1000)
                    for i in range(max(0,at-3600),min(len(work),at+3601)):work[i]=0.
                put(summary,n,ch,first/SR*1000 if first>=0 else float('nan'),db(peak),rt,end,';'.join(f'{v:.3f}' for v in sorted(taps)))
if __name__=='__main__': main()
