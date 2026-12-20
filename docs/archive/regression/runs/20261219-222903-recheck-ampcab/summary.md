# Регрессия AmpCab — recheck-ampcab

Запуск 20261219-222903, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `9482cbe1b4a08b35…`).
Кейсов: 75 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | knob_direction_db | 12.76 | 11.86 | -0.90 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 5.04 | 7.94 | 2.90 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 8.95 | 11.02 | 2.07 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 5.88 | 10.38 | 4.50 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 6.58 | 8.14 | 1.56 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 9.96 | 9.16 | -0.80 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 6.51 | 11.86 | 5.35 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 6.46 | 7.04 | 0.58 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 9.69 | 9.42 | -0.27 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 6.66 | 7.97 | 1.31 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 11.26 | 7.86 | -3.40 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 11.91 | 11.84 | -0.07 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 9.49 | 6.79 | -2.70 | знак как у эталона, |cand|≥1 | pass |
| plugin | gain_thd_direction_db | 8.95 | 8.46 | -0.48 | знак как у эталона, |cand|≥1 | pass |
| plugin | gain_thd_direction_db | 4.13 | 4.37 | 0.23 | знак как у эталона, |cand|≥1 | pass |
| plugin | gain_thd_direction_db | 0.05 | 2.57 | 2.52 | знак как у эталона, |cand|≥1 (info) |  |
| plugin | cab_pos_direction_hz | -1287.00 | -2070.05 | -783.05 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_pos_direction_hz | -1100.00 | -2211.64 | -1111.64 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 324.00 | 398.25 | 74.25 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 464.00 | 462.17 | -1.83 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 511.00 | 256.66 | -254.34 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_pos_direction_hz | -1437.00 | -1623.79 | -186.79 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_pos_direction_hz | -1387.00 | -1635.45 | -248.45 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 288.00 | 269.66 | -18.34 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 454.00 | 357.32 | -96.68 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 338.00 | 257.99 | -80.01 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_pos_direction_hz | -1049.00 | -1631.20 | -582.20 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_pos_direction_hz | -517.00 | -1605.45 | -1088.45 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 118.00 | 223.23 | 105.23 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 477.00 | 350.34 | -126.66 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 650.00 | 248.98 | -401.02 | знак как у эталона, |cand|≥50 | pass |
| plugin | failed_points | 0.00 | 4.00 | 4.00 | 0 из 200 | FAIL |

## Агрегаты AmpCab по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | cln ampBass @82 Hz | knob_direction_db | 12.76 | 11.86 | -0.90 | знак как у эталона, |cand|≥1 | pass |
| * | cln ampMid @880 Hz | knob_direction_db | 5.04 | 7.94 | 2.90 | знак как у эталона, |cand|≥1 | pass |
| * | cln ampTreble @3520 Hz | knob_direction_db | 8.95 | 11.02 | 2.07 | знак как у эталона, |cand|≥1 | pass |
| * | rst ampBass @82 Hz | knob_direction_db | 5.88 | 10.38 | 4.50 | знак как у эталона, |cand|≥1 | pass |
| * | rst ampMid @880 Hz | knob_direction_db | 6.58 | 8.14 | 1.56 | знак как у эталона, |cand|≥1 | pass |
| * | rst ampTreble @3520 Hz | knob_direction_db | 9.96 | 9.16 | -0.80 | знак как у эталона, |cand|≥1 | pass |
| * | rst ampPresence @3520 Hz | knob_direction_db | 6.51 | 11.86 | 5.35 | знак как у эталона, |cand|≥1 | pass |
| * | rst ampDepth @82 Hz | knob_direction_db | 6.46 | 7.04 | 0.58 | знак как у эталона, |cand|≥1 | pass |
| * | hot ampBass @82 Hz | knob_direction_db | 9.69 | 9.42 | -0.27 | знак как у эталона, |cand|≥1 | pass |
| * | hot ampMid @880 Hz | knob_direction_db | 6.66 | 7.97 | 1.31 | знак как у эталона, |cand|≥1 | pass |
| * | hot ampTreble @3520 Hz | knob_direction_db | 11.26 | 7.86 | -3.40 | знак как у эталона, |cand|≥1 | pass |
| * | hot ampPresence @3520 Hz | knob_direction_db | 11.91 | 11.84 | -0.07 | знак как у эталона, |cand|≥1 | pass |
| * | hot ampDepth @82 Hz | knob_direction_db | 9.49 | 6.79 | -2.70 | знак как у эталона, |cand|≥1 | pass |
| * | cln gain 0.25→1 | gain_thd_direction_db | 8.95 | 8.46 | -0.48 | знак как у эталона, |cand|≥1 | pass |
| * | rst gain 0.25→1 | gain_thd_direction_db | 4.13 | 4.37 | 0.23 | знак как у эталона, |cand|≥1 | pass |
| * | hot gain 0.25→1 | gain_thd_direction_db | 0.05 | 2.57 | 2.52 | знак как у эталона, |cand|≥1 (info) |  |
| * | cln dist 0: pos 0→1 | cab_pos_direction_hz | -1287.00 | -2070.05 | -783.05 | знак как у эталона, |cand|≥50 | pass |
| * | cln dist 1: pos 0→1 | cab_pos_direction_hz | -1100.00 | -2211.64 | -1111.64 | знак как у эталона, |cand|≥50 | pass |
| * | cln pos 0: dist 0→1 | cab_dist_direction_hz | 324.00 | 398.25 | 74.25 | знак как у эталона, |cand|≥50 | pass |
| * | cln pos 0.5: dist 0→1 | cab_dist_direction_hz | 464.00 | 462.17 | -1.83 | знак как у эталона, |cand|≥50 | pass |
| * | cln pos 1: dist 0→1 | cab_dist_direction_hz | 511.00 | 256.66 | -254.34 | знак как у эталона, |cand|≥50 | pass |
| * | rst dist 0: pos 0→1 | cab_pos_direction_hz | -1437.00 | -1623.79 | -186.79 | знак как у эталона, |cand|≥50 | pass |
| * | rst dist 1: pos 0→1 | cab_pos_direction_hz | -1387.00 | -1635.45 | -248.45 | знак как у эталона, |cand|≥50 | pass |
| * | rst pos 0: dist 0→1 | cab_dist_direction_hz | 288.00 | 269.66 | -18.34 | знак как у эталона, |cand|≥50 | pass |
| * | rst pos 0.5: dist 0→1 | cab_dist_direction_hz | 454.00 | 357.32 | -96.68 | знак как у эталона, |cand|≥50 | pass |
| * | rst pos 1: dist 0→1 | cab_dist_direction_hz | 338.00 | 257.99 | -80.01 | знак как у эталона, |cand|≥50 | pass |
| * | hot dist 0: pos 0→1 | cab_pos_direction_hz | -1049.00 | -1631.20 | -582.20 | знак как у эталона, |cand|≥50 | pass |
| * | hot dist 1: pos 0→1 | cab_pos_direction_hz | -517.00 | -1605.45 | -1088.45 | знак как у эталона, |cand|≥50 | pass |
| * | hot pos 0: dist 0→1 | cab_dist_direction_hz | 118.00 | 223.23 | 105.23 | знак как у эталона, |cand|≥50 | pass |
| * | hot pos 0.5: dist 0→1 | cab_dist_direction_hz | 477.00 | 350.34 | -126.66 | знак как у эталона, |cand|≥50 | pass |
| * | hot pos 1: dist 0→1 | cab_dist_direction_hz | 650.00 | 248.98 | -401.02 | знак как у эталона, |cand|≥50 | pass |
| * | * | failed_points | 0.00 | 4.00 | 4.00 | 0 из 200 | FAIL |

