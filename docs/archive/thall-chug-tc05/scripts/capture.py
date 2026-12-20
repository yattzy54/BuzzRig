"""Run from thall-chug-tc05 with compiled reference.mm as argv[1]."""
import array, subprocess as sp, sys

def decode(path):
    return sp.check_output(['ffmpeg','-v','error','-i',path,'-af','pan=mono|c0=c0','-f','f32le','-'])

def render(x,c,f):
    with open('raw/reference.log','ab') as log:
        y=sp.run([sys.argv[1],str(c/100),str(f)],input=bytes(49152*4)+x+bytes(2048+(-len(x))%2048),
                 stdout=sp.PIPE,stderr=log,check=True).stdout
    assert len(y)>=len(x)+(49152+512)*4,len(y)
    return y[(49152+11)*4:(49152+11)*4+len(x)]  # AU delay measured with the TC-02 impulse

for case in ['tones','di']:
    src=decode(f'../thall-chug/inputs/tc02_{case}.wav')
    host=decode(f'../thall-chug/raw/thall_fmid_chug100_{case}_p1.wav')
    y=render(src,100,.5)
    assert len(host)==len(y)+48000*4  # REAPER appends a one-second tail
    err=max(abs(a-b) for a,b in zip(array.array('f',host),array.array('f',y)))
    print(case,err,flush=True)
    assert err<=2**-24
x=decode('inputs/tc05_chug_in.wav')
for f in [.5,0,1]:
    for c in ([0,25,50,75,100] if f==.5 else [0,50,100]):
        y=render(x,c,f)
        assert c or x==y
        assert y==render(x,c,f)
        path=f'raw/thall_{f}_{c}'
        sp.run(['ffmpeg','-v','error','-y','-f','f32le','-ar','48000','-i','-','-c:a','pcm_f32le',path+'.wav'],input=y,check=True)
        with open(path+'.csv','w') as out:
            sp.run(['scripts/slotan',path+'.wav','inputs/chug_slots.csv'],stdout=out,check=True)
        print(path,flush=True)
