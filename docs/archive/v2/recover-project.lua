-- Reconstruct the unsaved three-track test project from the inventoried data.
local r=reaper
local dir=debug.getinfo(1,'S').source:sub(2):match('^(.*[/\\])')
local run=dir..'runs/2026-12-19-v2/'
local p=r.EnumProjects(-1,'')
assert(r.CountTracks(p)==0,'Run only in empty project')
for i,name in ipairs({'goj','buzz','Guitar DI A01-B02'}) do r.InsertTrackAtIndex(i-1,false);r.GetSetMediaTrackInfo_String(r.GetTrack(p,i-1),'P_NAME',name,true) end
local di=r.GetTrack(p,2)
local f=assert(io.open(run..'di-items.tsv','r'));f:read('l')
for line in f:lines() do
 local index,name,path,pos,len,offset,rate,vol=line:match('^(%d+)\t([^\t]+)\t([^\t]+)\t([^\t]+)\t([^\t]+)\t([^\t]+)\t([^\t]+)\t([^\t]+)$')
 assert(index,'Invalid DI row')
 local item=r.AddMediaItemToTrack(di);local take=r.AddTakeToMediaItem(item)
 r.SetMediaItemTake_Source(take,assert(r.PCM_Source_CreateFromFile(path)))
 for k,v in pairs({D_POSITION=pos,D_LENGTH=len,D_FADEINLEN=0,D_FADEOUTLEN=0,C_BEATATTACHMODE=0}) do r.SetMediaItemInfo_Value(item,k,tonumber(v)) end
 for k,v in pairs({D_STARTOFFS=offset,D_PLAYRATE=rate,D_VOL=vol}) do r.SetMediaItemTakeInfo_Value(take,k,tonumber(v)) end
 r.GetSetMediaItemTakeInfo_String(take,'P_NAME',name,true)
end
f:close()
r.GetSetProjectInfo(p,'PROJECT_SRATE',48000,true);r.GetSetProjectInfo(p,'PROJECT_SRATE_USE',1,true);r.SetCurrentBPM(p,120,false)
r.SetOnlyTrackSelected(di);r.UpdateArrange()
local dest=dir..'Recovered-test-project.RPP'
r.Main_SaveProjectEx(p,dest,0)
local tr=r.GetTrack(p,0);local fx=r.TrackFX_AddByName(tr,'AU: Archetype Gojira X (Neural DSP)',false,-1)
assert(fx>=0,'Gojira not found')
assert(r.TrackFX_GetNumParams(tr,fx)==141,'Gojira parameter count changed')
for line in io.lines(run..'inventory.tsv') do local i,v=line:match('^(%d+)\t[^\t]+\t([^\t]+)');if i then assert(r.TrackFX_SetParamNormalized(tr,fx,tonumber(i),tonumber(v))) end end
r.Main_SaveProjectEx(p,dest,0)
-- Exact buzz settings were not inventoried. Restore the likely installed prototype at default settings.
local buzz=r.GetTrack(p,1);local b=r.TrackFX_AddByName(buzz,'AU: Archetype T3K (BuzzOuter)',false,-1)
local log=assert(io.open(run..'recovery.txt','w'));log:write('DI items\t',r.CountTrackMediaItems(di),'\nGojira FX\t',select(2,r.TrackFX_GetFXName(tr,fx,'')),'\nbuzz FX index\t',b,'\n')
for i=0,140 do log:write(i,'\t',r.TrackFX_GetParamNormalized(tr,fx,i),'\t',select(2,r.TrackFX_GetFormattedParamValue(tr,fx,i,'')),'\n') end
log:close();r.Main_SaveProjectEx(p,dest,0);r.UpdateArrange()
