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

## Chug Satellite (BuzzRig Chug)
Standalone plugin with the same Chug Advanced DSP as BuzzRig (`chugAdv_engine = 1`): Chug, Low Cut, Focus Freq, Out Trim, Sub Mix, Tight/Wide, Bypass, PDC readout, preset JSON export/import. Plugin name `BuzzRig Chug`, codes `BzOt` / `BzCh`, formats VST3, AU, Standalone (CLAP is not wired yet; see the comment in `CMakeLists.txt`).

Build (from the project root; JUCE and NeuralAmpModelerCore must exist in `third_party/`):
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release   # skip if build/ is already configured
cmake --build build --target BuzzRigChug_Standalone BuzzRigChug_VST3 BuzzRigChug_AU
```
`COPY_PLUGIN_AFTER_BUILD` is off for this target, so the build does not touch installed plugins. Artefacts:
- Standalone: `build/BuzzRigChug_artefacts/Release/Standalone/BuzzRig Chug.app`
- VST3: `build/BuzzRigChug_artefacts/Release/VST3/BuzzRig Chug.vst3`
- AU: `build/BuzzRigChug_artefacts/Release/AU/BuzzRig Chug.component`

Run: `open "build/BuzzRigChug_artefacts/Release/Standalone/BuzzRig Chug.app"` (Standalone, allow microphone/audio input access if macOS asks). In a DAW, copy the bundle by hand: VST3 to `~/Library/Audio/Plug-Ins/VST3/`, AU to `~/Library/Audio/Plug-Ins/Components/`, then rescan. Check the AU with `auval -v aufx BzCh BzOt`.

Tests (no host needed):
```bash
cmake --build build --target buzzrig_chug_satellite_test buzzrig_chug_shell_test
./build/buzzrig_chug_satellite_test   # preset export/import, state round trip, PDC
./build/buzzrig_chug_shell_test       # BuzzRig vs satellite output match, Legacy bit-exactness
```
The satellite's preset format is the module card JSON, `{"schemaVersion":1,"module":"chug","params":{...},"assets":[]}`; a card that fails validation is rejected without applying anything.

## License
Proprietary / All rights reserved.
