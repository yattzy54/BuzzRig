#!/usr/bin/env python3
"""11-amp-double: noise of the Amp, OD, DRT, Delay and Reverb blocks against the same code with every float turned into double.
usage: 11-amp-double-noise.py <base src/buzzrig/dsp> <candidate src/buzzrig/dsp> <work dir> <DI 48 kHz wav>... (numpy, scipy)
The sources are compiled as they are (a stub replaces the JUCE AudioBuffer); of NamAmpEngine only the filters, the tube stages and
the loops of process() without NAM are taken. Numbers: RMS of the difference re. the output of the double build, dB, first 20 s.
Cases *-max: Amp Gain, Bass and Depth 10; OD Drive 10, Tone 0; DRT Dist 10."""
import re, subprocess, sys, pathlib
import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

STUB = '''#pragma once
#include <vector>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <cstdint>
namespace juce { template <class T> struct AudioBuffer { std::vector<T> d[2]; int n;
 AudioBuffer(int, int m) : n(m) { d[0].resize(m); d[1].resize(m); }
 int getNumSamples() const { return n; } int getNumChannels() const { return 2; }
 T* getWritePointer(int c, int s = 0) { return d[c].data() + s; } const T* getReadPointer(int c) const { return d[c].data(); }
 void clear() { for (auto& v : d) std::fill(v.begin(), v.end(), T(0)); }
 void copyFrom(int c, int s, const AudioBuffer& o, int oc, int os, int m) { std::copy_n(o.d[oc].begin() + os, m, d[c].begin() + s); }
 void applyGain(T g) { for (auto& v : d) for (auto& x : v) x *= g; } }; }
'''
MAIN = '''
#include "BuzzRigEffects.h"
#include "ReverbEngine.h"
#include "amp.h"
#include <cstdio>
#include <string>
#include <memory>
using namespace buzzrig; using F = float; using Buf = juce::AudioBuffer<F>;
template <class P> void go(const char* name, const std::vector<float_io>& x, double scale, const std::string& dir, P proc) {
  std::vector<double> y; const int B = 512; y.reserve(x.size());
  for (size_t p = 0; p + B <= x.size(); p += B) { Buf b(2, B);
    for (int i = 0; i < B; ++i) b.d[0][i] = b.d[1][i] = F(float_io(double(x[p + i]) * scale));
    proc(b); for (int i = 0; i < B; ++i) y.push_back(double(b.d[0][i]) / scale); }
  FILE* f = fopen((dir + "/" + name + ".f64").c_str(), "wb"); fwrite(y.data(), 8, y.size(), f); fclose(f); }
int main(int, char** v) { const double sr = atof(v[1]); FILE* f = fopen(v[2], "rb"); fseek(f, 0, 2); std::vector<float_io> x(ftell(f) / 4); rewind(f);
  if (fread(x.data(), 4, x.size(), f) != x.size()) return 1; fclose(f); const std::string d = v[3];
  const char* an[] = {"amp-cln", "amp-rst", "amp-hot", "amp-buzz"};
  for (int c = 0; c < 4; ++c) { auto a = std::make_unique<AmpCopy>(); a->prepare(sr); go(an[c], x, 1, d, [&](Buf& b) { a->process(b, c, AmpChannelParams{}, false); });
    AmpChannelParams hot; hot.gain = F(10.0f); hot.bass = hot.depth = F(10.0f); a = std::make_unique<AmpCopy>(); a->prepare(sr); go((std::string(an[c]) + "-max").c_str(), x, 1, d, [&](Buf& b) { a->process(b, c, hot, false); }); }
  for (int l = 0; l < 3; ++l) { auto o = std::make_unique<OverdrivePedal>(); o->prepare(sr); const char* n[] = {"od-legacy", "od-bank", "od-feedback"};
    go(n[l], x, 1, d, [&](Buf& b) { o->process(b, true, F(0.5f), F(0.5f), F(0.5f), OverdrivePedal::Law(l)); });
    o->prepare(sr); go((std::string(n[l]) + "-max").c_str(), x, 1, d, [&](Buf& b) { o->process(b, true, F(1.0f), F(0.0f), F(0.5f), OverdrivePedal::Law(l)); }); }
  for (int l = 0; l < 2; ++l) { auto o = std::make_unique<DistortionPedal>(); o->prepare(sr);
    go(l ? "drt-legacy" : "drt-rc", x, 1, d, [&](Buf& b) { o->process(b, true, F(0.5f), F(0.5f), F(0.5f), l == 1); });
    o->prepare(sr); go(l ? "drt-legacy-max" : "drt-rc-max", x, 1, d, [&](Buf& b) { o->process(b, true, F(1.0f), F(0.5f), F(0.5f), l == 1); }); }
  // Delay and Reverb read at fractional positions whose float rounding is not filter noise. Both are linear (the Delay well below its
  // tanh ceiling), so their noise is the difference between the output for x and the output for 0.7 x divided by 0.7 (+3 dB).
  for (int k = 0; k < 2; ++k) { auto o = std::make_unique<TapeDelayPedal>(); o->prepare(sr); go(k ? "delay-s" : "delay", x, k ? 0.7 / 4096 : 1.0 / 4096, d, [&](Buf& b) { o->process(b, true, F(380.0f), F(0.5f), F(0.5f), F(0.0f), F(1.0f), false); }); }
  using M = FdnShimmerReverb::Mode; const char* rn[] = {"rev-legacy", "rev-room", "rev-hall", "rev-plate", "rev-shimmer"};
  for (int m = 0; m < 5; ++m) for (int lc : {180, 20}) for (int k = 0; k < 2; ++k) { auto o = std::make_unique<FdnShimmerReverb>(); o->prepare(sr, 512);
    go((std::string(rn[m]) + "-lc" + std::to_string(lc) + (k ? "-s" : "")).c_str(), x, k ? 0.7 : 1.0, d, [&](Buf& b) { o->process(b, true, F(0.5f), F(1.0f), F(0.0f), false, F(lc), F(10000.0f), M(m)); }); } }
'''
def amp_header(d):
    h = (d / 'NamAmpEngine.h').read_text(); c = (d / 'NamAmpEngine.cpp').read_text()
    cut = lambda s, a, b: s[s.index(a):s.index(b, s.index(a))]
    params = cut(h, 'struct AmpChannelParams', '/**')
    structs = cut(h, '    // Coefficients and state in double' if 'struct BiquadOf' in h else '    struct Biquad {', '    struct Slot {')
    helpers = cut(c, 'inline float dbToGain', '} // namespace\n')
    filt = cut(c, '// Biquad\n', '// LoadedNam\n').replace('NamAmpEngine::', 'AmpCopy::')
    trims = re.search(r'static constexpr std::array<float, kNumChannels> kBuiltinTrimDb.*', h)[0]
    pre = cut(c, '    // Input gain: for NAM', '    // Core Amp Stage')
    tube = cut(c, '        for (int c = 0; c < procCh; ++c) {\n            float* ptr = buffer.getWritePointer(c);\n            auto& tb', '    // Post-stage')
    tube = tube[:tube.rindex('}')]
    post = cut(c, '    // Post-stage', '    // Mirror mono')
    return f'''#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
namespace buzzrig {{
{params}
namespace amp {{ constexpr double kPi = 3.14159265358979323846;
{helpers} }}
using namespace amp;
struct AmpCopy {{
 static constexpr int kNumChannels = 4;
 {trims}
{structs}
 std::array<ToneStack, 2> toneStack_; std::array<BuiltinTubeState, 2> tubeState_; double sampleRate_ = 48000.0;
 float gainSmoothCoef_ = 0.005f, smoothedInputGain_ = 1.0f, smoothedMasterGain_ = 1.0f, smoothedTubeGain_ = 0.5f, prevTargetMaster_ = 1.0f;
 bool smoothInit_ = false; int crossfadeSamplesRemaining_ = 0, crossfadeTotalSamples_ = 512;
 void prepare(double sr) {{ sampleRate_ = sr; for (auto& t : tubeState_) t.prepare(sr); }}
 void process(juce::AudioBuffer<float>& buffer, int activeAmpChannel, const AmpChannelParams& params, bool stereoInput) {{
  const int numSamples = buffer.getNumSamples(), numCh = 2; const bool runNam = false;
  for (int c = 0; c < numCh; ++c) toneStack_[c].update(sampleRate_, activeAmpChannel, params, runNam);
{pre}{tube}{post} }}
}};
'''.replace('{{', '{').replace('}}', '}') + filt.replace('void AmpCopy', 'inline void AmpCopy').replace('float AmpCopy', 'inline float AmpCopy').replace('inline inline', 'inline')[:filt.rindex('// ====') + 10**6].rsplit('// ====', 1)[0] + '\n}\n'
def double_all(s):
    s = re.sub(r'(?<![\w.])(\d+(?:\.\d*)?(?:[eE][-+]?\d+)?)f\b', r'FLIT(\1)', s)
    return re.sub(r'\bfloat\b', 'double', s).replace('FLIT(', 'flit(')
