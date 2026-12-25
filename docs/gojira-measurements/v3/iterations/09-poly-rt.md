# 09-poly-rt · Смена качества PolyShift без создания FFT в аудиопотоке

24.12.2026 · этап 09 · [аудит](09-audit.md) · [карточка](../TASKS.md#transpose--точность-и-переходы) · macOS arm64, Release

**Статус: partial.** Приёмка выполнена на стенде без хоста. REAPER, AU/VST3 и слух не проверялись.

## Изменения

- `PolyPitchEngine::prepare` создаёт оба FFT-setup своей частоты (Tight/Balanced и Ultra), смена режима
  только переключает указатель. Под окна память зарезервирована в конструкторе. `RealFFT.h` не менялся.
- PolyShift больше не вызывает `setLatencySamples` из `processBlock`. Задержку по выбранному режиму
  публикует `publishLatency()` из `prepareToPlay` и таймера 30 Гц (message thread). Хост получает новую
  задержку с опозданием до ~33 мс. Значение берётся из параметра (`latencySamplesFor`), состояние движка
  из message thread не читается.
- `prepareToPlay` делает `engine_.reset()` после чтения параметров. Раньше восстановленный проект начинал
  с разгона от 0 st, и выход не совпадал с движком, запущенным с этими значениями (400 из 400 блоков).

## Проверка

`polyshift_quality_switch_test`: стерео, −5 st, блок 128, переходы во всех шести направлениях, 1 с после
каждого. Считаются malloc/free (`malloc_logger`), `vDSP_create_fftsetup`/`destroy` и уведомления хоста
внутри `processBlock`. Эталон — отдельный движок, начавший в целевом режиме с того же отсчёта.

На базе `be72ca7` тест падает. Ниже 48 кГц, за один переход:

| Переход | alloc / free | FFT create / destroy | Уведомления хоста |
|---|---:|---:|---:|
| Tight → Balanced (первый) | 0 / 0 | 0 / 0 | 1 |
| Balanced → Ultra | 104 / 99 | 1 / 1 | 1 |
| Ultra → Tight | 93 / 98 | 1 / 1 | 1 |

На 96 кГц первый Tight → Balanced давал ещё 1 alloc и 1 free (окно синтеза).

| Критерий | Результат |
|---|---|
| Ноль alloc, free, FFT create/destroy и уведомлений в `processBlock`, 44,1/48/96 кГц | PASS |
| Задержка 511/767/1023 на 44,1 и 48 кГц, 1023/1535/2047 на 96 кГц | PASS |
| Выход после смены побитно равен режиму без смены | PASS |
| Восстановление состояния до prepare и на ходу, первый блок | PASS |
| Задержка доходит до хоста таймером | PASS (CFRunLoop, не хост) |

## Время блока

Блок 128, по 150 переключений. Машина во время замера была занята чужими сборками (load average 70–110),
поэтому p99 и максимум **НЕ ПРОВЕРЕНЫ**: они отражают вытеснение процесса. Медианы устойчивы между прогонами.

| Fs, кГц | Первый блок после смены p50, мкс: база → после | Установившийся p99 после, мкс (под нагрузкой) |
|---:|---:|---:|
| 44,1 | 244 → 39 | 400–770 |
| 48 | 244 → 38 | 437–1456 |
| 96 | 526 → 42 | 649–1369 |

## BuzzRig

Общий движок, звук не изменился:

- `PolyPitchEngine` до и после: все три режима × 44,1/48/96 кГц × −5/0/+7 st со сменами режима —
  выход побитно равен (SHA-256 `adbf5147…`).
- `buzzrig_render`, DI_A01 (SHA-256 `73c4506c…`), HQ, −5 и +7 st, блоки 64 и 512 — файлы побитно равны базе.
- `buzzrig_transpose_parity_test` с тем же DI (BuzzRig и сателлит Transpose): 200/0.

CTest: `dsp_benchmark`, `buzzrig_smoke_test`, `polypitch_dualmono_test`, `polyshift_quality_switch_test`,
`polyshift_notices_ui_test`, `buzzrig_transpose_satellite_test`, `buzzrig_transpose_parity_test`,
`buzzrig_multivoicer_test`, `buzzrig_multivoicer_connect_test` — PASS. `_di` внутри worktree пропущен
(нет файла), заменён прямым запуском выше. Полный прогон не делался.

## Не проверено и осталось

- REAPER, AU/VST3: автоматизация Tracking Mode, компенсация задержки, offline-рендер/экспорт.
- Слух. Смена режима по-прежнему сбрасывает движок: короткая тишина на переходе осталась (вне карточки).
- p99 времени блока на свободной машине, Intel и не-macOS сборки.

## Итерация 2 (25.12.2026, база `70f2fb1b`)

Согласованы применение `Tracking Mode` и публикация PDC без message loop и без гонок при повторном `prepareToPlay` 48/96 кГц:

- `PluginProcessor` хранит `committedMode_` (режим, чья задержка уже опубликована через `setLatencySamples()`), `preparedSampleRate_` (вместо чтения неатомарного `juce::AudioProcessor::getSampleRate()`) и `latencyMutex_` (сериализует `prepareToPlay`, `releaseResources`, `publishLatency` и `timerCallback`). `processBlock()` **не захватывает** `latencyMutex_` и читает только `committedMode_.load(std::memory_order_acquire)`.
- `publishLatencyLocked()` сначала вызывает `setLatencySamples(latency)`, затем публикует `committedMode_.store(modeIdx, std::memory_order_release)`. Поэтому с первого блока применённого режима PDC всегда совпадает с фактической задержкой движка.
- `prepareToPlay()` сохраняет подготовку обоих FFT-setup (`PolyPitchEngine::prepare`) и `engine_.reset()` после чтения параметров; `setStateInformation()` при уже подготовленном процессоре вызывает `publishLatency()` синхронно (без ожидания таймера).
- При автоматизации `Tracking Mode` без цикла сообщений (в том числе `setNonRealtime(true)`) смена режима остаётся отложенной до публикации задержки: фактическая задержка и PDC не расходятся, а в `processBlock()` по-прежнему ноль alloc/free, FFT setup/teardown, блокировок и уведомлений хоста.
- `src/dsp/PolyPitchEngine.cpp` не требовал изменений (подготовка обеих FFT-таблиц и отсутствие выделений при смене режима подтверждены тестом).

### Проверки итерации 2

`tests/polyshift_quality_switch_test.cpp` расширен: контрольные переходы больше не вызывают `publishLatency()` вручную; добавлены проверки отложенного переключения без message loop и в режиме `setNonRealtime(true)` (48/96 кГц), синхронного restore во время работы (48/96 кГц) и параллельного `prepareToPlay` 48/96 с работающим 30 Гц таймером.

| Проверка | Результат |
|---|---|
| Release `polyshift_quality_switch_test` (все 6 переходов, 44,1/48/96 кГц, с таймером без ручного `publishLatency`) | PASS, 0 alloc / 0 free / 0 FFT / 0 host notify |
| Release: 6 переходов без message loop и при `setNonRealtime(true)` (48/96 кГц) | PASS, PDC == фактическая задержка, 0 blocks differ |
| Release: restore до `prepareToPlay` и на ходу без таймера (48/96 кГц) | PASS, задержка 1023/2047 до первого блока, 0 blocks differ |
| Release: параллельный таймер + повторный `prepareToPlay` 48/96 | PASS (финальная задержка 1023/1023) |
| TSan `polyshift_quality_switch_test` (`halt_on_error=1:second_deadlock_stack=1`) | PASS (код 0, гонок нет; в тесте TSan `malloc_logger` не ловит подменённый `malloc`) |

Время блока в Release (`block 128`, 150 переключений):

| Fs, кГц | Первый блок после смены p50 / p99 / max, мкс | Установившийся Tight / Balanced / Ultra p50, мкс |
|---:|---:|---:|
| 44,1 | 37,5 / 98,0 / 110,6 | 79,6 / 77,1 / 130,8 |
| 48,0 | 37,5 / 98,0 / 98,5 | 80,2 / 77,6 / 126,5 |
| 96,0 | 38,7 / 69,8 / 76,5 | 114,6 / 1,8 / 1,8 |

**Рекомендуемый статус: `partial`** (в живом REAPER / AU / VST3 и на экспорте не проверялось).
