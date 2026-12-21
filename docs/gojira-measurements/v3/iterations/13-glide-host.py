#!/usr/bin/env python3
"""REAPER offline bounce, isolated projects, closed editors; 48 kHz.
Usage: python 13-glide-host.py WORKDIR INPUT_WAV [BuzzRig|Gojira|Valhalla|all] [sweep|settle|static|cal300|cal500] [render block].
An explicit render block uses SWS in an isolated instance and restores the previous preference.
The envelopes have identical millisecond knots, but normalized interpolation
between the knots follows each plugin's own parameter mapping.
"""
from pathlib import Path
import subprocess
import sys
import time
import numpy as np

work = Path(sys.argv[1]).resolve(); work.mkdir(parents=True, exist_ok=True)
source = Path(sys.argv[2]).resolve()
mode = sys.argv[3] if len(sys.argv)>3 else 'all'
scenario = sys.argv[4] if len(sys.argv)>4 else 'sweep'
points = {'sweep': [(0,300),(1,300),(3,500),(4,500),(6,300),(8,300)],
          'settle': [(0,20),(1,20),(2,1500),(7,1500)],
          'static': [(0,1500),(7,1500)],
          'cal300': [(0,300),(7,300)], 'cal500': [(0,500),(7,500)]}[scenario]
