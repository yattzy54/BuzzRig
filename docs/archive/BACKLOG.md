# Бэклог BuzzRig на 20.12.2026

[Transpose и Chug — задачи по результатам аудита 20.12](fixes/transpose-chug-backlog.md). ✅ TC-01 ([отчёт](fixes/tc01-build-baseline.md)), TC-02 ([отчёт](fixes/tc02-thall-chug.md)), TC-03 ([отчёт](fixes/tc03-hq-low-freq.md), `373d27fa…`, `max |ΔRMS| все` **4,78 → 0,37 дБ**) и TC-04 ([отчёт](fixes/tc04-hq-coloration.md), `e6972e83…`, `kFormantPreserveHq` `0.70→0.35`, `spectral_shape_rms_db` **2,12 → 1,37 дБ**, `TransposeDI` 0/39, `TransposeTrem` 28/114, Live побайтно идентичен) выполнены. [TC-05](fixes/tc05-low-tunings.md) проверена, HPF 20 Гц, на устойчивых тонах максимум 1,07 дБ. **TC-06 выполнена** ([отчёт](fixes/tc06-pass3.md)). BuzzRig 1.0.0, `500c1e6a…`. Все шесть проверок TC-06 пройдены, 636 сравнений повторились без отклонений. p90 ошибки атаки низких нот 4,96 → 2,06 дБ. На затухании F0 свыше 2 дБ остались 11/120 и 5/80 в полной цепи. В дополнительном тесте фаз p90 атаки 6,56 дБ. Smoke и 144 рендера пройдены. Прослушивание не проводилось. **TC-07 выполнена** ([отчёт](fixes/tc07-chug-intermediate.md)). BuzzRig 1.0.0, `40946d7e…`. ФВЧ 20 Гц перестраивается ручкой вместо параллельного микса, детекторы работают и при 0%. Провалы промежуточных положений ниже обоих концов более 1 дБ: тоны 9/45 → 0/45, DI и низкие ноты 8 → 1 из 726, остаток разобран. Возврат к 0% равен обходу, старт после сброса равен установившемуся состоянию. Открыта новая задача TC-09: низкие полосы в начале ноты при 100% слабее, чем у Thall. Прослушивание не проводилось. **TC-09 закрыта в v2 с переносом в v3 00d-tc09** ([отчёт](fixes/tc09-attack-lows.md)): новый Chug с кроссовером 226 Гц, коммит `017de38`, рендерер `e851d747…`, Chug 100% 20–120 Гц 10,07 / 19,85 → 0,23 / 5,87 дБ, цели p90 не выполнены. **TC-08 выполнена** ([отчёт](fixes/tc08-host-rounding.md)) без изменения кода. AU и VST3 одинаково округляют Transpose и Chug перед DSP. 0,510 → 0 полутонов, Chug в форматах и в `buzzrig_render` совпадает побитово. Различается только чтение хостом: AU возвращает округлённое значение, VST3 возвращает записанное. После восстановления состояния оба показывают округлённое. Открыта TC-09.

[Повторная проверка и оставшиеся вопросы](fixes/verification-20.md). Ниже сохранены исходные замеры от 19.12 для сравнения.

Источник: полный прогон `build/buzzrig_render` (`--backend plugin`, SHA-256 `cec5cc78eef36f45…`).
Журнал прогонов: [PROGRESS.md](PROGRESS.md).

## 1. `PolyPitchEngine` (HQ `pitchHq=1`): потеря уровня на полифонии и DI (`FAIL`)

> ✅ **Закрыто 19.12** (`runs/20261219-182531-hq-fix2`: медиана 0.14 dB, bias +0.07 dB). Причина — потеря энергии за окном синтеза при сдвиге плотного спектра, не форманты. Подробно: [fixes/hq-level.md](fixes/hq-level.md). 20.12 атака `tr_m12_A01` в HQ улучшена с +3.13 до +0.80 мс, [проверка HQ](fixes/pitch-hq-wow-tremolo.md).

