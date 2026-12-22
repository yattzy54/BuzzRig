// 21-hm2: offline AU host for Helix Stadium Native (no REAPER, no window, no audio device). Pattern: 11-cln-auhost.mm.
// clang++ -std=c++20 -O2 -fobjc-arc 21-hm2-auhost.mm -framework Cocoa -framework AudioToolbox -o host
// host dump STATE.plist        writes the default ClassInfo
// host JOBS                    each line: sampleRate<TAB>state.plist<TAB>in.f32 (mono)<TAB>out.f32 (left);  a fresh instance per line
// _Exit keeps the plug-in from rewriting its preferences on the way out.
#import <Cocoa/Cocoa.h>
#include <AudioToolbox/AudioToolbox.h>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
static void check(OSStatus s, const char* w) { if (s) { fprintf(stderr, "AU error %d at %s\n", (int)s, w); _Exit(1); } }
static constexpr UInt32 N = 512;
alignas(64) static float in_[N], l_[N], r_[N];
static OSStatus supply(void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32 n, AudioBufferList* b) {
    if (n > N) return -50;
    for (unsigned i = 0; i < b->mNumberBuffers; ++i) { auto& d = b->mBuffers[i]; if (!d.mData) d.mData = in_; else memcpy(d.mData, in_, n * 4); d.mDataByteSize = n * 4; }
    return 0;
}
static void pump(double sec) { const CFAbsoluteTime e = CFAbsoluteTimeGetCurrent() + sec; while (CFAbsoluteTimeGetCurrent() < e) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, false); }
static AudioUnit make(double sr) {
    AudioComponentDescription d = {'aumf', '6C63', 'LSIX', 0, 0};
    auto comp = AudioComponentFindNext(nullptr, &d); if (!comp) { fprintf(stderr, "no component\n"); _Exit(2); }
    AudioUnit au; check(AudioComponentInstanceNew(comp, &au), "new");
    AudioStreamBasicDescription f = {sr, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved, 4, 1, 4, 2, 32, 0};
    check(AudioUnitSetProperty(au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof f), "fmt in");
    check(AudioUnitSetProperty(au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &f, sizeof f), "fmt out");
    UInt32 mx = N, off = 1; check(AudioUnitSetProperty(au, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &mx, 4), "max");
    AudioUnitSetProperty(au, kAudioUnitProperty_OfflineRender, kAudioUnitScope_Global, 0, &off, 4);
    AURenderCallbackStruct cb = {supply, nullptr}; check(AudioUnitSetProperty(au, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb), "cb");
    check(AudioUnitInitialize(au), "init");
    return au;
}
int main(int argc, char** argv) { @autoreleasepool {
    if (argc < 2) return 2;
    if (argc == 3 && std::string(argv[1]) == "dump") {
        AudioUnit au = make(48000); pump(1.0);
        CFPropertyListRef p = nullptr; UInt32 s = sizeof p; check(AudioUnitGetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &p, &s), "get state");
        [[NSPropertyListSerialization dataWithPropertyList:(__bridge id)p format:NSPropertyListXMLFormat_v1_0 options:0 error:nil] writeToFile:@(argv[2]) atomically:YES];
        _Exit(0);
    }
    std::ifstream jobs(argv[1]); std::string line;
    while (std::getline(jobs, line)) { @autoreleasepool {
        std::stringstream ss(line); std::string sr, st, in, out; std::getline(ss, sr, '\t'); std::getline(ss, st, '\t'); std::getline(ss, in, '\t'); std::getline(ss, out, '\t');
        AudioUnit au = make(std::stod(sr));
        id pl = [NSPropertyListSerialization propertyListWithData:[NSData dataWithContentsOfFile:@(st.c_str())] options:0 format:nil error:nil];
        CFPropertyListRef p = (__bridge CFPropertyListRef)pl; check(AudioUnitSetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &p, sizeof p), "set state");
        pump(0.3);
        AudioTimeStamp ts = {}; ts.mFlags = kAudioTimeStampSampleTimeValid;
        std::ifstream fi(in, std::ios::binary); std::ofstream fo(out, std::ios::binary);
        const long lead = long(std::stod(sr) / N);   // 1 s of silence, not written
        for (long k = 0;; ++k) {
            memset(in_, 0, sizeof in_); UInt32 n = N;
            if (k >= lead) { fi.read((char*)in_, sizeof in_); n = UInt32(fi.gcount() / 4); if (!n) break; }
            struct { UInt32 c; AudioBuffer b[2]; } o = {2, {{1, n * 4, l_}, {1, n * 4, r_}}}; AudioUnitRenderActionFlags fl = 0;
            check(AudioUnitRender(au, &fl, &ts, 0, n, (AudioBufferList*)&o), "render"); ts.mSampleTime += n;
            if (k % 64 == 0) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true);
            const float* L = (const float*)o.b[0].mData; const float* R = (const float*)o.b[1].mData;
            for (UInt32 i = 0; i < n; ++i) if (!std::isfinite(L[i]) || L[i] != R[i]) { fprintf(stderr, "nan or L!=R\n"); _Exit(4); }
            if (k >= lead) fo.write((const char*)L, n * 4);
        }
        Float64 lat = 0; UInt32 ls = 8; AudioUnitGetProperty(au, kAudioUnitProperty_Latency, 0, 0, &lat, &ls);
        printf("%s lat %.2f\n", out.c_str(), lat * std::stod(sr)); fflush(stdout);
        // Not disposed on purpose: disposal rewrites the owner's preferences file. The process exits right after the batch.
    } }
    _Exit(0);
} }
