# Регрессия OCT — pitch-final2-live-oct

Запуск 20261220-121347, backend `plugin`, бинарник `/private/tmp/claude-501/s/724825147025/scratchpad/bin2/buzzrig_render` (SHA-256 `af256cb23ec3c169…`).
Кейсов: 20 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | oct_law_db | -12.04 | -12.04 | -0.00 | |Δ|≤0.2 | pass |
| plugin | oct_law_db | -6.02 | -6.02 | 0.00 | |Δ|≤0.2 | pass |
| plugin | oct_law_db | -2.50 | -2.50 | -0.00 | |Δ|≤0.2 | pass |
| plugin | oct_law_db | -12.04 | -12.04 | -0.00 | |Δ|≤0.2 | pass |
| plugin | oct_law_db | -6.02 | -6.02 | 0.00 | |Δ|≤0.2 | pass |
| plugin | oct_law_db | -2.50 | -2.50 | -0.00 | |Δ|≤0.2 | pass |
| plugin | oct_law_db | -12.04 | -12.04 | -0.00 | |Δ|≤0.2 | pass |
| plugin | oct_law_db | -6.02 | -6.02 | 0.00 | |Δ|≤0.2 | pass |
| plugin | oct_law_db | -2.50 | -2.50 | -0.00 | |Δ|≤0.2 | pass |
| plugin | voice_align_ms | 11.66 | 3.50 | -8.16 | Δ≤2 | pass |
| plugin | voice_align_ms | 20.45 | 6.17 | -14.28 | Δ≤2 | pass |
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 128 | pass |

## Агрегаты OCT по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | oct1 0.25 vs 1 | oct_law_db | -12.04 | -12.04 | -0.00 | |Δ|≤0.2 | pass |
| * | oct1 0.5 vs 1 | oct_law_db | -6.02 | -6.02 | 0.00 | |Δ|≤0.2 | pass |
| * | oct1 0.75 vs 1 | oct_law_db | -2.50 | -2.50 | -0.00 | |Δ|≤0.2 | pass |
| * | oct2 0.25 vs 1 | oct_law_db | -12.04 | -12.04 | -0.00 | |Δ|≤0.2 | pass |
| * | oct2 0.5 vs 1 | oct_law_db | -6.02 | -6.02 | 0.00 | |Δ|≤0.2 | pass |
| * | oct2 0.75 vs 1 | oct_law_db | -2.50 | -2.50 | -0.00 | |Δ|≤0.2 | pass |
| * | direct 0.25 vs 1 | oct_law_db | -12.04 | -12.04 | -0.00 | |Δ|≤0.2 | pass |
| * | direct 0.5 vs 1 | oct_law_db | -6.02 | -6.02 | 0.00 | |Δ|≤0.2 | pass |
| * | direct 0.75 vs 1 | oct_law_db | -2.50 | -2.50 | -0.00 | |Δ|≤0.2 | pass |
| * | oct1 vs direct | voice_align_ms | 11.66 | 3.50 | -8.16 | Δ≤2 | pass |
| * | oct2 vs direct | voice_align_ms | 20.45 | 6.17 | -14.28 | Δ≤2 | pass |
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 128 | pass |