knots = '{' + ','.join('{%g,%g}' % p for p in points) + '}'
feedback = .75 if scenario == 'sweep' else 0
duration = 8 if scenario == 'sweep' else 7
block = int(sys.argv[5]) if len(sys.argv)>5 else 0
reaper = '/Applications/REAPER.app/Contents/MacOS/REAPER'
failures = 0
formats = [('AU', 'AU: BuzzRig (BuzzOuter)'), ('VST3', 'VST3: BuzzRig (BuzzOuter)'), ('Gojira', 'AU: Archetype Gojira X (Neural DSP)'), ('Valhalla','AU: ValhallaDelay (Valhalla DSP, LLC)')]
for tag, fxname in formats:
    if mode == 'BuzzRig' and tag not in ('AU','VST3'):
        continue
    if mode in ('Gojira','Valhalla') and tag != mode:
        continue
    proj = work / (tag+'.rpp'); done = work / (tag+'.txt'); wav = work / (tag+'.wav'); lua = work / (tag+'.lua')
    live_render = tag == 'Gojira' or block > 0
    render_action = 'reaper.Main_OnCommand(42230,0)' if live_render else ''
    if block:
        render_action = f'''assert(reaper.SNM_GetIntConfigVar and reaper.SNM_SetIntConfigVar,'SWS unavailable')
local previous=reaper.SNM_GetIntConfigVar('renderbsnew',-999)
assert(previous~=-999,'renderbsnew unavailable')
reaper.SNM_SetIntConfigVar('renderbsnew',{block})
log('renderbsnew='..reaper.SNM_GetIntConfigVar('renderbsnew',-999))
local success,message=pcall(function() reaper.Main_OnCommand(42230,0) end)
reaper.SNM_SetIntConfigVar('renderbsnew',previous)
assert(success,message)'''
    controls = '''
for _,i in ipairs({2,5,7,8,12,16,17,21,25,27,32,57,83,120,121,132}) do set(i,0) end
for _,kv in ipairs({{0,.5},{1,.5},{4,.5},{138,0},{139,1},{140,0},{120,1},{121,1},{122,1},{123,.75},{124,.5},{127,0},{128,0},{130,0},{131,0}}) do set(kv[1],kv[2]) end
local pi=125
''' if tag=='Gojira' else '''
for _,n in ipairs({'Pitch Section','Pre-FX Section','Amp Section','EQ Section','Cab Section','Noise Gate','OCT On','WOW On','Doubler','Chug','REV On','DLY Ping-Pong','DLY Sync','DLY Tape Drive'}) do set(find(n),0) end
for _,n in ipairs({'Input Gain','Output Gain','Transpose','DLY Tone'}) do set(find(n),.5) end
for _,n in ipairs({'Stereo Input','Post-FX Section','DLY On','DLY Mix'}) do set(find(n),1) end
set(find('DLY Feedback'),.75)
local pi=find('DLY Time')
'''
    if tag == 'Valhalla':
        controls = f'''for _,kv in ipairs({{{{0,1}},{{1,0}},{{2,.25}},{{5,.25}},{{16,{feedback}}},{{18,0}},{{20,0}},{{25,0}},{{26,0}},{{27,0}},{{32,0.0416666667}},{{33,0.3333333333}},{{34,0}}}}) do set(kv[1],kv[2]) end
local pi=4
'''
    norm_body = 'return ms/1000' if tag == 'Valhalla' else '''
 local lo,hi=0,1
 for i=1,30 do local mid=(lo+hi)/2; local ok,s=reaper.TrackFX_FormatParamValueNormalized(tr,fx,pi,mid,''); local value=tonumber(s:match('[%d.]+')); assert(ok and value,'format time '..tostring(s)); if value<ms then lo=mid else hi=mid end end
 return (lo+hi)/2'''
    controls = controls.replace('123,.75', f'123,{feedback}').replace("find('DLY Feedback'),.75", f"find('DLY Feedback'),{feedback}")
    lua.write_text(f'''
local file=assert(io.open([[{done}]],'w'))
local function log(s) file:write(s..'\\n'); file:flush() end
local ok,err=xpcall(function()
reaper.InsertTrackAtIndex(0,false)
local tr=reaper.GetTrack(0,0)
local fx=reaper.TrackFX_AddByName(tr,[[{fxname}]],false,-1)
assert(fx>=0,'FX not found')
local function find(n) for i=0,reaper.TrackFX_GetNumParams(tr,fx)-1 do local _,s=reaper.TrackFX_GetParamName(tr,fx,i,''); if s==n then return i end end; error('missing '..n) end
local function set(i,v) reaper.TrackFX_SetParamNormalized(tr,fx,i,v); local _,n=reaper.TrackFX_GetParamName(tr,fx,i,''); local _,s=reaper.TrackFX_GetFormattedParamValue(tr,fx,i,''); log(n..'='..s) end
{controls}
local function norm(ms)
{norm_body}
end
local env=reaper.GetFXEnvelope(tr,fx,pi,true)
for _,p in ipairs({knots}) do local v=norm(p[2]); set(pi,v); reaper.InsertEnvelopePointEx(env,-1,p[1],v,0,0,false,true) end
reaper.Envelope_SortPoints(env)
reaper.SetOnlyTrackSelected(tr); reaper.SetEditCurPos(0,false,false); reaper.InsertMedia([[{source}]],0)
reaper.GetSetProjectInfo(0,'PROJECT_SRATE',48000,true); reaper.GetSetProjectInfo(0,'PROJECT_SRATE_USE',1,true)
reaper.GetSetProjectInfo(0,'RENDER_SRATE',48000,true); reaper.GetSetProjectInfo(0,'RENDER_CHANNELS',2,true)
reaper.GetSetProjectInfo(0,'RENDER_BOUNDSFLAG',0,true); reaper.GetSetProjectInfo(0,'RENDER_STARTPOS',0,true); reaper.GetSetProjectInfo(0,'RENDER_ENDPOS',{duration},true)
reaper.GetSetProjectInfo_String(0,'RENDER_FILE',[[{work}]],true); reaper.GetSetProjectInfo_String(0,'RENDER_PATTERN','{tag}',true)
reaper.GetSetProjectInfo_String(0,'RENDER_FORMAT','ZXZhdyAAAQ==',true)
reaper.Main_SaveProjectEx(0,[[{proj}]],0)
{render_action}
end,debug.traceback)
log(ok and 'OK' or (err..'\\nFAILED')); file:close()
''')
    with open(work/(tag+'-process.log'),'w') as log:
        process = subprocess.Popen([reaper,'-newinst','-nosplash',str(lua)],stdout=log,stderr=log)
        deadline=time.monotonic()+90
        while time.monotonic()<deadline and process.poll() is None:
            if done.exists() and done.read_text().endswith(('OK\n','FAILED\n')):
                break
            time.sleep(.25)
        time.sleep(1)
        process.terminate(); process.wait(timeout=10)
    result = done.read_text() if done.exists() else 'no Lua log'
    print(tag, result, flush=True)
    if not proj.exists() or not result.endswith('OK\n'):
        failures += 1
        continue
    if not live_render:
        subprocess.run([reaper,'-newinst','-nosplash','-renderproject',str(proj)],capture_output=True,timeout=120)
    if not wav.exists():
        print(tag, 'render failed', flush=True)
        failures += 1
        continue
    y=np.frombuffer(subprocess.check_output(['ffmpeg','-v','error','-i',str(wav),'-f','f32le','-']),'<f4').reshape(-1,2)
    d=np.abs(np.diff(y,axis=0)); i,c=np.unravel_index(d.argmax(),d.shape)
    print(tag,'peak',float(np.max(np.abs(y))),'max step',float(d[i,c]),'time',(i+1)/48000,flush=True)
    assert np.isfinite(y).all()
    active=np.flatnonzero(np.max(np.abs(y),axis=1)>1e-4)
    print(tag,'onset',active[0]/48000 if len(active) else 'silent',flush=True)
    # Mix=100% starts with the delayed signal. A dry/silent reference is invalid.
    if not len(active) or active[0] < .01 * 48000:
        print(tag, 'invalid wet-only render', flush=True)
        failures += 1
    print(tag,'peak sample',int(np.argmax(np.abs(y[:,0]))),flush=True)
    for a,z in ((.6,.9),(2,2.5),(4.5,5),(5.5,6)):
        s=y[int(a*48000):int(z*48000),0]
        spectrum=np.abs(np.fft.rfft(s*np.hanning(len(s))))
        print(tag,'window',a,z,'dominant Hz',np.argmax(spectrum)*48000/len(s),'RMS',float(np.sqrt(np.mean(s*s))),flush=True)

sys.exit(bool(failures))
