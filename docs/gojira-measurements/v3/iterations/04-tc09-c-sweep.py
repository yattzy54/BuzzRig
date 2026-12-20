import csv,sys,numpy as np
def load(p,f='fft0'):
    return {(r['series'],r['chug'],r['event'],r['start'],r['window'],r['band']):float(r['err_db']) for r in csv.DictReader(open(p)) if r['filter']==f}
ref=load(sys.argv[1])
for p in sys.argv[2:]:
    d=load(p); common=[k for k in ref if k in d]
    print(p.split('/')[-1],'rows',len(d),'common',len(common),'max|d-ref|',max(abs(d[k]-ref[k]) for k in common) if common else None)
    for ser in ('di','tempo','low','nat'):
        out=[]
        for w in ('w0_20','w20_100'):
            for b in ('sub_20_60','low_60_120','atk_1k_5k'):
                v=np.abs([d[k] for k in d if k[0]==ser and k[4]==w and k[5]==b])
                out.append(f'{w[1:]}/{b[:6]} {np.median(v):.2f}/{np.percentile(v,90):.2f}')
        print('  ',ser.ljust(5),' | '.join(out))