## Кейсы AmpCab

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| amp_0_gain_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_gain_0 | LR | peak_dbfs | -90.83 | -6.12 | 84.71 | ≤0 | pass |
| amp_0_gain_0 | L | level_delta_db | -90.87 | -20.22 | 70.65 | info |  |
| amp_0_gain_0 | 220 Hz −18 | rms_220_db | -90.87 | -24.62 | 66.25 | info |  |
| amp_0_gain_0 | 220 Hz −18 | thd_220_db | 47.76 | -34.60 | -82.36 | info |  |
| amp_0_gain_0 | 220 Hz −36→−6 | compression_db | -30.00 | -2.28 | 27.72 | info |  |
| amp_0_gain_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_gain_0.25 | LR | peak_dbfs | -6.50 | -3.13 | 3.37 | ≤0 | pass |
| amp_0_gain_0.25 | L | level_delta_db | -19.98 | -15.41 | 4.57 | info |  |
| amp_0_gain_0.25 | 220 Hz −18 | rms_220_db | -18.52 | -17.48 | 1.04 | info |  |
| amp_0_gain_0.25 | 220 Hz −18 | thd_220_db | -15.67 | -31.16 | -15.49 | info |  |
| amp_0_gain_0.25 | 220 Hz −36→−6 | compression_db | -14.37 | -5.18 | 9.19 | info |  |
| amp_0_gain_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_gain_0.5 | LR | peak_dbfs | -6.15 | -2.59 | 3.56 | ≤0 | pass |
| amp_0_gain_0.5 | L | level_delta_db | -19.71 | -13.79 | 5.92 | info |  |
| amp_0_gain_0.5 | 220 Hz −18 | rms_220_db | -18.01 | -14.09 | 3.92 | info |  |
| amp_0_gain_0.5 | 220 Hz −18 | thd_220_db | -13.46 | -28.70 | -15.24 | info |  |
| amp_0_gain_0.5 | 220 Hz −36→−6 | compression_db | -16.87 | -8.00 | 8.87 | info |  |
| amp_0_gain_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_gain_0.75 | LR | peak_dbfs | -4.87 | -2.44 | 2.43 | ≤0 | pass |
| amp_0_gain_0.75 | L | level_delta_db | -18.73 | -12.96 | 5.77 | info |  |
| amp_0_gain_0.75 | 220 Hz −18 | rms_220_db | -17.16 | -12.08 | 5.08 | info |  |
| amp_0_gain_0.75 | 220 Hz −18 | thd_220_db | -8.65 | -25.46 | -16.81 | info |  |
| amp_0_gain_0.75 | 220 Hz −36→−6 | compression_db | -24.06 | -10.28 | 13.78 | info |  |
| amp_0_gain_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_gain_1 | LR | peak_dbfs | -5.04 | -2.37 | 2.66 | ≤0 | pass |
| amp_0_gain_1 | L | level_delta_db | -18.37 | -12.44 | 5.92 | info |  |
| amp_0_gain_1 | 220 Hz −18 | rms_220_db | -17.23 | -10.79 | 6.45 | info |  |
| amp_0_gain_1 | 220 Hz −18 | thd_220_db | -6.73 | -22.70 | -15.97 | info |  |
| amp_0_gain_1 | 220 Hz −36→−6 | compression_db | -26.97 | -12.08 | 14.89 | info |  |
| amp_0_imd_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_imd_0 | LR | peak_dbfs | -90.83 | -10.76 | 80.08 | ≤0 | pass |
| amp_0_imd_0 | L | level_delta_db | -90.87 | -21.93 | 68.94 | info |  |
| amp_0_imd_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_imd_0.5 | LR | peak_dbfs | -10.19 | -4.88 | 5.31 | ≤0 | pass |
| amp_0_imd_0.5 | L | level_delta_db | -18.87 | -13.86 | 5.02 | info |  |
| amp_0_imd_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_imd_1 | LR | peak_dbfs | -7.19 | -3.54 | 3.65 | ≤0 | pass |
| amp_0_imd_1 | L | level_delta_db | -16.83 | -11.86 | 4.98 | info |  |
| cab_0_dynamic57 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_0_dynamic57 | LR | peak_dbfs | -39.16 | -39.77 | -0.61 | ≤0 | pass |
| cab_0_dynamic57 | L | level_delta_db | -84.83 | -82.42 | 2.41 | info |  |
| cab_0_dynamic57 | centroid | centroid_hz | 3057.32 | 2025.45 | -1031.87 | info |  |
| cab_0_dynamic57 | IR −60 dB | ir_ms | 20.85 | 21.00 | 0.15 | |Δ|≤5 | pass |
| cab_0_dynamic57 | gain | cab_gain_db | -14.00 | -12.84 | 1.16 | info |  |
| amp_cab_0_central | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_cab_0_central | LR | peak_dbfs | -13.91 | -6.50 | 7.41 | ≤0 | pass |
| amp_cab_0_central | L | level_delta_db | -27.71 | -20.14 | 7.57 | info |  |
| amp_cab_0_central | 220 Hz −18 | rms_220_db | -23.24 | -21.08 | 2.17 | info |  |
| amp_cab_0_central | 220 Hz −18 | thd_220_db | -16.20 | -28.22 | -12.02 | info |  |
| amp_cab_0_central | 220 Hz −36→−6 | compression_db | -17.25 | -7.95 | 9.30 | info |  |
| amp_1_gain_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_gain_0 | LR | peak_dbfs | -54.22 | -22.10 | 32.12 | ≤0 | pass |
| amp_1_gain_0 | L | level_delta_db | -83.84 | -33.96 | 49.88 | info |  |
| amp_1_gain_0 | 220 Hz −18 | rms_220_db | -84.59 | -33.70 | 50.89 | info |  |
| amp_1_gain_0 | 220 Hz −18 | thd_220_db | -11.66 | -29.32 | -17.65 | info |  |
| amp_1_gain_0 | 220 Hz −36→−6 | compression_db | -30.00 | -5.22 | 24.78 | info |  |
| amp_1_gain_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_gain_0.25 | LR | peak_dbfs | -13.99 | -18.10 | -4.11 | ≤0 | pass |
| amp_1_gain_0.25 | L | level_delta_db | -24.44 | -27.05 | -2.61 | info |  |
| amp_1_gain_0.25 | 220 Hz −18 | rms_220_db | -20.42 | -23.04 | -2.63 | info |  |
| amp_1_gain_0.25 | 220 Hz −18 | thd_220_db | -17.38 | -14.08 | 3.29 | info |  |
| amp_1_gain_0.25 | 220 Hz −36→−6 | compression_db | -18.39 | -22.02 | -3.63 | info |  |
| amp_1_gain_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_gain_0.5 | LR | peak_dbfs | -13.76 | -16.78 | -3.02 | ≤0 | pass |
| amp_1_gain_0.5 | L | level_delta_db | -22.05 | -25.33 | -3.28 | info |  |
| amp_1_gain_0.5 | 220 Hz −18 | rms_220_db | -19.63 | -22.17 | -2.54 | info |  |
| amp_1_gain_0.5 | 220 Hz −18 | thd_220_db | -13.34 | -10.72 | 2.63 | info |  |
| amp_1_gain_0.5 | 220 Hz −36→−6 | compression_db | -29.48 | -28.21 | 1.27 | info |  |
| amp_1_gain_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_gain_0.75 | LR | peak_dbfs | -13.66 | -16.39 | -2.73 | ≤0 | pass |
| amp_1_gain_0.75 | L | level_delta_db | -21.40 | -24.60 | -3.19 | info |  |
| amp_1_gain_0.75 | 220 Hz −18 | rms_220_db | -19.57 | -21.93 | -2.36 | info |  |
| amp_1_gain_0.75 | 220 Hz −18 | thd_220_db | -13.25 | -9.94 | 3.31 | info |  |
| amp_1_gain_0.75 | 220 Hz −36→−6 | compression_db | -29.85 | -29.44 | 0.41 | info |  |
| amp_1_gain_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_gain_1 | LR | peak_dbfs | -12.70 | -16.28 | -3.58 | ≤0 | pass |
| amp_1_gain_1 | L | level_delta_db | -21.08 | -24.18 | -3.10 | info |  |
| amp_1_gain_1 | 220 Hz −18 | rms_220_db | -19.56 | -21.83 | -2.27 | info |  |
| amp_1_gain_1 | 220 Hz −18 | thd_220_db | -13.24 | -9.72 | 3.52 | info |  |
| amp_1_gain_1 | 220 Hz −36→−6 | compression_db | -29.95 | -29.73 | 0.22 | info |  |
| amp_1_imd_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_imd_0 | LR | peak_dbfs | -54.22 | -22.68 | 31.55 | ≤0 | pass |
| amp_1_imd_0 | L | level_delta_db | -83.60 | -33.41 | 50.19 | info |  |
| amp_1_imd_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_imd_0.5 | LR | peak_dbfs | -13.70 | -18.44 | -4.74 | ≤0 | pass |
| amp_1_imd_0.5 | L | level_delta_db | -19.73 | -23.27 | -3.54 | info |  |
| amp_1_imd_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_imd_1 | LR | peak_dbfs | -13.55 | -17.72 | -4.16 | ≤0 | pass |
| amp_1_imd_1 | L | level_delta_db | -19.46 | -22.55 | -3.10 | info |  |
| cab_1_dynamic57 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_1_dynamic57 | LR | peak_dbfs | -38.87 | -39.77 | -0.91 | ≤0 | pass |
| cab_1_dynamic57 | L | level_delta_db | -84.84 | -82.42 | 2.42 | info |  |
| cab_1_dynamic57 | centroid | centroid_hz | 2533.73 | 2025.45 | -508.28 | info |  |
| cab_1_dynamic57 | IR −60 dB | ir_ms | 20.98 | 21.00 | 0.02 | |Δ|≤5 | pass |
| cab_1_dynamic57 | gain | cab_gain_db | -14.01 | -12.84 | 1.17 | info |  |
| amp_cab_1_central | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_cab_1_central | LR | peak_dbfs | -13.39 | -19.49 | -6.10 | ≤0 | pass |
| amp_cab_1_central | L | level_delta_db | -26.07 | -30.98 | -4.90 | info |  |
| amp_cab_1_central | 220 Hz −18 | rms_220_db | -22.51 | -29.00 | -6.49 | info |  |
| amp_cab_1_central | 220 Hz −18 | thd_220_db | -17.41 | -9.08 | 8.33 | info |  |
| amp_cab_1_central | 220 Hz −36→−6 | compression_db | -29.70 | -28.03 | 1.67 | info |  |
| amp_2_gain_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_2_gain_0 | LR | peak_dbfs | -45.73 | -18.28 | 27.44 | ≤0 | pass |
| amp_2_gain_0 | L | level_delta_db | -83.02 | -30.34 | 52.67 | info |  |
| amp_2_gain_0 | 220 Hz −18 | rms_220_db | -96.68 | -25.76 | 70.91 | info |  |
| amp_2_gain_0 | 220 Hz −18 | thd_220_db | -11.66 | -19.92 | -8.26 | info |  |
| amp_2_gain_0 | 220 Hz −36→−6 | compression_db | -30.00 | -12.99 | 17.01 | info |  |
| amp_2_gain_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_2_gain_0.25 | LR | peak_dbfs | -10.02 | -16.81 | -6.79 | ≤0 | pass |
| amp_2_gain_0.25 | L | level_delta_db | -20.32 | -25.02 | -4.71 | info |  |
| amp_2_gain_0.25 | 220 Hz −18 | rms_220_db | -18.90 | -21.60 | -2.70 | info |  |
| amp_2_gain_0.25 | 220 Hz −18 | thd_220_db | -13.36 | -13.87 | -0.52 | info |  |
| amp_2_gain_0.25 | 220 Hz −36→−6 | compression_db | -30.08 | -30.02 | 0.06 | info |  |
| amp_2_gain_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_2_gain_0.5 | LR | peak_dbfs | -9.75 | -16.10 | -6.35 | ≤0 | pass |
| amp_2_gain_0.5 | L | level_delta_db | -20.05 | -23.73 | -3.67 | info |  |
| amp_2_gain_0.5 | 220 Hz −18 | rms_220_db | -19.06 | -21.27 | -2.20 | info |  |
| amp_2_gain_0.5 | 220 Hz −18 | thd_220_db | -12.96 | -12.82 | 0.14 | info |  |
| amp_2_gain_0.5 | 220 Hz −36→−6 | compression_db | -30.18 | -30.25 | -0.07 | info |  |
| amp_2_gain_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_2_gain_0.75 | LR | peak_dbfs | -9.63 | -15.16 | -5.53 | ≤0 | pass |
| amp_2_gain_0.75 | L | level_delta_db | -19.92 | -23.12 | -3.20 | info |  |
| amp_2_gain_0.75 | 220 Hz −18 | rms_220_db | -19.11 | -21.07 | -1.96 | info |  |
| amp_2_gain_0.75 | 220 Hz −18 | thd_220_db | -12.86 | -11.84 | 1.02 | info |  |
| amp_2_gain_0.75 | 220 Hz −36→−6 | compression_db | -30.23 | -30.12 | 0.11 | info |  |
| amp_2_gain_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_2_gain_1 | LR | peak_dbfs | -9.63 | -14.70 | -5.08 | ≤0 | pass |
| amp_2_gain_1 | L | level_delta_db | -19.38 | -22.87 | -3.49 | info |  |
| amp_2_gain_1 | 220 Hz −18 | rms_220_db | -18.94 | -20.96 | -2.02 | info |  |
| amp_2_gain_1 | 220 Hz −18 | thd_220_db | -13.31 | -11.30 | 2.00 | info |  |
| amp_2_gain_1 | 220 Hz −36→−6 | compression_db | -29.83 | -30.05 | -0.22 | info |  |
| amp_2_imd_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_2_imd_0 | LR | peak_dbfs | -45.73 | -19.14 | 26.59 | ≤0 | pass |
| amp_2_imd_0 | L | level_delta_db | -81.72 | -28.71 | 53.01 | info |  |
| amp_2_imd_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_2_imd_0.5 | LR | peak_dbfs | -11.08 | -16.72 | -5.64 | ≤0 | pass |
| amp_2_imd_0.5 | L | level_delta_db | -18.22 | -21.85 | -3.62 | info |  |
| amp_2_imd_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_2_imd_1 | LR | peak_dbfs | -10.93 | -15.65 | -4.73 | ≤0 | pass |
| amp_2_imd_1 | L | level_delta_db | -18.03 | -21.59 | -3.56 | info |  |
| cab_2_dynamic57 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_2_dynamic57 | LR | peak_dbfs | -39.61 | -39.77 | -0.16 | ≤0 | pass |
| cab_2_dynamic57 | L | level_delta_db | -84.80 | -82.42 | 2.38 | info |  |
| cab_2_dynamic57 | centroid | centroid_hz | 2550.32 | 2025.45 | -524.87 | info |  |
| cab_2_dynamic57 | IR −60 dB | ir_ms | 21.02 | 21.00 | -0.02 | |Δ|≤5 | pass |
| cab_2_dynamic57 | gain | cab_gain_db | -13.97 | -12.84 | 1.13 | info |  |
| amp_cab_2_central | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_cab_2_central | LR | peak_dbfs | -13.62 | -17.39 | -3.77 | ≤0 | pass |
| amp_cab_2_central | L | level_delta_db | -26.76 | -28.86 | -2.10 | info |  |
| amp_cab_2_central | 220 Hz −18 | rms_220_db | -22.85 | -28.17 | -5.31 | info |  |
| amp_cab_2_central | 220 Hz −18 | thd_220_db | -15.58 | -11.40 | 4.18 | info |  |
| amp_cab_2_central | 220 Hz −36→−6 | compression_db | -30.25 | -30.31 | -0.06 | info |  |
| s3_cln_knob37_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob37_0 | LR | peak_dbfs | — | -9.24 | — | ≤0 | pass |
| s3_cln_knob37_0 | band 82 Hz | knob_band_db | -27.98 | -19.58 | 8.40 | info |  |
| s3_cln_knob37_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob37_1 | LR | peak_dbfs | — | -4.03 | — | ≤0 | pass |
| s3_cln_knob37_1 | band 82 Hz | knob_band_db | -15.22 | -7.72 | 7.50 | info |  |
| s3_cln_knob38_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob38_0 | LR | peak_dbfs | — | -9.37 | — | ≤0 | pass |
| s3_cln_knob38_0 | band 880 Hz | knob_band_db | -21.18 | -19.38 | 1.80 | info |  |
| s3_cln_knob38_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob38_1 | LR | peak_dbfs | — | -8.18 | — | ≤0 | pass |
| s3_cln_knob38_1 | band 880 Hz | knob_band_db | -16.14 | -11.45 | 4.69 | info |  |
| s3_cln_knob39_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob39_0 | LR | peak_dbfs | — | -10.19 | — | ≤0 | pass |
| s3_cln_knob39_0 | band 3520 Hz | knob_band_db | -22.23 | -18.08 | 4.15 | info |  |
| s3_cln_knob39_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob39_1 | LR | peak_dbfs | — | -3.62 | — | ≤0 | pass |
| s3_cln_knob39_1 | band 3520 Hz | knob_band_db | -13.28 | -7.06 | 6.22 | info |  |
| s3_rst_knob42_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob42_0 | LR | peak_dbfs | — | -19.26 | — | ≤0 | pass |
| s3_rst_knob42_0 | band 82 Hz | knob_band_db | -22.37 | -25.35 | -2.98 | info |  |
| s3_rst_knob42_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob42_1 | LR | peak_dbfs | — | -11.48 | — | ≤0 | pass |
| s3_rst_knob42_1 | band 82 Hz | knob_band_db | -16.49 | -14.97 | 1.52 | info |  |
| s3_rst_knob43_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob43_0 | LR | peak_dbfs | — | -17.11 | — | ≤0 | pass |
| s3_rst_knob43_0 | band 880 Hz | knob_band_db | -27.11 | -28.09 | -0.98 | info |  |
| s3_rst_knob43_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob43_1 | LR | peak_dbfs | — | -17.00 | — | ≤0 | pass |
| s3_rst_knob43_1 | band 880 Hz | knob_band_db | -20.53 | -19.94 | 0.59 | info |  |
| s3_rst_knob44_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob44_0 | LR | peak_dbfs | — | -17.04 | — | ≤0 | pass |
| s3_rst_knob44_0 | band 3520 Hz | knob_band_db | -25.61 | -27.46 | -1.85 | info |  |
| s3_rst_knob44_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob44_1 | LR | peak_dbfs | — | -14.60 | — | ≤0 | pass |
| s3_rst_knob44_1 | band 3520 Hz | knob_band_db | -15.65 | -18.30 | -2.65 | info |  |
| s3_rst_knob46_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob46_0 | LR | peak_dbfs | — | -17.05 | — | ≤0 | pass |
| s3_rst_knob46_0 | band 3520 Hz | knob_band_db | -19.70 | -28.80 | -9.10 | info |  |
| s3_rst_knob46_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob46_1 | LR | peak_dbfs | — | -13.64 | — | ≤0 | pass |
| s3_rst_knob46_1 | band 3520 Hz | knob_band_db | -13.19 | -16.94 | -3.75 | info |  |
| s3_rst_knob47_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob47_0 | LR | peak_dbfs | — | -18.51 | — | ≤0 | pass |
| s3_rst_knob47_0 | band 82 Hz | knob_band_db | -22.88 | -23.79 | -0.91 | info |  |
| s3_rst_knob47_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob47_1 | LR | peak_dbfs | — | -12.62 | — | ≤0 | pass |
| s3_rst_knob47_1 | band 82 Hz | knob_band_db | -16.42 | -16.75 | -0.33 | info |  |
| s3_hot_knob50_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_hot_knob50_0 | LR | peak_dbfs | — | -16.84 | — | ≤0 | pass |
| s3_hot_knob50_0 | band 82 Hz | knob_band_db | -21.26 | -23.28 | -2.02 | info |  |
| s3_hot_knob50_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_hot_knob50_1 | LR | peak_dbfs | — | -10.38 | — | ≤0 | pass |
| s3_hot_knob50_1 | band 82 Hz | knob_band_db | -11.57 | -13.86 | -2.29 | info |  |
| s3_hot_knob51_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_hot_knob51_0 | LR | peak_dbfs | — | -15.99 | — | ≤0 | pass |
| s3_hot_knob51_0 | band 880 Hz | knob_band_db | -28.07 | -27.84 | 0.23 | info |  |
| s3_hot_knob51_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_hot_knob51_1 | LR | peak_dbfs | — | -15.94 | — | ≤0 | pass |
| s3_hot_knob51_1 | band 880 Hz | knob_band_db | -21.41 | -19.87 | 1.54 | info |  |
| s3_hot_knob52_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_hot_knob52_0 | LR | peak_dbfs | — | -15.96 | — | ≤0 | pass |
| s3_hot_knob52_0 | band 3520 Hz | knob_band_db | -27.34 | -25.70 | 1.64 | info |  |
| s3_hot_knob52_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_hot_knob52_1 | LR | peak_dbfs | — | -12.66 | — | ≤0 | pass |
| s3_hot_knob52_1 | band 3520 Hz | knob_band_db | -16.08 | -17.84 | -1.76 | info |  |
| s3_hot_knob54_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_hot_knob54_0 | LR | peak_dbfs | — | -15.96 | — | ≤0 | pass |
| s3_hot_knob54_0 | band 3520 Hz | knob_band_db | -20.92 | -27.68 | -6.76 | info |  |
| s3_hot_knob54_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_hot_knob54_1 | LR | peak_dbfs | — | -11.32 | — | ≤0 | pass |
| s3_hot_knob54_1 | band 3520 Hz | knob_band_db | -9.01 | -15.84 | -6.83 | info |  |
| s3_hot_knob55_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_hot_knob55_0 | LR | peak_dbfs | — | -16.72 | — | ≤0 | pass |
| s3_hot_knob55_0 | band 82 Hz | knob_band_db | -19.48 | -22.08 | -2.60 | info |  |
| s3_hot_knob55_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_hot_knob55_1 | LR | peak_dbfs | — | -11.28 | — | ≤0 | pass |
| s3_hot_knob55_1 | band 82 Hz | knob_band_db | -9.99 | -15.29 | -5.30 | info |  |
| cab_pos0_dist0_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist0_cln | LR | peak_dbfs | — | -32.36 | — | ≤0 | pass |
| cab_pos0_dist0_cln | centroid | centroid_hz | 3287.00 | 3083.27 | -203.73 | info |  |
| cab_pos0_dist0_cln | IR −60 dB | ir_ms | 20.90 | 15.96 | -4.94 | |Δ|≤5 | pass |
| cab_pos0_dist0_cln | gain | cab_gain_db | -13.96 | -8.30 | 5.66 | info |  |
| cab_pos0_dist1_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist1_cln | LR | peak_dbfs | — | -30.60 | — | ≤0 | pass |
| cab_pos0_dist1_cln | centroid | centroid_hz | 3611.00 | 3481.52 | -129.48 | info |  |
| cab_pos0_dist1_cln | IR −60 dB | ir_ms | 20.50 | 10.50 | -10.00 | |Δ|≤5 | FAIL |
| cab_pos0_dist1_cln | gain | cab_gain_db | -13.97 | -6.06 | 7.91 | info |  |
| cab_pos0.5_dist0_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist0_cln | LR | peak_dbfs | — | -40.35 | — | ≤0 | pass |
| cab_pos0.5_dist0_cln | centroid | centroid_hz | 2924.00 | 1666.84 | -1257.16 | info |  |
| cab_pos0.5_dist0_cln | IR −60 dB | ir_ms | 20.90 | 17.02 | -3.88 | |Δ|≤5 | pass |
| cab_pos0.5_dist0_cln | gain | cab_gain_db | -13.95 | -14.44 | -0.49 | info |  |
| cab_pos0.5_dist1_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist1_cln | LR | peak_dbfs | — | -38.61 | — | ≤0 | pass |
| cab_pos0.5_dist1_cln | centroid | centroid_hz | 3388.00 | 2129.00 | -1259.00 | info |  |
| cab_pos0.5_dist1_cln | IR −60 dB | ir_ms | 20.50 | 11.46 | -9.04 | |Δ|≤5 | FAIL |
| cab_pos0.5_dist1_cln | gain | cab_gain_db | -14.00 | -13.66 | 0.34 | info |  |
| cab_pos1_dist0_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist0_cln | LR | peak_dbfs | — | -46.86 | — | ≤0 | pass |
| cab_pos1_dist0_cln | centroid | centroid_hz | 2000.00 | 1013.22 | -986.78 | info |  |
| cab_pos1_dist0_cln | IR −60 dB | ir_ms | 21.00 | 17.52 | -3.48 | |Δ|≤5 | pass |
| cab_pos1_dist0_cln | gain | cab_gain_db | -13.92 | -17.14 | -3.22 | info |  |
| cab_pos1_dist1_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist1_cln | LR | peak_dbfs | — | -46.36 | — | ≤0 | pass |
| cab_pos1_dist1_cln | centroid | centroid_hz | 2511.00 | 1269.88 | -1241.12 | info |  |
| cab_pos1_dist1_cln | IR −60 dB | ir_ms | 20.70 | 15.75 | -4.95 | |Δ|≤5 | pass |
| cab_pos1_dist1_cln | gain | cab_gain_db | -13.93 | -17.21 | -3.28 | info |  |
| cab_pos0_dist0_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist0_rst | LR | peak_dbfs | — | -34.32 | — | ≤0 | pass |
| cab_pos0_dist0_rst | centroid | centroid_hz | 2984.00 | 2645.82 | -338.18 | info |  |
| cab_pos0_dist0_rst | IR −60 dB | ir_ms | 20.90 | 19.56 | -1.34 | |Δ|≤5 | pass |
| cab_pos0_dist0_rst | gain | cab_gain_db | -13.95 | -8.42 | 5.53 | info |  |
| cab_pos0_dist1_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist1_rst | LR | peak_dbfs | — | -32.67 | — | ≤0 | pass |
| cab_pos0_dist1_rst | centroid | centroid_hz | 3272.00 | 2915.48 | -356.52 | info |  |
| cab_pos0_dist1_rst | IR −60 dB | ir_ms | 20.80 | 15.08 | -5.72 | |Δ|≤5 | FAIL |
| cab_pos0_dist1_rst | gain | cab_gain_db | -13.96 | -6.35 | 7.61 | info |  |
| cab_pos0.5_dist0_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist0_rst | LR | peak_dbfs | — | -41.53 | — | ≤0 | pass |
| cab_pos0.5_dist0_rst | centroid | centroid_hz | 2235.00 | 1590.90 | -644.10 | info |  |
| cab_pos0.5_dist0_rst | IR −60 dB | ir_ms | 21.00 | 20.40 | -0.60 | |Δ|≤5 | pass |
| cab_pos0.5_dist0_rst | gain | cab_gain_db | -13.98 | -14.51 | -0.53 | info |  |
| cab_pos0.5_dist1_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist1_rst | LR | peak_dbfs | — | -40.22 | — | ≤0 | pass |
| cab_pos0.5_dist1_rst | centroid | centroid_hz | 2689.00 | 1948.23 | -740.77 | info |  |
| cab_pos0.5_dist1_rst | IR −60 dB | ir_ms | 20.70 | 18.67 | -2.03 | |Δ|≤5 | pass |
| cab_pos0.5_dist1_rst | gain | cab_gain_db | -13.98 | -13.74 | 0.24 | info |  |
| cab_pos1_dist0_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist0_rst | LR | peak_dbfs | — | -46.82 | — | ≤0 | pass |
| cab_pos1_dist0_rst | centroid | centroid_hz | 1547.00 | 1022.04 | -524.96 | info |  |
| cab_pos1_dist0_rst | IR −60 dB | ir_ms | 21.00 | 21.12 | 0.12 | |Δ|≤5 | pass |
| cab_pos1_dist0_rst | gain | cab_gain_db | -13.91 | -17.35 | -3.44 | info |  |
| cab_pos1_dist1_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist1_rst | LR | peak_dbfs | — | -46.70 | — | ≤0 | pass |
| cab_pos1_dist1_rst | centroid | centroid_hz | 1885.00 | 1280.03 | -604.97 | info |  |
| cab_pos1_dist1_rst | IR −60 dB | ir_ms | 20.90 | 19.08 | -1.82 | |Δ|≤5 | pass |
| cab_pos1_dist1_rst | gain | cab_gain_db | -13.92 | -17.43 | -3.51 | info |  |
| cab_pos0_dist0_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist0_hot | LR | peak_dbfs | — | -35.22 | — | ≤0 | pass |
| cab_pos0_dist0_hot | centroid | centroid_hz | 2794.00 | 2651.65 | -142.35 | info |  |
| cab_pos0_dist0_hot | IR −60 dB | ir_ms | 20.90 | 20.56 | -0.34 | |Δ|≤5 | pass |
| cab_pos0_dist0_hot | gain | cab_gain_db | -13.94 | -8.31 | 5.63 | info |  |
| cab_pos0_dist1_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist1_hot | LR | peak_dbfs | — | -33.82 | — | ≤0 | pass |
| cab_pos0_dist1_hot | centroid | centroid_hz | 2912.00 | 2874.88 | -37.12 | info |  |
| cab_pos0_dist1_hot | IR −60 dB | ir_ms | 20.90 | 16.19 | -4.71 | |Δ|≤5 | pass |
| cab_pos0_dist1_hot | gain | cab_gain_db | -13.94 | -6.17 | 7.77 | info |  |
| cab_pos0.5_dist0_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist0_hot | LR | peak_dbfs | — | -42.14 | — | ≤0 | pass |
| cab_pos0.5_dist0_hot | centroid | centroid_hz | 2287.00 | 1604.03 | -682.97 | info |  |
| cab_pos0.5_dist0_hot | IR −60 dB | ir_ms | 21.00 | 25.02 | 4.02 | |Δ|≤5 | pass |
| cab_pos0.5_dist0_hot | gain | cab_gain_db | -13.98 | -14.78 | -0.80 | info |  |
| cab_pos0.5_dist1_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist1_hot | LR | peak_dbfs | — | -41.10 | — | ≤0 | pass |
| cab_pos0.5_dist1_hot | centroid | centroid_hz | 2764.00 | 1954.37 | -809.63 | info |  |
| cab_pos0.5_dist1_hot | IR −60 dB | ir_ms | 21.10 | 19.27 | -1.83 | |Δ|≤5 | pass |
| cab_pos0.5_dist1_hot | gain | cab_gain_db | -13.96 | -13.95 | 0.01 | info |  |
| cab_pos1_dist0_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist0_hot | LR | peak_dbfs | — | -47.00 | — | ≤0 | pass |
| cab_pos1_dist0_hot | centroid | centroid_hz | 1745.00 | 1020.45 | -724.55 | info |  |
| cab_pos1_dist0_hot | IR −60 dB | ir_ms | 21.10 | 28.52 | 7.42 | |Δ|≤5 | FAIL |
| cab_pos1_dist0_hot | gain | cab_gain_db | -13.91 | -17.66 | -3.75 | info |  |
| cab_pos1_dist1_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist1_hot | LR | peak_dbfs | — | -46.90 | — | ≤0 | pass |
| cab_pos1_dist1_hot | centroid | centroid_hz | 2395.00 | 1269.43 | -1125.57 | info |  |
| cab_pos1_dist1_hot | IR −60 dB | ir_ms | 21.00 | 19.73 | -1.27 | |Δ|≤5 | pass |
| cab_pos1_dist1_hot | gain | cab_gain_db | -13.93 | -17.72 | -3.79 | info |  |
| ampcab_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (4)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| cab_pos0_dist1_cln | plugin |  | IR −60 dB | ir_ms | 20.50 | 10.50 | -10.00 | |Δ|≤5 |
| cab_pos0.5_dist1_cln | plugin |  | IR −60 dB | ir_ms | 20.50 | 11.46 | -9.04 | |Δ|≤5 |
| cab_pos1_dist0_hot | plugin |  | IR −60 dB | ir_ms | 21.10 | 28.52 | 7.42 | |Δ|≤5 |
| cab_pos0_dist1_rst | plugin |  | IR −60 dB | ir_ms | 20.80 | 15.08 | -5.72 | |Δ|≤5 |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