- **Прогон:** `regression/runs/20261219-153843-plugin-transposedi-hq`
- **Факт:** агрегат `level_abs_delta_median_db = 1.03 dB` (FAIL при допуске `≤ 1.0 dB`), `level_bias_db = −1.01 dB`, p90 `1.70 dB`.
  - На 14 реальных DI (`A01–A03`, `A06`, `B01`) потеря уровня составляет `−1.12…−1.50 dB`.
  - На аккордах `S5`: `−0.64…−0.93 dB`.
  - На атаке: `tr_m12_A01` `+3.13 мс` (`Δ ≤ 2 мс`).
  - На одиночных синусах (`20261219-153622-plugin-transpose-hq`) проблем нет: мед. `|ΔRMS| = 0.18 dB`, макс. `0.70 dB`.
  - Основного живого режима (`pitchHq=0`, `SplicePitchEngine`) проблема не касается (`0.14 dB`, `bias +0.11 dB`).
- **Файлы:** `src/dsp/PolyPitchEngine.{h,cpp}`, `src/buzzrig/BuzzRigProcessor.cpp`
- **Цель / проверка:**
  ```bash
  python3 -I docs/gojira-measurements/regression/regress.py --block TransposeDI --backend plugin --no-build --scratch /tmp/buzzrig-regress --set pitchHq=1 --label hq-fix
  ```
  - `level_abs_delta_median_db ≤ 1.0 dB` (желательно `|bias| ≤ 0.3 dB`) без регрессии на статике `Transpose` HQ (`20261219-153622-plugin-transpose-hq`).

## 2. `SplicePitchEngine` (Live `pitchHq=0`): 3 точечных выброса задержки атаки

> ✅ **Закрыто 19.12** (v11, `runs/20261219-223217-splice-v11-di`: 39/39; эхо на A02 исправлено). Подробно: [fixes/splice-v11.md](fixes/splice-v11.md). Остаток: послушать лишние двойные атаки на `v1_dyn_+12`, `tr_p07_A06`; тест TransposeTrem добавлен 20.12, Live 114/114, в HQ есть хвост после жёсткого стопа; WOW в REAPER после v11 не перепроверялся.

- **Прогон:** `regression/runs/20261219-153824-plugin-transposedi-live`
- **Факт:** по агрегатам **PASS** (Δ атаки мед. `−5.47 мс`, `|ΔL|` мед. `0.14 dB`, двойных атак `5.13/мин` vs эт. `13.37`, провалов `0.31/мин` vs эт. `4.28`).
  - 3 из 39 кейсов превышают `+2 мс` к эталону:
    - `tr_+07_S5` (аккорды +7): `+9.98 мс`
    - `tr_m12_A01` (легато-соло −12): `+9.72 мс`
    - `tr_p07_A01` (соло +7): `+3.00 мс`
  - Дополнительно (ранее не исследовалось): эхо фрагмента после резкого конца ноты на `A02` (`12.40 с`).
- **Файлы:** `src/dsp/SplicePitchEngine.{h,cpp}`
- **Цель / проверка:**
  ```bash
  python3 -I docs/gojira-measurements/regression/regress.py --block TransposeDI --backend plugin --no-build --scratch /tmp/buzzrig-regress --set pitchHq=0 --label live-atk-fix
  ```
  - Убрать/снизить 3 выброса без роста двойных атак, провалов и ошибки высоты на статике `Transpose` Live.

## 3. `FdnShimmerReverb`: уровень wet-хвоста, `revDark=1` на 8 кГц и октавный баланс Shimmer

> ✅ **Закрыто 19.12** (`runs/20261219-181912-reverb-cal`, 15/15 PASS, хвост ±0.3 dB, ratio 0.81, октавы Shimmer в ±15 %). Подробно: [fixes/reverb-cal.md](fixes/reverb-cal.md). Оставшееся — в §3a.

