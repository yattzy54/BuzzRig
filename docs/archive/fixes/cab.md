# DualCabIR — калибровка (этап 8) и RT-очистка (этап 9)

Эталонные данные: `docs/gojira-measurements/v2/runs/2026-12-19-v2/metrics/positions.csv`, `mics-summary.csv`.

## Что изменено

1. **Длина встроенных IR (~21 мс)** (`src/archetype/dsp/DualCabIR.cpp`):
   - `irLen` изменён с фиксированных `2048` сэмплов (`42.67 ms` при 48 кГц) на `std::max(512, static_cast<int>(std::lround(sampleRate * 0.021)))` (`1008` сэмплов = `21.00 ms` при 48 кГц), что соответствует эталону `ir_ms_to_-60dB ≈ 20.5–21.2 ms`.
   - Частотный отклик и центроид при 2048 и 1008 сэмплах совпадают до 1 Гц.

2. **Общий уровень встроенных IR** (решение):
   - В эталоне Gojira v2 уровень `gain_db ≈ −14.0 dB` (`-13.91..-14.10 dB`).
   - В `DualCabIR.cpp` оставлена текущая RMS-нормализация `0.38` (`−8.40 dB`), чтобы не нарушить существующий баланс громкости пресетов и пост-цепи плагина (снижение на ~5.6 dB потребовало бы перекалибровки всей цепочки).

3. **Законы `micPos` и `micDist`** (`src/archetype/dsp/DualCabIR.cpp`):
   - Было:
     - `axisShelfDb = (0.25 - pos) * 10.0` (`2600 Hz`, Q `0.75`)
     - `coneDipDb   = -pos * 4.0` (`3700 Hz`, Q `1.6`)
     - `proxDb      = (0.20 - dist) * 6.0` (`155 Hz`, Q `0.75`)
   - Стало:
     - `axisShelfDb = (0.25 - pos) * 18.0 - pos * 4.0 + dist * 3.5` (`2200 Hz`, Q `0.70`)
     - `coneDipDb   = -pos * 7.5` (`3500 Hz`, Q `1.4`)
     - `proxDb      = (0.20 - dist) * 10.0` (`210 Hz`, Q `0.70`)

4. **Real-time safety (этап 9)** (`src/archetype/dsp/DualCabIR.cpp`):
   - Удалены вызовы `scratchA_.setSize` / `scratchB_.setSize` из `DualCabIR::process()`.
   - Блоки больше `scratchA_.getNumSamples()` обрабатываются чанками по `maxScratch = scratchA_.getNumSamples()` без аллокаций в аудиопотоке.

5. **Кэширование коэффициентов биквадов** (`src/archetype/dsp/DualCabIR.h`, `DualCabIR.cpp`):
   - В `CabUnit` добавлены поля `coeffsValid`, `lastSampleRate`, `lastHpfHz`, `lastLpfHz`, `lastMicPos`, `lastMicDist`.
   - Биквады HPF/LPF/mic пересчитываются только при изменении параметров или `sampleRate` (а в `prepare()` флаг сбрасывается).

## Центроиды до / после vs Gojira v2 (48 кГц)

| Пресет / Параметры | Gojira v2 (Hz) | До (Hz) | После (Hz) |
|---|---:|---:|---:|
| `rst(1)` `pos=0.00, dist=0.0` | 2984 | 3061 | 3167 |
| `rst(1)` `pos=0.25, dist=0.0` | 2620 | 2853 | 2755 |
| `rst(1)` `pos=0.50, dist=0.0` | 2235 | 2645 | 2322 |
| `rst(1)` `pos=0.75, dist=0.0` | 1880 | 2442 | 1930 |
| `rst(1)` `pos=1.00, dist=0.0` | 1547 | 2253 | 1613 |
| `rst(1)` `pos=0.00, dist=1.0` | 3272 | 3085 | 3434 |
| `rst(1)` `pos=1.00, dist=1.0` | 1885 | 2286 | 1877 |
| `cln(0)` `pos=0.00, dist=0.0` | 3287 | 3682 | 3811 |
| `cln(0)` `pos=1.00, dist=0.0` | 2000 | 2658 | 1840 |
| `hot(2)` `pos=0.00, dist=0.0` | 2794 | 2876 | 2972 |
| `hot(2)` `pos=1.00, dist=0.0` | 1745 | 2147 | 1550 |

### Наклон `micDist` (0.0 → 1.0) на `rst(1)`
- `pos=0.00`: эталон **+288 Hz**, до +24 Hz, после **+267 Hz**.
- `pos=1.00`: эталон **+338 Hz**, до +33 Hz, после **+264 Hz**.

## Проверка
- Измерения выполнены через standalone harness: `/Users/mamontov/.gemini/antigravity/brain/400c1797-5e1c-45ad-b0c2-64c5a53bd802/scratch/cab-check/measure.cpp`.
- `build/` и `cmake --build` не запускались согласно ограничениям задачи.
