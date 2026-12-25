# 09-low-out · Вывод эксперимента двух частот (`e31dcff`) из поставочного Ultra

25.12.2026 · этап 09 · [ревью](09-review.md) · [09-hq-low](09-hq-low.md) · [патч X5](09-hq-low-x5.patch) · [стенд X5](09-hq-low-x5-bench.cpp) · [результаты X5](09-hq-low-x5-results.txt) · база `b84418e` · macOS arm64, Release

**Статус: done (техническая изоляция выполнена, правки фазы/RT/прогрева сохранены).**
**Приёмка владельца:** слух, REAPER и установленные AU/VST3 не проверялись (сборка в `build-wt` с `-DBUZZRIG_COPY_PLUGINS=OFF`).

## Что сделано

Экспериментальная модель двух близких низких частот из коммита `e31dcff` (и её память) выведена из поставочного Ultra и сохранена как воспроизводимый опыт **X5**:

- `src/dsp/PolyPitchEngine.h` и `src/dsp/PolyPitchEngine.cpp` возвращены к точному состоянию `5307965` (`git diff 5307965 -- src/dsp/PolyPitchEngine.{h,cpp}` пуст). Правки фазы (`0c01148`), RT-переключения PolyShift (`52fa783`), переходов/прогрева Live ↔ HQ (`0fe7ac6`) и ускорения HQ (`19a4ac7`) сохранены без изменений.
- Удалён тест `tests/transpose_low_pair_test.cpp` и его регистрация в `CMakeLists.txt`.
- Сохранены артефакты опыта X5:
  - [`09-hq-low-x5.patch`](09-hq-low-x5.patch) — чистый патч `e31dcff` на `src/dsp/PolyPitchEngine.{h,cpp}`, `tests/transpose_low_pair_test.cpp` и `CMakeLists.txt` (проверен `git apply --check` поверх `09-low-out`).
  - [`09-hq-low-x5-bench.cpp`](09-hq-low-x5-bench.cpp) — автономный стенд, воспроизводящий совместное вибрато и тремоло из ревью `09-review.md`, пары `82+89` и `94+101` Гц и ровную ноту `82` Гц.
  - [`09-hq-low-x5-results.txt`](09-hq-low-x5-results.txt) — измеренный вывод стенда для `e31dcff`, `5307965` и рабочего дерева `09-low-out`.
- В [`09-hq-low.md`](09-hq-low.md) добавлена пометка об изоляции модели в X5 со ссылками. Существующий `09-hq-low-experiment.patch` сохранён без изменений.

> Примечание по границе файлов: строка `set(BUZZRIG_TIMEOUT_transpose_low_pair_test 400)` в `cmake/Tests.cmake:47` оставлена нетронутой (файл вне списка задачи). Она безвредна и может быть убрана ведущим при желании.

## Высвобождённая память

| Ресурс | `e31dcff` | `09-low-out` (`5307965`) | Разница |
|---|---:|---:|---:|
| `sizeof(PolyPitchEngine)` | 3088 Б | 2832 Б | −256 Б |
| `lowHistory_` (2 канала × 64 × 64 × `complex<float>`) | 65 536 Б | 0 | −64 КиБ |
| `restRe_` + `restIm_` (2 канала × `kMaxBins` × 2 × `float`) | 262 160 Б | 0 | −256 КиБ |
| Статическая таблица `ultraWindowTable()` | 10 256 Б | 0 | −10 КиБ (и одноразовый прогрев в `prepare()`) |

## Сравнение с `5307965` и воспроизведение дефекта из ревью

Стенд `09-hq-low-x5-bench.cpp`: стерео `R = 0.85 L`, 48 кГц, блок 256, Ultra, Formant 0.35, Transient 0.88. Для вибрато+тремоло: `L = 0.1 (1 + a cos(2πmt)) sin(2π·82t + a sin(2πmt))`, окно Hann по последним 4 с из 6 с.

| Сценарий | `e31dcff` (X5) | `5307965` | `09-low-out` |
|---|---|---|---|
| Вибрато+тремоло `a=0.20, m=5.0 Гц`, +7 st | `pairHops=1045`, `+5`: −41.84 дБFS, `+7.49`: **−34.53 дБFS** | `pairHops=0`, `+5`: −33.87 дБFS, `+7.49`: −120.88 дБFS | побитно равен `5307965` (`hashL=e89e59c6952e2f96`) |
| Вибрато+тремоло `a=0.45, m=7.0 Гц`, +7 st | `pairHops=82`, `+2m`: −32.78 дБFS, `+7.49`: −55.10 дБFS | `pairHops=0`, `+2m`: −34.35 дБFS, `+7.49`: −64.47 дБFS | побитно равен `5307965` (`hashL=848b2d9acd391e96`) |
| `82+89 Гц`, +7 st | `pairHops=857`, 0.0 / 0.0 ct, −21.45 / −21.50 дБFS | `pairHops=0`, пики +18.2 / −26.2 ct | побитно равен `5307965` (`hashL=75782ca111b10bce`) |
| `82+89 Гц`, −5 st | `pairHops=857`, 0.0 / 0.0 ct, −21.62 / −21.45 дБFS | `pairHops=0`, пики +30.7 / +48.6 ct | побитно равен `5307965` (`hashL=930263c79dccb325`) |
| `94+101 Гц`, +7 st | `pairHops=857`, 0.0 / 0.0 ct, −21.41 / −21.54 дБFS | `pairHops=0`, пики +7.4 / −19.6 ct | побитно равен `5307965` (`hashL=b9bfe07d055f96d0` → `d01acc603713ab2c`) |
| Ровная нота `82 Гц`, +7 st | `pairHops=0`, −20.00 дБFS | `pairHops=0`, −20.00 дБFS | побитно равен обоим (`hashL=ba5ad04a39d4e17f`) |

