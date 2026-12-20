-- SPEC-V2 §7: BuzzRig vs Gojira X in REAPER (new project tab; existing projects and V1/V2 folders are only read).
-- Phase from ab-phase.txt next to this script: host | render | build. Writes <script>.done when finished.
--  host   : new tab -> BuzzRig-vs-Gojira-AB.RPP; AU + VST3 BuzzRig; PDC (pitchHq 0/1) at 48k, then 44.1k / 96k via
--           project rate + audio device restart; state save/restore round trip (state-roundtrip.RPP). -> host-checks.tsv
--  render : reaper-plan.tsv (made by chains_ab.py prepare). Gojira X = copy of the 'goj' track chunk from
--           ../Recovered-test-project.RPP (read only; Mono input mode). One AU instance per track, never recreated
--           (destroying/recreating the Gojira AU crashed REAPER once). Project render 42230, 32-bit float WAV.
--           -> work/reaper/<id>.wav, reaper-renders.tsv
--  build  : ab-layout.tsv (made by chains_ab.py analyse) -> tracks, items, markers, regions; saves the AB project.
local r=reaper
local dir=debug.getinfo(1,'S').source:sub(2):match('^(.*[/\\])')
local script=debug.getinfo(1,'S').source:sub(2)
local AB=dir..'BuzzRig-vs-Gojira-AB.RPP'
local OUT=dir..'work/reaper/'
local function rd(p) local f=io.open(p,'r');if not f then return nil end;local s=f:read('a');f:close();return s end
local function done(msg) local f=io.open(script..'.done','w');f:write(msg or 'ok');f:close() end
local phase=(rd(dir..'ab-phase.txt') or 'host'):gsub('%s','')
local AU_NAME,VST3_NAME='AU: BuzzRig (BuzzOuter)','VST3: BuzzRig (BuzzOuter)'
r.RecursiveCreateDirectory(OUT,0)

local function find_ab()
 for i=0,99 do local p,fn=r.EnumProjects(i,'');if not p then break end;if fn==AB then return p end end
end
local function track_by_name(p,name)
 for i=0,r.CountTracks(p)-1 do local t=r.GetTrack(p,i);local _,n=r.GetTrackName(t);if n==name then return t end end
end
local function pmap(t,fx)
 local m={};for i=0,r.TrackFX_GetNumParams(t,fx)-1 do local _,n=r.TrackFX_GetParamName(t,fx,i,'');m[n]=i end;return m
end
local function fmt(t,fx,i) return select(2,r.TrackFX_GetFormattedParamValue(t,fx,i,'')) end
local function pdc(t,fx) local ok,v=r.TrackFX_GetNamedConfigParm(t,fx,'pdc');return ok and v or '?' end
-- wait helper: run fn after `sec` seconds of defer cycles (audio keeps running, latency changes propagate)
local function after(sec,fn) local t0=r.time_precise();local function w() if r.time_precise()-t0<sec then r.defer(w) else fn() end end;r.defer(w) end
local function chain(steps) local i=0;local function nx() i=i+1;if steps[i] then steps[i](nx) end end;nx() end

