// clang++ -std=c++17 -framework AudioToolbox -framework Cocoa reference.mm -o reference
// Read mono float32 from stdin, emit left float32 on stdout. Chug, Frequency normalized.
#import <Cocoa/Cocoa.h>
#include <AudioToolbox/AudioToolbox.h>
#include <map>
#include <string>
#include <cmath>

static void check(OSStatus s) {
    if (s) { fprintf(stderr, "AU error %d\n", (int)s); exit(1); }
}
alignas(64) static float input[4096];
static OSStatus supply(void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*,
                       UInt32, UInt32 n, AudioBufferList* b) {
    if (n > 512) return -50;
    for (unsigned i=0; i<b->mNumberBuffers; ++i) {
        auto& dst=b->mBuffers[i];
        if (!dst.mData) dst.mData=input;
        else memcpy(dst.mData,input,n*4);
        dst.mDataByteSize=n*4;
    }
    return 0;
}
int main(int argc,char** argv) {
  @autoreleasepool {
    if (argc!=3) return 1;
    [NSApplication sharedApplication];
    AudioComponentDescription desc={'aufx','Th4m','OdAu',0,0};
    auto component=AudioComponentFindNext(nullptr,&desc);
    if (!component) return 2;
    AudioUnit au;
    check(AudioComponentInstanceNew(component,&au));
    AudioStreamBasicDescription fmt={48000,kAudioFormatLinearPCM,
        kAudioFormatFlagsNativeFloatPacked|kAudioFormatFlagIsNonInterleaved,4,1,4,2,32,0};
    for (auto scope : {kAudioUnitScope_Input,kAudioUnitScope_Output})
        check(AudioUnitSetProperty(au,kAudioUnitProperty_StreamFormat,scope,0,&fmt,sizeof fmt));
    AURenderCallbackStruct cb={supply,nullptr};
    check(AudioUnitSetProperty(au,kAudioUnitProperty_SetRenderCallback,1,0,&cb,sizeof cb));
    check(AudioUnitInitialize(au));
    std::map<std::string,float> params={
        {"Cab Power",0},{"Tone Matching Power",0},{"Amplifier Power",0},
        {"Pitch Power",0},{"Tone Matching Amount",0},{"Shape Power",1},
        {"Tighten Gate",0},{"Tighten Chug",float(atof(argv[1]))},
        {"Tighten Frequency",float(atof(argv[2]))},{"Mono/Stereo Toggle",1}};
    AudioUnitParameterID ids[128];
    UInt32 size=sizeof ids;
    check(AudioUnitGetProperty(au,kAudioUnitProperty_ParameterList,0,0,ids,&size));
    for (unsigned i=0;i<size/sizeof(*ids);++i) {
        auto id=ids[i];
        AudioUnitParameterInfo info={};
        UInt32 bytes=sizeof info;
        check(AudioUnitGetProperty(au,kAudioUnitProperty_ParameterInfo,0,id,&info,&bytes));
        auto it=params.find(info.name);
        if (it!=params.end()) {
            check(AudioUnitSetParameter(au,id,0,0,info.minValue+it->second*(info.maxValue-info.minValue),0));
            params.erase(it);
        }
        float value;
        check(AudioUnitGetParameter(au,id,0,0,&value));
        fprintf(stderr,"%s %g [%g,%g]\n",info.name,value,info.minValue,info.maxValue);
    }
    if (!params.empty()) return 3;
    AudioTimeStamp ts={};
    ts.mFlags=kAudioTimeStampSampleTimeValid;
    alignas(64) static float l[4096],r[4096];
    while (auto n=fread(input,4,512,stdin)) {
        struct { UInt32 count; AudioBuffer buffers[2]; } out={2,{{1,UInt32(n*4),l},{1,UInt32(n*4),r}}};
        AudioUnitRenderActionFlags flags=0;
        if (int(ts.mSampleTime)%48000==0) fprintf(stderr,"frame %g\n",ts.mSampleTime);
        check(AudioUnitRender(au,&flags,&ts,0,n,(AudioBufferList*)&out));
        for (int i=0;i<n;++i) if (!std::isfinite(l[i]) || l[i]!=r[i]) return 4;
        fwrite(l,4,n,stdout);
        ts.mSampleTime+=n;
    }
    // Terminate the one-shot process before AU teardown (intermittent SIGSEGV).
    _Exit(fflush(stdout)!=0);
  }
}