Ложное раздвоение из `09-review.md` воспроизведено точно (`1045` кадров, `+5 Гц` −33.87 → −41.84 дБFS, `+7.49 Гц` −120.88 → −34.53 дБFS) и полностью устранено.

## Семь DI и все режимы

Прогон `DI_A01`, `DI_A02`, `DI_A03`, `DI_A04`, `DI_A06`, `DI_B01`, `DI_B02` (48 кГц, стерео IEEE Float, блок 512) во всех трёх режимах (`Ultra`, `Balanced`, `Tight`) и трёх сдвигах (`−12`, `−5`, `+7` st) — всего **63 рендера**:

- На `e31dcff`: **0** кадров с включением модели во всех 63 рендерах (`hops=0`).
- Сравнение хэшей FNV-1a (`e31dcff` vs `09-low-out`): **63/63 побитно идентичны**.

SHA-256 проверенных локальных DI (`/Volumes/yattzy/ReaperProjects/Pitch/docs/archive/v2/ab-verification/work/in/`):
- `DI_A01.wav`: `73c4506cd9b2585521473174e7871b0bd228a6bfced3a88b8c3de8861ee4c801`
- `DI_A02.wav`: `efedd7e1fd9c19c1f2a69c1ca74302193d10b450c81cc1af14adc17ef8d7261c`
- `DI_A03.wav`: `a1c90128d9b6da832d68bb198f0359325ec40dc9f40c94cc22843479110d5e63`
- `DI_A04.wav`: `18a4d1131bc31babfc405535d611fa3029f42bb300188f0e60d64fc23506ad77`
- `DI_A06.wav`: `2397a607d4e176488663d0160e6a37394a0f5fadf059e928b9229b85f71db87e`
- `DI_B01.wav`: `ec0a8abe24f789754190f838cbea3fba8a9e6fa5f16aa80730f551480097188a`
- `DI_B02.wav`: `d7de0ab123f793a51217e3f603b542e04171a9296961a5a2598f785886389e6b`

## Целевой CTest (`build-wt`, Release, `BUZZRIG_COPY_PLUGINS=OFF`)

**20/20 PASSED** (108.57 с, `-DBUZZRIG_TEST_DI=.../DI_A01.wav`):

- `dsp_benchmark` (2.67 с)
- `buzzrig_smoke_test` (1.40 с)
- `polypitch_dualmono_test` (5.60 с)
- `polyshift_quality_switch_test` (4.85 с)
- `polyshift_notices_ui_test` (0.53 с)
- `buzzrig_routing_test` (3.93 с)
- `buzzrig_params_test` (0.45 с)
- `splice_unison_test` (61.42 с)
- `buzzrig_wow_pedal_test` (14.54 с)
- `buzzrig_transpose_satellite_test` (2.83 с)
- `buzzrig_transpose_parity_test` (42.20 с)
- `buzzrig_transpose_parity_test_di` (87.24 с)
- `buzzrig_multivoicer_test` (50.81 с)
- `buzzrig_multivoicer_int_test` (18.65 с)
- `buzzrig_multivoicer_connect_test` (36.31 с)
- `buzzrig_multivoicer_connect_test_di` (48.63 с)
- `transpose_m4_test` (28.90 с)
- `transpose_m4_test_di` (2.99 с)
- `transpose_anchor_test` (33.81 с)
- `transpose_track_test` (45.16 с)

## Как воспроизвести опыт X5

```sh
git apply docs/gojira-measurements/v3/iterations/09-hq-low-x5.patch
clang++ -std=c++20 -O3 -Isrc -framework Accelerate -DX5_HAS_LOW_PAIR=1 \
  src/dsp/PolyPitchEngine.cpp src/dsp/SplicePitchEngine.cpp \
  docs/gojira-measurements/v3/iterations/09-hq-low-x5-bench.cpp -o /tmp/x5_bench
/tmp/x5_bench x5
```

## Не проверено

- Прослушивание, REAPER, установленные AU/VST3 и Standalone (не ставились).
- Полный CTest всего репозитория (выполнен только целевой набор 20/20).
- Intel / не-macOS.