-------------------------------------------------------------------------------- host
local function host()
 assert(r.GetPlayState()==0,'Stop transport first')
 assert(not find_ab(),'AB project already open: close its tab first')
 local log=assert(io.open(dir..'host-checks.tsv','w'))
 local function L(...) log:write(table.concat({...},'\t'),'\n');log:flush() end
 L('check','format','param','value','expected','note')
 local _,dev_sr=r.GetAudioDeviceInfo('SRATE','');local _,dev_bs=r.GetAudioDeviceInfo('BSIZE','')
 local _,dev_in=r.GetAudioDeviceInfo('IDENT_IN','');local _,dev_out=r.GetAudioDeviceInfo('IDENT_OUT','')
 L('env','','REAPER',r.GetAppVersion(),'','');L('env','','device',dev_in..' / '..dev_out,'','');L('env','','device_srate',dev_sr,'','');L('env','','device_bsize',dev_bs,'','')
 r.Main_OnCommand(40859,0)                                     -- new project tab
 local p=r.EnumProjects(-1,'');assert(r.CountTracks(p)==0,'Expected empty new tab')
 r.GetSetProjectInfo(p,'PROJECT_SRATE',48000,true);r.GetSetProjectInfo(p,'PROJECT_SRATE_USE',1,true)
 r.GetSetProjectInfo_String(p,'RECORD_PATH',OUT,true);r.SetCurrentBPM(p,120,false)
 r.Main_SaveProjectEx(p,AB,0);r.Main_openProject('noprompt:'..AB)   -- reopen so the tab owns the AB file name
 p=r.EnumProjects(-1,'');assert(find_ab()==p,'AB project not active after reopen')
 local tr={}
 for k,spec in ipairs({{'BuzzRig AU (live)',AU_NAME,'AU'},{'BuzzRig VST3 (live)',VST3_NAME,'VST3'}}) do
  r.InsertTrackAtIndex(k-1,false);local t=r.GetTrack(p,k-1);r.GetSetMediaTrackInfo_String(t,'P_NAME',spec[1],true)
  local fx=r.TrackFX_AddByName(t,spec[2],false,-1)
  local _,n=r.TrackFX_GetFXName(t,math.max(fx,0),'')
  L('load',spec[3],'fx_index',fx,'0',n);L('load',spec[3],'num_params',r.TrackFX_GetNumParams(t,0),'','')
  tr[spec[3]]=t
 end
 assert(r.TrackFX_GetCount(tr.AU)==1 and r.TrackFX_GetCount(tr.VST3)==1,'BuzzRig failed to load (see host-checks.tsv)')
 local pm={AU=pmap(tr.AU,0),VST3=pmap(tr.VST3,0)}
 local function setp(f,name,v) assert(pm[f][name],'param '..name..' missing in '..f);r.TrackFX_SetParamNormalized(tr[f],0,pm[f][name],v) end
 local function both(name,v) setp('AU',name,v);setp('VST3',name,v) end
 local function read_pdc(tag,expected) return function(nx)
   r.OnPlayButtonEx(p)
   after(1.0,function() r.OnStopButtonEx(p);local _,sr=r.GetAudioDeviceInfo('SRATE','')
     for _,f in ipairs({'AU','VST3'}) do L('pdc',f,tag..' dev_sr='..sr,pdc(tr[f],0),expected,'') end;nx() end) end end
 local function set_rate(sr) return function(nx)
   r.GetSetProjectInfo(p,'PROJECT_SRATE',sr,true);r.GetSetProjectInfo(p,'PROJECT_SRATE_USE',1,true)
   r.Audio_Quit();r.Audio_Init();after(2.0,nx) end end
 local function hq(v) return function(nx) both('Pitch HQ (Ultra)',v);both('Transpose',7/24);after(0.3,nx) end end
 local function toggle_stress(nx)                               -- 20 fast pitchHq toggles while playing: no crash, PDC follows
   r.OnPlayButtonEx(p);local k=0
   local function t() k=k+1;both('Pitch HQ (Ultra)',k%2);if k<20 then after(0.15,t) else after(1.0,function() r.OnStopButtonEx(p)
     for _,f in ipairs({'AU','VST3'}) do L('pdc',f,'after 20 toggles (hq=0)',pdc(tr[f],0),'58','') end;nx() end) end end
   t() end
 local state_vals={['Pitch HQ (Ultra)']=1,['DLY Sync']=1,['DLY Note']=6/7,['Noise Gate']=(96-73.4)/96,['Doubler Spread']=(17.3-3)/17,
   ['Transpose']=7/24,['Doubler']=1,['DLY Time']=0.5,['WOW Mode']=0.75,['Amp Channel']=1/3}
 local function roundtrip(nx)
   for n,v in pairs(state_vals) do both(n,v) end
   local before={};for _,f in ipairs({'AU','VST3'}) do before[f]={};for n in pairs(state_vals) do before[f][n]=fmt(tr[f],0,pm[f][n]) end end
   local rt=dir..'state-roundtrip.RPP';r.Main_SaveProjectEx(p,AB,0)
   local a=assert(io.open(AB,'rb'));local b=assert(io.open(rt,'wb'));b:write(a:read('a'));a:close();b:close()   -- copy: AB keeps its name
   r.Main_OnCommand(40859,0);r.Main_openProject('noprompt:'..rt)
   after(2.0,function()
     local q,fn=r.EnumProjects(-1,'');assert(fn==rt,'round-trip project not active: '..tostring(fn))
     for _,f in ipairs({'AU','VST3'}) do local t=track_by_name(q,f=='AU' and 'BuzzRig AU (live)' or 'BuzzRig VST3 (live)');local m=pmap(t,0)
       for n in pairs(state_vals) do local a=fmt(t,0,m[n]);L('state',f,n,a,before[f][n],a==before[f][n] and 'OK' or 'MISMATCH') end
       L('pdc',f,'after reload (hq=1)',pdc(t,0),'1023','') end
     r.Main_OnCommand(40860,0)                                 -- close round-trip tab (the active one)
     r.SelectProjectInstance(p);nx() end) end
 chain({hq(0),read_pdc('48k hq=0','58'),hq(1),read_pdc('48k hq=1','1023'),hq(0),toggle_stress,
   set_rate(44100),read_pdc('44.1k hq=0','53'),hq(1),read_pdc('44.1k hq=1','1023'),hq(0),
   set_rate(96000),read_pdc('96k hq=0','115'),hq(1),read_pdc('96k hq=1','2047'),hq(0),
   set_rate(48000),read_pdc('48k restored hq=0','58'),roundtrip,
   function() both('Pitch HQ (Ultra)',0);both('Transpose',0.5);both('Doubler',0)
     for _,f in ipairs({'AU','VST3'}) do r.SetMediaTrackInfo_Value(tr[f],'B_MUTE',1) end
     local _,sr=r.GetAudioDeviceInfo('SRATE','');local _,bs=r.GetAudioDeviceInfo('BSIZE','');L('env','','device_restored',sr..' / '..bs,dev_sr..' / '..dev_bs,'')
     r.Main_SaveProjectEx(p,AB,0);log:close();done('host ok') end})
