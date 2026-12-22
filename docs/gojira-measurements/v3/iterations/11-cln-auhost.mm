// Offline AU host for Archetype Gojira X (no REAPER). Adapted from thall-chug-tc05/scripts/reference.mm.
// auhost PARAMS.tsv < mono f32 @48k > stereo f32. PARAMS: "index<TAB>name<TAB>value 0..1" (host-normalized), "auto<TAB>index<TAB>t,v;t,v".
#import <Cocoa/Cocoa.h>
#include <AudioToolbox/AudioToolbox.h>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <cmath>
static void check(OSStatus s,const char* w){ if(s){fprintf(stderr,"AU error %d at %s\n",(int)s,w);exit(1);} }
static constexpr UInt32 N=512; static constexpr double SR=48000;
alignas(64) static float in_[N]; static double pos=0;
static OSStatus supply(void*,AudioUnitRenderActionFlags*,const AudioTimeStamp*,UInt32,UInt32 n,AudioBufferList* b){
  if(n>N) return -50;
  for(unsigned i=0;i<b->mNumberBuffers;++i){auto& d=b->mBuffers[i]; if(!d.mData) d.mData=in_; else memcpy(d.mData,in_,n*4); d.mDataByteSize=n*4;} return 0;}
static OSStatus beat(void*,Float64* b,Float64* t){ if(b)*b=pos/SR*2; if(t)*t=120; return 0;}
static OSStatus tr(void*,Boolean* p,Boolean* c,Float64* s,Boolean* cy,Float64* a,Float64* z){ if(p)*p=1; if(c)*c=0; if(s)*s=pos; if(cy)*cy=0; if(a)*a=0; if(z)*z=0; return 0;}
int main(int argc,char** argv){ @autoreleasepool{
  [NSApplication sharedApplication];
  AudioComponentDescription d={'aumf','NGJX','NDSP',0,0};
  auto comp=AudioComponentFindNext(nullptr,&d); if(!comp){fprintf(stderr,"no component\n");return 2;}
  AudioUnit au; check(AudioComponentInstanceNew(comp,&au),"new");
  int nin=atoi(argv[2]);
  AudioStreamBasicDescription f={SR,kAudioFormatLinearPCM,kAudioFormatFlagsNativeFloatPacked|kAudioFormatFlagIsNonInterleaved,4,1,4,(UInt32)nin,32,0};
  check(AudioUnitSetProperty(au,kAudioUnitProperty_StreamFormat,kAudioUnitScope_Input,0,&f,sizeof f),"fmt in");
  f.mChannelsPerFrame=2;
  check(AudioUnitSetProperty(au,kAudioUnitProperty_StreamFormat,kAudioUnitScope_Output,0,&f,sizeof f),"fmt out");
  UInt32 mx=N; check(AudioUnitSetProperty(au,kAudioUnitProperty_MaximumFramesPerSlice,kAudioUnitScope_Global,0,&mx,4),"max");
  UInt32 off=1; AudioUnitSetProperty(au,kAudioUnitProperty_OfflineRender,kAudioUnitScope_Global,0,&off,4);
  AURenderCallbackStruct cb={supply,nullptr}; check(AudioUnitSetProperty(au,kAudioUnitProperty_SetRenderCallback,kAudioUnitScope_Input,0,&cb,sizeof cb),"cb");
  HostCallbackInfo h={}; h.beatAndTempoProc=beat; h.transportStateProc=tr; AudioUnitSetProperty(au,kAudioUnitProperty_HostCallbacks,kAudioUnitScope_Global,0,&h,sizeof h);
  check(AudioUnitInitialize(au),"init");
  UInt32 size=0; Boolean w; check(AudioUnitGetPropertyInfo(au,kAudioUnitProperty_ParameterList,0,0,&size,&w),"plist");
  std::vector<AudioUnitParameterID> ids(size/4); check(AudioUnitGetProperty(au,kAudioUnitProperty_ParameterList,0,0,ids.data(),&size),"plist");
  auto info=[&](int i){AudioUnitParameterInfo p={};UInt32 s=sizeof p;check(AudioUnitGetProperty(au,kAudioUnitProperty_ParameterInfo,0,ids[i],&p,&s),"pinfo");return p;};
  std::ifstream pf(argv[1]); std::string line; struct Pt{double t,v;}; int ai=-1; std::vector<Pt> env;
  while(std::getline(pf,line)){ std::stringstream ss(line); std::string a,b,c; std::getline(ss,a,'\t');std::getline(ss,b,'\t');std::getline(ss,c,'\t');
    if(a=="auto"){ ai=std::stoi(b); std::stringstream q(c); std::string e; while(std::getline(q,e,';')){Pt p; sscanf(e.c_str(),"%lf,%lf",&p.t,&p.v); env.push_back(p);} continue;}
    int i=std::stoi(a); if(i>=(int)ids.size()){fprintf(stderr,"idx %d of %zu\n",i,ids.size());return 3;}
    auto p=info(i); if(b!=p.name){fprintf(stderr,"name %d '%s' != '%s'\n",i,b.c_str(),p.name);return 3;}
    check(AudioUnitSetParameter(au,ids[i],0,0,p.minValue+std::stof(c)*(p.maxValue-p.minValue),0),"set"); }
  CFRunLoopRunInMode(kCFRunLoopDefaultMode,3.0,false);
  Float64 lat=0; UInt32 ls=8; AudioUnitGetProperty(au,kAudioUnitProperty_Latency,0,0,&lat,&ls);
  fprintf(stderr,"params %zu latency %.1f\n",ids.size(),lat*SR);
  AudioTimeStamp ts={}; ts.mFlags=kAudioTimeStampSampleTimeValid;
  alignas(64) static float l[N],r[N]; std::vector<float> out(2*N);
  float mn=0,mxv=1; if(ai>=0){auto p=info(ai);mn=p.minValue;mxv=p.maxValue;}
  long lead=long(2*SR/N); long k=0; bool eof=false; long blk=0;
  while(true){ UInt32 n=N; memset(in_,0,sizeof in_);
    if(k>=lead){ n=(UInt32)fread(in_,4,N,stdin); if(!n) break; pos=(k-lead)*double(N);
      if(ai>=0){ double t=pos/SR,v=env.back().v; if(t<=env[0].t)v=env[0].v; else for(size_t j=1;j<env.size();++j) if(t<env[j].t){double u=(t-env[j-1].t)/(env[j].t-env[j-1].t);v=env[j-1].v+u*(env[j].v-env[j-1].v);break;}
        check(AudioUnitSetParameter(au,ids[ai],0,0,mn+v*(mxv-mn),0),"auto"); } }
    struct{UInt32 c;AudioBuffer b[2];} o={2,{{1,n*4,l},{1,n*4,r}}}; AudioUnitRenderActionFlags fl=0;
    check(AudioUnitRender(au,&fl,&ts,0,n,(AudioBufferList*)&o),"render"); ts.mSampleTime+=n;
    if(k%64==0) CFRunLoopRunInMode(kCFRunLoopDefaultMode,0,true);
    if(k>=lead){ for(UInt32 i=0;i<n;++i){out[2*i]=l[i];out[2*i+1]=r[i];if(!std::isfinite(l[i])){fprintf(stderr,"nan\n");return 4;}} fwrite(out.data(),4,2*n,stdout);} ++k; }
  _Exit(fflush(stdout)!=0);
}}
