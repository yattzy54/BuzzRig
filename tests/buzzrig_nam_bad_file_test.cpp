// buzzrig_nam_bad_file_test — v3 card 05-nam-bad-file: an incomplete or damaged .nam must end in an error text or in a
// working model, never in undefined behaviour. Takes the small example models of the NAM core and spoils one place at a
// time: every key removed, every scalar replaced, weights cut, extended or emptied. Meant to run under ASan/UBSan too.
#include <juce_core/juce_core.h>

#include "NAM/get_dsp.h"
#include "buzzrig/dsp/NamAmpEngine.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

using buzzrig::NamAmpEngine;
using json = nlohmann::json;

namespace {
int gFail = 0, gRun = 0, gRejected = 0, gLoaded = 0;
void check(bool ok, const std::string& what) {
    ++gRun;
    if (!ok) { ++gFail; std::cout << "FAIL  " << what << "\n"; }
}

juce::String load(NamAmpEngine& amp, const juce::File& dir, const json& j, const std::string& what) {
    if (juce::SystemStats::getEnvironmentVariable("NAM_BAD_VERBOSE", {}).isNotEmpty()) std::cout << what << std::endl;
    const auto f = dir.getChildFile("broken.nam");
    f.replaceWithText(juce::String::fromUTF8(j.dump().c_str()));
    const auto err = amp.loadNamModel(0, f, "broken", 1, 1, "amp");
    if (err.isEmpty()) ++gLoaded; else ++gRejected;
    return err;
}

// Every key and scalar below the root, except the number lists (weights are treated separately).
void paths(const json& j, const json::json_pointer& at, std::vector<json::json_pointer>& out) {
    if (j.is_object()) {
        for (const auto& [k, v] : j.items()) {
            out.push_back(at / k);
            if (k != "weights" && k != "metadata") paths(v, at / k, out);
        }
    } else if (j.is_array() && !j.empty() && j[0].is_structured()) {
        for (size_t i = 0; i < j.size(); ++i) paths(j[i], at / i, out);
    }
}
} // namespace

int main() {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("buzzrig-nam-bad-" + juce::Uuid().toString());
    dir.createDirectory();
    NamAmpEngine amp;
    amp.prepare(48000.0, 256);

    json linear = {{"version", "0.5.4"}, {"architecture", "Linear"}, {"config", {{"receptive_field", 4}, {"bias", false}}},
                   {"weights", {0.5, 0.1, 0.05, 0.02}}, {"sample_rate", 48000}};
    std::vector<std::pair<std::string, json>> models{{"linear", linear}};
    for (const auto* name : {"lstm", "wavenet", "slimmable_wavenet", "slimmable_container", "wavenet_condition_dsp"}) {
        const juce::File f(juce::String(BUZZRIG_NAM_MODELS) + "/" + name + ".nam");
        check(f.existsAsFile(), std::string("example model present: ") + name);
        if (f.existsAsFile()) models.emplace_back(name, json::parse(f.loadFileAsString().toStdString()));
    }

    // The two cases found by the sanitizers: a required field of the config is not there.
    for (const auto* key : {"bias", "receptive_field"}) {
        auto j = linear;
        j["config"].erase(key);
        check(load(amp, dir, j, key).isNotEmpty(), std::string("Linear without ") + key + " is refused");
    }

    for (const auto& [name, good] : models) {
        check(load(amp, dir, good, name).isEmpty(), name + " loads before it is spoiled");
        std::vector<json::json_pointer> where;
        paths(good, json::json_pointer(), where);
        for (const auto& p : where) {
            const auto what = name + p.to_string();
            {
                auto j = good;
                j.at(p.parent_pointer()).erase(p.back());
                load(amp, dir, j, what + " removed");
            }
            for (const auto& v : {json(nullptr), json("x"), json(0), json(-1), json(json::array()), json(json::object())}) {
                auto j = good;
                j.at(p) = v;
                load(amp, dir, j, what + " = " + v.dump());
            }
        }
        // WaveNet reads its weights first and compares the count afterwards (core, not changed here): see the report.
        for (const auto& w : where) {
            if (w.back() != "weights" || (name != "linear" && name != "lstm")) continue;
            const auto n = good.at(w).size();
            for (size_t keep : {size_t(0), size_t(1), n / 2, n - 1}) {
                auto j = good;
                auto& a = j.at(w);
                a.erase(a.begin() + static_cast<std::ptrdiff_t>(keep), a.end());
                const auto err = load(amp, dir, j, name + w.to_string() + " cut to " + std::to_string(keep));
                check(err.isNotEmpty(), name + w.to_string() + " cut to " + std::to_string(keep) + " is refused");
            }
            auto j = good;
            j.at(w).push_back(0.1);
            check(load(amp, dir, j, name + w.to_string() + " one more").isNotEmpty(), name + w.to_string() + " with one extra weight is refused");
        }
    }

    // After all of that the engine still takes a good model.
    check(load(amp, dir, linear, "good again").isEmpty(), "a good model loads after the damaged ones");
    dir.deleteRecursively();
    std::cout << "refused " << gRejected << ", loaded " << gLoaded << "\nSUMMARY passed=" << (gRun - gFail) << " failed=" << gFail << "\n";
    return gFail == 0 ? 0 : 1;
}
