-- Stage 3, step 1: list the discrete values of the Cab mic-type parameters (no rendering).
-- Output: runs/2026-12-19-v2/mic-types.tsv  (param, name, first normalized value, last normalized value)
-- Run from the saved project that contains track 'goj' (same as capture-stage2.lua).
-- Works on a copy of the AU in a new tab; the original 'goj' is not touched. Leave the new tab open afterwards.
local r=reaper
local dir=debug.getinfo(1,'S').source:sub(2):match('^(.*[/\\])')
local run=dir..'runs/2026-12-19-v2/'
local original=r.EnumProjects(-1,'')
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
r.Main_OnCommand(40859,0)
local p=r.EnumProjects(-1,'')
assert(p~=original and r.CountTracks(p)==0,'Expected empty new project tab')
r.InsertTrackAtIndex(0,false)
local tr=r.GetTrack(p,0)
r.GetSetMediaTrackInfo_String(tr,'P_NAME','Gojira V2 mic discovery',true)
r.TrackFX_CopyToTrack(source,0,tr,0,false)
assert(r.TrackFX_GetCount(tr)==1,'FX copy failed')
local out=assert(io.open(run..'mic-types.tsv','w'))
out:write('param\tparam_name\tamp_type\tname\tfirst_norm\tlast_norm\n')
local function sweep(idx,amp_norm)
 r.TrackFX_SetParamNormalized(tr,0,34,amp_norm)
 local last,first,lastv
 for k=0,200 do
  local v=k/200
  r.TrackFX_SetParamNormalized(tr,0,idx,v)
  local name=select(2,r.TrackFX_GetFormattedParamValue(tr,0,idx,''))
  if name~=last then
   if last then out:write(idx,'\t',select(2,r.TrackFX_GetParamName(tr,0,idx,'')),'\t',amp_norm,'\t',last,'\t',first,'\t',lastv,'\n') end
   last,first=name,v
  end
  lastv=v
 end
 out:write(idx,'\t',select(2,r.TrackFX_GetParamName(tr,0,idx,'')),'\t',amp_norm,'\t',last,'\t',first,'\t',lastv,'\n')
end
-- Cab Type (unlinked) and the six per-amp mic parameters (L and R)
for _,a in ipairs({0,.5,1}) do
 r.TrackFX_SetParamNormalized(tr,0,33,0)
 r.TrackFX_SetParamNormalized(tr,0,57,1)
end
sweep(58,.5)
sweep(60,0);sweep(61,.5);sweep(62,1)
sweep(72,0);sweep(73,.5);sweep(74,1)
out:close()
r.ShowConsoleMsg('mic discovery done: '..run..'mic-types.tsv\n')
r.SelectProjectInstance(original)
