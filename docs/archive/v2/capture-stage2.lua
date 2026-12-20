-- Stage 2, SPEC-V2: interpolation points 37/68 % (MODE='mono') and the full Stereo set (MODE='stereo').
-- Plan: runs/2026-12-19-v2/stage2-plan.tsv (made by prepare_stage2.py). Outputs: raw/reference/<case>.wav
-- Log: runs/2026-12-19-v2/stage2.tsv (append). Cases whose WAV already exists are skipped, so a rerun resumes.
--
-- HOW TO RUN
--  1. Open the saved project that contains tracks 'goj' (AU Gojira X) and 'Guitar DI A01-B02'.
--     Input mode of 'goj' must match MODE (Mono for 'mono'; the script waits for Stereo, see below).
--  2. Set MODE below. Run once per mode (mono first, then stereo).
--  3. Stereo only: when the new tab opens, the copied AU window is shown. Set Input Mode = Stereo in the AU GUI,
--     close nothing, then create an empty file  runs/2026-12-19-v2/stage2-ready  (e.g. `touch` in a terminal).
--     The script then removes that file and starts rendering.
--  4. Do NOT close the test tab or delete its track while running: destroying and recreating the AU copy
--     crashed REAPER once (SIGSEGV in JuceAUFactory). One AU copy per tab, reused for all cases.
local MODE='mono'   -- 'mono' or 'stereo'
local PLAN='stage4-plan.tsv'   -- 'stage2-plan.tsv' (interpolation + stereo), 'stage3-plan.tsv' (cab mics, amp knobs) or 'stage4-plan.tsv' (real DI)
local LOG=PLAN:gsub('%-plan%.tsv$','.tsv')   -- stage3.tsv / stage2.tsv

local r=reaper
local dir=debug.getinfo(1,'S').source:sub(2):match('^(.*[/\\])')
local run=dir..'runs/2026-12-19-v2/'
assert(MODE=='mono' or MODE=='stereo','MODE must be mono or stereo')
local original,project_path=r.EnumProjects(-1,'')
assert(r.GetPlayState()==0,'Stop transport before running')
local source
for i=0,r.CountTracks(original)-1 do
 local tr=r.GetTrack(original,i)
 local _,n=r.GetTrackName(tr)
 if n=='goj' then source=tr end
end
assert(source,'Source track goj not found')
local _,fxname=r.TrackFX_GetFXName(source,0,'')
assert(fxname:find('Gojira') and r.TrackFX_GetNumParams(source,0)==141,'Unexpected source FX')
local initial={}
local inv=assert(io.open(run..LOG:gsub('%.tsv$','')..'-inventory-'..MODE..'.tsv','w'))
inv:write('REAPER\t',r.GetAppVersion(),'\nProject\t',tostring(project_path),'\nFX\t',fxname,'\nMODE\t',MODE,'\n')
for _,k in ipairs({'IDENT_IN','IDENT_OUT','SRATE','BSIZE'}) do local _,v=r.GetAudioDeviceInfo(k,'');inv:write(k,'\t',v,'\n') end
inv:write('index\tname\tnormalized\tformatted\n')
for i=0,140 do
 initial[i]=r.TrackFX_GetParamNormalized(source,0,i)
 inv:write(i,'\t',select(2,r.TrackFX_GetParamName(source,0,i,'')),'\t',initial[i],'\t',select(2,r.TrackFX_GetFormattedParamValue(source,0,i,'')),'\n')
end
inv:close()

