# 11-nam-resample · NAM на 44,1 / 88,2 / 96 кГц без потери верха

25.12.2026, ветка `main`, база `d8815d3`.

Предлагаемый статус: **partial**. Осталось: прослушивание и проверка в REAPER, повторный прогон `11-nam-calibration.py` (в песочнице отсутствуют `numpy`/`scipy` в системном Python).

## Что сделано

В `NamAmpEngine::LoadedNam` ([NamAmpEngine.h](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/dsp/NamAmpEngine.h), [NamAmpEngine.cpp](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/dsp/NamAmpEngine.cpp)) заменён `juce::LagrangeInterpolator` (5 точек) на непрерывный полифазный FIR-конвертер `ResamplerTable` + `StreamResampler`:

- **256 фаз** с линейной интерполяцией между соседними строками таблицы (шум квантования фазы ниже −110 дБ).
- **Окно Кайзера (Kaiser-24, β = 9,2, `cutoffFrac = 0,85`)** с масштабированием длины и частоты среза при понижении частоты (`ratio > 1`).
- **48 кГц без изменений:** `needsResample == false`, таблицы не строятся, задержка `0` (цепочка 80 отсчётов — как до правки).
- Таблицы строятся только в `prepareForHost()` (не в `processBlock()`). `pull()` не выделяет память.
- `measureResamplerLatency()` измеряет фактический групповой сдвиг DC на импульсе (`kBlocks = 64`) и публикует точное значение в `resamplerLatency` / `resamplerLatencySamples`.

## Сравнение вариантов (чистый конвертер `up + down`, `modelSr = 48 кГц`, блок 512)

Отдельный стенд без параллельной сборки/тестов, 10 с аудио, Release `-O3`:

| Вариант | Частота | Taps (up/down) | Задержка (отсч.) | 1 кГц | 12,5 кГц | 16 кГц | 28 кГц | 30 кГц | CPU (10 с) |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Lanczos-12 (`fc=0,90`) | 44,1 кГц | 24/28 | 24,87 | −0,002 дБ | −0,003 дБ | +0,008 дБ | — | — | 17,62 мс (0,176%) |
| Lanczos-12 (`fc=0,90`) | 88,2 кГц | 46/24 | 46,88 | −0,001 дБ | −0,023 дБ | −0,052 дБ | −55,8 дБ | −57,6 дБ | 18,44 мс (0,184%) |
| Lanczos-12 (`fc=0,90`) | 96,0 кГц | 48/24 | 50,00 | +0,007 дБ | −0,020 дБ | −0,058 дБ | −62,5 дБ | −63,0 дБ | 15,66 мс (0,157%) |
| Kaiser-16 (`β=8,9, fc=0,84`) | 44,1 кГц | 32/36 | 32,54 | −0,002 дБ | −0,000 дБ | **−0,348 дБ** | — | — | 9,65 мс (0,097%) |
| Kaiser-16 (`β=8,9, fc=0,84`) | 88,2 кГц | 60/32 | 61,24 | +0,002 дБ | −0,000 дБ | −0,002 дБ | −109,2 дБ | −98,2 дБ | 14,92 мс (0,149%) |
| Kaiser-16 (`β=8,9, fc=0,84`) | 96,0 кГц | 64/32 | 66,00 | −0,001 дБ | −0,001 дБ | −0,003 дБ | −124,7 дБ | −91,4 дБ | 15,23 мс (0,152%) |
| **Kaiser-24 (`β=9,2, fc=0,85`)** | **44,1 кГц** | **48/54** | **48,81** | **−0,001 дБ** | **−0,000 дБ** | **+0,000 дБ** | — | — | **10,06 мс (0,101%)** |
| **Kaiser-24 (`β=9,2, fc=0,85`)** | **88,2 кГц** | **90/48** | **90,94** | **−0,001 дБ** | **+0,000 дБ** | **+0,000 дБ** | **−105,7 дБ** | **−109,8 дБ** | **18,88 мс (0,189%)** |
| **Kaiser-24 (`β=9,2, fc=0,85`)** | **96,0 кГц** | **96/48** | **98,00** | **+0,000 дБ** | **+0,000 дБ** | **+0,000 дБ** | **−99,4 дБ** | **−97,4 дБ** | **19,42 мс (0,194%)** |

