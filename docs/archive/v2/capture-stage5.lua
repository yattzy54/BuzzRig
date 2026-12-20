-- Stage 5: re-renders of the two clipped Amp Output cases at a lower input level, and WOW pedal passes on real DI.
-- Derived from capture-extra.lua (host automation via project render 42230). Plan: runs/2026-12-19-v2/stage5-plan.tsv
-- Run from the saved project with tracks 'goj' and 'Guitar DI A01-B02' (Input Mode Mono). Log: stage5.tsv
-- Stage 0, SPEC-V2. Run from the original project containing goj and the DI.
local r=reaper
local dir=debug.getinfo(1,'S').source:sub(2):match('^(.*[/\\])')
local run=dir..'runs/2026-12-19-v2/'
local original,project_path=r.EnumProjects(-1,'')
assert(r.GetPlayState()==0,'Stop transport before running the pilot')
local source,di
for i=0,r.CountTracks(original)-1 do
 local tr=r.GetTrack(original,i)
 local _,n=r.GetTrackName(tr)
 if n=='goj' then source=tr end
 if n=='Guitar DI A01-B02' then di=tr end
end
assert(source,'Source track goj not found')
local _,fxname=r.TrackFX_GetFXName(source,0,'')
assert(fxname:find('Gojira') and r.TrackFX_GetNumParams(source,0)==141,'Unexpected source FX')
local initial={}
local inv=assert(io.open(run..'stage5-inventory.tsv','w'))
inv:write('REAPER\t',r.GetAppVersion(),'\nProject\t',project_path,'\nFX\t',fxname,'\n')
for _,k in ipairs({'IDENT_IN','IDENT_OUT','SRATE','BSIZE'}) do local _,v=r.GetAudioDeviceInfo(k,'');inv:write(k,'\t',v,'\n') end
inv:write('index\tname\tnormalized\tformatted\n')
for i=0,140 do
 initial[i]=r.TrackFX_GetParamNormalized(source,0,i)
 inv:write(i,'\t',select(2,r.TrackFX_GetParamName(source,0,i,'')),'\t',initial[i],'\t',select(2,r.TrackFX_GetFormattedParamValue(source,0,i,'')),'\n')