def build(src, out, dbl):
    out.mkdir(parents=True, exist_ok=True); (out / 'juce_audio_basics').mkdir(exist_ok=True)
    (out / 'juce_audio_basics/juce_audio_basics.h').write_text(STUB + '\nusing float_io = float; constexpr double flit(double v) { return double(float_io(v)); }\n')
    files = {n: (src / n).read_text() for n in ('BuzzRigEffects.h', 'BuzzRigEffects.cpp', 'ReverbEngine.h', 'ReverbEngine.cpp', 'WetDucker.h')}
    files['amp.h'] = amp_header(src); files['main.cpp'] = MAIN
    for n, s in files.items():
        if dbl:
            s = s.replace('template struct SimpleBiquadOf<float>;', '')
            s = double_all(s)
        (out / n).write_text(s)
    subprocess.run(['clang++', '-std=c++20', '-O3', '-w', f'-I{out}', '-o', out / 'run', out / 'main.cpp', out / 'BuzzRigEffects.cpp', out / 'ReverbEngine.cpp'], check=True)
def db(e, r): return 10 * np.log10(np.sum(e * e) / np.sum(r * r) + 1e-30)
if __name__ == '__main__':
    base, cand, work = map(pathlib.Path, sys.argv[1:4])
    for n, s, d in (('base', base, False), ('cand', cand, False), ('ref', cand, True)): build(s, work / n, d)
    for wav in sys.argv[4:]:
        sr0, x = wavfile.read(wav); assert sr0 == 48000
        x = x.astype(np.float64) / (1.0 if x.dtype.kind == 'f' else -float(np.iinfo(x.dtype).min)); x = (x if x.ndim == 1 else x[:, 0])[:20 * 48000]
        res = {}
        for sr, (u, dn) in ((44100, (147, 160)), (48000, (1, 1)), (96000, (2, 1))):
            f = work / 'in.f32'; (x if sr == sr0 else resample_poly(x, u, dn)).astype(np.float32).tofile(f)
            ps = []
            for n in ('base', 'cand', 'ref'):
                (work / n / 'out').mkdir(exist_ok=True); ps.append(subprocess.Popen([work / n / 'run', str(sr), f, work / n / 'out']))
            assert not any(p.wait() for p in ps)
            rd = lambda n, k: np.fromfile(work / n / 'out' / f'{k}.f64')
            for p in sorted((work / 'cand/out').glob('*.f64')):
                k = p.stem
                if k.endswith('-s'): continue
                if k.startswith(('rev', 'delay')): v = [db(rd(n, k) - rd(n, k + '-s'), rd(n, k)) for n in ('base', 'cand')]
                else: v = [db(rd(n, k) - rd('ref', k), rd('ref', k)) for n in ('base', 'cand')]
                res.setdefault(k, []).extend(v + [db(rd('cand', k) - rd('base', k), rd('base', k)),
                    20 * np.log10(np.abs(rd('cand', k) - rd('base', k)).max() / np.abs(rd('base', k)).max() + 1e-15)])
            for n in ('base', 'cand', 'ref'):   # up to 1.8 GB at 96 kHz
                for p in (work / n / 'out').glob('*.f64'): p.unlink()
        print(pathlib.Path(wav).name, '| 44.1 / 48 / 96 kHz: base -> cand (cand vs base: RMS / max re. peak), dB')
        for k, v in sorted(res.items()): print(f'{k:20s}' + ''.join(f'   {v[i]:7.1f} -> {v[i+1]:7.1f} ({v[i+2]:6.1f} /{v[i+3]:6.1f})' for i in (0, 4, 8)))
