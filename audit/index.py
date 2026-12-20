import csv,collections,pathlib,json,hashlib
D=pathlib.Path(__file__).resolve().parents[1]/'docs/archive'
with open(pathlib.Path(__file__).with_name('inventory.tsv'),'w') as f:
 for p in sorted(D.rglob('*')):
  if p.suffix not in ['.csv','.tsv','.md','.json','.wav','.flac','.txt']:continue
  n='';h=''
  if p.suffix in ['.csv','.tsv','.md','.json','.txt']:
   b=p.read_bytes();s=b.decode('utf-8-sig',errors='replace');h=hashlib.sha256(b).hexdigest()
   n=len(s.splitlines())
   if p.suffix in ['.csv','.tsv']:
    a=csv.reader(s.splitlines(),delimiter=',' if p.suffix=='.csv' else '\t');head=next(a,[]);counts=collections.Counter(len(r) for r in a);n=str(sum(counts.values()))+' '+str(dict(counts))
    if 'metrics/' in str(p) or p.parent==D:print(p.name,n,','.join(head)[:95])
  print(p.relative_to(D),p.stat().st_size,n,h,sep='\t',file=f)
