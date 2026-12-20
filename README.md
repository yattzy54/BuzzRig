# BuzzRig & PolyShift

Advanced C++ Audio DSP and Plugins built with [JUCE](https://juce.com/) and CMake.

## Features
- **PolyShift**: Real-time polyphonic pitch shifting and audio DSP engine utilizing custom FFT and DSP algorithms with Apple Accelerate framework support on macOS.
- **BuzzRig**: Modular guitar amp modeling and audio processing platform integrating Neural Amp Modeler (NAM) core DSP.
- **Test Suites & CLIs**: Comprehensive unit tests, benchmarking tools (`dsp_benchmark`), and rendering tools (`buzzrig_render`, `pitch_cli`, `splice_cli`).

## Project Structure
- `src/dsp/`: Core audio processing algorithms (RealFFT, Windowing, Pitch Shifting engines).
- `src/plugin/`: JUCE AudioProcessor and AudioProcessorEditor for VST3 & AU plugins.
- `src/buzzrig/`: BuzzRig DSP & UI modules and design tokens.
- `third_party/`: Submodules / external dependencies including JUCE and NeuralAmpModelerCore.
- `tests/`: Comprehensive regression and test executables.

## Requirements
- CMake 3.22 or higher
- C++20 compatible compiler (Clang / GCC / MSVC)
- Xcode (for macOS builds / AU / VST3)

## Building
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## License
Proprietary / All rights reserved.
