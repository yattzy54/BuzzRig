# Интеграция SplicePitchEngine (этап 1N + этап 5 WOW) и RT-правки (этап 9)

Дата: 19.12.2026

## Изменённые файлы

- [ArchetypeProcessor.h](file:///Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/src/archetype/ArchetypeProcessor.h)
- [ArchetypeProcessor.cpp](file:///Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/src/archetype/ArchetypeProcessor.cpp)
- `PitchStage.h` — без изменений: шаблон `PitchStage<Engine>` уже совместим с `polypitch::SplicePitchEngine` (`reset()`, `process(const float* const*, float* const*, int, int)`, `getLatencySamples()`) и не выполняет аллокаций в `process()`.

## 1. Интеграция SplicePitchEngine (Transpose, WOW, OCT)

- В `ArchetypeProcessor.h` добавлен `#include "dsp/SplicePitchEngine.h"`.
- Движки `transposeEngine_`, `wowEngine_`, `oct1Engine_`, `oct2Engine_` и соответствующие `PitchStage<...>` переведены на `polypitch::SplicePitchEngine`.
- Задержка в живом режиме (`setLatencySamples(transposeEngine_.getLatencySamples())`): ≈1.2 мс (58 smp @48 кГц, 53 smp @44.1 кГц, 115 smp @96 кГц).
- Прогрев (`spliceWarmup`): ≈8 мс (`std::lround(0.008 * sampleRate_)`), кроссфейд `pitchFadeSamples_` = 10 мс.
- При `0 st` (и WOW на пятке) `transposeStage_` / `wowStage_` выдают latency-matched dry с той же задержкой `minDelaySamples_`, без скачков задержки и щелчков.
- В OCT `octDryDelay_` выровнен по `oct1Engine_.getLatencySamples()` (≈1.2 мс).
- Добавлен параметр `pitchHq` (`AudioParameterBool`, default `false`, `kStateVersion = 4` с обратной совместимостью для старых состояний — при отсутствии атрибута `pitchHq` берётся `false`).
  - При `pitchHq = true` Transpose маршрутизируется через `transposeHqEngine_` (`polypitch::PolyPitchEngine`, `QualityMode::Ultra`) с включённой формантной коррекцией из Волны 1 (`kFormantPreserveHq = 0.70f`).
  - Заявленная хосту задержка в живом режиме остаётся равной задержке `SplicePitchEngine`.

## 2. RT-безопасность и офлайн-режим (этап 9)

- **MIDI CC #1 / CC #11 (`processBlock`)**: удалён вызов `wowParam->setValueNotifyingHost(...)` из аудиопотока. Значение пишется в `std::atomic<float> midiWowOverride_` и флаг `std::atomic<bool> midiWowDirty_`, применяется напрямую к `wowPedal` в `processBlock`, а синхронизация с APVTS/хостом выполняется в `performHousekeeping()`.
- **Загрузчики NAM и IR (`loadNamFileAsync`, `loadCabIrFileAsync`)**: побочные эффекты (`ampUseNam`, `cabSecOn`, `cabAOn`, `cabBOn`) сразу выставляются в атомарные override-поля (`ampUseNamOverride_`, `cabSecOnOverride_`, `cabAOnOverride_`, `cabBOnOverride_`), чтобы в офлайн-режиме без цикла сообщений `MessageManager` загруженные модели и IR работали немедленно. При наличии `MessageManager` выполняется асинхронная синхронизация параметров с APVTS/хостом и сброс override-флагов.
- Удалено неиспользуемое поле `lastAmpChannelLinked_` (`-Wunused-private-field`).

## Проверка

- Сборка (`cmake --build`) не запускалась по условиям задачи.
- Проверены сигнатуры `SplicePitchEngine`, `PitchStage<Engine>`, инклюды и все обращения к изменённым полям в `ArchetypeProcessor.{h,cpp}`.
