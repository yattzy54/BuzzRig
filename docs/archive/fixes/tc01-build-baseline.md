# TC-01 · Подтверждение актуальной сборки и базовая регрессия

Дата: 20.12.2026. Задача из [transpose-chug-backlog.md](transpose-chug-backlog.md). Изменения в DSP и в проекте REAPER не вносились; `audit/` не изменялся.

## 1. Сборка, smoke-тест и PDC

- `src/buzzrig/BuzzRigEditor.cpp` (строки 449–452): все четыре лямбды форматтеров API EQ уже захватывают `fmtChoiceFreq` по значению (`[fmtChoiceFreq]`).
- `cmake --build build --target buzzrig_render buzzrig_smoke_test`: код возврата `0`, `ninja: no work to do` (артефакты уже собраны 20.12.2026 в 13:34).
- `./build/buzzrig_smoke_test`: код возврата `0`, `[SUCCESS] All BuzzRig DSP + NAM Core + Dual Cab IR + Tuner checks passed! Peak=0.404142` (включая `ChugShaper`, `GraphicEQ9`, `Api550bEQ`, `Ssl4000EQ`, NAM, Dual Cab IR и тюнер).
- Проверка PDC (`python3 audit/pdc.py`, 48 кГц, блок 512, `--all-off`): полностью совпадает с [audit/pdc.txt](../../../audit/pdc.txt) — **58 отсчётов Live** (`pitchHq=0`) и **1023 отсчёта HQ** (`pitchHq=1`); с WOW/OCT: 116/174 Live и 1081/1139 HQ.

## 2. Версии, пути, временные метки и SHA-256

`build/CMakeCache.txt` содержит `JUCE_COPY_PLUGIN_AFTER_BUILD:BOOL=OFF`, однако установленные бандлы в `~/Library/Audio/Plug-Ins/` по времени, размеру и SHA-256 побайтно совпадают с `build/BuzzRig_artefacts/Release/` (скопированы в 13:34:30 вне автокопирования CMake). Копий BuzzRig в `/Library/Audio/Plug-Ins/` нет.

| Объект | Путь | Версия | Время (2026) | Размер, байт | SHA-256 | Параметров |
|---|---|---|---|---:|---|---:|
| `buzzrig_render` (аудит 13:15–13:19) | `build/buzzrig_render` (до пересборки) | — | — | — | `0f0f519cd9d4daea5a4d1f5a3794e86cf3bafe3a49ae22468638fe7024be490c` | — |
| `buzzrig_render` (текущий) | `build/buzzrig_render` | — | 12-20 13:34:30 | 8 315 056 | `313b85b9121296a9ce9a09973cdf7b70302a18d3e321326bcdb910e24c328bb4` | 130 |
| `buzzrig_smoke_test` | `build/buzzrig_smoke_test` | — | 12-20 13:34:01 | 4 524 384 | `d6d5ac948f39ac9209a4e47f85368de78e3af55e1cdaaaa3f7316d72a5b35ee5` | — |
| Собранный AU | `build/BuzzRig_artefacts/Release/AU/BuzzRig.component/Contents/MacOS/BuzzRig` | `1.0.0` (AU `65536`) | 12-20 13:34:30 | 8 497 328 | `5b28f19b01e54611e06322f4d91d27e575e219cc3d34c00a54b5c71cdf043e0f` | — |
| Собранный VST3 | `build/BuzzRig_artefacts/Release/VST3/BuzzRig.vst3/Contents/MacOS/BuzzRig` | `1.0.0` | 12-20 13:34:30 | 8 569 088 | `f3f42d6a03964b65ad02b5071bb93997ffe3fa747a05c71950fc3f0b637e81c5` | — |
| Установленный AU | `~/Library/Audio/Plug-Ins/Components/BuzzRig.component/Contents/MacOS/BuzzRig` | `1.0.0` (AU `65536`) | 12-20 13:34:30 | 8 497 328 | `5b28f19b01e54611e06322f4d91d27e575e219cc3d34c00a54b5c71cdf043e0f` | — |
| Установленный VST3 | `~/Library/Audio/Plug-Ins/VST3/BuzzRig.vst3/Contents/MacOS/BuzzRig` | `1.0.0` | 12-20 13:34:30 | 8 569 088 | `f3f42d6a03964b65ad02b5071bb93997ffe3fa747a05c71950fc3f0b637e81c5` | — |
| Эталон Gojira X (справка) | `/Library/Audio/Plug-Ins/Components/Archetype Gojira X.component/Contents/MacOS/Archetype Gojira X` | `1.0.2` (AU `65538`) | 2024-11-18 14:30:56 | 241 227 600 | `da6ce63be6517dfc19fa7be65f563ffd6b17e252da92496d20e430444af8c75b` | — |
| Эталон thall amp (справка) | `/Library/Audio/Plug-Ins/Components/thall amp.component/Contents/MacOS/thall amp` | `1.1.2` (AU `65794`) | 2026-10-07 20:36:25 | 67 267 984 | `b2194b8164500d35e47cf8253ecc52200b279058bc6ec88b9ac833f87ef74de2` | — |

### Состояние плагинов, загруженных в REAPER (проверено через `reaper-control` MCP)

