"""Check recovery and changes in detected onsets at 100% Chug."""
import csv
import math
import sys
import tempfile
from pathlib import Path
from statistics import median
from measure import BASE, TC02, SR, band, decode, onsets, tempo_input, ref_render, render, rms

def recovery(dry,wet,start,end):
    # First 20 ms window within 1 dB of baseline that stays within tolerance for another 20 ms.
    for p in range(start+960,end-1920,240):
        if all(rms(dry,q,q+960)>-90 and abs(rms(wet,q,q+960)-rms(dry,q,q+960))<=1 for q in (p,p+960)):
            return (p-start)*1000/SR
    return ''  # right-censored at the next attack or end of the segment

def detected_near(expected,observed):
    remaining=list(observed); missed=[]
    for tag,start,_ in expected:
        hits=[q for q in remaining if q[0]==tag and abs(q[1]-start)<=720]
        if hits: remaining.remove(min(hits,key=lambda q:abs(q[1]-start)))
        else: missed.append((tag,start))
    return missed,[(q[0],q[1]) for q in remaining]

def main(before,after,reference):
    with tempfile.TemporaryDirectory() as td,open(BASE/'recovery.csv','w') as f,open(BASE/'attack-events.csv','w') as af:
        tmp=Path(td); out=csv.writer(f); events_out=csv.writer(af)
        out.writerow(['series','plugin','event','start','next_attack_or_end','recovery_ms','next_attack_band_delta_db'])
        events_out.writerow(['series','plugin','event','start','classification'])
        tempo=BASE/'tempo.wav'; tev=tempo_input(tempo); di=TC02/'inputs/tc02_di.wav'; dev=onsets(di)
        for name,src,events in [('di',di,dev),('tempo',tempo,tev)]:
            dry=band(src,120,250)
            for label,exe in [('thall',reference),('before',before),('after',after)]:
                dst=tmp/'wet.wav'
                if label=='thall':
                    if name=='di': dst=TC02/'raw/thall_fmid_chug100_di_p1.wav'
                    else: ref_render(src,dst,100,exe)
                else: render(exe,src,dst,100)
                wet=band(dst,120,250)
                for tag,s,e in events:
                    p=max(s+960,e-960)
                    out.writerow([name,label,tag,s,e,recovery(dry,wet,s,e),rms(wet,p,e)-rms(dry,p,e)])
                if name=='di':
                    missed,extra=detected_near(events,onsets(dst))
                    for tag,s in missed: events_out.writerow([name,label,tag,s,'missed'])
                    for tag,s in extra: events_out.writerow([name,label,tag,s,'additional'])
                else:
                    # Known synthetic attack schedule. A matched high-band rise is compared to the same dry window.
                    hd,hw=band(src,1000,5000),band(dst,1000,5000)
                    for tag,s,e in events:
                        if rms(hd,s,min(s+960,e))>-90 and rms(hw,s,min(s+960,e)) < rms(hd,s,min(s+960,e))-12:
                            events_out.writerow([name,label,tag,s,'attack_attenuated_over_12dB'])
        for label in ('before','after'):
            for c in (0,100):
                path=BASE/f'{label}_amp_{c}.wav'; x=decode(path)
                print(label,c,'amp RMS',round(rms(x,0,len(x)),3),'peak',round(20*math.log10(max(map(abs,x))),3),'clip',sum(abs(v)>=1 for v in x))

if __name__=='__main__': main(*sys.argv[1:])