end
inv:close()
local di_inputs={}
if di then
 local log=assert(io.open(run..'stage5-di-items.tsv','w'))
 log:write('item\tname\tpath\tposition\tlength\toffset\tplayrate\tvolume\n')
 for i=0,r.CountTrackMediaItems(di)-1 do
  local it=r.GetTrackMediaItem(di,i); local tk=r.GetActiveTake(it)
  if tk then
   local path=r.GetMediaSourceFileName(r.GetMediaItemTake_Source(tk),'')
   local len=r.GetMediaItemInfo_Value(it,'D_LENGTH')
   local off=r.GetMediaItemTakeInfo_Value(tk,'D_STARTOFFS')
   local rate=r.GetMediaItemTakeInfo_Value(tk,'D_PLAYRATE')
   log:write(i,'\t',r.GetTakeName(tk) or '','\t',path,'\t',r.GetMediaItemInfo_Value(it,'D_POSITION'),'\t',len,'\t',off,'\t',rate,'\t',r.GetMediaItemTakeInfo_Value(tk,'D_VOL'),'\n')
   if path~='' and rate==1 then di_inputs[#di_inputs+1]={path=path,length=len,offset=off} end
  end
 end
 log:close()
end
r.Main_OnCommand(40859,0)
local p=r.EnumProjects(-1,'')
assert(p~=original and r.CountTracks(p)==0,'Expected empty new project tab')
r.GetSetProjectInfo(p,'PROJECT_SRATE',48000,true)
r.GetSetProjectInfo(p,'PROJECT_SRATE_USE',1,true)
r.GetSetProjectInfo_String(p,'RECORD_PATH',run,true)
r.SetCurrentBPM(p,120,false)
r.InsertTrackAtIndex(0,false)
local tr=r.GetTrack(p,0)
r.GetSetMediaTrackInfo_String(tr,'P_NAME','Gojira V2 stage5',true)
r.TrackFX_CopyToTrack(source,0,tr,0,false)
local guid=r.GetTrackGUID(tr)
assert(r.TrackFX_GetCount(tr)==1 and select(2,r.TrackFX_GetFXName(tr,0,''))==fxname,'FX copy failed')
local function verify()
 assert(r.EnumProjects(-1,'')==p and r.CountTracks(p)==1 and r.GetTrackGUID(r.GetTrack(p,0))==guid,'Pilot project changed')
 assert(select(2,r.TrackFX_GetFXName(tr,0,''))==fxname,'Pilot FX changed')
end
local function set(i,v) assert(r.TrackFX_SetParamNormalized(tr,0,i,v),'Parameter '..i) end
local function reset()
 for i=0,137 do set(i,initial[i]) end
 for _,i in ipairs({2,5,7,8,12,16,17,21,25,27,32,57,83,120,121,132}) do set(i,0) end
 set(0,.5);set(1,.5);set(4,.5);set(138,0);set(139,1);set(140,0)
end
local cases={}
local function add(id,file,params,di_item,bypass)
 cases[#cases+1]={id=id,file=file,params=params,di=di_item,bypass=bypass}
end
local plan=assert(io.open(run..'stage5-plan.tsv','r'));plan:read('l')
for line in plan:lines() do
 local id,block,file,encoded,rep,rate,bpm,auto=line:gsub('\r$',''):match('^([^\t]+)\t([^\t]+)\t([^\t]+)\t([^\t]*)\t([^\t]+)\t([^\t]+)\t([^\t]+)\t(.*)$')
 assert(id,'Invalid plan row '..line)
 local params={};for i,v in encoded:gmatch('(%d+)=([^;]+)') do params[tonumber(i)]=assert(tonumber(v)) end
 local di_item=nil
 for _,d in ipairs(di_inputs) do if file==d.path then di_item=d;break end end
 add(id,file,params,di_item);cases[#cases].rate=tonumber(rate);cases[#cases].bpm=tonumber(bpm);cases[#cases].auto=auto
end
plan:close()
local log=assert(io.open(run..'stage5.tsv','a'))
if log:seek('end')==0 then log:write('case\tinput\tstatus\tpdc\tsettings\n') end
local idx=0
local function next_case()
 idx=idx+1; local c=cases[idx]
 if not c then log:close();r.GetSetProjectInfo(p,'PROJECT_SRATE',48000,true);r.SelectProjectInstance(original);return end
 local outpath=run..'raw/reference/'..c.id..'.wav'
 local existing=io.open(outpath,'rb');if existing then existing:close();r.defer(next_case);return end
 local ok,err=xpcall(function()
  verify();r.GetSetProjectInfo(p,'PROJECT_SRATE',c.rate,true);r.SetCurrentBPM(p,c.bpm,false)
  -- Reuse the initial isolated AU; rapid destruction/recreation crashed this AU.
  for i=0,140 do local env=r.GetFXEnvelope(tr,0,i,false);if env then r.DeleteEnvelopePointRange(env,-1,100000);local ok,chunk=r.GetEnvelopeStateChunk(env,'',false);if ok then chunk=chunk:gsub('ACT 1','ACT 0',1);r.SetEnvelopeStateChunk(env,chunk,false) end end end
  reset();for i,v in pairs(c.params) do set(i,v) end
  local requested_ms=c.id:match('^delay_free_(%d+)ms$')
  if requested_ms then
   local lo,hi=0,1
   for j=1,28 do local v=(lo+hi)/2;local _,fmt=r.TrackFX_FormatParamValueNormalized(tr,0,125,v,'');local ms=tonumber(fmt:match('[%d.]+'));assert(ms,'Unrecognized delay time '..fmt);if ms<tonumber(requested_ms) then lo=v else hi=v end end
   set(125,(lo+hi)/2)
  end
  local note=c.id:match('^delay_host_(%a+)_%d+$')
  local names={quarter='1/4',eighth='1/8',triplet='1/8T'}
  if names[note] then
   local found=false
   for i=0,20 do local _,fmt=r.TrackFX_FormatParamValueNormalized(tr,0,126,i/20,'');if fmt==names[note] then set(126,i/20);found=true;break end end
   if not found then error('Requested delay note unavailable '..names[note]) end
  end
  if c.auto~='' then
   local index,encoded=c.auto:match('^(%d+)|(.+)$');local env=assert(r.GetFXEnvelope(tr,0,tonumber(index),true));r.SetTrackAutomationMode(tr,1);local ok,chunk=r.GetEnvelopeStateChunk(env,'',false);if ok then chunk=chunk:gsub('ACT 0','ACT 1',1);r.SetEnvelopeStateChunk(env,chunk,false) end
   for t,v,shape in encoded:gmatch('([^,;]+),([^,;]+),([^,;]+)') do assert(r.InsertEnvelopePoint(env,tonumber(t),tonumber(v),tonumber(shape),0,false,true)) end
   r.Envelope_SortPoints(env)
  else r.SetTrackAutomationMode(tr,0) end
  if c.bypass then set(138,1) end
  local settings={};for i=0,140 do settings[#settings+1]=i..'='..select(2,r.TrackFX_GetFormattedParamValue(tr,0,i,'')) end
  settings[#settings+1]='BPM='..c.bpm;settings[#settings+1]='sample_rate='..c.rate;settings[#settings+1]='automation='..c.auto:gsub(';','|')
  local _,pdc=r.TrackFX_GetNamedConfigParm(tr,0,'pdc')
  assert(r.CountTrackMediaItems(tr)==0,'Unexpected item on test track')
  local item=r.AddMediaItemToTrack(tr);local take=r.AddTakeToMediaItem(item)
  local pcm=assert(r.PCM_Source_CreateFromFile(c.file));r.SetMediaItemTake_Source(take,pcm)
  r.SetMediaItemInfo_Value(item,'D_LENGTH',c.di and c.di.length or r.GetMediaSourceLength(pcm))
  if c.di then r.SetMediaItemTakeInfo_Value(take,'D_STARTOFFS',c.di.offset) end
  r.SetMediaItemInfo_Value(item,'D_FADEINLEN',0);r.SetMediaItemInfo_Value(item,'D_FADEOUTLEN',0)
  r.SetMediaItemInfo_Value(item,'B_LOOPSRC',0);r.SetMediaItemSelected(item,true)
  local path
  if c.auto~='' then
   -- Offline project render is required for host parameter envelopes.
   local action=r.kbd_getTextFromCmd(42230,0)
   assert(action:lower():find('render'),'Unexpected render action '..action)
   for k,v in pairs({RENDER_SETTINGS=0,RENDER_BOUNDSFLAG=0,RENDER_STARTPOS=0,RENDER_ENDPOS=r.GetMediaItemInfo_Value(item,'D_LENGTH'),RENDER_SRATE=c.rate,RENDER_CHANNELS=2,RENDER_ADDTOPROJ=0,RENDER_NORMALIZE=0,RENDER_TAILFLAG=0}) do r.GetSetProjectInfo(p,k,v,true) end
   r.GetSetProjectInfo_String(p,'RENDER_FILE',run,true)
   r.GetSetProjectInfo_String(p,'RENDER_PATTERN',c.id..'_project',true)
   r.GetSetProjectInfo_String(p,'RENDER_FORMAT','ZXZhdxgAAA==',true)
   r.Main_OnCommand(42230,0)
   path=run..c.id..'_project.wav'
  else
   r.Main_OnCommand(40209,0)
   assert(r.CountTakes(item)==2,'Apply FX did not create take')
   path=r.GetMediaSourceFileName(r.GetMediaItemTake_Source(r.GetActiveTake(item)),'')
  end
  local input=assert(io.open(path,'rb'));local output=assert(io.open(outpath..'.partial','wb'))
  while true do local chunk=input:read(1048576);if not chunk then break end;assert(output:write(chunk)) end
  input:close();output:close();assert(os.rename(outpath..'.partial',outpath))
  r.DeleteTrackMediaItem(tr,item)
  if path~=c.file and path:sub(1,#run)==run then os.remove(path) end
  log:write(c.id,'\t',c.file,'\tok\t',pdc or '','\t',table.concat(settings,';'),'\n')
 end,debug.traceback)
 if not ok then log:write(c.id,'\t',c.file,'\tERROR\t\t',(tostring(err):gsub('[\n\t]',' ')),'\n');log:flush();if tostring(err):find('Requested delay note unavailable') then r.defer(next_case);return end;log:close();r.ShowConsoleMsg(tostring(err));return end
 log:flush()
 if c.id=='auto_wow_holds_1' then
  local function await_validation()
   local ready=io.open(run..'automation-validated','r')
   if ready then ready:close();os.remove(run..'automation-validated');r.defer(next_case);return end
   r.defer(await_validation)
  end
  await_validation()
 else r.defer(next_case) end
end
next_case()
