import re, sys
s = open('docs/gojira-measurements/v3/iterations/07-odss-eval.py').read()
# replace render() with resample -> render -> resample back
new_render = '''
RATE = int(os.environ['SR']); BLK = os.environ['BLK']
def render(drive, tone, stem, out, level=5.0):
    inp = work / f'in_{RATE}_{stem}.wav'
    if not inp.exists():
        subprocess.run(['ffmpeg','-v','error','-y','-i',str(SYN/f'{stem}.wav'),'-ar',str(RATE),'-c:a','pcm_f32le',str(inp)],check=True)
    raw = work / f'raw_{RATE}.wav'
    cmd = [binp,'--in',str(inp),'--out',str(raw),'--all-off','--block',BLK,'--tail-sec','0','--compensate-latency','--quiet',
           '--set','preFxSecOn=1','--set','odOn=1',f'--set',f'odDrive={drive:g}','--set',f'odLevel={level:g}','--set',f'odTone={tone:g}']
    for s_ in ('chug=0','stereoIn=0','tunerMute=0','revDark=0','ampUseNam=1','ampNormNam=1'): cmd += ['--set', s_]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
    subprocess.run(['ffmpeg','-v','error','-y','-i',str(raw),'-ar','48000','-c:a','pcm_f32le',str(out)],check=True)
    raw.unlink()
'''
a = s.index('def render('); b = s.index('n = npass = 0')
s = s[:a] + new_render + '\n' + s[b:]
exec(compile(s, 'sr-ss', 'exec'))
