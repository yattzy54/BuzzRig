# Регрессия WOW — pitch-final2-live-wow

Запуск 20261220-121335, backend `plugin`, бинарник `/private/tmp/claude-501/s/724825147025/scratchpad/bin2/buzzrig_render` (SHA-256 `af256cb23ec3c169…`).
Кейсов: 97 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 349 | pass |

## Агрегаты WOW по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 349 | pass |

## Кейсы WOW

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| wow_0_000 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_000 | L | level_delta_db | -24.43 | -24.04 | 0.39 | info |  |
| wow_0_000 | 110 Hz | shift_cents | -1202.12 | -0.32 | 1201.80 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_000 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 (info) |  |
| wow_0_000 | 220 Hz | shift_cents | -1201.14 | 0.17 | 1201.31 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_000 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_000 | 440 Hz | shift_cents | -1199.82 | 0.15 | 1199.97 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_000 | 440 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_005 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_005 | L | level_delta_db | -24.46 | -24.03 | 0.43 | info |  |
| wow_0_005 | 110 Hz | shift_cents | -1080.02 | -59.24 | 1020.78 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_005 | 110 Hz | seg_rms_db | -21.02 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_005 | 220 Hz | shift_cents | -1080.18 | -60.13 | 1020.05 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_005 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_005 | 440 Hz | shift_cents | -1079.93 | -59.93 | 1020.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_005 | 440 Hz | seg_rms_db | -21.06 | -21.03 | 0.03 | |Δ|≤1 (info) |  |
| wow_0_010 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_010 | L | level_delta_db | -24.46 | -24.03 | 0.43 | info |  |
| wow_0_010 | 110 Hz | shift_cents | -961.31 | -119.87 | 841.44 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_010 | 110 Hz | seg_rms_db | -21.04 | -21.02 | 0.01 | |Δ|≤1 (info) |  |
| wow_0_010 | 220 Hz | shift_cents | -960.36 | -119.87 | 840.48 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_010 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_010 | 440 Hz | shift_cents | -959.68 | -119.88 | 839.80 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_010 | 440 Hz | seg_rms_db | -21.02 | -21.02 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_015 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_015 | L | level_delta_db | -24.46 | -24.03 | 0.43 | info |  |
| wow_0_015 | 110 Hz | shift_cents | -839.56 | -180.61 | 658.95 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_015 | 110 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_015 | 220 Hz | shift_cents | -840.04 | -180.40 | 659.64 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_015 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_015 | 440 Hz | shift_cents | -839.86 | -179.81 | 660.05 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_015 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 (info) |  |
| wow_0_020 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_020 | L | level_delta_db | -24.46 | -24.03 | 0.42 | info |  |
| wow_0_020 | 110 Hz | shift_cents | -721.29 | -240.84 | 480.45 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_020 | 110 Hz | seg_rms_db | -21.02 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_020 | 220 Hz | shift_cents | -720.69 | -239.63 | 481.06 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_020 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_020 | 440 Hz | shift_cents | -719.88 | -240.21 | 479.67 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_020 | 440 Hz | seg_rms_db | -21.05 | -21.02 | 0.02 | |Δ|≤1 (info) |  |
| wow_0_025 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_025 | L | level_delta_db | -24.46 | -24.04 | 0.42 | info |  |
| wow_0_025 | 110 Hz | shift_cents | -600.73 | -300.54 | 300.20 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_025 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 (info) |  |
| wow_0_025 | 220 Hz | shift_cents | -600.18 | -299.70 | 300.48 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_025 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_025 | 440 Hz | shift_cents | -599.79 | -299.78 | 300.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_025 | 440 Hz | seg_rms_db | -21.01 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_030 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_030 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_0_030 | 110 Hz | shift_cents | -479.76 | -359.97 | 119.78 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_030 | 110 Hz | seg_rms_db | -21.03 | -21.02 | 0.00 | |Δ|≤1 (info) |  |
| wow_0_030 | 220 Hz | shift_cents | -480.55 | -360.01 | 120.54 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_030 | 220 Hz | seg_rms_db | -21.02 | -21.02 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_030 | 440 Hz | shift_cents | -480.20 | -360.01 | 120.19 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_030 | 440 Hz | seg_rms_db | -21.01 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_035 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_035 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_0_035 | 110 Hz | shift_cents | -360.01 | -419.64 | -59.62 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_035 | 110 Hz | seg_rms_db | -21.02 | -21.02 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_035 | 220 Hz | shift_cents | -360.25 | -420.19 | -59.95 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_035 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_035 | 440 Hz | shift_cents | -360.01 | -420.18 | -60.17 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_035 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_040 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_040 | L | level_delta_db | -24.47 | -24.03 | 0.44 | info |  |
| wow_0_040 | 110 Hz | shift_cents | -240.90 | -479.60 | -238.70 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_040 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 (info) |  |
| wow_0_040 | 220 Hz | shift_cents | -239.78 | -480.22 | -240.44 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_040 | 220 Hz | seg_rms_db | -21.02 | -21.02 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_040 | 440 Hz | shift_cents | -240.21 | -480.20 | -239.99 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_040 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_045 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_045 | L | level_delta_db | -24.46 | -24.03 | 0.42 | info |  |
| wow_0_045 | 110 Hz | shift_cents | -119.94 | -539.85 | -419.91 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_045 | 110 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_045 | 220 Hz | shift_cents | -120.03 | -540.07 | -420.05 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_045 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_045 | 440 Hz | shift_cents | -119.88 | -540.07 | -420.19 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_045 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_050 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_050 | L | level_delta_db | -24.48 | -24.03 | 0.45 | info |  |
| wow_0_050 | 110 Hz | shift_cents | -0.32 | -600.47 | -600.15 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_050 | 110 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_050 | 220 Hz | shift_cents | 0.17 | -599.75 | -599.92 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_050 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_050 | 440 Hz | shift_cents | 0.15 | -599.78 | -599.93 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_050 | 440 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_055 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_055 | L | level_delta_db | -24.45 | -24.04 | 0.42 | info |  |
| wow_0_055 | 110 Hz | shift_cents | 120.68 | -661.00 | -781.68 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_055 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 (info) |  |
| wow_0_055 | 220 Hz | shift_cents | 119.87 | -659.46 | -779.33 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_055 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_055 | 440 Hz | shift_cents | 119.97 | -660.18 | -780.15 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_055 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 (info) |  |
| wow_0_060 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_060 | L | level_delta_db | -24.46 | -24.03 | 0.43 | info |  |
| wow_0_060 | 110 Hz | shift_cents | 240.46 | -721.05 | -961.51 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_060 | 110 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_060 | 220 Hz | shift_cents | 240.07 | -720.22 | -960.30 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_060 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_060 | 440 Hz | shift_cents | 239.97 | -719.88 | -959.85 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_060 | 440 Hz | seg_rms_db | -21.05 | -21.03 | 0.03 | |Δ|≤1 (info) |  |
| wow_0_065 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_065 | L | level_delta_db | -24.47 | -24.03 | 0.44 | info |  |
| wow_0_065 | 110 Hz | shift_cents | 360.76 | -780.42 | -1141.18 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_065 | 110 Hz | seg_rms_db | -21.04 | -21.03 | 0.00 | |Δ|≤1 (info) |  |
| wow_0_065 | 220 Hz | shift_cents | 360.08 | -780.39 | -1140.47 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_065 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_065 | 440 Hz | shift_cents | 359.93 | -780.29 | -1140.22 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_065 | 440 Hz | seg_rms_db | -21.04 | -21.03 | 0.01 | |Δ|≤1 (info) |  |
| wow_0_070 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_070 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_0_070 | 110 Hz | shift_cents | 479.87 | -839.34 | -1319.21 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_070 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_070 | 220 Hz | shift_cents | 479.99 | -839.44 | -1319.43 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_070 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_070 | 440 Hz | shift_cents | 480.12 | -839.87 | -1319.98 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_070 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_075 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_075 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_0_075 | 110 Hz | shift_cents | 600.50 | -898.79 | -1499.28 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_075 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_075 | 220 Hz | shift_cents | 600.22 | -900.58 | -1500.80 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_075 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_075 | 440 Hz | shift_cents | 600.09 | -899.69 | -1499.78 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_075 | 440 Hz | seg_rms_db | -21.04 | -21.03 | 0.01 | |Δ|≤1 (info) |  |
| wow_0_080 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_080 | L | level_delta_db | -24.45 | -24.04 | 0.41 | info |  |
| wow_0_080 | 110 Hz | shift_cents | 720.05 | -960.72 | -1680.77 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_080 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_080 | 220 Hz | shift_cents | 719.09 | -959.60 | -1678.69 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_080 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_080 | 440 Hz | shift_cents | 719.90 | -959.69 | -1679.58 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_080 | 440 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_085 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_085 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_0_085 | 110 Hz | shift_cents | 840.26 | -1021.03 | -1861.28 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_085 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_085 | 220 Hz | shift_cents | 839.71 | -1020.64 | -1860.34 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_085 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_085 | 440 Hz | shift_cents | 839.99 | -1019.67 | -1859.65 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_085 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_090 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_090 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_0_090 | 110 Hz | shift_cents | 960.71 | -1079.20 | -2039.90 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_090 | 110 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_090 | 220 Hz | shift_cents | 959.71 | -1079.34 | -2039.05 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_090 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_090 | 440 Hz | shift_cents | 960.02 | -1079.94 | -2039.96 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_090 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 (info) |  |
| wow_0_095 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_095 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_0_095 | 110 Hz | shift_cents | 1080.42 | -1139.21 | -2219.63 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_095 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_095 | 220 Hz | shift_cents | 1079.90 | -1140.44 | -2220.34 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_095 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_095 | 440 Hz | shift_cents | 1080.09 | -1140.35 | -2220.44 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_095 | 440 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_100 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_100 | L | level_delta_db | -24.45 | -24.04 | 0.42 | info |  |
| wow_0_100 | 110 Hz | shift_cents | 1200.47 | -1201.37 | -2401.84 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_100 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_0_100 | 220 Hz | shift_cents | 1200.25 | -1200.31 | -2400.56 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_100 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_0_100 | 440 Hz | shift_cents | 1200.08 | -1199.83 | -2399.90 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_100 | 440 Hz | seg_rms_db | -21.04 | -21.03 | 0.01 | |Δ|≤1 (info) |  |
| wow_0_mix_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_mix_0 | L | level_delta_db | -24.48 | -24.04 | 0.44 | info |  |
| wow_0_mix_0 | 110 Hz | shift_cents | -0.32 | -0.32 | 0.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0 | 110 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_mix_0 | 220 Hz | shift_cents | 0.17 | 0.17 | 0.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_mix_0 | 440 Hz | shift_cents | 0.15 | 0.15 | -0.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0 | 440 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 (info) |  |
| wow_0_mix_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_mix_0.25 | L | level_delta_db | -23.50 | -26.08 | -2.58 | info |  |
| wow_0_mix_0.25 | 110 Hz | shift_cents | -0.32 | -0.32 | 0.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0.25 | 110 Hz | seg_rms_db | -20.03 | -23.08 | -3.05 | |Δ|≤1 (info) |  |
| wow_0_mix_0.25 | 220 Hz | shift_cents | 0.17 | 0.17 | -0.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0.25 | 220 Hz | seg_rms_db | -20.04 | -23.07 | -3.03 | |Δ|≤1 (info) |  |
| wow_0_mix_0.25 | 440 Hz | shift_cents | 0.15 | 0.15 | 0.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0.25 | 440 Hz | seg_rms_db | -20.05 | -23.07 | -3.02 | |Δ|≤1 (info) |  |
| wow_0_mix_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_mix_0.5 | L | level_delta_db | -21.45 | -27.05 | -5.60 | info |  |
| wow_0_mix_0.5 | 110 Hz | shift_cents | 600.50 | -898.78 | -1499.28 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0.5 | 110 Hz | seg_rms_db | -17.99 | -24.06 | -6.06 | |Δ|≤1 (info) |  |
| wow_0_mix_0.5 | 220 Hz | shift_cents | 0.17 | 0.17 | -0.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0.5 | 220 Hz | seg_rms_db | -18.00 | -24.04 | -6.04 | |Δ|≤1 (info) |  |
| wow_0_mix_0.5 | 440 Hz | shift_cents | 0.15 | 0.15 | 0.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0.5 | 440 Hz | seg_rms_db | -18.01 | -24.04 | -6.02 | |Δ|≤1 (info) |  |
| wow_0_mix_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_0_mix_0.75 | L | level_delta_db | -23.48 | -26.08 | -2.60 | info |  |
| wow_0_mix_0.75 | 110 Hz | shift_cents | 600.50 | -898.79 | -1499.28 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0.75 | 110 Hz | seg_rms_db | -20.04 | -23.08 | -3.04 | |Δ|≤1 (info) |  |
| wow_0_mix_0.75 | 220 Hz | shift_cents | 600.22 | -900.58 | -1500.80 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0.75 | 220 Hz | seg_rms_db | -20.05 | -23.07 | -3.03 | |Δ|≤1 (info) |  |
| wow_0_mix_0.75 | 440 Hz | shift_cents | 600.09 | -899.69 | -1499.78 | |cand|≤max(2,|ref|) (info) |  |
| wow_0_mix_0.75 | 440 Hz | seg_rms_db | -20.06 | -23.07 | -3.01 | |Δ|≤1 (info) |  |
| wow_1_000 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_000 | L | level_delta_db | -24.48 | -24.04 | 0.44 | info |  |
| wow_1_000 | 110 Hz (ном. +0.00 st) | shift_cents | -0.32 | -0.32 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_000 | 110 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_1_000 | 220 Hz (ном. +0.00 st) | shift_cents | 0.17 | 0.17 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_000 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_1_000 | 440 Hz (ном. +0.00 st) | shift_cents | 0.15 | 0.15 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_000 | 440 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_1_005 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_005 | L | level_delta_db | -24.46 | -24.03 | 0.43 | info |  |
| wow_1_005 | 110 Hz (ном. +0.60 st) | shift_cents | -0.44 | -0.44 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_005 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_1_005 | 220 Hz (ном. +0.60 st) | shift_cents | -0.46 | -0.35 | -0.11 | |cand|≤max(2,|ref|) | pass |
| wow_1_005 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_1_005 | 440 Hz (ном. +0.60 st) | shift_cents | 0.03 | 0.03 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_005 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_010 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_010 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_1_010 | 110 Hz (ном. +1.20 st) | shift_cents | 0.68 | 0.66 | -0.02 | |cand|≤max(2,|ref|) | pass |
| wow_1_010 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_1_010 | 220 Hz (ном. +1.20 st) | shift_cents | -0.13 | 0.06 | -0.07 | |cand|≤max(2,|ref|) | pass |
| wow_1_010 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_1_010 | 440 Hz (ном. +1.20 st) | shift_cents | -0.03 | -0.03 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_010 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_1_015 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_015 | L | level_delta_db | -24.46 | -24.03 | 0.43 | info |  |
| wow_1_015 | 110 Hz (ном. +1.80 st) | shift_cents | -0.54 | -0.64 | 0.10 | |cand|≤max(2,|ref|) | pass |
| wow_1_015 | 110 Hz | seg_rms_db | -21.01 | -21.02 | -0.01 | |Δ|≤1 | pass |
| wow_1_015 | 220 Hz (ном. +1.80 st) | shift_cents | 0.09 | 0.33 | 0.24 | |cand|≤max(2,|ref|) | pass |
| wow_1_015 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_015 | 440 Hz (ном. +1.80 st) | shift_cents | -0.15 | -0.15 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_015 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_020 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_020 | L | level_delta_db | -24.46 | -24.03 | 0.43 | info |  |
| wow_1_020 | 110 Hz (ном. +2.40 st) | shift_cents | 0.46 | 0.40 | -0.06 | |cand|≤max(2,|ref|) | pass |
| wow_1_020 | 110 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_1_020 | 220 Hz (ном. +2.40 st) | shift_cents | 0.07 | 0.32 | 0.24 | |cand|≤max(2,|ref|) | pass |
| wow_1_020 | 220 Hz | seg_rms_db | -21.02 | -21.02 | 0.00 | |Δ|≤1 | pass |
| wow_1_020 | 440 Hz (ном. +2.40 st) | shift_cents | -0.03 | -0.03 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_020 | 440 Hz | seg_rms_db | -21.05 | -21.02 | 0.03 | |Δ|≤1 | pass |
| wow_1_025 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_025 | L | level_delta_db | -24.45 | -24.04 | 0.42 | info |  |
| wow_1_025 | 110 Hz (ном. +3.00 st) | shift_cents | -0.52 | -0.58 | 0.06 | |cand|≤max(2,|ref|) | pass |
| wow_1_025 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_1_025 | 220 Hz (ном. +3.00 st) | shift_cents | 0.05 | 0.31 | 0.26 | |cand|≤max(2,|ref|) | pass |
| wow_1_025 | 220 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_1_025 | 440 Hz (ном. +3.00 st) | shift_cents | -0.12 | -0.12 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_025 | 440 Hz | seg_rms_db | -21.01 | -21.02 | -0.01 | |Δ|≤1 | pass |
| wow_1_030 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_030 | L | level_delta_db | -24.47 | -24.03 | 0.44 | info |  |
| wow_1_030 | 110 Hz (ном. +3.60 st) | shift_cents | 0.76 | 0.56 | -0.20 | |cand|≤max(2,|ref|) | pass |
| wow_1_030 | 110 Hz | seg_rms_db | -21.04 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_1_030 | 220 Hz (ном. +3.60 st) | shift_cents | 0.08 | 0.13 | 0.06 | |cand|≤max(2,|ref|) | pass |
| wow_1_030 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_1_030 | 440 Hz (ном. +3.60 st) | shift_cents | -0.07 | -0.07 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_030 | 440 Hz | seg_rms_db | -21.04 | -21.02 | 0.02 | |Δ|≤1 | pass |
| wow_1_035 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_035 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_1_035 | 110 Hz (ном. +4.20 st) | shift_cents | -0.26 | -0.39 | 0.14 | |cand|≤max(2,|ref|) | pass |
| wow_1_035 | 110 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_035 | 220 Hz (ном. +4.20 st) | shift_cents | -0.80 | -0.29 | -0.51 | |cand|≤max(2,|ref|) | pass |
| wow_1_035 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_1_035 | 440 Hz (ном. +4.20 st) | shift_cents | 0.09 | 0.09 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_035 | 440 Hz | seg_rms_db | -21.03 | -21.02 | 0.01 | |Δ|≤1 | pass |
| wow_1_040 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_040 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_1_040 | 110 Hz (ном. +4.80 st) | shift_cents | -0.13 | -0.22 | 0.10 | |cand|≤max(2,|ref|) | pass |
| wow_1_040 | 110 Hz | seg_rms_db | -21.03 | -21.02 | 0.01 | |Δ|≤1 | pass |
| wow_1_040 | 220 Hz (ном. +4.80 st) | shift_cents | -0.01 | 0.12 | 0.11 | |cand|≤max(2,|ref|) | pass |
| wow_1_040 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_040 | 440 Hz (ном. +4.80 st) | shift_cents | 0.12 | 0.11 | -0.01 | |cand|≤max(2,|ref|) | pass |
| wow_1_040 | 440 Hz | seg_rms_db | -21.02 | -21.02 | -0.01 | |Δ|≤1 | pass |
| wow_1_045 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_045 | L | level_delta_db | -24.45 | -24.03 | 0.41 | info |  |
| wow_1_045 | 110 Hz (ном. +5.40 st) | shift_cents | 0.66 | 0.54 | -0.12 | |cand|≤max(2,|ref|) | pass |
| wow_1_045 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_1_045 | 220 Hz (ном. +5.40 st) | shift_cents | 0.04 | -0.18 | 0.14 | |cand|≤max(2,|ref|) | pass |
| wow_1_045 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_045 | 440 Hz (ном. +5.40 st) | shift_cents | 0.10 | 0.10 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_045 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_050 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_050 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_1_050 | 110 Hz (ном. +6.00 st) | shift_cents | 0.50 | 0.25 | -0.24 | |cand|≤max(2,|ref|) | pass |
| wow_1_050 | 110 Hz | seg_rms_db | -21.03 | -21.02 | 0.00 | |Δ|≤1 | pass |
| wow_1_050 | 220 Hz (ном. +6.00 st) | shift_cents | 0.22 | 0.22 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_1_050 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_1_050 | 440 Hz (ном. +6.00 st) | shift_cents | 0.09 | 0.10 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_1_050 | 440 Hz | seg_rms_db | -21.04 | -21.02 | 0.01 | |Δ|≤1 | pass |
| wow_1_055 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_055 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_1_055 | 110 Hz (ном. +6.60 st) | shift_cents | 0.14 | -0.07 | -0.06 | |cand|≤max(2,|ref|) | pass |
| wow_1_055 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_1_055 | 220 Hz (ном. +6.60 st) | shift_cents | -0.36 | -0.07 | -0.29 | |cand|≤max(2,|ref|) | pass |
| wow_1_055 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_055 | 440 Hz (ном. +6.60 st) | shift_cents | -0.07 | -0.07 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_055 | 440 Hz | seg_rms_db | -21.03 | -21.02 | 0.01 | |Δ|≤1 | pass |
| wow_1_060 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_060 | L | level_delta_db | -24.45 | -24.03 | 0.41 | info |  |
| wow_1_060 | 110 Hz (ном. +7.20 st) | shift_cents | 0.05 | -0.22 | 0.16 | |cand|≤max(2,|ref|) | pass |
| wow_1_060 | 110 Hz | seg_rms_db | -21.03 | -21.02 | 0.01 | |Δ|≤1 | pass |
| wow_1_060 | 220 Hz (ном. +7.20 st) | shift_cents | -0.91 | -0.20 | -0.72 | |cand|≤max(2,|ref|) | pass |
| wow_1_060 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_060 | 440 Hz (ном. +7.20 st) | shift_cents | -0.10 | -0.11 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_1_060 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_1_065 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_065 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_1_065 | 110 Hz (ном. +7.80 st) | shift_cents | 0.05 | -0.19 | 0.15 | |cand|≤max(2,|ref|) | pass |
| wow_1_065 | 110 Hz | seg_rms_db | -21.02 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_1_065 | 220 Hz (ном. +7.80 st) | shift_cents | -0.83 | -0.18 | -0.65 | |cand|≤max(2,|ref|) | pass |
| wow_1_065 | 220 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_1_065 | 440 Hz (ном. +7.80 st) | shift_cents | -0.12 | -0.12 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_065 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_070 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_070 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_1_070 | 110 Hz (ном. +8.40 st) | shift_cents | 0.26 | -0.01 | -0.24 | |cand|≤max(2,|ref|) | pass |
| wow_1_070 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_1_070 | 220 Hz (ном. +8.40 st) | shift_cents | -0.29 | -0.01 | -0.28 | |cand|≤max(2,|ref|) | pass |
| wow_1_070 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_070 | 440 Hz (ном. +8.40 st) | shift_cents | -0.01 | -0.01 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_070 | 440 Hz | seg_rms_db | -21.02 | -21.02 | -0.01 | |Δ|≤1 | pass |
| wow_1_075 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_075 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_1_075 | 110 Hz (ном. +9.00 st) | shift_cents | 0.47 | 0.30 | -0.17 | |cand|≤max(2,|ref|) | pass |
| wow_1_075 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_1_075 | 220 Hz (ном. +9.00 st) | shift_cents | 0.35 | 0.22 | -0.13 | |cand|≤max(2,|ref|) | pass |
| wow_1_075 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_075 | 440 Hz (ном. +9.00 st) | shift_cents | -0.07 | -0.07 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_075 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_080 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_080 | L | level_delta_db | -24.45 | -24.03 | 0.41 | info |  |
| wow_1_080 | 110 Hz (ном. +9.60 st) | shift_cents | 0.71 | 0.37 | -0.34 | |cand|≤max(2,|ref|) | pass |
| wow_1_080 | 110 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_080 | 220 Hz (ном. +9.60 st) | shift_cents | -0.29 | -0.21 | -0.08 | |cand|≤max(2,|ref|) | pass |
| wow_1_080 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_080 | 440 Hz (ном. +9.60 st) | shift_cents | 0.02 | 0.01 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_080 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_1_085 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_085 | L | level_delta_db | -24.44 | -24.03 | 0.41 | info |  |
| wow_1_085 | 110 Hz (ном. +10.20 st) | shift_cents | -0.07 | -0.40 | 0.33 | |cand|≤max(2,|ref|) | pass |
| wow_1_085 | 110 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_085 | 220 Hz (ном. +10.20 st) | shift_cents | 0.21 | 0.19 | -0.02 | |cand|≤max(2,|ref|) | pass |
| wow_1_085 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_085 | 440 Hz (ном. +10.20 st) | shift_cents | -0.09 | -0.10 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_1_085 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_090 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_090 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_1_090 | 110 Hz (ном. +10.80 st) | shift_cents | 0.42 | 0.13 | -0.30 | |cand|≤max(2,|ref|) | pass |
| wow_1_090 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_090 | 220 Hz (ном. +10.80 st) | shift_cents | -0.10 | 0.12 | 0.02 | |cand|≤max(2,|ref|) | pass |
| wow_1_090 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_1_090 | 440 Hz (ном. +10.80 st) | shift_cents | 0.09 | 0.10 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_1_090 | 440 Hz | seg_rms_db | -21.03 | -21.02 | 0.00 | |Δ|≤1 | pass |
| wow_1_095 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_095 | L | level_delta_db | -24.46 | -24.03 | 0.43 | info |  |
| wow_1_095 | 110 Hz (ном. +11.40 st) | shift_cents | 0.14 | -0.13 | -0.02 | |cand|≤max(2,|ref|) | pass |
| wow_1_095 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_1_095 | 220 Hz (ном. +11.40 st) | shift_cents | -0.33 | 0.07 | -0.26 | |cand|≤max(2,|ref|) | pass |
| wow_1_095 | 220 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_1_095 | 440 Hz (ном. +11.40 st) | shift_cents | 0.07 | 0.06 | -0.01 | |cand|≤max(2,|ref|) | pass |
| wow_1_095 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_1_100 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_100 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_1_100 | 110 Hz (ном. +12.00 st) | shift_cents | 0.47 | 0.17 | -0.30 | |cand|≤max(2,|ref|) | pass |
| wow_1_100 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_1_100 | 220 Hz (ном. +12.00 st) | shift_cents | 0.25 | 0.15 | -0.09 | |cand|≤max(2,|ref|) | pass |
| wow_1_100 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_1_100 | 440 Hz (ном. +12.00 st) | shift_cents | 0.08 | 0.08 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_1_100 | 440 Hz | seg_rms_db | -21.04 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_1_mix_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_mix_0 | L | level_delta_db | -24.45 | -24.04 | 0.41 | info |  |
| wow_1_mix_0 | 110 Hz | shift_cents | 900.47 | -0.32 | -900.79 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 (info) |  |
| wow_1_mix_0 | 220 Hz | shift_cents | 900.35 | 0.17 | -900.18 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_1_mix_0 | 440 Hz | shift_cents | 899.93 | 0.15 | -899.78 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 (info) |  |
| wow_1_mix_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_mix_0.25 | L | level_delta_db | -24.45 | -26.08 | -1.63 | info |  |
| wow_1_mix_0.25 | 110 Hz | shift_cents | 900.47 | -0.32 | -900.79 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0.25 | 110 Hz | seg_rms_db | -21.03 | -23.07 | -2.04 | |Δ|≤1 (info) |  |
| wow_1_mix_0.25 | 220 Hz | shift_cents | 900.35 | 0.17 | -900.18 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0.25 | 220 Hz | seg_rms_db | -21.02 | -23.07 | -2.05 | |Δ|≤1 (info) |  |
| wow_1_mix_0.25 | 440 Hz | shift_cents | 899.93 | 0.15 | -899.78 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0.25 | 440 Hz | seg_rms_db | -21.02 | -23.07 | -2.05 | |Δ|≤1 (info) |  |
| wow_1_mix_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_mix_0.5 | L | level_delta_db | -24.45 | -27.04 | -2.59 | info |  |
| wow_1_mix_0.5 | 110 Hz | shift_cents | 900.47 | 900.30 | -0.17 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0.5 | 110 Hz | seg_rms_db | -21.03 | -24.04 | -3.00 | |Δ|≤1 (info) |  |
| wow_1_mix_0.5 | 220 Hz | shift_cents | 900.35 | 0.17 | -900.18 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0.5 | 220 Hz | seg_rms_db | -21.02 | -24.04 | -3.02 | |Δ|≤1 (info) |  |
| wow_1_mix_0.5 | 440 Hz | shift_cents | 899.93 | 0.15 | -899.78 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0.5 | 440 Hz | seg_rms_db | -21.02 | -24.04 | -3.02 | |Δ|≤1 (info) |  |
| wow_1_mix_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_1_mix_0.75 | L | level_delta_db | -24.45 | -26.07 | -1.62 | info |  |
| wow_1_mix_0.75 | 110 Hz | shift_cents | 900.47 | 900.30 | -0.17 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0.75 | 110 Hz | seg_rms_db | -21.03 | -23.07 | -2.04 | |Δ|≤1 (info) |  |
| wow_1_mix_0.75 | 220 Hz | shift_cents | 900.35 | 900.22 | -0.13 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0.75 | 220 Hz | seg_rms_db | -21.02 | -23.07 | -2.05 | |Δ|≤1 (info) |  |
| wow_1_mix_0.75 | 440 Hz | shift_cents | 899.93 | 899.93 | -0.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_1_mix_0.75 | 440 Hz | seg_rms_db | -21.02 | -23.07 | -2.05 | |Δ|≤1 (info) |  |
| wow_2_000 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_000 | L | level_delta_db | -24.48 | -24.04 | 0.44 | info |  |
| wow_2_000 | 110 Hz (ном. +0.00 st) | shift_cents | -0.32 | -0.32 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_000 | 110 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_2_000 | 220 Hz (ном. +0.00 st) | shift_cents | 0.17 | 0.17 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_000 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_2_000 | 440 Hz (ном. +0.00 st) | shift_cents | 0.15 | 0.15 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_000 | 440 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_2_005 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_005 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_2_005 | 110 Hz (ном. +1.20 st) | shift_cents | 0.68 | 0.66 | -0.02 | |cand|≤max(2,|ref|) | pass |
| wow_2_005 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_2_005 | 220 Hz (ном. +1.20 st) | shift_cents | -0.13 | 0.06 | -0.07 | |cand|≤max(2,|ref|) | pass |
| wow_2_005 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_2_005 | 440 Hz (ном. +1.20 st) | shift_cents | -0.03 | -0.03 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_005 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_2_010 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_010 | L | level_delta_db | -24.46 | -24.03 | 0.43 | info |  |
| wow_2_010 | 110 Hz (ном. +2.40 st) | shift_cents | 0.46 | 0.40 | -0.06 | |cand|≤max(2,|ref|) | pass |
| wow_2_010 | 110 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_2_010 | 220 Hz (ном. +2.40 st) | shift_cents | 0.07 | 0.32 | 0.24 | |cand|≤max(2,|ref|) | pass |
| wow_2_010 | 220 Hz | seg_rms_db | -21.02 | -21.02 | 0.00 | |Δ|≤1 | pass |
| wow_2_010 | 440 Hz (ном. +2.40 st) | shift_cents | -0.03 | -0.03 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_010 | 440 Hz | seg_rms_db | -21.05 | -21.02 | 0.03 | |Δ|≤1 | pass |
| wow_2_015 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_015 | L | level_delta_db | -24.47 | -24.03 | 0.44 | info |  |
| wow_2_015 | 110 Hz (ном. +3.60 st) | shift_cents | 0.76 | 0.56 | -0.20 | |cand|≤max(2,|ref|) | pass |
| wow_2_015 | 110 Hz | seg_rms_db | -21.04 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_2_015 | 220 Hz (ном. +3.60 st) | shift_cents | 0.08 | 0.13 | 0.06 | |cand|≤max(2,|ref|) | pass |
| wow_2_015 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_2_015 | 440 Hz (ном. +3.60 st) | shift_cents | -0.07 | -0.07 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_015 | 440 Hz | seg_rms_db | -21.04 | -21.02 | 0.02 | |Δ|≤1 | pass |
| wow_2_020 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_020 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_2_020 | 110 Hz (ном. +4.80 st) | shift_cents | -0.13 | -0.22 | 0.10 | |cand|≤max(2,|ref|) | pass |
| wow_2_020 | 110 Hz | seg_rms_db | -21.03 | -21.02 | 0.01 | |Δ|≤1 | pass |
| wow_2_020 | 220 Hz (ном. +4.80 st) | shift_cents | -0.01 | 0.12 | 0.11 | |cand|≤max(2,|ref|) | pass |
| wow_2_020 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_2_020 | 440 Hz (ном. +4.80 st) | shift_cents | 0.12 | 0.11 | -0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_020 | 440 Hz | seg_rms_db | -21.02 | -21.02 | -0.01 | |Δ|≤1 | pass |
| wow_2_025 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_025 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_2_025 | 110 Hz (ном. +6.00 st) | shift_cents | 0.50 | 0.25 | -0.24 | |cand|≤max(2,|ref|) | pass |
| wow_2_025 | 110 Hz | seg_rms_db | -21.03 | -21.02 | 0.00 | |Δ|≤1 | pass |
| wow_2_025 | 220 Hz (ном. +6.00 st) | shift_cents | 0.22 | 0.22 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_025 | 220 Hz | seg_rms_db | -21.01 | -21.03 | -0.02 | |Δ|≤1 | pass |
| wow_2_025 | 440 Hz (ном. +6.00 st) | shift_cents | 0.09 | 0.10 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_025 | 440 Hz | seg_rms_db | -21.04 | -21.02 | 0.01 | |Δ|≤1 | pass |
| wow_2_030 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_030 | L | level_delta_db | -24.45 | -24.03 | 0.41 | info |  |
| wow_2_030 | 110 Hz (ном. +7.20 st) | shift_cents | 0.05 | -0.22 | 0.16 | |cand|≤max(2,|ref|) | pass |
| wow_2_030 | 110 Hz | seg_rms_db | -21.03 | -21.02 | 0.01 | |Δ|≤1 | pass |
| wow_2_030 | 220 Hz (ном. +7.20 st) | shift_cents | -0.91 | -0.20 | -0.72 | |cand|≤max(2,|ref|) | pass |
| wow_2_030 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_2_030 | 440 Hz (ном. +7.20 st) | shift_cents | -0.10 | -0.11 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_030 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_035 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_035 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_2_035 | 110 Hz (ном. +8.40 st) | shift_cents | 0.26 | -0.01 | -0.24 | |cand|≤max(2,|ref|) | pass |
| wow_2_035 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_035 | 220 Hz (ном. +8.40 st) | shift_cents | -0.29 | -0.01 | -0.28 | |cand|≤max(2,|ref|) | pass |
| wow_2_035 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_2_035 | 440 Hz (ном. +8.40 st) | shift_cents | -0.01 | -0.01 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_035 | 440 Hz | seg_rms_db | -21.02 | -21.02 | -0.01 | |Δ|≤1 | pass |
| wow_2_040 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_040 | L | level_delta_db | -24.45 | -24.03 | 0.41 | info |  |
| wow_2_040 | 110 Hz (ном. +9.60 st) | shift_cents | 0.71 | 0.37 | -0.34 | |cand|≤max(2,|ref|) | pass |
| wow_2_040 | 110 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_2_040 | 220 Hz (ном. +9.60 st) | shift_cents | -0.29 | -0.21 | -0.08 | |cand|≤max(2,|ref|) | pass |
| wow_2_040 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_2_040 | 440 Hz (ном. +9.60 st) | shift_cents | 0.02 | 0.01 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_040 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_045 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_045 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_2_045 | 110 Hz (ном. +10.80 st) | shift_cents | 0.42 | 0.13 | -0.30 | |cand|≤max(2,|ref|) | pass |
| wow_2_045 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_2_045 | 220 Hz (ном. +10.80 st) | shift_cents | -0.10 | 0.12 | 0.02 | |cand|≤max(2,|ref|) | pass |
| wow_2_045 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_045 | 440 Hz (ном. +10.80 st) | shift_cents | 0.09 | 0.10 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_045 | 440 Hz | seg_rms_db | -21.03 | -21.02 | 0.00 | |Δ|≤1 | pass |
| wow_2_050 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_050 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_2_050 | 110 Hz (ном. +12.00 st) | shift_cents | 0.47 | 0.17 | -0.30 | |cand|≤max(2,|ref|) | pass |
| wow_2_050 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_050 | 220 Hz (ном. +12.00 st) | shift_cents | 0.25 | 0.15 | -0.09 | |cand|≤max(2,|ref|) | pass |
| wow_2_050 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_2_050 | 440 Hz (ном. +12.00 st) | shift_cents | 0.08 | 0.08 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_050 | 440 Hz | seg_rms_db | -21.04 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_2_055 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_055 | L | level_delta_db | -24.46 | -24.03 | 0.42 | info |  |
| wow_2_055 | 110 Hz (ном. +13.20 st) | shift_cents | 0.40 | 0.06 | -0.34 | |cand|≤max(2,|ref|) | pass |
| wow_2_055 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_055 | 220 Hz (ном. +13.20 st) | shift_cents | -0.31 | -0.03 | -0.28 | |cand|≤max(2,|ref|) | pass |
| wow_2_055 | 220 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_055 | 440 Hz (ном. +13.20 st) | shift_cents | -0.03 | -0.03 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_055 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_2_060 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_060 | L | level_delta_db | -24.44 | -24.03 | 0.41 | info |  |
| wow_2_060 | 110 Hz (ном. +14.40 st) | shift_cents | 0.65 | 0.32 | -0.34 | |cand|≤max(2,|ref|) | pass |
| wow_2_060 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_060 | 220 Hz (ном. +14.40 st) | shift_cents | -0.22 | -0.03 | -0.19 | |cand|≤max(2,|ref|) | pass |
| wow_2_060 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_2_060 | 440 Hz (ном. +14.40 st) | shift_cents | 0.00 | 0.02 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_060 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_2_065 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_065 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_2_065 | 110 Hz (ном. +15.60 st) | shift_cents | 0.50 | 0.13 | -0.36 | |cand|≤max(2,|ref|) | pass |
| wow_2_065 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_065 | 220 Hz (ном. +15.60 st) | shift_cents | -0.19 | -0.07 | -0.12 | |cand|≤max(2,|ref|) | pass |
| wow_2_065 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_065 | 440 Hz (ном. +15.60 st) | shift_cents | -0.07 | -0.06 | -0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_065 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_2_070 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_070 | L | level_delta_db | -24.45 | -24.03 | 0.41 | info |  |
| wow_2_070 | 110 Hz (ном. +16.80 st) | shift_cents | 0.49 | 0.12 | -0.37 | |cand|≤max(2,|ref|) | pass |
| wow_2_070 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_070 | 220 Hz (ном. +16.80 st) | shift_cents | 0.06 | 0.11 | 0.05 | |cand|≤max(2,|ref|) | pass |
| wow_2_070 | 220 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_070 | 440 Hz (ном. +16.80 st) | shift_cents | 0.06 | 0.07 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_070 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.01 | |Δ|≤1 | pass |
| wow_2_075 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_075 | L | level_delta_db | -24.45 | -24.03 | 0.41 | info |  |
| wow_2_075 | 110 Hz (ном. +18.00 st) | shift_cents | 0.68 | 0.22 | -0.45 | |cand|≤max(2,|ref|) | pass |
| wow_2_075 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_075 | 220 Hz (ном. +18.00 st) | shift_cents | 0.10 | 0.10 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_075 | 220 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_075 | 440 Hz (ном. +18.00 st) | shift_cents | -0.06 | -0.06 | -0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_075 | 440 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_080 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_080 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_2_080 | 110 Hz (ном. +19.20 st) | shift_cents | 0.24 | -0.20 | -0.05 | |cand|≤max(2,|ref|) | pass |
| wow_2_080 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_2_080 | 220 Hz (ном. +19.20 st) | shift_cents | -0.09 | -0.11 | 0.02 | |cand|≤max(2,|ref|) | pass |
| wow_2_080 | 220 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_080 | 440 Hz (ном. +19.20 st) | shift_cents | 0.06 | 0.06 | -0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_080 | 440 Hz | seg_rms_db | -21.02 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_085 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_085 | L | level_delta_db | -24.45 | -24.04 | 0.41 | info |  |
| wow_2_085 | 110 Hz (ном. +20.40 st) | shift_cents | 0.48 | -0.01 | -0.47 | |cand|≤max(2,|ref|) | pass |
| wow_2_085 | 110 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_085 | 220 Hz (ном. +20.40 st) | shift_cents | 0.03 | -0.01 | -0.02 | |cand|≤max(2,|ref|) | pass |
| wow_2_085 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_085 | 440 Hz (ном. +20.40 st) | shift_cents | -0.00 | -0.01 | 0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_085 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_090 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_090 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_2_090 | 110 Hz (ном. +21.60 st) | shift_cents | 0.26 | -0.21 | -0.05 | |cand|≤max(2,|ref|) | pass |
| wow_2_090 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_090 | 220 Hz (ном. +21.60 st) | shift_cents | -0.06 | 0.01 | -0.05 | |cand|≤max(2,|ref|) | pass |
| wow_2_090 | 220 Hz | seg_rms_db | -21.02 | -21.03 | -0.00 | |Δ|≤1 | pass |
| wow_2_090 | 440 Hz (ном. +21.60 st) | shift_cents | -0.02 | -0.01 | -0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_090 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_2_095 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_095 | L | level_delta_db | -24.45 | -24.03 | 0.41 | info |  |
| wow_2_095 | 110 Hz (ном. +22.80 st) | shift_cents | 0.56 | 0.12 | -0.44 | |cand|≤max(2,|ref|) | pass |
| wow_2_095 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_095 | 220 Hz (ном. +22.80 st) | shift_cents | 0.21 | 0.10 | -0.11 | |cand|≤max(2,|ref|) | pass |
| wow_2_095 | 220 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_095 | 440 Hz (ном. +22.80 st) | shift_cents | -0.01 | -0.01 | 0.00 | |cand|≤max(2,|ref|) | pass |
| wow_2_095 | 440 Hz | seg_rms_db | -21.03 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_2_100 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_100 | L | level_delta_db | -24.45 | -24.03 | 0.42 | info |  |
| wow_2_100 | 110 Hz (ном. +24.00 st) | shift_cents | 0.63 | 0.15 | -0.48 | |cand|≤max(2,|ref|) | pass |
| wow_2_100 | 110 Hz | seg_rms_db | -21.04 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_100 | 220 Hz (ном. +24.00 st) | shift_cents | -0.02 | 0.08 | 0.06 | |cand|≤max(2,|ref|) | pass |
| wow_2_100 | 220 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 | pass |
| wow_2_100 | 440 Hz (ном. +24.00 st) | shift_cents | -0.05 | -0.04 | -0.01 | |cand|≤max(2,|ref|) | pass |
| wow_2_100 | 440 Hz | seg_rms_db | -21.04 | -21.03 | 0.01 | |Δ|≤1 | pass |
| wow_2_mix_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_mix_0 | L | level_delta_db | -24.45 | -24.04 | 0.41 | info |  |
| wow_2_mix_0 | 110 Hz | shift_cents | 1800.68 | -0.32 | -1800.99 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0 | 110 Hz | seg_rms_db | -21.03 | -21.03 | 0.00 | |Δ|≤1 (info) |  |
| wow_2_mix_0 | 220 Hz | shift_cents | 1800.10 | 0.17 | -1799.93 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0 | 220 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_2_mix_0 | 440 Hz | shift_cents | 1799.94 | 0.15 | -1799.78 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0 | 440 Hz | seg_rms_db | -21.03 | -21.03 | -0.00 | |Δ|≤1 (info) |  |
| wow_2_mix_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_mix_0.25 | L | level_delta_db | -24.45 | -26.08 | -1.63 | info |  |
| wow_2_mix_0.25 | 110 Hz | shift_cents | 1800.68 | -0.32 | -1800.99 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0.25 | 110 Hz | seg_rms_db | -21.03 | -23.07 | -2.04 | |Δ|≤1 (info) |  |
| wow_2_mix_0.25 | 220 Hz | shift_cents | 1800.10 | 0.17 | -1799.93 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0.25 | 220 Hz | seg_rms_db | -21.03 | -23.07 | -2.04 | |Δ|≤1 (info) |  |
| wow_2_mix_0.25 | 440 Hz | shift_cents | 1799.94 | 0.15 | -1799.78 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0.25 | 440 Hz | seg_rms_db | -21.03 | -23.07 | -2.04 | |Δ|≤1 (info) |  |
| wow_2_mix_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_mix_0.5 | L | level_delta_db | -24.45 | -27.04 | -2.60 | info |  |
| wow_2_mix_0.5 | 110 Hz | shift_cents | 1800.68 | 1800.22 | -0.45 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0.5 | 110 Hz | seg_rms_db | -21.03 | -24.03 | -3.00 | |Δ|≤1 (info) |  |
| wow_2_mix_0.5 | 220 Hz | shift_cents | 1800.10 | 0.17 | -1799.93 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0.5 | 220 Hz | seg_rms_db | -21.03 | -24.04 | -3.01 | |Δ|≤1 (info) |  |
| wow_2_mix_0.5 | 440 Hz | shift_cents | 1799.94 | 0.15 | -1799.78 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0.5 | 440 Hz | seg_rms_db | -21.03 | -24.04 | -3.01 | |Δ|≤1 (info) |  |
| wow_2_mix_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_2_mix_0.75 | L | level_delta_db | -24.45 | -26.07 | -1.63 | info |  |
| wow_2_mix_0.75 | 110 Hz | shift_cents | 1800.68 | 1800.22 | -0.45 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0.75 | 110 Hz | seg_rms_db | -21.03 | -23.07 | -2.04 | |Δ|≤1 (info) |  |
| wow_2_mix_0.75 | 220 Hz | shift_cents | 1800.10 | 1800.10 | 0.00 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0.75 | 220 Hz | seg_rms_db | -21.03 | -23.07 | -2.04 | |Δ|≤1 (info) |  |
| wow_2_mix_0.75 | 440 Hz | shift_cents | 1799.94 | 1799.94 | 0.01 | |cand|≤max(2,|ref|) (info) |  |
| wow_2_mix_0.75 | 440 Hz | seg_rms_db | -21.03 | -23.07 | -2.04 | |Δ|≤1 (info) |  |
| wow_blade1_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_blade1_A01 | L | level_delta_db | -37.06 | -36.74 | 0.32 | info |  |
| wow_blade1_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_blade1_A02 | L | level_delta_db | -31.27 | -30.96 | 0.30 | info |  |
| wow_blade1_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_blade1_A03 | L | level_delta_db | -29.99 | -29.81 | 0.18 | info |  |
| wow_blade1_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_blade1_A04 | L | level_delta_db | -38.42 | -37.99 | 0.43 | info |  |
| wow_blade1_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_blade1_A05 | L | level_delta_db | -45.63 | -45.45 | 0.17 | info |  |
| wow_blade1_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| wow_blade1_A06 | L | level_delta_db | -28.26 | -28.05 | 0.21 | info |  |
| auto_wow_holds_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_holds_1 | L | level_delta_db | -21.70 | -21.72 | -0.02 | info |  |
| auto_wow_0_0.1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_0_0.1 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_0_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_0_0.5 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_0_2 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_0_2 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_0_8 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_0_8 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_holds_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_holds_0 | L | level_delta_db | -21.70 | -21.72 | -0.02 | info |  |
| auto_wow_1_0.1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_1_0.1 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_1_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_1_0.5 | L | level_delta_db | -21.58 | -21.59 | -0.02 | info |  |
| auto_wow_1_2 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_1_2 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_1_8 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_1_8 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_2_0.1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_2_0.1 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_2_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_2_0.5 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_2_2 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_2_2 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_2_8 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_2_8 | L | level_delta_db | -21.58 | -21.59 | -0.02 | info |  |
| auto_wow_holds_2 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_holds_2 | L | level_delta_db | -21.70 | -21.72 | -0.02 | info |  |
| wow_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
