local dir=debug.getinfo(1,'S').source:sub(2):match('^(.*[/\\])')
local f=assert(io.open(dir..'inventory.txt','w'))
local p,path=reaper.EnumProjects(-1,'')
f:write(reaper.GetAppVersion(),'\n',path,'\n',reaper.GetPlayState(),'\n')
for _,k in ipairs({'IDENT_IN','IDENT_OUT','SRATE','BSIZE'}) do local ok,v=reaper.GetAudioDeviceInfo(k,'');f:write(k,'\t',tostring(v),'\n') end
for i=0,reaper.CountTracks(p)-1 do local tr=reaper.GetTrack(p,i); f:write(i,'\t',select(2,reaper.GetTrackName(tr)),'\n');for j=0,reaper.CountTrackMediaItems(tr)-1 do local it=reaper.GetTrackMediaItem(tr,j); local tk=reaper.GetActiveTake(it); if tk then f:write(reaper.GetMediaItemInfo_Value(it,'D_POSITION'),'\t',reaper.GetMediaItemInfo_Value(it,'D_LENGTH'),'\t',reaper.GetMediaItemTakeInfo_Value(tk,'D_STARTOFFS'),'\t',reaper.GetMediaSourceFileName(reaper.GetMediaItemTake_Source(tk),''),'\t',select(2,reaper.GetTakeName(tk)),'\n') end end end
f:close()
