import csv,collections,statistics,math,pathlib
D=pathlib.Path(__file__).parent
groups=collections.defaultdict(list)
for r in csv.DictReader(open(D/'curves.tsv'),delimiter='\t'):
 b,k,m,t,x,y,d=r.values()
 if k.startswith('amp_') and k.endswith('_0'):continue
 if m not in ('FR','RMS') and float(x)<=-50:continue
 groups[b,k if m=='FR' else m].append((float(d),k,t,x,y))
with open(D/'limits.tsv','w') as f:
 for (b,m),a in sorted(groups.items()):
  limit=1 if m=='RMS' else 3
  print(b,m,len(a),sum(abs(r[0])>limit for r in a) if not m.startswith('s3') else '-',round(math.sqrt(statistics.mean(r[0]**2 for r in a)),3),*max(a,key=lambda r:abs(r[0])),sep='\t',file=f)
