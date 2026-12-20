# Правки NoiseGate, OD, DRT и Modulation (Phaser/Chorus)

Дата: 2026-12-19

Изменённые файлы:
- [GojiraEffects.h](file:///Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/src/archetype/dsp/GojiraEffects.h)
- [GojiraEffects.cpp](file:///Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/src/archetype/dsp/GojiraEffects.cpp)

Не затронуты: `ShimmerReverbPedal`, `GraphicEQ9`, `TapeDelayPedal`, `ArchetypeProcessor.*`, `DualCabIR.*`, `CMakeLists.txt`, `build/`.

## 1. NoiseGate (`kneeDbForSetting`)
- Откалибрована кусочно-линейная таблица `kGateKnobDb` / `kGateKneeDb` по измеренным опорным точкам `gate-thresholds.csv` @ 220 Hz:
  - `kGateKnobDb = {-96.0, -72.0, -60.0, -48.0, -36.0, -24.0, 0.0}`
  - `kGateKneeDb = {-74.80, -57.70, -49.16, -40.57, -31.96, -20.13, -5.00}`
- Старые брейкпоинты (`-74.4, -45.6, -31.2, -16.8`) приводили к систематической ошибке от `-5.6 dB` до `+1.6 dB`. С новой таблицей невязка во всех 5 измеренных точках (`-72, -60, -48, -36, -24 dB`) равна `0.00 dB`.
- 0 аллокаций в `process()`.

## 2. OverdrivePedal (OD)
- Закон `Level` приведён к линейному по амплитуде: `outLevel = clamp(level, 0, 1) * 2.0f` (`25/50/75/100% -> 0 / +6.0 / +9.5 / +12.0 dB`).
- Сохранён асимметричный диодный софт-клиппер со смещением `kOdBias = 0.08f` (точное вычитание `std::tanh(kOdBias)` для удаления DC).
- Добавлен **2x inline oversampling** вокруг нелинейности с предвыделенными `SimpleBiquad osUpLpf_[2], osDownLpf_[2]` (частота среза `min(0.42 * sr, 20000 Hz)` @ `2 * sr`, Butterworth `Q = 0.7071`). 0 аллокаций в `process()`.

## 3. DistortionPedal (DRT)
- Закон `Level` приведён к степенному `x^2.54`: `outLevel = std::pow(clamp(level, 0, 1), 2.54f) * 1.6f` (`25/50/75/100% -> 0 / +15.3 / +24.2 / +30.6 dB`).
- Строго симметричный клиппер (`std::tanh(std::clamp(u, -1.6f, 1.6f) * 1.35f)`).
- Добавлен **2x inline oversampling** вокруг нелинейности с предвыделенными `SimpleBiquad osUpLpf_[2], osDownLpf_[2]`. 0 аллокаций в `process()`.

## 4. PhaserPedal & ChorusPedal
- Добавлено по-сэмпловое однополюсное сглаживание параметров `Rate`, `Depth`, `Feedback`, `Mix` (τ = 15 ms, коэффициент вычисляется в `prepare(sampleRate)`, мгновенный снап при первом блоке после `reset()`).
- В `ChorusPedal` сохранён квадратурный стерео-разнос LFO 90° (`lfoR = sin(phase + π/2)`).
- В `PhaserPedal` частота развёртки ограничена `min(..., 0.42 * sampleRate)` для безопасности на 44.1 / 48 / 96 кГц.
- 0 аллокаций в `process()`.

## Примечание по сборке
- По условиям задачи `cmake --build` не запускался; пересборка и прогон регрессии Волны 2 выполняются в общей фазе сборки.