## Кейсы OCT

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| oct_13_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_13_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| oct_13_0 | all voices | silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| oct_13_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_13_0.25 | L | level_delta_db | -34.97 | -34.82 | 0.15 | info |  |
| oct_13_0.25 | oct1 41.2 Hz | voice_level_db | -30.03 | -30.04 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_0.25 | oct1 41.2 Hz | leak_dbfs | -93.35 | -102.55 | -9.20 | info |  |
| oct_13_0.25 | oct1 55 Hz | voice_level_db | -30.02 | -30.04 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_13_0.25 | oct1 55 Hz | leak_dbfs | -97.29 | -111.26 | -13.97 | info |  |
| oct_13_0.25 | oct1 61.74 Hz | voice_level_db | -30.03 | -30.04 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_0.25 | oct1 61.74 Hz | leak_dbfs | -90.97 | -111.68 | -20.71 | info |  |
| oct_13_0.25 | oct1 73.42 Hz | voice_level_db | -30.03 | -30.04 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_0.25 | oct1 73.42 Hz | leak_dbfs | -95.02 | -116.76 | -21.74 | info |  |
| oct_13_0.25 | oct1 82.41 Hz | voice_level_db | -30.04 | -30.04 | 0.00 | |Δ|≤0.5 | pass |
| oct_13_0.25 | oct1 82.41 Hz | leak_dbfs | -93.08 | -119.16 | -26.07 | info |  |
| oct_13_0.25 | oct1 110 Hz | voice_level_db | -30.03 | -30.04 | -0.02 | |Δ|≤0.5 | pass |
| oct_13_0.25 | oct1 110 Hz | leak_dbfs | -90.35 | -126.19 | -35.84 | info |  |
| oct_13_0.25 | oct1 147 Hz | voice_level_db | -30.03 | -30.04 | -0.02 | |Δ|≤0.5 | pass |
| oct_13_0.25 | oct1 147 Hz | leak_dbfs | -114.31 | -136.64 | -22.33 | info |  |
| oct_13_0.25 | oct1 220 Hz | voice_level_db | -30.05 | -30.04 | 0.00 | |Δ|≤0.5 | pass |
| oct_13_0.25 | oct1 220 Hz | leak_dbfs | -101.04 | -143.57 | -42.53 | info |  |
| oct_13_0.25 | oct1 440 Hz | voice_level_db | -30.03 | -30.04 | -0.01 | |Δ|≤0.5 | pass |
| oct_13_0.25 | oct1 440 Hz | leak_dbfs | -130.01 | -142.63 | -12.62 | info |  |
| oct_13_0.25 | oct1 880 Hz | voice_level_db | -30.04 | -30.04 | -0.00 | |Δ|≤0.5 | pass |
| oct_13_0.25 | oct1 880 Hz | leak_dbfs | -140.51 | -139.24 | 1.27 | info |  |
| oct_13_0.25 | oct1 1760 Hz | voice_level_db | -30.08 | -30.04 | 0.04 | |Δ|≤0.5 | pass |
| oct_13_0.25 | oct1 1760 Hz | leak_dbfs | -164.69 | -177.88 | -13.19 | info |  |
| oct_13_0.25 | oct1 3520 Hz | voice_level_db | -30.22 | -30.05 | 0.17 | |Δ|≤0.5 | pass |
| oct_13_0.25 | oct1 3520 Hz | leak_dbfs | -186.39 | -135.42 | 50.98 | info |  |
| oct_13_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_13_0.5 | L | level_delta_db | -28.95 | -28.80 | 0.15 | info |  |
| oct_13_0.5 | oct1 41.2 Hz | voice_level_db | -24.01 | -24.02 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_0.5 | oct1 41.2 Hz | leak_dbfs | -87.33 | -96.53 | -9.20 | info |  |
| oct_13_0.5 | oct1 55 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_13_0.5 | oct1 55 Hz | leak_dbfs | -91.27 | -105.24 | -13.97 | info |  |
| oct_13_0.5 | oct1 61.74 Hz | voice_level_db | -24.01 | -24.02 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_0.5 | oct1 61.74 Hz | leak_dbfs | -84.95 | -105.66 | -20.71 | info |  |
| oct_13_0.5 | oct1 73.42 Hz | voice_level_db | -24.01 | -24.02 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_0.5 | oct1 73.42 Hz | leak_dbfs | -89.00 | -110.74 | -21.74 | info |  |
| oct_13_0.5 | oct1 82.41 Hz | voice_level_db | -24.02 | -24.02 | 0.00 | |Δ|≤0.5 | pass |
| oct_13_0.5 | oct1 82.41 Hz | leak_dbfs | -87.06 | -113.13 | -26.07 | info |  |
| oct_13_0.5 | oct1 110 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 | pass |
| oct_13_0.5 | oct1 110 Hz | leak_dbfs | -84.33 | -120.17 | -35.84 | info |  |
| oct_13_0.5 | oct1 147 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 | pass |
| oct_13_0.5 | oct1 147 Hz | leak_dbfs | -108.29 | -130.62 | -22.33 | info |  |
| oct_13_0.5 | oct1 220 Hz | voice_level_db | -24.03 | -24.02 | 0.00 | |Δ|≤0.5 | pass |
| oct_13_0.5 | oct1 220 Hz | leak_dbfs | -95.01 | -137.55 | -42.53 | info |  |
| oct_13_0.5 | oct1 440 Hz | voice_level_db | -24.01 | -24.02 | -0.01 | |Δ|≤0.5 | pass |
| oct_13_0.5 | oct1 440 Hz | leak_dbfs | -123.99 | -136.61 | -12.62 | info |  |
| oct_13_0.5 | oct1 880 Hz | voice_level_db | -24.02 | -24.02 | -0.00 | |Δ|≤0.5 | pass |
| oct_13_0.5 | oct1 880 Hz | leak_dbfs | -134.48 | -133.22 | 1.26 | info |  |
| oct_13_0.5 | oct1 1760 Hz | voice_level_db | -24.06 | -24.02 | 0.04 | |Δ|≤0.5 | pass |
| oct_13_0.5 | oct1 1760 Hz | leak_dbfs | -158.74 | -171.86 | -13.12 | info |  |
| oct_13_0.5 | oct1 3520 Hz | voice_level_db | -24.20 | -24.03 | 0.17 | |Δ|≤0.5 | pass |
| oct_13_0.5 | oct1 3520 Hz | leak_dbfs | -180.46 | -129.39 | 51.06 | info |  |
| oct_13_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_13_0.75 | L | level_delta_db | -25.43 | -25.28 | 0.15 | info |  |
| oct_13_0.75 | oct1 41.2 Hz | voice_level_db | -20.49 | -20.50 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_0.75 | oct1 41.2 Hz | leak_dbfs | -83.81 | -93.01 | -9.20 | info |  |
| oct_13_0.75 | oct1 55 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_13_0.75 | oct1 55 Hz | leak_dbfs | -87.75 | -101.72 | -13.97 | info |  |
| oct_13_0.75 | oct1 61.74 Hz | voice_level_db | -20.49 | -20.50 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_0.75 | oct1 61.74 Hz | leak_dbfs | -81.43 | -102.13 | -20.71 | info |  |
| oct_13_0.75 | oct1 73.42 Hz | voice_level_db | -20.49 | -20.50 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_0.75 | oct1 73.42 Hz | leak_dbfs | -85.47 | -107.22 | -21.74 | info |  |
| oct_13_0.75 | oct1 82.41 Hz | voice_level_db | -20.50 | -20.50 | 0.00 | |Δ|≤0.5 | pass |
| oct_13_0.75 | oct1 82.41 Hz | leak_dbfs | -83.54 | -109.61 | -26.07 | info |  |
| oct_13_0.75 | oct1 110 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 | pass |
| oct_13_0.75 | oct1 110 Hz | leak_dbfs | -80.81 | -116.65 | -35.84 | info |  |
| oct_13_0.75 | oct1 147 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 | pass |
| oct_13_0.75 | oct1 147 Hz | leak_dbfs | -104.77 | -127.10 | -22.33 | info |  |
| oct_13_0.75 | oct1 220 Hz | voice_level_db | -20.50 | -20.50 | 0.00 | |Δ|≤0.5 | pass |
| oct_13_0.75 | oct1 220 Hz | leak_dbfs | -91.49 | -134.03 | -42.53 | info |  |
| oct_13_0.75 | oct1 440 Hz | voice_level_db | -20.49 | -20.50 | -0.01 | |Δ|≤0.5 | pass |
| oct_13_0.75 | oct1 440 Hz | leak_dbfs | -120.47 | -133.08 | -12.62 | info |  |
| oct_13_0.75 | oct1 880 Hz | voice_level_db | -20.50 | -20.50 | -0.00 | |Δ|≤0.5 | pass |
| oct_13_0.75 | oct1 880 Hz | leak_dbfs | -130.95 | -129.70 | 1.26 | info |  |
| oct_13_0.75 | oct1 1760 Hz | voice_level_db | -20.54 | -20.50 | 0.04 | |Δ|≤0.5 | pass |
| oct_13_0.75 | oct1 1760 Hz | leak_dbfs | -155.17 | -168.31 | -13.14 | info |  |
| oct_13_0.75 | oct1 3520 Hz | voice_level_db | -20.68 | -20.50 | 0.17 | |Δ|≤0.5 | pass |
| oct_13_0.75 | oct1 3520 Hz | leak_dbfs | -174.35 | -125.87 | 48.47 | info |  |
| oct_13_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_13_1 | L | level_delta_db | -22.93 | -22.78 | 0.15 | info |  |
| oct_13_1 | oct1 41.2 Hz | voice_level_db | -17.99 | -18.00 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_1 | oct1 41.2 Hz | leak_dbfs | -81.31 | -90.51 | -9.20 | info |  |
| oct_13_1 | oct1 55 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_13_1 | oct1 55 Hz | leak_dbfs | -85.25 | -99.22 | -13.97 | info |  |
| oct_13_1 | oct1 61.74 Hz | voice_level_db | -17.99 | -18.00 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_1 | oct1 61.74 Hz | leak_dbfs | -78.93 | -99.64 | -20.71 | info |  |
| oct_13_1 | oct1 73.42 Hz | voice_level_db | -17.99 | -18.00 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_13_1 | oct1 73.42 Hz | leak_dbfs | -82.97 | -104.72 | -21.74 | info |  |
| oct_13_1 | oct1 82.41 Hz | voice_level_db | -18.00 | -18.00 | 0.00 | |Δ|≤0.5 | pass |
| oct_13_1 | oct1 82.41 Hz | leak_dbfs | -81.04 | -107.11 | -26.07 | info |  |
| oct_13_1 | oct1 110 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 | pass |
| oct_13_1 | oct1 110 Hz | leak_dbfs | -78.31 | -114.15 | -35.84 | info |  |
| oct_13_1 | oct1 147 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 | pass |
| oct_13_1 | oct1 147 Hz | leak_dbfs | -102.27 | -124.60 | -22.33 | info |  |
| oct_13_1 | oct1 220 Hz | voice_level_db | -18.00 | -18.00 | 0.00 | |Δ|≤0.5 | pass |
| oct_13_1 | oct1 220 Hz | leak_dbfs | -88.99 | -131.53 | -42.53 | info |  |
| oct_13_1 | oct1 440 Hz | voice_level_db | -17.99 | -18.00 | -0.01 | |Δ|≤0.5 | pass |
| oct_13_1 | oct1 440 Hz | leak_dbfs | -117.97 | -130.59 | -12.62 | info |  |
| oct_13_1 | oct1 880 Hz | voice_level_db | -18.00 | -18.00 | -0.00 | |Δ|≤0.5 | pass |
| oct_13_1 | oct1 880 Hz | leak_dbfs | -128.47 | -127.20 | 1.27 | info |  |
| oct_13_1 | oct1 1760 Hz | voice_level_db | -18.04 | -18.00 | 0.04 | |Δ|≤0.5 | pass |
| oct_13_1 | oct1 1760 Hz | leak_dbfs | -152.68 | -165.84 | -13.16 | info |  |
| oct_13_1 | oct1 3520 Hz | voice_level_db | -18.18 | -18.01 | 0.17 | |Δ|≤0.5 | pass |
| oct_13_1 | oct1 3520 Hz | leak_dbfs | -173.96 | -123.37 | 50.58 | info |  |
| oct_14_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_14_0.25 | L | level_delta_db | -34.98 | -34.84 | 0.14 | info |  |
| oct_14_0.25 | oct2 41.2 Hz | voice_level_db | -30.03 | -30.04 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_0.25 | oct2 41.2 Hz | leak_dbfs | -97.25 | -102.60 | -5.35 | info |  |
| oct_14_0.25 | oct2 55 Hz | voice_level_db | -30.03 | -30.04 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_14_0.25 | oct2 55 Hz | leak_dbfs | -101.41 | -110.95 | -9.53 | info |  |
| oct_14_0.25 | oct2 61.74 Hz | voice_level_db | -30.03 | -30.04 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_0.25 | oct2 61.74 Hz | leak_dbfs | -91.91 | -111.61 | -19.70 | info |  |
| oct_14_0.25 | oct2 73.42 Hz | voice_level_db | -30.03 | -30.04 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_0.25 | oct2 73.42 Hz | leak_dbfs | -91.39 | -116.87 | -25.48 | info |  |
| oct_14_0.25 | oct2 82.41 Hz | voice_level_db | -30.06 | -30.04 | 0.02 | |Δ|≤0.5 | pass |
| oct_14_0.25 | oct2 82.41 Hz | leak_dbfs | -89.52 | -119.50 | -29.97 | info |  |
| oct_14_0.25 | oct2 110 Hz | voice_level_db | -30.03 | -30.04 | -0.01 | |Δ|≤0.5 | pass |
| oct_14_0.25 | oct2 110 Hz | leak_dbfs | -100.58 | -125.72 | -25.14 | info |  |
| oct_14_0.25 | oct2 147 Hz | voice_level_db | -30.02 | -30.04 | -0.02 | |Δ|≤0.5 | pass |
| oct_14_0.25 | oct2 147 Hz | leak_dbfs | -109.79 | -132.79 | -23.00 | info |  |
| oct_14_0.25 | oct2 220 Hz | voice_level_db | -30.07 | -30.04 | 0.03 | |Δ|≤0.5 | pass |
| oct_14_0.25 | oct2 220 Hz | leak_dbfs | -104.01 | -135.76 | -31.74 | info |  |
| oct_14_0.25 | oct2 440 Hz | voice_level_db | -30.03 | -30.04 | -0.01 | |Δ|≤0.5 | pass |
| oct_14_0.25 | oct2 440 Hz | leak_dbfs | -118.58 | -133.65 | -15.07 | info |  |
| oct_14_0.25 | oct2 880 Hz | voice_level_db | -30.04 | -30.04 | -0.00 | |Δ|≤0.5 | pass |
| oct_14_0.25 | oct2 880 Hz | leak_dbfs | -128.50 | -135.96 | -7.46 | info |  |
| oct_14_0.25 | oct2 1760 Hz | voice_level_db | -30.08 | -30.04 | 0.04 | |Δ|≤0.5 | pass |
| oct_14_0.25 | oct2 1760 Hz | leak_dbfs | -160.88 | -149.79 | 11.10 | info |  |
| oct_14_0.25 | oct2 3520 Hz | voice_level_db | -30.22 | -30.05 | 0.17 | |Δ|≤0.5 | pass |
| oct_14_0.25 | oct2 3520 Hz | leak_dbfs | -173.54 | -152.94 | 20.60 | info |  |
| oct_14_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_14_0.5 | L | level_delta_db | -28.96 | -28.81 | 0.14 | info |  |
| oct_14_0.5 | oct2 41.2 Hz | voice_level_db | -24.01 | -24.02 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_0.5 | oct2 41.2 Hz | leak_dbfs | -91.23 | -96.58 | -5.35 | info |  |
| oct_14_0.5 | oct2 55 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_14_0.5 | oct2 55 Hz | leak_dbfs | -95.39 | -104.92 | -9.53 | info |  |
| oct_14_0.5 | oct2 61.74 Hz | voice_level_db | -24.01 | -24.02 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_0.5 | oct2 61.74 Hz | leak_dbfs | -85.89 | -105.58 | -19.70 | info |  |
| oct_14_0.5 | oct2 73.42 Hz | voice_level_db | -24.01 | -24.02 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_0.5 | oct2 73.42 Hz | leak_dbfs | -85.37 | -110.85 | -25.48 | info |  |
| oct_14_0.5 | oct2 82.41 Hz | voice_level_db | -24.04 | -24.02 | 0.02 | |Δ|≤0.5 | pass |
| oct_14_0.5 | oct2 82.41 Hz | leak_dbfs | -83.50 | -113.47 | -29.97 | info |  |
| oct_14_0.5 | oct2 110 Hz | voice_level_db | -24.01 | -24.02 | -0.01 | |Δ|≤0.5 | pass |
| oct_14_0.5 | oct2 110 Hz | leak_dbfs | -94.56 | -119.70 | -25.14 | info |  |
| oct_14_0.5 | oct2 147 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 | pass |
| oct_14_0.5 | oct2 147 Hz | leak_dbfs | -103.77 | -126.77 | -23.00 | info |  |
| oct_14_0.5 | oct2 220 Hz | voice_level_db | -24.05 | -24.02 | 0.03 | |Δ|≤0.5 | pass |
| oct_14_0.5 | oct2 220 Hz | leak_dbfs | -97.99 | -129.74 | -31.74 | info |  |
| oct_14_0.5 | oct2 440 Hz | voice_level_db | -24.01 | -24.02 | -0.01 | |Δ|≤0.5 | pass |
| oct_14_0.5 | oct2 440 Hz | leak_dbfs | -112.56 | -127.63 | -15.07 | info |  |
| oct_14_0.5 | oct2 880 Hz | voice_level_db | -24.02 | -24.02 | -0.00 | |Δ|≤0.5 | pass |
| oct_14_0.5 | oct2 880 Hz | leak_dbfs | -122.48 | -129.94 | -7.46 | info |  |
| oct_14_0.5 | oct2 1760 Hz | voice_level_db | -24.06 | -24.02 | 0.04 | |Δ|≤0.5 | pass |
| oct_14_0.5 | oct2 1760 Hz | leak_dbfs | -155.02 | -143.77 | 11.25 | info |  |
| oct_14_0.5 | oct2 3520 Hz | voice_level_db | -24.20 | -24.03 | 0.17 | |Δ|≤0.5 | pass |
| oct_14_0.5 | oct2 3520 Hz | leak_dbfs | -168.60 | -146.92 | 21.68 | info |  |
| oct_14_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_14_0.75 | L | level_delta_db | -25.44 | -25.29 | 0.14 | info |  |
| oct_14_0.75 | oct2 41.2 Hz | voice_level_db | -20.49 | -20.50 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_0.75 | oct2 41.2 Hz | leak_dbfs | -87.71 | -93.06 | -5.35 | info |  |
| oct_14_0.75 | oct2 55 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_14_0.75 | oct2 55 Hz | leak_dbfs | -91.87 | -101.40 | -9.53 | info |  |
| oct_14_0.75 | oct2 61.74 Hz | voice_level_db | -20.49 | -20.50 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_0.75 | oct2 61.74 Hz | leak_dbfs | -82.37 | -102.06 | -19.70 | info |  |
| oct_14_0.75 | oct2 73.42 Hz | voice_level_db | -20.48 | -20.50 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_0.75 | oct2 73.42 Hz | leak_dbfs | -81.85 | -107.33 | -25.48 | info |  |
| oct_14_0.75 | oct2 82.41 Hz | voice_level_db | -20.52 | -20.50 | 0.02 | |Δ|≤0.5 | pass |
| oct_14_0.75 | oct2 82.41 Hz | leak_dbfs | -79.98 | -109.95 | -29.97 | info |  |
| oct_14_0.75 | oct2 110 Hz | voice_level_db | -20.49 | -20.50 | -0.01 | |Δ|≤0.5 | pass |
| oct_14_0.75 | oct2 110 Hz | leak_dbfs | -91.04 | -116.18 | -25.14 | info |  |
| oct_14_0.75 | oct2 147 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 | pass |
| oct_14_0.75 | oct2 147 Hz | leak_dbfs | -100.25 | -123.25 | -23.00 | info |  |
| oct_14_0.75 | oct2 220 Hz | voice_level_db | -20.53 | -20.50 | 0.03 | |Δ|≤0.5 | pass |
| oct_14_0.75 | oct2 220 Hz | leak_dbfs | -94.47 | -126.21 | -31.74 | info |  |
| oct_14_0.75 | oct2 440 Hz | voice_level_db | -20.49 | -20.50 | -0.01 | |Δ|≤0.5 | pass |
| oct_14_0.75 | oct2 440 Hz | leak_dbfs | -109.04 | -124.10 | -15.07 | info |  |
| oct_14_0.75 | oct2 880 Hz | voice_level_db | -20.49 | -20.50 | -0.00 | |Δ|≤0.5 | pass |
| oct_14_0.75 | oct2 880 Hz | leak_dbfs | -118.96 | -126.42 | -7.46 | info |  |
| oct_14_0.75 | oct2 1760 Hz | voice_level_db | -20.53 | -20.50 | 0.04 | |Δ|≤0.5 | pass |
| oct_14_0.75 | oct2 1760 Hz | leak_dbfs | -151.46 | -140.25 | 11.22 | info |  |
| oct_14_0.75 | oct2 3520 Hz | voice_level_db | -20.68 | -20.51 | 0.17 | |Δ|≤0.5 | pass |
| oct_14_0.75 | oct2 3520 Hz | leak_dbfs | -165.05 | -143.40 | 21.66 | info |  |
| oct_14_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_14_1 | L | level_delta_db | -22.94 | -22.79 | 0.14 | info |  |
| oct_14_1 | oct2 41.2 Hz | voice_level_db | -17.99 | -18.00 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_1 | oct2 41.2 Hz | leak_dbfs | -85.21 | -90.56 | -5.35 | info |  |
| oct_14_1 | oct2 55 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_14_1 | oct2 55 Hz | leak_dbfs | -89.37 | -98.90 | -9.53 | info |  |
| oct_14_1 | oct2 61.74 Hz | voice_level_db | -17.99 | -18.00 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_1 | oct2 61.74 Hz | leak_dbfs | -79.87 | -99.56 | -19.70 | info |  |
| oct_14_1 | oct2 73.42 Hz | voice_level_db | -17.99 | -18.00 | -0.01 | |Δ|≤0.5 (info) |  |
| oct_14_1 | oct2 73.42 Hz | leak_dbfs | -79.35 | -104.83 | -25.48 | info |  |
| oct_14_1 | oct2 82.41 Hz | voice_level_db | -18.02 | -18.00 | 0.02 | |Δ|≤0.5 | pass |
| oct_14_1 | oct2 82.41 Hz | leak_dbfs | -77.48 | -107.45 | -29.97 | info |  |
| oct_14_1 | oct2 110 Hz | voice_level_db | -17.99 | -18.00 | -0.01 | |Δ|≤0.5 | pass |
| oct_14_1 | oct2 110 Hz | leak_dbfs | -88.54 | -113.68 | -25.14 | info |  |
| oct_14_1 | oct2 147 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 | pass |
| oct_14_1 | oct2 147 Hz | leak_dbfs | -97.75 | -120.75 | -23.00 | info |  |
| oct_14_1 | oct2 220 Hz | voice_level_db | -18.03 | -18.00 | 0.03 | |Δ|≤0.5 | pass |
| oct_14_1 | oct2 220 Hz | leak_dbfs | -91.97 | -123.72 | -31.74 | info |  |
| oct_14_1 | oct2 440 Hz | voice_level_db | -17.99 | -18.00 | -0.01 | |Δ|≤0.5 | pass |
| oct_14_1 | oct2 440 Hz | leak_dbfs | -106.54 | -121.61 | -15.07 | info |  |
| oct_14_1 | oct2 880 Hz | voice_level_db | -18.00 | -18.00 | -0.00 | |Δ|≤0.5 | pass |
| oct_14_1 | oct2 880 Hz | leak_dbfs | -116.46 | -123.92 | -7.46 | info |  |
| oct_14_1 | oct2 1760 Hz | voice_level_db | -18.03 | -18.00 | 0.04 | |Δ|≤0.5 | pass |
| oct_14_1 | oct2 1760 Hz | leak_dbfs | -148.88 | -137.75 | 11.14 | info |  |
| oct_14_1 | oct2 3520 Hz | voice_level_db | -18.18 | -18.01 | 0.17 | |Δ|≤0.5 | pass |
| oct_14_1 | oct2 3520 Hz | leak_dbfs | -162.08 | -140.90 | 21.19 | info |  |
| oct_15_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_15_0.25 | L | level_delta_db | -34.98 | -34.83 | 0.15 | info |  |
| oct_15_0.25 | direct 41.2 Hz | voice_level_db | -30.02 | -30.04 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.25 | direct 41.2 Hz | leak_dbfs | -119.03 | -119.14 | -0.11 | info |  |
| oct_15_0.25 | direct 55 Hz | voice_level_db | -30.02 | -30.04 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.25 | direct 55 Hz | leak_dbfs | -126.00 | -126.12 | -0.12 | info |  |
| oct_15_0.25 | direct 61.74 Hz | voice_level_db | -30.02 | -30.04 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.25 | direct 61.74 Hz | leak_dbfs | -137.42 | -136.82 | 0.61 | info |  |
| oct_15_0.25 | direct 73.42 Hz | voice_level_db | -30.02 | -30.04 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.25 | direct 73.42 Hz | leak_dbfs | -135.73 | -135.85 | -0.12 | info |  |
| oct_15_0.25 | direct 82.41 Hz | voice_level_db | -30.02 | -30.04 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.25 | direct 82.41 Hz | leak_dbfs | -141.65 | -141.05 | 0.60 | info |  |
| oct_15_0.25 | direct 110 Hz | voice_level_db | -30.02 | -30.04 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.25 | direct 110 Hz | leak_dbfs | -153.25 | -154.98 | -1.73 | info |  |
| oct_15_0.25 | direct 147 Hz | voice_level_db | -30.02 | -30.04 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.25 | direct 147 Hz | leak_dbfs | -151.81 | -151.78 | 0.03 | info |  |
| oct_15_0.25 | direct 220 Hz | voice_level_db | -30.02 | -30.04 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.25 | direct 220 Hz | leak_dbfs | -206.33 | -204.43 | 1.90 | info |  |
| oct_15_0.25 | direct 440 Hz | voice_level_db | -30.03 | -30.04 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.25 | direct 440 Hz | leak_dbfs | -218.37 | -218.26 | 0.11 | info |  |
| oct_15_0.25 | direct 880 Hz | voice_level_db | -30.03 | -30.04 | -0.01 | |Δ|≤0.5 | pass |
| oct_15_0.25 | direct 880 Hz | leak_dbfs | -230.41 | -229.98 | 0.43 | info |  |
| oct_15_0.25 | direct 1760 Hz | voice_level_db | -30.05 | -30.04 | 0.01 | |Δ|≤0.5 | pass |
| oct_15_0.25 | direct 1760 Hz | leak_dbfs | -240.00 | -240.00 | 0.00 | info |  |
| oct_15_0.25 | direct 3520 Hz | voice_level_db | -30.11 | -30.04 | 0.07 | |Δ|≤0.5 | pass |
| oct_15_0.25 | direct 3520 Hz | leak_dbfs | -240.00 | -240.00 | 0.00 | info |  |
| oct_15_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_15_0.5 | L | level_delta_db | -28.96 | -28.81 | 0.15 | info |  |
| oct_15_0.5 | direct 41.2 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.5 | direct 41.2 Hz | leak_dbfs | -113.02 | -113.12 | -0.10 | info |  |
| oct_15_0.5 | direct 55 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.5 | direct 55 Hz | leak_dbfs | -119.98 | -120.10 | -0.12 | info |  |
| oct_15_0.5 | direct 61.74 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.5 | direct 61.74 Hz | leak_dbfs | -131.41 | -130.80 | 0.61 | info |  |
| oct_15_0.5 | direct 73.42 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.5 | direct 73.42 Hz | leak_dbfs | -129.70 | -129.83 | -0.13 | info |  |
| oct_15_0.5 | direct 82.41 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.5 | direct 82.41 Hz | leak_dbfs | -135.60 | -135.03 | 0.57 | info |  |
| oct_15_0.5 | direct 110 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.5 | direct 110 Hz | leak_dbfs | -147.24 | -148.96 | -1.72 | info |  |
| oct_15_0.5 | direct 147 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.5 | direct 147 Hz | leak_dbfs | -145.81 | -145.76 | 0.05 | info |  |
| oct_15_0.5 | direct 220 Hz | voice_level_db | -24.00 | -24.02 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.5 | direct 220 Hz | leak_dbfs | -200.31 | -198.41 | 1.90 | info |  |
| oct_15_0.5 | direct 440 Hz | voice_level_db | -24.01 | -24.02 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.5 | direct 440 Hz | leak_dbfs | -212.35 | -212.24 | 0.11 | info |  |
| oct_15_0.5 | direct 880 Hz | voice_level_db | -24.01 | -24.02 | -0.01 | |Δ|≤0.5 | pass |
| oct_15_0.5 | direct 880 Hz | leak_dbfs | -224.39 | -223.96 | 0.43 | info |  |
| oct_15_0.5 | direct 1760 Hz | voice_level_db | -24.03 | -24.02 | 0.01 | |Δ|≤0.5 | pass |
| oct_15_0.5 | direct 1760 Hz | leak_dbfs | -236.42 | -235.15 | 1.28 | info |  |
| oct_15_0.5 | direct 3520 Hz | voice_level_db | -24.09 | -24.02 | 0.07 | |Δ|≤0.5 | pass |
| oct_15_0.5 | direct 3520 Hz | leak_dbfs | -240.00 | -240.00 | 0.00 | info |  |
| oct_15_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_15_0.75 | L | level_delta_db | -25.44 | -25.29 | 0.15 | info |  |
| oct_15_0.75 | direct 41.2 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.75 | direct 41.2 Hz | leak_dbfs | -109.49 | -109.60 | -0.10 | info |  |
| oct_15_0.75 | direct 55 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.75 | direct 55 Hz | leak_dbfs | -116.46 | -116.58 | -0.12 | info |  |
| oct_15_0.75 | direct 61.74 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.75 | direct 61.74 Hz | leak_dbfs | -127.89 | -127.28 | 0.61 | info |  |
| oct_15_0.75 | direct 73.42 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_0.75 | direct 73.42 Hz | leak_dbfs | -126.19 | -126.31 | -0.12 | info |  |
| oct_15_0.75 | direct 82.41 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.75 | direct 82.41 Hz | leak_dbfs | -132.08 | -131.51 | 0.57 | info |  |
| oct_15_0.75 | direct 110 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.75 | direct 110 Hz | leak_dbfs | -143.71 | -145.44 | -1.72 | info |  |
| oct_15_0.75 | direct 147 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.75 | direct 147 Hz | leak_dbfs | -142.30 | -142.24 | 0.06 | info |  |
| oct_15_0.75 | direct 220 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.75 | direct 220 Hz | leak_dbfs | -196.78 | -194.88 | 1.90 | info |  |
| oct_15_0.75 | direct 440 Hz | voice_level_db | -20.48 | -20.50 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_0.75 | direct 440 Hz | leak_dbfs | -208.83 | -208.72 | 0.11 | info |  |
| oct_15_0.75 | direct 880 Hz | voice_level_db | -20.49 | -20.50 | -0.01 | |Δ|≤0.5 | pass |
| oct_15_0.75 | direct 880 Hz | leak_dbfs | -220.87 | -220.44 | 0.43 | info |  |
| oct_15_0.75 | direct 1760 Hz | voice_level_db | -20.51 | -20.50 | 0.01 | |Δ|≤0.5 | pass |
| oct_15_0.75 | direct 1760 Hz | leak_dbfs | -232.90 | -231.62 | 1.28 | info |  |
| oct_15_0.75 | direct 3520 Hz | voice_level_db | -20.57 | -20.50 | 0.07 | |Δ|≤0.5 | pass |
| oct_15_0.75 | direct 3520 Hz | leak_dbfs | -240.00 | -240.00 | 0.00 | info |  |
| oct_15_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_15_1 | L | level_delta_db | -22.94 | -22.79 | 0.15 | info |  |
| oct_15_1 | direct 41.2 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_1 | direct 41.2 Hz | leak_dbfs | -107.00 | -107.10 | -0.10 | info |  |
| oct_15_1 | direct 55 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_1 | direct 55 Hz | leak_dbfs | -113.96 | -114.08 | -0.12 | info |  |
| oct_15_1 | direct 61.74 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_1 | direct 61.74 Hz | leak_dbfs | -125.40 | -124.78 | 0.62 | info |  |
| oct_15_1 | direct 73.42 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 (info) |  |
| oct_15_1 | direct 73.42 Hz | leak_dbfs | -123.68 | -123.81 | -0.12 | info |  |
| oct_15_1 | direct 82.41 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_1 | direct 82.41 Hz | leak_dbfs | -129.59 | -129.01 | 0.58 | info |  |
| oct_15_1 | direct 110 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_1 | direct 110 Hz | leak_dbfs | -141.21 | -142.94 | -1.72 | info |  |
| oct_15_1 | direct 147 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_1 | direct 147 Hz | leak_dbfs | -139.79 | -139.74 | 0.05 | info |  |
| oct_15_1 | direct 220 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_1 | direct 220 Hz | leak_dbfs | -194.29 | -192.38 | 1.90 | info |  |
| oct_15_1 | direct 440 Hz | voice_level_db | -17.98 | -18.00 | -0.02 | |Δ|≤0.5 | pass |
| oct_15_1 | direct 440 Hz | leak_dbfs | -206.33 | -206.22 | 0.11 | info |  |
| oct_15_1 | direct 880 Hz | voice_level_db | -17.99 | -18.00 | -0.01 | |Δ|≤0.5 | pass |
| oct_15_1 | direct 880 Hz | leak_dbfs | -218.37 | -217.94 | 0.43 | info |  |
| oct_15_1 | direct 1760 Hz | voice_level_db | -18.01 | -18.00 | 0.01 | |Δ|≤0.5 | pass |
| oct_15_1 | direct 1760 Hz | leak_dbfs | -230.40 | -229.13 | 1.28 | info |  |
| oct_15_1 | direct 3520 Hz | voice_level_db | -18.07 | -18.00 | 0.07 | |Δ|≤0.5 | pass |
| oct_15_1 | direct 3520 Hz | leak_dbfs | -240.00 | -240.00 | 0.00 | info |  |
| oct_mix_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_mix_A01 | L | level_delta_db | -38.17 | -37.92 | 0.26 | info |  |
| oct_mix_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_mix_A02 | L | level_delta_db | -32.46 | -32.31 | 0.15 | info |  |
| oct_mix_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_mix_A03 | L | level_delta_db | -31.25 | -31.12 | 0.13 | info |  |
| oct_mix_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_mix_A04 | L | level_delta_db | -39.59 | -39.48 | 0.10 | info |  |
| oct_mix_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_mix_A05 | L | level_delta_db | -46.68 | -46.68 | 0.00 | info |  |
| oct_mix_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| oct_mix_A06 | L | level_delta_db | -29.49 | -29.36 | 0.13 | info |  |
| oct_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