-- plan ---------------------------------------------------------------
local function split(line)
 local t,pos={},1
 while true do
  local s=line:find('\t',pos,true)
  if not s then t[#t+1]=line:sub(pos);break end
  t[#t+1]=line:sub(pos,s-1);pos=s+1
 end
 return t
end
local cases={}
local plan=assert(io.open(run..PLAN,'r'));plan:read('l')
for line in plan:lines() do
 line=line:gsub('\r$','')
 local f=split(line)
 assert(#f>=7,'Invalid plan row: '..line)
 if f[6]==MODE then
  local params={};for i,v in f[4]:gmatch('(%d+)=([^;]+)') do params[tonumber(i)]=assert(tonumber(v)) end
  cases[#cases+1]={id=f[1],block=f[2],file=f[3],params=params,bpm=tonumber(f[7]) or 120,tail=tonumber(f[14]) or 0}
 end
end
plan:close()
r.ShowConsoleMsg('stage2 '..MODE..': '..#cases..' cases\n')

-- isolated test tab -------------------------------------------------
r.Main_OnCommand(40859,0)
local p=r.EnumProjects(-1,'')
assert(p~=original and r.CountTracks(p)==0,'Expected empty new project tab')
r.GetSetProjectInfo(p,'PROJECT_SRATE',48000,true)
r.GetSetProjectInfo(p,'PROJECT_SRATE_USE',1,true)
r.GetSetProjectInfo_String(p,'RECORD_PATH',run,true)
r.SetCurrentBPM(p,120,false)
r.InsertTrackAtIndex(0,false)
local tr=r.GetTrack(p,0)
r.GetSetMediaTrackInfo_String(tr,'P_NAME','Gojira V2 stage2 '..MODE,true)
r.TrackFX_CopyToTrack(source,0,tr,0,false)
local guid=r.GetTrackGUID(tr)
assert(r.TrackFX_GetCount(tr)==1 and select(2,r.TrackFX_GetFXName(tr,0,''))==fxname,'FX copy failed')
local function verify()
 assert(r.EnumProjects(-1,'')==p and r.CountTracks(p)==1 and r.GetTrackGUID(r.GetTrack(p,0))==guid,'Test project changed')
 assert(select(2,r.TrackFX_GetFXName(tr,0,''))==fxname,'Test FX changed')
end
local function set(i,v) assert(r.TrackFX_SetParamNormalized(tr,0,i,v),'Parameter '..i) end
local function reset()
 for i=0,137 do set(i,initial[i]) end
 for _,i in ipairs({2,5,7,8,12,16,17,21,25,27,32,57,83,120,121,132}) do set(i,0) end
 set(0,.5);set(1,.5);set(4,.5);set(138,0);set(139,1);set(140,0)
end

local log=assert(io.open(run..LOG,'a'))
if log:seek('end')==0 then log:write('case\tmode\tinput\tstatus\tpdc\tsettings\n') end
local idx,done,skipped=0,0,0
local function finish(msg)
 log:close()
 r.ShowConsoleMsg(msg..' done='..done..' skipped='..skipped..' of '..#cases..'\n')
 r.SelectProjectInstance(original)   -- test tab stays open on purpose (see header)
end
local function next_case()
 idx=idx+1; local c=cases[idx]
 if not c then finish('finished');return end
 local outpath=run..'raw/reference/'..c.id..'.wav'
 local existing=io.open(outpath,'rb')
 if existing then existing:close();skipped=skipped+1;r.defer(next_case);return end
 local ok,err=xpcall(function()
  verify();reset();for i,v in pairs(c.params) do set(i,v) end
  r.SetCurrentBPM(p,c.bpm,false)
  local settings={};for i=0,140 do settings[#settings+1]=i..'='..select(2,r.TrackFX_GetFormattedParamValue(tr,0,i,'')) end
  local _,pdc=r.TrackFX_GetNamedConfigParm(tr,0,'pdc')
  assert(r.CountTrackMediaItems(tr)==0,'Unexpected item on test track')
  local item=r.AddMediaItemToTrack(tr);local take=r.AddTakeToMediaItem(item)
  local pcm=assert(r.PCM_Source_CreateFromFile(c.file),'Cannot open '..c.file);r.SetMediaItemTake_Source(take,pcm)
  r.SetMediaItemInfo_Value(item,'D_LENGTH',r.GetMediaSourceLength(pcm)+c.tail)   -- tail: silence after the source so reverb/delay decay is kept
  r.SetMediaItemInfo_Value(item,'D_FADEINLEN',0);r.SetMediaItemInfo_Value(item,'D_FADEOUTLEN',0)
  r.SetMediaItemInfo_Value(item,'B_LOOPSRC',0);r.SetMediaItemSelected(item,true)
  r.Main_OnCommand(40209,0)   -- Apply track FX to items
  assert(r.CountTakes(item)==2,'Apply FX did not create take')
  local path=r.GetMediaSourceFileName(r.GetMediaItemTake_Source(r.GetActiveTake(item)),'')
  local input=assert(io.open(path,'rb'));local output=assert(io.open(outpath..'.partial','wb'))
  while true do local chunk=input:read(1048576);if not chunk then break end;assert(output:write(chunk)) end
  input:close();output:close();assert(os.rename(outpath..'.partial',outpath))
  r.DeleteTrackMediaItem(tr,item)
  if path~=c.file and path:sub(1,#run)==run then os.remove(path) end
  log:write(c.id,'\t',MODE,'\t',c.file,'\tok\t',pdc or '','\t',table.concat(settings,';'),'\n')
  done=done+1
 end,debug.traceback)
 if not ok then
  log:write(c.id,'\t',MODE,'\t',c.file,'\tERROR\t\t',(tostring(err):gsub('[\n\t]',' ')),'\n');log:flush()
  finish('STOPPED on '..c.id..': '..tostring(err));return
 end
 log:flush();r.defer(next_case)
end

if MODE=='stereo' then
 -- Input mode is not automatable: operator sets Stereo in the AU GUI, then creates runs/.../stage2-ready
 r.TrackFX_Show(tr,0,3)
 r.ShowConsoleMsg('Set Input Mode = Stereo in the AU window, then create the file '..run..'stage2-ready\n')
 local function await()
  local ready=io.open(run..'stage2-ready','r')
  if ready then ready:close();os.remove(run..'stage2-ready');r.TrackFX_Show(tr,0,2);next_case();return end
  r.defer(await)
 end
 await()
else
 next_case()
end
