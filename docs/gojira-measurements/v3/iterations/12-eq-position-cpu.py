# % of one core = user time of buzzrig_render / audio length, minimum/median of interleaved repeats
import resource,subprocess,statistics as st,sys,json,os
base,new,wav,configs=sys.argv[1],sys.argv[2],sys.argv[3],json.loads(sys.argv[4])
out=wav+'.out.wav'
def t(b,bl,a):
    u=resource.getrusage(resource.RUSAGE_CHILDREN).ru_utime
    subprocess.run([b,'--in',wav,'--out',out,'--block',bl,'--quiet',*a],check=True,capture_output=True)
    return 100*(resource.getrusage(resource.RUSAGE_CHILDREN).ru_utime-u)/20.0
for bl in ('64','512'):
    r={k:[] for k in configs}
    for _ in range(7):
        for k,(w,a) in configs.items(): r[k].append(t(base if w=='base' else new,bl,a))
    for k,v in r.items(): print('block %s %-24s %.2f / %.2f'%(bl,k,min(v),st.median(v)),flush=True)
os.remove(out)
