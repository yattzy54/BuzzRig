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
add('baseline',{})
for sem=-12,12 do if sem~=0 then add(string.format('transpose_%+03d',sem),{[4]=(sem+12)/24}) end end
for _,v in ipairs({0,.25,.5,.75,1,initial[6]}) do add('doubler_'..string.format('%03d',math.floor(v*100+.5)),{[5]=1,[6]=v}) end
for _,v in ipairs({0,.5,1}) do
 add('od_'..v,{[16]=1,[17]=1,[18]=v}); add('drt_'..v,{[16]=1,[21]=1,[22]=v}); add('phaser_'..v,{[16]=1,[25]=1,[26]=v}); add('chorus_'..v,{[16]=1,[27]=1,[28]=v})
 add('delay_'..v,{[120]=1,[121]=1,[122]=v}); add('reverb_'..v,{[120]=1,[132]=1,[133]=v})
end
add('shimmer',{[120]=1,[132]=1,[133]=1,[134]=1})
for mode=0,2 do for _,v in ipairs({0,.5,1}) do add('wow_'..mode..'_'..v,{[7]=1,[8]=1,[9]=v,[10]=1,[11]=mode/2}) end end
add('octave1',{[7]=1,[12]=1,[13]=1,[14]=0,[15]=0})
add('octave2',{[7]=1,[12]=1,[13]=0,[14]=1,[15]=0})
add('octave_mix',{[7]=1,[12]=1})
for _,v in ipairs({.125,.375,.625}) do add('gate_'..v,{[2]=1,[3]=v}) end
for n=0,2 do
 add('amp_'..n,{[32]=1,[34]=n/2})
 add('cab_'..n,{[57]=1,[58]=n/2})
 add('amp_cab_'..n,{[32]=1,[34]=n/2,[57]=1,[58]=n/2})
end
for j=0,8 do for _,v in ipairs({0,1}) do add('eq_'..j..'_'..v,{[34]=1,[83]=1,[108]=1,[109+j]=v,[112]=j==3 and v or .5}) end end
add('eq_hp',{[83]=1,[108]=1,[118]=.5}); add('eq_lp',{[83]=1,[108]=1,[119]=.5})
-- A dedicated stereo, stepped-frequency probe for bandwidth and routing.
add('spectrum_baseline',{},'spectrum.wav')
for _,sem in ipairs({-12,-7,-5,-2,2,5,7,12}) do add('spectrum_transpose_'..sem,{[4]=(sem+12)/24},'spectrum.wav') end
add('spectrum_doubler',{[5]=1,[6]=initial[6]},'spectrum.wav')
for _,v in ipairs({0,.5,1}) do add('spectrum_od_'..v,{[16]=1,[17]=1,[18]=v},'spectrum.wav');add('spectrum_drt_'..v,{[16]=1,[21]=1,[22]=v},'spectrum.wav') end
local log=assert(io.open(dir..'runs.tsv','w')); log:write('case\tprobe\tstatus\tpdc\tsettings\n');log:flush()
local idx=0
local function next_case()
 idx=idx+1; local c=cases[idx]
 if not c then log:close(); reaper.UpdateArrange(); return end
 local ok,err=xpcall(function()
  reset(); for i,v in pairs(c[2]) do set(i,v) end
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
