-- Return to the original comparison tab and open the reference plug-in.
local index=0
while true do
 local proj=reaper.EnumProjects(index,''); if not proj then break end
 if reaper.CountTracks(proj)==2 then
  local track=reaper.GetTrack(proj,0)
  local _,name=reaper.GetTrackName(track)
  local _,fx=reaper.TrackFX_GetFXName(track,0,'')
  if name=='goj' and fx:find('Gojira') then reaper.SelectProjectInstance(proj); reaper.TrackFX_SetOpen(track,0,true); return end
 end
 index=index+1
end