end

-------------------------------------------------------------------------------- render
local function render()
 local p=assert(find_ab(),'Open the AB tab first (run phase host)');r.SelectProjectInstance(p)
 assert(r.GetPlayState()==0,'Stop transport first')
 local function mk(name,setup)
  local t=track_by_name(p,name);if t then return t end
  r.InsertTrackAtIndex(r.CountTracks(p),false);t=r.GetTrack(p,r.CountTracks(p)-1);setup(t);r.GetSetMediaTrackInfo_String(t,'P_NAME',name,true);return t
 end
 -- Gojira X: FX copied from the live 'goj' track of the open Recovered-test-project.RPP tab (TrackFX_CopyToTrack, as in V2;
 -- that project is not modified or saved). A copy restored from the saved track chunk outputs digital silence.
 local function goj_source()
  for i=0,99 do local q,fn=r.EnumProjects(i,'');if not q then break end
   if fn:match('Recovered%-test%-project%.RPP$') then local t=track_by_name(q,'goj');if t then return t end end end
  error('Open ../Recovered-test-project.RPP in a REAPER tab (track goj) first')
 end
 for _,n in ipairs({'Gojira X (live)','Gojira X (fresh test)'}) do local t=track_by_name(p,n)    -- silent chunk copy / fresh test: keep, never destroy AU
  if t then r.SetMediaTrackInfo_Value(t,'B_MUTE',1);r.GetSetMediaTrackInfo_String(t,'P_NAME',n=='Gojira X (live)' and 'unused: Gojira X (chunk copy, silent)' or 'unused: Gojira X (fresh, default state)',true) end end
 local gname_override=rd(dir..'ab-goj.txt')            -- optional: render on another existing Gojira track (by name)
 local goj=gname_override and assert(track_by_name(p,(gname_override:gsub('\n$',''))),'track '..gname_override)
   or mk('Gojira X (goj copy)',function(t) r.TrackFX_CopyToTrack(goj_source(),0,t,0,false) end)
 local _,gname=r.TrackFX_GetFXName(goj,0,'');assert(gname:find('Gojira') and r.TrackFX_GetNumParams(goj,0)==141,'Unexpected Gojira FX '..gname)
 local bau=mk('render BuzzRig AU',function(t) r.TrackFX_AddByName(t,AU_NAME,false,-1) end)
 local bv3=mk('render BuzzRig VST3',function(t) r.TrackFX_AddByName(t,VST3_NAME,false,-1) end)
 local init={};for _,t in ipairs({goj,bau,bv3}) do init[t]={};for i=0,r.TrackFX_GetNumParams(t,0)-1 do init[t][i]=r.TrackFX_GetParamNormalized(t,0,i) end end
 local pm={[bau]=pmap(bau,0),[bv3]=pmap(bv3,0)}
 local log=assert(io.open(dir..'reaper-renders.tsv','a'));if log:seek('end')==0 then log:write('id\tkind\tstatus\tpdc\trate\tfile\tsettings\n') end
 local plan=assert(io.open(dir..((rd(dir..'ab-plan.txt') or 'reaper-plan.tsv'):gsub('%s','')),'r'));plan:read('l');local cases={}
 for line in plan:lines() do local f={};for x in (line..'\t'):gmatch('([^\t]*)\t') do f[#f+1]=x end
  cases[#cases+1]={id=f[1],kind=f[2],input=f[3],params=f[4],auto=f[5],bpm=tonumber(f[6]),rate=tonumber(f[7])} end
 plan:close()
 local idx=0
 local function nxt()
  idx=idx+1;local c=cases[idx]
  if not c then log:close();r.GetSetProjectInfo(p,'PROJECT_SRATE',48000,true);r.Main_SaveProjectEx(p,AB,0);done('render ok');return end
  local outp=OUT..c.id..'.wav';local ex=io.open(outp,'rb');if ex then ex:close();r.defer(nxt);return end
  local ok,err=xpcall(function()
   local t=(c.kind=='gojira' and goj) or (c.kind=='buzzrig_vst3' and bv3) or bau
   for i=0,r.CountTracks(p)-1 do local u=r.GetTrack(p,i);r.SetMediaTrackInfo_Value(u,'B_MUTE',u==t and 0 or 1) end
   for i=0,r.TrackFX_GetNumParams(t,0)-1 do local env=r.GetFXEnvelope(t,0,i,false)
    if env then r.DeleteEnvelopePointRange(env,-1,100000);local o,ch=r.GetEnvelopeStateChunk(env,'',false);if o then r.SetEnvelopeStateChunk(env,(ch:gsub('ACT 1','ACT 0',1)),false) end end end
   for i,v in pairs(init[t]) do r.TrackFX_SetParamNormalized(t,0,i,v) end
   if t==goj then
    for _,i in ipairs({2,5,7,8,12,16,17,21,25,27,32,57,83,120,121,132}) do r.TrackFX_SetParamNormalized(t,0,i,0) end
    for _,kv in ipairs({{0,.5},{1,.5},{4,.5},{138,0},{139,1},{140,0}}) do r.TrackFX_SetParamNormalized(t,0,kv[1],kv[2]) end
    for i,v in c.params:gmatch('(%d+)=([^;]+)') do r.TrackFX_SetParamNormalized(t,0,tonumber(i),tonumber(v)) end
   else
    for n,v in c.params:gmatch('([^=;]+)=([^;]+)') do assert(pm[t][n],'BuzzRig param '..n);r.TrackFX_SetParamNormalized(t,0,pm[t][n],tonumber(v)) end
   end
   r.SetCurrentBPM(p,c.bpm,false);r.GetSetProjectInfo(p,'PROJECT_SRATE',c.rate,true)
   if c.auto~='' then
    local key,enc=c.auto:match('^([^|]+)|(.+)$');local pi=tonumber(key) or pm[t][key];assert(pi,'automation param '..key)
    local env=assert(r.GetFXEnvelope(t,0,pi,true));r.SetTrackAutomationMode(t,1)
    local o,ch=r.GetEnvelopeStateChunk(env,'',false);if o then r.SetEnvelopeStateChunk(env,(ch:gsub('ACT 0','ACT 1',1)),false) end
    for tt,v,sh in enc:gmatch('([^,;]+),([^,;]+),([^,;]+)') do assert(r.InsertEnvelopePoint(env,tonumber(tt),tonumber(v),tonumber(sh),0,false,true)) end
    r.Envelope_SortPoints(env)
   else r.SetTrackAutomationMode(t,0) end
   local settings={};for i=0,r.TrackFX_GetNumParams(t,0)-1 do settings[#settings+1]=i..'='..fmt(t,0,i) end
   local item=r.AddMediaItemToTrack(t);local take=r.AddTakeToMediaItem(item)
   local src=assert(r.PCM_Source_CreateFromFile(c.input),'input '..c.input);r.SetMediaItemTake_Source(take,src)
   local len=r.GetMediaSourceLength(src);r.SetMediaItemInfo_Value(item,'D_POSITION',0);r.SetMediaItemInfo_Value(item,'D_LENGTH',len)
   r.SetMediaItemInfo_Value(item,'D_FADEINLEN',0);r.SetMediaItemInfo_Value(item,'D_FADEOUTLEN',0);r.SetMediaItemInfo_Value(item,'B_LOOPSRC',0)
   for k,v in pairs({RENDER_SETTINGS=0,RENDER_BOUNDSFLAG=0,RENDER_STARTPOS=0,RENDER_ENDPOS=len,RENDER_SRATE=c.rate,RENDER_CHANNELS=2,
     RENDER_ADDTOPROJ=0,RENDER_NORMALIZE=0,RENDER_TAILFLAG=0,RENDER_DITHER=0}) do r.GetSetProjectInfo(p,k,v,true) end
   r.GetSetProjectInfo_String(p,'RENDER_FILE',OUT,true);r.GetSetProjectInfo_String(p,'RENDER_PATTERN',c.id..'_render',true)
   r.GetSetProjectInfo_String(p,'RENDER_FORMAT','ZXZhdyAAAA==',true)          -- WAV 32-bit float
   local pd=pdc(t,0)
   r.Main_OnCommand(42230,0)
   local tmp=OUT..c.id..'_render.wav';assert(io.open(tmp,'rb'),'render produced no file '..tmp):close()
   assert(os.rename(tmp,outp));r.DeleteTrackMediaItem(t,item)
   log:write(c.id,'\t',c.kind,'\tok\t',pd,'\t',c.rate,'\t',outp,'\t',table.concat(settings,';'),'\n');log:flush()
  end,debug.traceback)
  if not ok then log:write(c.id,'\t',c.kind,'\tERROR\t\t',c.rate,'\t\t',(tostring(err):gsub('[\n\t]',' ')),'\n');log:flush() end
  r.defer(nxt)
 end
 nxt()
end

-------------------------------------------------------------------------------- build
local function build()
 local p=assert(find_ab(),'AB tab not open');r.SelectProjectInstance(p)
 for _,n in ipairs({'render BuzzRig AU','render BuzzRig VST3'}) do local t=track_by_name(p,n);if t then r.DeleteTrack(t) end end
 local g=track_by_name(p,'Gojira X (goj copy)');if g then r.SetMediaTrackInfo_Value(g,'B_MUTE',1);r.SetTrackAutomationMode(g,0) end
 for _,n in ipairs({'BuzzRig AU (live)','BuzzRig VST3 (live)'}) do local t=track_by_name(p,n);if t then r.SetMediaTrackInfo_Value(t,'B_MUTE',1) end end
 r.GetSetProjectInfo(p,'PROJECT_SRATE',48000,true);r.SetCurrentBPM(p,120,false)
 local f=assert(io.open(dir..'ab-layout.tsv','r'));f:read('l')
 local tracks={};local base=0
 for line in f:lines() do local c={};for x in (line..'\t'):gmatch('([^\t]*)\t') do c[#c+1]=x end
  local kind=c[1]
  if kind=='track' then                                        -- track, name, color(r,g,b), mute, solo-defeat
   r.InsertTrackAtIndex(base,false);local t=r.GetTrack(p,base);base=base+1;tracks[c[2]]=t
   r.GetSetMediaTrackInfo_String(t,'P_NAME',c[2],true);local cr,cg,cb=c[3]:match('(%d+),(%d+),(%d+)')
   if cr then r.SetTrackColor(t,r.ColorToNative(tonumber(cr),tonumber(cg),tonumber(cb))) end
   r.SetMediaTrackInfo_Value(t,'B_MUTE',tonumber(c[4]) or 0)
  elseif kind=='item' then                                     -- item, track, file, position, offset, length, gain_db, name
   local t=assert(tracks[c[2]],'track '..c[2]);local it=r.AddMediaItemToTrack(t);local tk=r.AddTakeToMediaItem(it)
   r.SetMediaItemTake_Source(tk,assert(r.PCM_Source_CreateFromFile(c[3]),c[3]))
   r.SetMediaItemInfo_Value(it,'D_POSITION',tonumber(c[4]));r.SetMediaItemTakeInfo_Value(tk,'D_STARTOFFS',tonumber(c[5]))
   r.SetMediaItemInfo_Value(it,'D_LENGTH',tonumber(c[6]));r.SetMediaItemTakeInfo_Value(tk,'D_VOL',10^(tonumber(c[7])/20))
   r.SetMediaItemInfo_Value(it,'D_FADEINLEN',0.005);r.SetMediaItemInfo_Value(it,'D_FADEOUTLEN',0.005)
   r.GetSetMediaItemTakeInfo_String(tk,'P_NAME',c[8],true)
  elseif kind=='region' or kind=='marker' then                 -- region|marker, start, end, name, color
   local cr,cg,cb=(c[5] or ''):match('(%d+),(%d+),(%d+)');local col=cr and (r.ColorToNative(tonumber(cr),tonumber(cg),tonumber(cb))|0x1000000) or 0
   r.AddProjectMarker2(p,kind=='region',tonumber(c[2]),tonumber(c[3]),c[4],-1,col)
  elseif kind=='notes' then r.GetSetProjectNotes(p,true,(c[2]:gsub('\\n','\n')))
  end
 end
 f:close();r.UpdateArrange();r.Main_SaveProjectEx(p,AB,0);done('build ok')
end

-------------------------------------------------------------------------------- diag
-- (1) PDC after pitchHq toggle with the plugin window open vs closed; (2) VST3/AU state blob after a parameter change
-- made with the transport stopped vs after 1 s of playback. -> diag.tsv, diag-<fmt>-<when>.chunk
local function diag()
 local p=assert(find_ab(),'AB tab not open');r.SelectProjectInstance(p)
 local log=assert(io.open(dir..'diag.tsv','w'));local function L(...) log:write(table.concat({...},'\t'),'\n');log:flush() end
 local tr={AU=track_by_name(p,'BuzzRig AU (live)'),VST3=track_by_name(p,'BuzzRig VST3 (live)')}
 local pm={AU=pmap(tr.AU,0),VST3=pmap(tr.VST3,0)}
 local function both(n,v) for f,t in pairs(tr) do r.TrackFX_SetParamNormalized(t,0,pm[f][n],v) end end
 local function dump(when) for f,t in pairs(tr) do local _,ch=r.GetTrackStateChunk(t,'',false);local o=io.open(dir..'diag-'..f..'-'..when..'.chunk','w');o:write(ch);o:close() end end
 for _,t in pairs(tr) do r.SetMediaTrackInfo_Value(t,'B_MUTE',0) end
 chain({
  function(nx) both('Pitch HQ (Ultra)',0);r.OnPlayButtonEx(p);after(1,function() r.OnStopButtonEx(p);both('Noise Gate',(96-73.4)/96);both('Doubler Spread',(17.3-3)/17);after(1.0,nx) end) end,
  function(nx) dump('stopped');r.OnPlayButtonEx(p);after(1.0,function() r.OnStopButtonEx(p);dump('played');nx() end) end,
  function(nx) r.OnPlayButtonEx(p);both('Pitch HQ (Ultra)',1);after(1.5,function() for f,t in pairs(tr) do L('pdc_hq1_window_closed',f,pdc(t,0)) end;nx() end) end,
  function(nx) for _,t in pairs(tr) do r.TrackFX_Show(t,0,3) end;after(1.5,function() for f,t in pairs(tr) do L('pdc_hq1_window_open',f,pdc(t,0)) end
    both('Pitch HQ (Ultra)',0);after(1.0,function() for f,t in pairs(tr) do L('pdc_hq0_window_open',f,pdc(t,0)) end;nx() end) end) end,
  function(nx) for _,t in pairs(tr) do r.TrackFX_Show(t,0,2) end;r.OnStopButtonEx(p)
    both('Noise Gate',(96-58)/96);both('Doubler Spread',(11.5-3)/17)
    for _,t in pairs(tr) do r.SetMediaTrackInfo_Value(t,'B_MUTE',1) end;log:close();done('diag ok') end})
end

-- state round trip with a settle delay before saving (host phase saved immediately: VST3 race) -> roundtrip2.tsv
local function roundtrip2()
 local p=assert(find_ab(),'AB tab not open');r.SelectProjectInstance(p)
 local log=assert(io.open(dir..'roundtrip2.tsv','w'));local function L(...) log:write(table.concat({...},'\t'),'\n');log:flush() end
 local names={AU='BuzzRig AU (live)',VST3='BuzzRig VST3 (live)'};local tr,pm={},{}
 for f,n in pairs(names) do tr[f]=track_by_name(p,n);pm[f]=pmap(tr[f],0) end
 local vals={['Pitch HQ (Ultra)']=1,['DLY Sync']=1,['DLY Note']=6/7,['Noise Gate']=(96-73.4)/96,['Doubler Spread']=(17.3-3)/17,
   ['Transpose']=7/24,['Doubler']=1,['DLY Time']=0.5,['WOW Mode']=0.75,['Amp Channel']=1/3}
 local before={}
 for f,t in pairs(tr) do before[f]={};for n,v in pairs(vals) do r.TrackFX_SetParamNormalized(t,0,pm[f][n],v) end end
 after(1.5,function()
  for f,t in pairs(tr) do for n in pairs(vals) do before[f][n]=fmt(t,0,pm[f][n]) end end
  local rt=dir..'state-roundtrip2.RPP';r.Main_SaveProjectEx(p,AB,0)
  local a=assert(io.open(AB,'rb'));local b=assert(io.open(rt,'wb'));b:write(a:read('a'));a:close();b:close()
  r.Main_OnCommand(40859,0);r.Main_openProject('noprompt:'..rt)
  after(2.5,function()
   local q,fn=r.EnumProjects(-1,'');assert(fn==rt,'round-trip project not active')
   for f,n in pairs(names) do local t=track_by_name(q,n);local m=pmap(t,0)
    for k in pairs(vals) do local a=fmt(t,0,m[k]);L('state',f,k,a,before[f][k],a==before[f][k] and 'OK' or 'MISMATCH') end
    L('pdc',f,'after reload (hq=1)',pdc(t,0),'1023','') end
   r.Main_OnCommand(40860,0);r.SelectProjectInstance(p)
   for f,t in pairs(tr) do for _,kv in ipairs({{'Pitch HQ (Ultra)',0},{'Transpose',0.5},{'Doubler',0}}) do r.TrackFX_SetParamNormalized(t,0,pm[f][kv[1]],kv[2]) end end
   after(1.5,function() r.Main_SaveProjectEx(p,AB,0);log:close();done('roundtrip2 ok') end)
  end)
 end)
end

-- names: set the control-case params on the AU and VST3 render tracks, dump name=formatted for both -> names.tsv
local function names()
 local p=assert(find_ab(),'AB tab not open');r.SelectProjectInstance(p)
 local plan=assert(io.open(dir..'reaper-plan.tsv','r'));plan:read('l');local par
 for line in plan:lines() do if line:find('^br_au_control_low_rhythm_A01') then par=line:match('^[^\t]*\t[^\t]*\t[^\t]*\t([^\t]*)') end end
 local o=assert(io.open(dir..'names.tsv','w'));o:write('fmt\tname\tnorm\tformatted\tmin\tmax\n')
 for _,spec in ipairs({{'AU','render BuzzRig AU'},{'VST3','render BuzzRig VST3'}}) do
  local t=assert(track_by_name(p,spec[2]));local m=pmap(t,0)
  for n,v in par:gmatch('([^=;]+)=([^;]+)') do r.TrackFX_SetParamNormalized(t,0,m[n],tonumber(v)) end
  for i=0,math.min(r.TrackFX_GetNumParams(t,0)-1,140) do local _,n=r.TrackFX_GetParamName(t,0,i,'');local v,mn,mx=r.TrackFX_GetParam(t,0,i)
   o:write(spec[1],'\t',n,'\t',r.TrackFX_GetParamNormalized(t,0,i),'\t',fmt(t,0,i),'\t',mn,'\t',mx,'\n') end
 end
 o:close();done('names ok')
end

-- verify (after the D1 fix and a REAPER restart): new unsaved tab, AU + VST3 with windows CLOSED;
-- pitchHq toggles while playing -> PDC; then the low_rhythm_A01 control render with AU and VST3 (D2). -> verify.tsv
local function verify()
 assert(r.GetPlayState()==0,'Stop transport first')
 local log=assert(io.open(dir..'verify.tsv','w'));local function L(...) log:write(table.concat({...},'\t'),'\n');log:flush() end
 r.Main_OnCommand(40859,0);local p=r.EnumProjects(-1,'')
 r.GetSetProjectInfo(p,'PROJECT_SRATE',48000,true);r.GetSetProjectInfo(p,'PROJECT_SRATE_USE',1,true);r.SetCurrentBPM(p,120,false)
 local tr,pm={},{}
 for k,f in ipairs({'AU','VST3'}) do r.InsertTrackAtIndex(k-1,false);local t=r.GetTrack(p,k-1);r.GetSetMediaTrackInfo_String(t,'P_NAME','verify '..f,true)
  r.TrackFX_AddByName(t,f=='AU' and AU_NAME or VST3_NAME,false,-1);tr[f]=t;pm[f]=pmap(t,0) end
 local function both(n,v) for f,t in pairs(tr) do r.TrackFX_SetParamNormalized(t,0,pm[f][n],v) end end
 local seq={0,1,0,1,0};local i=0
 r.OnPlayButtonEx(p)
 local function step()
  i=i+1;if not seq[i] then r.OnStopButtonEx(p);return after(0.5,renders) end
  both('Pitch HQ (Ultra)',seq[i]);both('Transpose',7/24)
  after(1.0,function() for f,t in pairs(tr) do L('pdc_window_closed',f,'hq='..seq[i],pdc(t,0),seq[i]==1 and '1023' or '58',tostring(r.TrackFX_GetOpen(t,0))) end;step() end)
 end
 function renders()
  local plan=assert(io.open(dir..'reaper-plan.tsv','r'));plan:read('l');local c
  for line in plan:lines() do if line:find('^br_au_control_low_rhythm_A01') then local f={};for x in (line..'\t'):gmatch('([^\t]*)\t') do f[#f+1]=x end;c={input=f[3],params=f[4]} end end
  plan:close()
  for f,t in pairs(tr) do
   for n,v in c.params:gmatch('([^=;]+)=([^;]+)') do r.TrackFX_SetParamNormalized(t,0,pm[f][n],tonumber(v)) end
  end
  after(1.5,function()
   for f,t in pairs(tr) do
    for _,u in pairs(tr) do r.SetMediaTrackInfo_Value(u,'B_MUTE',u==t and 0 or 1) end
    local item=r.AddMediaItemToTrack(t);local take=r.AddTakeToMediaItem(item);local src=r.PCM_Source_CreateFromFile(c.input);r.SetMediaItemTake_Source(take,src)
    local len=r.GetMediaSourceLength(src);r.SetMediaItemInfo_Value(item,'D_LENGTH',len)
    for k,v in pairs({RENDER_SETTINGS=0,RENDER_BOUNDSFLAG=0,RENDER_STARTPOS=0,RENDER_ENDPOS=len,RENDER_SRATE=48000,RENDER_CHANNELS=2,RENDER_ADDTOPROJ=0,RENDER_NORMALIZE=0,RENDER_TAILFLAG=0,RENDER_DITHER=0}) do r.GetSetProjectInfo(p,k,v,true) end
    r.GetSetProjectInfo_String(p,'RENDER_FILE',OUT,true);r.GetSetProjectInfo_String(p,'RENDER_PATTERN','verify_'..f:lower()..'_control_low_rhythm_A01',true)
    r.GetSetProjectInfo_String(p,'RENDER_FORMAT','ZXZhdyAAAA==',true);r.Main_OnCommand(42230,0);r.DeleteTrackMediaItem(t,item)
    L('render',f,OUT..'verify_'..f:lower()..'_control_low_rhythm_A01.wav')
   end
   log:close();done('verify ok')
  end)
 end
 after(1.0,step)
end

local ok,err=xpcall(function() ({host=host,render=render,build=build,diag=diag,roundtrip2=roundtrip2,names=names,verify=verify})[phase]() end,debug.traceback)
if not ok then r.ShowConsoleMsg(tostring(err)..'\n');done('ERROR '..tostring(err)) end
