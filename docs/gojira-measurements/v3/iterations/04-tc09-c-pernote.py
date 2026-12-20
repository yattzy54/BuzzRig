# per-note error table for accept-00d.csv (nat/low, 20-60 Hz, 0-20 ms, FFT); run: python3 -I <this> accept-00d.csv
import csv,collections,sys
R=[r for r in csv.DictReader(open(sys.argv[1])) if r['filter']=='fft0' and r['band']=='sub_20_60' and r['window']=='w0_20' and r['series'] in('nat','low')]
d=collections.defaultdict(dict)
for r in R: d[(r['series'],r['event'],r['start'])][int(r['chug'])]=(float(r['level0_db']),float(r['thall_db']),float(r['buzz_db']),float(r['err_db']))
for k in sorted(d,key=lambda k:(k[0],int(k[2]))):
    v=d[k]; print(k[0],k[1][:14].ljust(14),'L0 %6.1f'%v[100][0],'thall/buzz@100 %6.1f %6.1f'%v[100][1:3],'err25/50/75/100',' '.join('%5.1f'%v[c][3] for c in (25,50,75,100)))