- **Track 0 (`verify AU`):** `AU: BuzzRig (BuzzOuter)` — всего **102** параметра (`98: Noise Gate`, `99: Bypass`, `100: Wet`, `101: Delta`), то есть **99 параметров плагина** (индекс 0: `Chug`, индекс 97: `DRT Dist`).
- **Track 1 (`verify VST3`, muted):** `VST3: BuzzRig (BuzzOuter)` — всего **2184** параметра (индекс 0: `Input Gain`, `97: REV Low Cut`, `98: REV High Cut`, `99: Bypass`, `100: Program`, `101: MIDI CC 0|0`, `128: MIDI CC 0|27`), то есть также **99 параметров плагина**.
- В `build/buzzrig_render --print-params` сейчас **130 параметров плагина** (131 строка с заголовком) — добавлен 31 параметр API 550B / SSL 4000 EQ (`eqMode`, 12 `api*`, 18 `ssl*`).
- **Вывод:** текущий запущенный процесс REAPER всё ещё держит в памяти **прежнюю сборку** с 99 параметрами, хотя на диске в `~/Library/Audio/Plug-Ins/` уже лежат новые бинарники от 13:34:30. Инструменты `reaper-control` MCP не предоставляют `TrackFX_GetNamedConfigParm` для чтения `dll`/`fx_ident`/`pdc` напрямую из хоста.

## 3. Сравнение четырёх серий регрессии (аудит `0f0f519c` vs TC-01 `313b85b9`)

Все четыре команды выполнены с параметрами из исходных `run.json` (`--backend plugin --no-build --jobs 4 --set pitchHq=0/1`). Во всех четырёх `run.json` подтверждён `binary_sha256 = 313b85b9121296a9ce9a09973cdf7b70302a18d3e321326bcdb910e24c328bb4`.

| Серия | Live (аудит → TC-01) | HQ (аудит → TC-01) | Статус |
|---|---|---|---|
| `Transpose`, 25 интервалов, макс. ошибка высоты | 0,38 → **0,38 цента** ([отчёт](../regression/runs/20261220-142312-tc01-live-Transpose/summary.md), [run.json](../regression/runs/20261220-142312-tc01-live-Transpose/run.json)) | 0,38 → **0,38 цента** ([отчёт](../regression/runs/20261220-142322-tc01-hq-Transpose/summary.md), [run.json](../regression/runs/20261220-142322-tc01-hq-Transpose/run.json)) | PASS (0/25) |
| `Transpose`, макс. \|ΔRMS\| 82–3520 Гц / все | 0,37 / 0,37 → **0,37 / 0,37 дБ** | 0,36 / 4,78 → **0,36 / 4,78 дБ** | PASS |
| `TransposeDI`, 39 кейсов, мед. \|ΔL\| от Gojira | 0,13 → **0,13 дБ** ([отчёт](../regression/runs/20261220-142355-tc01-live-TransposeDI/summary.md), [run.json](../regression/runs/20261220-142355-tc01-live-TransposeDI/run.json)) | 0,13 → **0,13 дБ** ([отчёт](../regression/runs/20261220-142415-tc01-hq-TransposeDI/summary.md), [run.json](../regression/runs/20261220-142415-tc01-hq-TransposeDI/run.json)) | PASS (0/39) |
| `TransposeDI`, `spectral_shape_rms_db` | 0,68 → **0,68 дБ** | 2,13 → **2,13 дБ** | info |

## 4. Построчное сравнение всех случаев

Полная таблица сравнения (2 776 строк) сохранена в [tc01-case-diff.csv](tc01-case-diff.csv).

| Серия | Режим | Базовый прогон | TC-01 прогон | Строк | Отличий (>0) | Макс. \|diff\| | `results.csv` байт-в-байт |
|---|---|---|---|---:|---:|---:|---|
| `Transpose` | Live | `20261220-131548-audit-alt-Transpose` | `20261220-142312-tc01-live-Transpose` | 908 | 0 | 0.0 | Да |
| `Transpose` | HQ | `20261220-131846-audit-Transpose` | `20261220-142322-tc01-hq-Transpose` | 908 | 0 | 0.0 | Да |
| `TransposeDI` | Live | `20261220-131606-audit-alt-TransposeDI` | `20261220-142355-tc01-live-TransposeDI` | 480 | 0 | 0.0 | Да |
| `TransposeDI` | HQ | `20261220-131900-audit-TransposeDI` | `20261220-142415-tc01-hq-TransposeDI` | 480 | 0 | 0.0 | Да |

**Объяснение нулевых отклонений:** изменения между `0f0f519c` и `313b85b9` затронули добавление API 550B / SSL 4000 EQ и захват `fmtChoiceFreq` в UI (`BuzzRigEditor.{h,cpp}`, `BuzzRigEffects.{h,cpp}`, `BuzzRigProcessor.{h,cpp}`, `buzzrig_smoke_test.cpp`). Файлы `PolyPitchEngine.{h,cpp}` и `SplicePitchEngine.{h,cpp}` (время изменения 11:53–11:54) не менялись, а в регрессиях `Transpose` / `TransposeDI` секция EQ выключена флагом `--all-off`.

## 5. Прослушивание и ограничения

- **Прослушивание:** не проводилось (изменений DSP в TC-01 нет, выходы побайтно совпадают с аудитом).
- **Ограничения:**
  1. Перед задачами **TC-02** / **TC-08** в REAPER необходимо перезапустить REAPER (или перезагрузить экземпляры AU/VST3 после пересканирования), чтобы хост загрузил установленные 13:34:30 плагины со 130 параметрами вместо старой 99-параметровой версии в памяти.
  2. `JUCE_COPY_PLUGIN_AFTER_BUILD` выключен в `build/CMakeCache.txt` — при будущих пересборках AU/VST3 копировать в `~/Library/Audio/Plug-Ins/` вручную или включать флаг явно.
  3. Временный каталог `/tmp/buzzrig-tc01-regress` удалён после проверки.
  4. Прогон `TransposeDI` требует доступа к исходным DI вне репозитория (`ReaperProjects/Hold Me Up/Media/...`).
