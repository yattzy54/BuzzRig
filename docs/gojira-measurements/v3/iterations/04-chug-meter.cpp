// Compiled only by 04-chug-meter.py, with a private copy of ChugShaper.h.
#include "ChugShaper.cpp"
#include <cstdio>
#include <cstring>
#include <stdexcept>

using Shape = buzzrig::ChugShaper;
static void require(bool ok) {
    if (!ok) throw std::runtime_error("04-chug-meter mismatch");
}

// Only for reading the independent sample-by-sample control envelope.
namespace buzzrig {
struct MeterReference {
    static float db(const ChugShaper& shaper) {
        return -20.f * std::log10(shaper.state_[0].lowGain);
    }
};
}

int main() {
    juce::ScopedNoDenormals noDenormals;
    for (int sr : {44100, 48000, 96000}) {
        for (auto engine : {Shape::Topology::Legacy, Shape::Topology::Advanced}) {
            const bool advanced = engine == Shape::Topology::Advanced;
            Shape ref;
            ref.prepare(sr, engine);
            ref.setSubVoiceEnabled(false);
            Shape::ModuleValues v;
            v.chugPct = 100;
            const auto process = [advanced](Shape& core, juce::AudioBuffer<float>& buf, Shape::ModuleValues values) {
                if (advanced) core.processModule(buf, values);
                else core.process(buf, values.chugPct * .01f);
            };
            // One isolated full-scale detector impulse followed by silence.
            std::vector<float> envelope, output;
            juce::AudioBuffer<float> one(1, 1);
            for (int i = 0; i < sr; ++i) {
                one.setSample(0, 0, i == 0 ? .8f : 0.f);
                process(ref, one, v);
                envelope.push_back(buzzrig::MeterReference::db(ref));
                output.push_back(one.getSample(0, 0));
            }
            const auto peak = std::max_element(envelope.begin(), envelope.end());
            require(*peak > 1.f);
            const auto last = std::find_if(peak, envelope.end(), [](float db) { return db < .05f; });
            require(last != envelope.end());
            for (int block : {64, 256, 511, 1024}) {
                Shape core;
                core.prepare(sr, engine);
                core.setSubVoiceEnabled(false);
                float error = 0.f, oldPeak = 0.f;
                int decay = -1;
                for (int pos = 0; pos < sr; pos += block) {
                    const int n = std::min(sr-pos, block);
                    juce::AudioBuffer<float> buf(1, n);
                    buf.clear();
                    if (pos == 0) buf.setSample(0, 0, .8f);
                    process(core, buf, v);
                    const int end = pos + n - 1;
                    const float db = core.reductionDb(1);
                    error = std::max(error, std::abs(db - envelope[static_cast<size_t>(end)]));
                    oldPeak = std::max(oldPeak, core.getActivity());
                    if (end >= peak-envelope.begin() && decay < 0 && db < .05f) decay = end;
                    require(std::memcmp(buf.getReadPointer(0), output.data()+pos,
                                        sizeof(float)*static_cast<size_t>(n)) == 0);
                }
                const auto lag = decay - (last-envelope.begin());
                require(error <= .1f && lag >= 0 && lag < block && core.reductionDb(1) == 0.f);
                juce::AudioBuffer<float> attack(2, block);
                auto restart = [&](Shape::ModuleValues params) {
                    core.reset();
                    require(core.reductionDb(2) == 0.f);
                    attack.clear();
                    attack.setSample(1, 0, .8f);
                    process(core, attack, params);
                    return core.reductionDb(2);
                };
                const auto active = restart(v);
                require(active > .1f);
                auto params = v;
                params.chugPct = 0;
                require(restart(params) == 0.f);
                if (advanced) {
                    params = v;
                    params.trimDb = 12;
                    params.lowCutHz = 200;
                    require(std::abs(restart(params)-active) < .001f);
                    params.bypass = true;
                    require(restart(params) == 0.f);
                }
                std::printf("%d %s %d oldPeak=%.4f error=%.5f lag=%td\n",
                            sr, advanced ? "Advanced" : "Legacy", block, oldPeak, error, lag);
            }
        }
    }
}
