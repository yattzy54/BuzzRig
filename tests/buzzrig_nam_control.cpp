// buzzrig_nam_control — control playback of a .nam file for v3 card 11-nam-calibration. Not part of the plugin.
//
// NeuralAmpModelerCore alone: no JUCE, no NamAmpEngine, no gain, no filter, no rate conversion. The caller supplies the
// input at the rate of the model.
//
//   buzzrig_nam_control MODEL.nam RATE BLOCK IN.f32 OUT.f32     (raw mono float32, native byte order)
//
// Prints what the core has read from the file as "key<TAB>value".
#include "NAM/dsp.h"
#include "NAM/get_dsp.h"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 6) {
        std::cerr << "usage: buzzrig_nam_control MODEL.nam RATE BLOCK IN.f32 OUT.f32\n";
        return 2;
    }
    try {
        const double rate = std::stod(argv[2]);
        const int block = std::stoi(argv[3]);
        std::ifstream in(argv[4], std::ios::binary | std::ios::ate);
        if (!in || block < 1 || rate <= 0.0) {
            std::cerr << "bad input, rate or block\n";
            return 2;
        }
        std::vector<float> x(static_cast<size_t>(in.tellg()) / sizeof(float));
        in.seekg(0);
        in.read(reinterpret_cast<char*>(x.data()), static_cast<std::streamsize>(x.size() * sizeof(float)));

        auto dsp = nam::get_dsp(std::filesystem::path(argv[1]));
        if (!dsp || dsp->NumInputChannels() != 1 || dsp->NumOutputChannels() != 1) {
            std::cerr << "not a mono model\n";
            return 1;
        }
        dsp->Reset(rate, block);

        std::vector<double> a(static_cast<size_t>(block)), b(static_cast<size_t>(block));
        for (size_t pos = 0; pos < x.size(); pos += a.size()) {
            const size_t n = std::min(a.size(), x.size() - pos);
            std::copy_n(x.begin() + static_cast<std::ptrdiff_t>(pos), n, a.begin());
            double* ip = a.data();
            double* op = b.data();
            dsp->process(&ip, &op, static_cast<int>(n));
            for (size_t i = 0; i < n; ++i) x[pos + i] = static_cast<float>(b[i]);
        }
        std::ofstream out(argv[5], std::ios::binary);
        out.write(reinterpret_cast<const char*>(x.data()), static_cast<std::streamsize>(x.size() * sizeof(float)));
        if (!out.flush()) {
            std::cerr << "cannot write the output\n";
            return 1;
        }

        const auto print = [](const char* key, bool known, double value) {
            std::cout << key << '\t' << (known ? std::to_string(value) : std::string("-")) << '\n';
        };
        print("rate", dsp->GetExpectedSampleRate() > 0.0, dsp->GetExpectedSampleRate());
        print("loudness_db", dsp->HasLoudness(), dsp->HasLoudness() ? dsp->GetLoudness() : 0.0);
        print("input_level_dbu", dsp->HasInputLevel(), dsp->HasInputLevel() ? dsp->GetInputLevel() : 0.0);
        print("output_level_dbu", dsp->HasOutputLevel(), dsp->HasOutputLevel() ? dsp->GetOutputLevel() : 0.0);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
