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
cmake -B build -DCMAKE_BUILD_TYPE=Release   # an existing build/ may be configured for another path: check CMAKE_HOME_DIRECTORY in its CMakeCache.txt
cmake --build build --config Release
```

## Running BuzzRig and PolyShift

Both plugins build to VST3 and AU; BuzzRig also builds a Standalone app. Codes: BuzzRig `BzOt`/`BzRg`, PolyShift `BzOt`/`PShf`.

**Warning:** `COPY_PLUGIN_AFTER_BUILD` is on for both targets, so building a format target **replaces the installed plugin** in `~/Library/Audio/Plug-Ins/`. Back up the installed bundles first if you need them. To check that the code compiles without touching installed plugins, build the shared-code targets `BuzzRig` and `PolyShift`.

```bash
# JUCE and NeuralAmpModelerCore must exist in third_party/
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release   # skip if build/ is already configured
cmake --build build --target BuzzRig_Standalone            # BuzzRig app
open "build/BuzzRig_artefacts/Release/Standalone/BuzzRig.app"
```
Allow audio input access if macOS asks. The Standalone app has no sidechain, so External Key is unavailable there.

In a DAW (REAPER, Logic): `cmake --build build --target BuzzRig_VST3 BuzzRig_AU` (or `PolyShift_VST3 PolyShift_AU`). The build copies the bundles to `~/Library/Audio/Plug-Ins/VST3/` and `~/Library/Audio/Plug-Ins/Components/`; rescan plugins in the host. Check AU with `auval -v aufx BzRg BzOt` (PolyShift: `auval -v aufx PShf BzOt`).

Without a host (offline):
```bash
cmake --build build --target buzzrig_smoke_test buzzrig_render
./build/buzzrig_smoke_test
./build/buzzrig_render --print-params
./build/buzzrig_render --in input.wav --out output.wav --block 512 --sr-check   # full processor chain; --set id=value, --tail-sec N
cmake --build build --target dsp_benchmark pitch_cli splice_cli                  # PolyShift tools
```

### Studio Gate (BuzzRig)
Studio Gate has an independent detector (internal DI or External Key) and applies gain after the amp, aligned to PDC. Parameters: `kgOn`, `kgMode` (Gate / Expander 2:1 soft knee), `kgDetector` (Internal by default; an unconnected AU Key bus feeds silence). In the editor, the strip right of the preset arrows has the Studio Gate button, the Gate/Expander selector and a Key indicator (DETECTOR DI, NO KEY - DI, KEY SILENT, KEY IN, STUDIO OFF); clicking the indicator switches the detector. Tests: `cmake --build build --target buzzrig_key_host_test buzzrig_gate_ui_test`, then run `./build/buzzrig_key_host_test [44100|48000|96000]` and `./build/buzzrig_gate_ui_test`. Reports: `docs/gojira-measurements/v3/iterations/08-*.md`.

### NAM pedals (BuzzRig)
Four NAM slots in a row in front of the drive pedals: `pedalNamOn/In/Out` for the first, `pedalNam2..4On/In/Out` for the others. The order is saved with the project and is not a parameter. A slot takes any `.nam` file, also one that is marked as an amp. Every pedal that is on costs as much as a NAM amp.

Load of the whole plugin with the standard WaveNet in the amp and in all four pedals, block 64, on the developer's Mac (p99 of the time of a block): mono, the default: 47 % at 48 kHz, 88 % at 96 kHz; stereo: 82 % at 48 kHz, 131 % at 96 kHz, which drops out. With one pedal: 26, 62, 39 and 78 %. In stereo at 96 kHz use fewer or lighter models.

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
Proprietary / All rights reserved. Third-party components and their licences: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), also behind the LICENSES button of every plugin.

The built-in "4x12 Closed" cabinets of BuzzRig (`src/buzzrig/assets/cab-mics/`) are impulse responses by Darwin's Cat, darwinscat.com, made with the [Guitar Cab Builder](https://darwinscat.com/audio-tools/guitar-cab-builder), under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Changes: files renamed; on loading BuzzRig converts them to the host sample rate, aligns them in time, sets their level and interpolates between places and distances. A few more of the same files, used only by the tests, are in `tests/data/cab-positions/`.