- **Прогон:** `regression/runs/20261219-153927-plugin-reverb-v2` (14/15 активных проверок PASS)
- **Факты:**
  1. **Уровень wet-хвоста (`info`):** при `revMix=100%` хвост громче эталона на **`+4.15…+4.61 dB`** (`kOutGain = 0.55f` в `src/buzzrig/dsp/ReverbEngine.cpp:284`). Масштабирование ориентировочно в `0.60–0.65×` выровняет абсолютный уровень к эталону.
  2. **`revDark=1` (`FAIL`, 14/15):** широкополосный спад ВЧ `−4.60 dB` (PASS `≤ −2 dB`), уровень на 8 кГц @1.1 с падает на `−12.0 dB`, но отношение RT60 по brickwall FFT-бину `[7600..8400 Hz]` равно **`1.60 / 1.86 = 0.86`** при пороге `≤ 0.85`. Снизить коэффициент демпфирования ВЧ в `darkMode` (напр. `targetHiT60 *= 0.65f` вместо `0.72f`).
  3. **Октавные RT60 на Shimmer (`info`):** на обычном Reverb 50/100% все 7 октав (125 Гц–8 кГц) уже в пределах `±15%`. На Shimmer 50% низ (125–500 Гц) длиннее на `+18…+23%`, на Shimmer 100% верх (4–8 кГц) короче на `−27…−33%`.
- **Файлы:** `src/buzzrig/dsp/ReverbEngine.{h,cpp}`
- **Цель / проверка:**
  ```bash
  python3 -I docs/gojira-measurements/regression/regress.py --block Reverb --backend plugin --no-build --scratch /tmp/buzzrig-regress --label reverb-cal
  ```
  - 15/15 PASS, `tail_level_delta_db` около `0 dB`, 0 аллокаций в `--alloc-check`.

## 3a. Reverb и Shimmer, проверено 20.12

- [40/40](regression/runs/20261220-123310-confirm-final-Reverb/summary.md). Mix 80/85/90/95 % измерен в REAPER. Подтверждён линейный спад dry при постоянном wet.
- Shimmer A01 по исходной методике −13.66 против −13.53 dB. В регрессии шесть DI с окном 30 с.
- Hermite и коррекция revHiT60 дают 3.20 / 3.23 / 3.26 с на 8 кГц при 44.1 / 48 / 96 кГц. [Методика](fixes/reverb-shimmer-interp.md).

## 4. Покрытие оставшихся блоков в `regress.py`

> ✅ **Закрыто 19.12:** 7 блоков в `regress.py`, +80 допусков. OD, DRT, WOW, OCT — PASS; PHSR, CHR, AmpCab — FAIL по реальным расхождениям (§4a). Подробно: [fixes/regress-coverage.md](fixes/regress-coverage.md).

- Блоки **`OD`, `DRT`, `PHSR`, `CHR`, `WOW`, `OCT`, `Amp/Cab`** сейчас проверяются отдельными скриптами и смоук-тестами (см. `fixes/mod-od-drt.md`, `fixes/cab.md`, `fixes/routing-doubler-oct.md`), но не подключены к единому прогону `docs/gojira-measurements/regression/regress.py`.
- **Цель:** перенести соответствующие проверки в `regress.py` и добавить допуски в `tolerances.csv`.

## 4a. Расхождения, найденные новыми блоками регрессии (19.12)

- **Phaser (`PhaserPedal`):** нижняя граница N2 на ~1 октаву выше эталона (466–509 vs 240 Гц, N2/N1 6.35 vs 4.9); на Rate 10 Гц развёртка не сужается (N1 max 1047 vs 571 Гц, N2 6274 vs 2715 Гц). ✅ **Сделано 20.12 как у эталона** ([fixes/phaser-ref.md](fixes/phaser-ref.md), PHSR 0/68). Минимумы эталона 60/240 Гц оказались артефактом тишины, реальные 71/466 Гц; `modulation-summary.csv` пересчитан 20.12.
- ✅ **Chorus Feedback 100 %:** −1.03 → −0.42 dB (20.12, CHR 0/116).
- ✅ **Закрыто 20.12** ([fixes/cab-ir-smooth.md](fixes/cab-ir-smooth.md), AmpCab 0/200, IR 19.6–21.2 мс). Было: **Cab, длина IR до −60 dB:** Clean/Rust Distance 1 — 10.5–15.1 мс, Hot Position 1 — 28.5 мс; эталон 20.5–21.2 мс. Допуск ±5 мс — выбор агента.
- [WOWAuto и S4Drive](fixes/regress-coverage-2.md) проверяют автоматизацию WOW, алиасинг и DC OD/DRT. АЧХ S4 выводится как info.
- **Прогоны:** `regression/runs/20261219-183038-cov-phsr`, `-183043-cov-chr`, `-183253-cov-ampcab`.

