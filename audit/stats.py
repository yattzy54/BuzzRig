import csv,glob,collections,sys,pathlib,statistics
root=pathlib.Path(__file__).resolve().parents[1]
fs=sorted(root.glob('docs/archive/regression/runs/*-audit-*/results.csv'))
files={p.parent.name.split('-audit-')[1]:p for p in sorted(fs,key=lambda x:x.stat().st_size)}
out=open(root/'audit/extrema.tsv','w')
print('block','metric','N','fail','median_abs_delta','case','point','reference','candidate','delta','tolerance','result',sep='\t',file=out)
for b,p in sorted(files.items()):
 d=collections.defaultdict(list);c=collections.Counter()
 for r in csv.DictReader(open(p)):
  c[r['pass']]+=1
  try:r['abs']=abs(float(r['delta']))
  except:continue
  d[r['metric']].append(r)
 print(b,dict(c))
 for k,a in d.items():
  r=max(a,key=lambda r:r['abs']);v=[b,k,len(a),sum(x['pass']=='FAIL' for x in a),round(statistics.median(x['abs'] for x in a),4),*[r[i] for i in 'case point reference candidate delta tolerance pass'.split()]]
  print(*v,sep='\t',file=out)
  if b in sys.argv and r['abs']>0:print(*v[1:-2])
