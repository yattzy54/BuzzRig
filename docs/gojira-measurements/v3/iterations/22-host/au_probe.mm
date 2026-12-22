// 22-host-prep: offline probe of the INSTALLED Audio Units (no REAPER, no window, no audio device).
// clang++ -std=c++20 -O1 -fobjc-arc au_probe.mm -framework Cocoa -framework AudioToolbox -o au_probe
// au_probe TYPE SUBTYPE SR IN.plist|- OUT.plist|-    IN = state to load ("-" = plug-in defaults), OUT = state after it.
// Prints: LAT samples, TAIL seconds, IMP measured delay of an impulse, its gain and the peak of everything else,
// then P id<TAB>name<TAB>value<TAB>min<TAB>max in the order of the AU parameter list.
// _Exit: no disposal, so the plug-in does not write any preferences.
#import <Cocoa/Cocoa.h>
#include <AudioToolbox/AudioToolbox.h>
#include <cmath>
#include <cstring>
#include <vector>
static constexpr UInt32 N = 512;
static float in_[N], l_[N], r_[N];
static OSType cc(const char* s) { return (OSType(s[0]) << 24) | (OSType(s[1]) << 16) | (OSType(s[2]) << 8) | OSType(s[3]); }
static void check(OSStatus s, const char* w) { if (s) { printf("ERR %d %s\n", (int)s, w); fflush(stdout); _Exit(4); } }
static void pump(double sec) { const auto e = CFAbsoluteTimeGetCurrent() + sec; while (CFAbsoluteTimeGetCurrent() < e) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, false); }
static OSStatus supply(void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32 n, AudioBufferList* b) {
    for (UInt32 i = 0; i < b->mNumberBuffers; ++i) { auto& d = b->mBuffers[i]; if (!d.mData) d.mData = in_; else memcpy(d.mData, in_, n * 4); d.mDataByteSize = n * 4; }
    return 0;
}
int main(int c, char** v) { @autoreleasepool {
    if (c != 6) return 2;
    AudioComponentDescription d = {cc(v[1]), cc(v[2]), 'BzOt', 0, 0};
    auto comp = AudioComponentFindNext(nullptr, &d); if (!comp) { puts("ERR no component"); return 3; }
    AudioUnit au; check(AudioComponentInstanceNew(comp, &au), "new"); const double sr = atof(v[3]);
    AudioStreamBasicDescription f = {sr, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved, 4, 1, 4, 2, 32, 0};
    check(AudioUnitSetProperty(au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof f), "format in");
    check(AudioUnitSetProperty(au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &f, sizeof f), "format out");
    UInt32 mx = N; check(AudioUnitSetProperty(au, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &mx, 4), "max frames");
    AURenderCallbackStruct cb = {supply, nullptr}; check(AudioUnitSetProperty(au, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb), "callback");
    if (strcmp(v[4], "-")) {
        id pl = [NSPropertyListSerialization propertyListWithData:[NSData dataWithContentsOfFile:@(v[4])] options:0 format:nil error:nil];
        CFPropertyListRef p = (__bridge CFPropertyListRef)pl; check(AudioUnitSetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &p, sizeof p), "set state");
    }
    check(AudioUnitInitialize(au), "init"); pump(0.3);
    if (strcmp(v[5], "-")) {
        CFPropertyListRef p = nullptr; UInt32 z = sizeof p; check(AudioUnitGetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &p, &z), "get state");
        [[NSPropertyListSerialization dataWithPropertyList:(__bridge id)p format:NSPropertyListXMLFormat_v1_0 options:0 error:nil] writeToFile:@(v[5]) atomically:YES];
    }
    AudioTimeStamp ts = {}; ts.mFlags = kAudioTimeStampSampleTimeValid; const long at = long(sr) / N * N + 100; std::vector<float> y;
    for (long k = 0; k < 2 * at; k += N) {
        memset(in_, 0, sizeof in_); if (at >= k && at < k + N) in_[at - k] = 0.5f;
        struct { UInt32 c; AudioBuffer b[2]; } o = {2, {{1, N * 4, l_}, {1, N * 4, r_}}}; AudioUnitRenderActionFlags fl = 0;
        check(AudioUnitRender(au, &fl, &ts, 0, N, (AudioBufferList*)&o), "render"); ts.mSampleTime += N;
        y.insert(y.end(), (float*)o.b[0].mData, (float*)o.b[0].mData + N);
        if (k % (N * 16) == 0) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true);
    }
    size_t m = 0; for (size_t i = 0; i < y.size(); ++i) if (std::fabs(y[i]) > std::fabs(y[m])) m = i;
    float rest = 0; for (size_t i = 0; i < y.size(); ++i) if (i != m) rest = std::max(rest, std::fabs(y[i]));
    Float64 lat = 0, tail = 0; UInt32 z = 8; AudioUnitGetProperty(au, kAudioUnitProperty_Latency, 0, 0, &lat, &z); z = 8; AudioUnitGetProperty(au, kAudioUnitProperty_TailTime, 0, 0, &tail, &z);
    printf("LAT %.3f\nTAIL %g\nIMP %ld %.7f %.3g\n", lat * sr, tail, long(m) - at, y[m] / 0.5, rest);
    UInt32 n = 0; AudioUnitGetPropertyInfo(au, kAudioUnitProperty_ParameterList, 0, 0, &n, nullptr); std::vector<AudioUnitParameterID> ids(n / 4);
    AudioUnitGetProperty(au, kAudioUnitProperty_ParameterList, 0, 0, ids.data(), &n);
    for (auto id : ids) {
        AudioUnitParameterInfo i = {}; z = sizeof i; AudioUnitGetProperty(au, kAudioUnitProperty_ParameterInfo, 0, id, &i, &z); float x = 0; AudioUnitGetParameter(au, id, 0, 0, &x);
        printf("P %u\t%s\t%.7g\t%g\t%g\n", (unsigned)id, i.cfNameString ? [(__bridge NSString*)i.cfNameString UTF8String] : i.name, x, i.minValue, i.maxValue);
    }
    fflush(stdout); _Exit(0);
} }
