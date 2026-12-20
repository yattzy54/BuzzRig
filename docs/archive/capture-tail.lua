-- Measurement runner. Run only on the dedicated single-track measurement tab.
local dir=debug.getinfo(1,'S').source:sub(2):match('^(.*[/\\])')
local p=reaper.EnumProjects(-1,'')
local tr=reaper.GetTrack(p,0)
assert(reaper.CountTracks(p)==1 and tr and select(2,reaper.GetSetMediaTrackInfo_String(tr,'P_NAME','',false))=='Gojira measurement','Select dedicated measurement tab')
local _,name=reaper.TrackFX_GetFXName(tr,0,''); assert(name:find('Gojira'))
local function set(i,v) assert(reaper.TrackFX_SetParamNormalized(tr,0,i,v),'set '..i) end
local initial={}
for line in io.lines(dir..'parameters.tsv') do
 local i,v=line:match('^(%d+)\t[^\t]+\t([^\t]+)'); if i then initial[tonumber(i)]=tonumber(v) end
end
local function reset()
 for i=0,137 do set(i,initial[i]) end
 for _,i in ipairs({2,5,7,8,12,16,17,21,25,27,32,57,83,120,121,132}) do set(i,0) end
 set(0,.5); set(1,.5); set(4,.5)
end
local cases={}
local function add(n,changes,probe) cases[#cases+1]={n,changes,probe or 'probe.wav'} end
add('tail_baseline',{},'tail.wav')
for _,v in ipairs({0,.5,1}) do
 add('tail_reverb_decay_'..v,{[120]=1,[132]=1,[133]=1,[135]=v},'tail.wav')
 add('tail_shimmer_decay_'..v,{[120]=1,[132]=1,[133]=1,[134]=1,[135]=v},'tail.wav')
 add('tail_delay_feedback_'..v,{[120]=1,[121]=1,[122]=1,[123]=v},'tail.wav')
end
add('tail_delay_free',{[120]=1,[121]=1,[122]=1,[130]=0},'tail.wav')
add('tail_delay_host',{[120]=1,[121]=1,[122]=1,[130]=.5},'tail.wav')
for _,rate in ipairs({44100,96000}) do
 for _,sem in ipairs({-12,-5,0,5,12}) do add('rate_'..rate..'_transpose_'..sem,{[4]=(sem+12)/24},'probe'..rate..'.wav');cases[#cases][4]=rate end
end
local log=assert(io.open(dir..'runs-tail.tsv','w')); log:write('case\tprobe\tstatus\tpdc\tsettings\n');log:flush()
local idx=0
local function next_case()
 idx=idx+1; local c=cases[idx]
 if not c then reaper.GetSetProjectInfo(p,'PROJECT_SRATE',48000,true); log:close(); reaper.UpdateArrange(); return end
 local ok,err=xpcall(function()
  reaper.GetSetProjectInfo(p,'PROJECT_SRATE',c[4] or 48000,true); reset(); for i,v in pairs(c[2]) do set(i,v) end
  local settings={}; for i=0,137 do local _,s=reaper.TrackFX_GetFormattedParamValue(tr,0,i,''); settings[#settings+1]=i..'='..s end
  local _,pdc=reaper.TrackFX_GetNamedConfigParm(tr,0,'pdc')
  for i=reaper.CountTrackMediaItems(tr)-1,0,-1 do reaper.DeleteTrackMediaItem(tr,reaper.GetTrackMediaItem(tr,i)) end
  local item=reaper.AddMediaItemToTrack(tr); local take=reaper.AddTakeToMediaItem(item)
  local source=assert(reaper.PCM_Source_CreateFromFile(dir..c[3])); reaper.SetMediaItemTake_Source(take,source)
  reaper.SetMediaItemInfo_Value(item,'D_LENGTH',reaper.GetMediaSourceLength(source)); reaper.SetMediaItemInfo_Value(item,'D_FADEINLEN',0); reaper.SetMediaItemInfo_Value(item,'D_FADEOUTLEN',0)
  reaper.SetMediaItemSelected(item,true)
  reaper.Main_OnCommand(40209,0)
  assert(reaper.CountTakes(item)==2,'render did not create take')
  local path=reaper.GetMediaSourceFileName(reaper.GetMediaItemTake_Source(reaper.GetActiveTake(item)),'')
  local f=assert(io.open(path,'rb')); local data=f:read('a'); f:close()
  local out=assert(io.open(dir..'raw/'..c[1]..'.wav','wb')); out:write(data); out:close()
  reaper.DeleteTrackMediaItem(tr,item); os.remove(path)
  log:write(c[1],'\t',c[3],'\tok\t',pdc or '', '\t',table.concat(settings,';'),'\n')
 end,debug.traceback)
 if not ok then log:write(c[1],'\t',c[3],'\tERROR: ',tostring(err):gsub('[\n\t]',' '),'\n') end
 log:flush(); reaper.defer(next_case)
end
next_case()