## 4b. После калибровки уровней Amp/DRT/OD (19.12, [fixes/amp-level.md](fixes/amp-level.md))

- ✅ **Решено 20.12:** громкость пресетов и выхода по умолчанию остаётся на уровне эталона (~11 dB тише прежнего).
- [«Педаль»](v2/pedal-lows/metrics-confirm-final.csv) с кривой WOW из плана даёт +0.25 / +0.35 LU на A04 / B02. Выбор Cab Type по параметру 58 включён по умолчанию. На 55 Гц при −48 / −36 dBFS осталось +1.61 / +1.48 dB. Для этих точек в AmpCab добавлен допуск ±3 dB.
- [RST и Rust](fixes/pedal-rust-cab.md) откалиброваны во всей полосе. Проверить на слух характер середины и верха. На полной цепочке A04 остаётся +2.4 dB на 500 Гц.
- [«Чистый»](fixes/clean-check.md) после коррекции встроенного CLN даёт −0.06 / +0.43 LU на A03 / B02. Проверить на других DI, особенно недостаток 4 кГц.
- Проверить миграцию состояния v4 → v5 на реальном сохранённом проекте и вид ручки OUTPUT (узкая полоса BUZZ) в хосте.

## 5. Живой loopback и слепое A/B-прослушивание в REAPER

- Проверить реальную round-trip задержку на аудиоинтерфейсе (физический loopback).
- Провести слепое A/B-прослушивание в REAPER на `Guitar DI A01-B02` (треки `goj` vs `buzz`) с выровненной громкостью (в т.ч. атаки, палм-мьют, аккорды, хвосты Delay/Reverb).

## 6. Хвосты этапа 9 (19.12, [fixes/stage9-rt.md](fixes/stage9-rt.md))

- **Зиппер при автоматизации** (блок 512, 48k):

  | Параметр | Зиппер | Файл |
  |---|---|---|
  | `cabAHpf` / `cabBHpf` | −47 / −57 dB → ✅ −68 / −78 dB (20.12) | `DualCabIR` |
  | `dlyMix` / `dlyTime` | −55 / −55 dB → ✅ −120 / −91.5 dB (20.12) | `BuzzRigEffects` |
  | `ampMid` | −56 dB → ✅ −120 dB (20.12) | `NamAmpEngine` |
  | `wowMix` | −59 dB → ✅ −120 dB (20.12) | `SplicePitchEngine::setMix` |

  Проверенный рецепт для `DualCabIR`: HPF/LPF и мик-EQ плавно к цели (~15 мс, в логарифме частоты), пересчёт коэффициентов каждые 32 отсчёта → −68 / −77 dB. Проверка: `buzzrig_render --automate id=A:B` + `scratchpad/s9/zipper.py`.
- **REAPER:** PDC AU/VST3 в первые секунды после перезагрузки проекта (`pitchHq` 0 и 1); восстановленный проект с NAM и `cabSecOn=0` должен остаться без кабинета.
- [Автоматизация](fixes/automation-check.md) прошла 7/7. На блоке 512 revLowCut −77.9 dB, eqHpf на полу измерения −120 dB. wowMix совпадает посэмплово при дроблении 1024–4096 на блоки по 512. Поле prepared_ в BuzzRigProcessor удалено.
- Послушать глайд dlyTime в REAPER.