- Lanczos-12 не проходит требование `< −80 дБ` по зеркальным частотам (на 88,2 / 96 кГц только −56…−63 дБ).
- Kaiser-16 не проходит `±0,1 дБ` на 16 кГц при 44,1 кГц (−0,348 дБ).
- **Выбран Kaiser-24**: ровная АЧХ до 16 кГц (±0,001 дБ), подавление алиасинга 28–30 кГц ниже −97 дБ, CPU 0,10–0,19% одного ядра.

## Проверка полной цепочки (`buzzrig_render`)

### 1. Частоты × блоки × `--alloc-check` (`A2.nam`, `ampSecOn=1, ampUseNam=1`)

Все 16 комбинаций (44,1 / 48 / 88,2 / 96 кГц × блоки 1 / 64 / 512 / 4096) завершены с `rc=0` и `alloc_check_new_calls = 0`:

| Частота | `latency_samples` (блоки 1, 64, 512, 4096) | `latency_ms` | `alloc_check_new_calls` |
|---:|---:|---:|---:|
| 44,1 кГц | 124 (было 79, +45 отсч.) | 2,812 | 0 |
| 48,0 кГц | **80 (без изменений)** | 1,667 | 0 |
| 88,2 кГц | 219 | 2,483 | 0 |
| 96,0 кГц | 235 (было 145, +90 отсч.) | 2,448 | 0 |

### 2. Алиасинг 30 кГц → 18 кГц на 96 кГц (`lstm.nam`, `cabSecOn=0`)

- Вход: синус 30 кГц, амплитуда 0,5, 96 кГц, блок 512.
- На выходе (`fmt = float32 stereo`): тон 18 кГц = **−81,1 дБ**, тон 30 кГц = **−176,3 дБ**.

### 3. Автотесты CTest (`build-orch-m3`, `-R "nam|smoke"`)

**8/8 PASS** (75,07 с):
- `buzzrig_smoke_test` (0,95 с)
- `buzzrig_nam_reset_test` (7,70 с)
- `buzzrig_nam_bad_file_test` (1,32 с)
- `buzzrig_pedal_nam_test` (35,89 с)
- `buzzrig_nam_start_test` (23,42 с)
- `buzzrig_cab_dynamics_test` (4,72 с)
- `buzzrig_old_names_test` (0,19 с)
- `buzzrig_nam_library_test` (0,89 с)

## Что НЕ проверено

- Повторный прогон `11-nam-calibration.py`: в системном Python этой среды нет `numpy` и `scipy`.
- Сравнение на слух и проверка в REAPER (AU/VST3) — за владельцем.
- Четыре NAM-педали одновременно с реальным DI на 44,1/96 кГц.

## Исправление после полного прогона CTest (25.12.2026)

- В `StreamResampler::prepare` ([NamAmpEngine.h](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/dsp/NamAmpEngine.h)) размер FIFO увеличен с `maxIn + taps + 32` до `maxIn + 2 * taps + 32`, а ограничение в `reset()` / `settle()` / `prime()` изменено с `fifo.size() / 2` на `fifo.size() - 8`, чтобы `basePrime = taps - 1` не усекался на малых блоках (1 / 64) и высоком отношении частот (96 кГц → 44,1 кГц).
- В `LoadedNam::processMono` ([NamAmpEngine.cpp](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/dsp/NamAmpEngine.cpp)) запас `maxHostChunk` обновлён до `fifo.size() - upTaps - 32`.
- В тестах [buzzrig_pedal_chain_test.cpp](file:///Volumes/yattzy/ReaperProjects/Pitch/tests/buzzrig_pedal_chain_test.cpp) (`N8`) и [buzzrig_pedal_chain_connect_test.cpp](file:///Volumes/yattzy/ReaperProjects/Pitch/tests/buzzrig_pedal_chain_connect_test.cpp) (`C9`) развёртка фазы на 300 Гц привязана к `reported`, так как суммарная задержка трёх Kaiser-24 в серии (146,4 / 294 отсч.) превышает полпериода 300 Гц (73,5 / 160 отсч.) и раньше заворачивалась `std::remainder` на −1 цикл (реальная ошибка задержки ≤ 0,001 отсч.).
- После правки: `buzzrig_amp_click_test` **PASS** (62,94 с), `buzzrig_pedal_chain_test` **PASS** (178,49 с), `buzzrig_pedal_chain_connect_test` **PASS**.
