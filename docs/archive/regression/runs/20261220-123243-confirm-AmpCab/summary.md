# Регрессия AmpCab — confirm-AmpCab

Запуск 20261220-123243, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `eb7e31a46393a4a3…`).
Кейсов: 75 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | knob_direction_db | 12.76 | 11.86 | -0.90 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 5.04 | 7.91 | 2.87 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 8.95 | 11.02 | 2.07 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 5.88 | 10.94 | 5.06 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 6.58 | 8.05 | 1.47 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 9.96 | 9.13 | -0.83 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 6.51 | 11.80 | 5.29 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 6.46 | 7.40 | 0.94 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 9.69 | 9.42 | -0.27 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 6.66 | 7.97 | 1.31 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 11.26 | 7.86 | -3.40 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 11.91 | 11.84 | -0.07 | знак как у эталона, |cand|≥1 | pass |
| plugin | knob_direction_db | 9.49 | 6.79 | -2.70 | знак как у эталона, |cand|≥1 | pass |
| plugin | gain_thd_direction_db | 8.95 | 7.39 | -1.56 | знак как у эталона, |cand|≥1 | pass |
| plugin | gain_thd_direction_db | 4.13 | 1.24 | -2.90 | знак как у эталона, |cand|≥1 | pass |
| plugin | gain_thd_direction_db | 0.05 | 2.57 | 2.52 | знак как у эталона, |cand|≥1 (info) |  |
| plugin | cab_pos_direction_hz | -1287.00 | -2054.58 | -767.58 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_pos_direction_hz | -1100.00 | -2193.47 | -1093.47 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 324.00 | 398.65 | 74.65 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 464.00 | 455.48 | -8.52 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 511.00 | 259.76 | -251.24 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_pos_direction_hz | -1437.00 | -2764.58 | -1327.58 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_pos_direction_hz | -1387.00 | -2587.76 | -1200.76 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 288.00 | 288.98 | 0.98 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 454.00 | 823.29 | 369.29 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 338.00 | 465.80 | 127.80 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_pos_direction_hz | -1049.00 | -1632.42 | -583.42 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_pos_direction_hz | -517.00 | -1598.08 | -1081.08 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 118.00 | 219.38 | 101.38 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 477.00 | 351.61 | -125.39 | знак как у эталона, |cand|≥50 | pass |
| plugin | cab_dist_direction_hz | 650.00 | 253.72 | -396.28 | знак как у эталона, |cand|≥50 | pass |
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 202 | pass |

## Агрегаты AmpCab по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | cln ampBass @82 Hz | knob_direction_db | 12.76 | 11.86 | -0.90 | знак как у эталона, |cand|≥1 | pass |
| * | cln ampMid @880 Hz | knob_direction_db | 5.04 | 7.91 | 2.87 | знак как у эталона, |cand|≥1 | pass |
| * | cln ampTreble @3520 Hz | knob_direction_db | 8.95 | 11.02 | 2.07 | знак как у эталона, |cand|≥1 | pass |
| * | rst ampBass @82 Hz | knob_direction_db | 5.88 | 10.94 | 5.06 | знак как у эталона, |cand|≥1 | pass |
| * | rst ampMid @880 Hz | knob_direction_db | 6.58 | 8.05 | 1.47 | знак как у эталона, |cand|≥1 | pass |
| * | rst ampTreble @3520 Hz | knob_direction_db | 9.96 | 9.13 | -0.83 | знак как у эталона, |cand|≥1 | pass |
| * | rst ampPresence @3520 Hz | knob_direction_db | 6.51 | 11.80 | 5.29 | знак как у эталона, |cand|≥1 | pass |
| * | rst ampDepth @82 Hz | knob_direction_db | 6.46 | 7.40 | 0.94 | знак как у эталона, |cand|≥1 | pass |
| * | hot ampBass @82 Hz | knob_direction_db | 9.69 | 9.42 | -0.27 | знак как у эталона, |cand|≥1 | pass |
| * | hot ampMid @880 Hz | knob_direction_db | 6.66 | 7.97 | 1.31 | знак как у эталона, |cand|≥1 | pass |
| * | hot ampTreble @3520 Hz | knob_direction_db | 11.26 | 7.86 | -3.40 | знак как у эталона, |cand|≥1 | pass |
| * | hot ampPresence @3520 Hz | knob_direction_db | 11.91 | 11.84 | -0.07 | знак как у эталона, |cand|≥1 | pass |
| * | hot ampDepth @82 Hz | knob_direction_db | 9.49 | 6.79 | -2.70 | знак как у эталона, |cand|≥1 | pass |
| * | cln gain 0.25→1 | gain_thd_direction_db | 8.95 | 7.39 | -1.56 | знак как у эталона, |cand|≥1 | pass |
| * | rst gain 0.25→1 | gain_thd_direction_db | 4.13 | 1.24 | -2.90 | знак как у эталона, |cand|≥1 | pass |
| * | hot gain 0.25→1 | gain_thd_direction_db | 0.05 | 2.57 | 2.52 | знак как у эталона, |cand|≥1 (info) |  |
| * | cln dist 0: pos 0→1 | cab_pos_direction_hz | -1287.00 | -2054.58 | -767.58 | знак как у эталона, |cand|≥50 | pass |
| * | cln dist 1: pos 0→1 | cab_pos_direction_hz | -1100.00 | -2193.47 | -1093.47 | знак как у эталона, |cand|≥50 | pass |
| * | cln pos 0: dist 0→1 | cab_dist_direction_hz | 324.00 | 398.65 | 74.65 | знак как у эталона, |cand|≥50 | pass |
| * | cln pos 0.5: dist 0→1 | cab_dist_direction_hz | 464.00 | 455.48 | -8.52 | знак как у эталона, |cand|≥50 | pass |
| * | cln pos 1: dist 0→1 | cab_dist_direction_hz | 511.00 | 259.76 | -251.24 | знак как у эталона, |cand|≥50 | pass |
| * | rst dist 0: pos 0→1 | cab_pos_direction_hz | -1437.00 | -2764.58 | -1327.58 | знак как у эталона, |cand|≥50 | pass |
| * | rst dist 1: pos 0→1 | cab_pos_direction_hz | -1387.00 | -2587.76 | -1200.76 | знак как у эталона, |cand|≥50 | pass |
| * | rst pos 0: dist 0→1 | cab_dist_direction_hz | 288.00 | 288.98 | 0.98 | знак как у эталона, |cand|≥50 | pass |
| * | rst pos 0.5: dist 0→1 | cab_dist_direction_hz | 454.00 | 823.29 | 369.29 | знак как у эталона, |cand|≥50 | pass |
| * | rst pos 1: dist 0→1 | cab_dist_direction_hz | 338.00 | 465.80 | 127.80 | знак как у эталона, |cand|≥50 | pass |
| * | hot dist 0: pos 0→1 | cab_pos_direction_hz | -1049.00 | -1632.42 | -583.42 | знак как у эталона, |cand|≥50 | pass |
| * | hot dist 1: pos 0→1 | cab_pos_direction_hz | -517.00 | -1598.08 | -1081.08 | знак как у эталона, |cand|≥50 | pass |
| * | hot pos 0: dist 0→1 | cab_dist_direction_hz | 118.00 | 219.38 | 101.38 | знак как у эталона, |cand|≥50 | pass |
| * | hot pos 0.5: dist 0→1 | cab_dist_direction_hz | 477.00 | 351.61 | -125.39 | знак как у эталона, |cand|≥50 | pass |
| * | hot pos 1: dist 0→1 | cab_dist_direction_hz | 650.00 | 253.72 | -396.28 | знак как у эталона, |cand|≥50 | pass |
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 202 | pass |

## Кейсы AmpCab

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| amp_0_gain_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_gain_0 | LR | peak_dbfs | -90.83 | -5.62 | 85.22 | ≤0 | pass |
| amp_0_gain_0 | L | level_delta_db | -90.87 | -20.52 | 70.34 | info |  |
| amp_0_gain_0 | 220 Hz −18 | rms_220_db | -90.87 | -24.80 | 66.07 | info |  |
| amp_0_gain_0 | 220 Hz −18 | thd_220_db | 47.76 | -34.79 | -82.55 | info |  |
| amp_0_gain_0 | 220 Hz −36→−6 | compression_db | -30.00 | -2.28 | 27.72 | info |  |
| amp_0_gain_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_gain_0.25 | LR | peak_dbfs | -6.50 | -2.30 | 4.21 | ≤0 | pass |
| amp_0_gain_0.25 | L | level_delta_db | -19.98 | -15.71 | 4.27 | info |  |
| amp_0_gain_0.25 | 220 Hz −18 | rms_220_db | -18.52 | -17.66 | 0.85 | info |  |
| amp_0_gain_0.25 | 220 Hz −18 | thd_220_db | -15.67 | -31.78 | -16.11 | info |  |
| amp_0_gain_0.25 | 220 Hz −36→−6 | compression_db | -14.37 | -5.20 | 9.17 | info |  |
| amp_0_gain_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_gain_0.5 | LR | peak_dbfs | -6.15 | -1.65 | 4.50 | ≤0 | pass |
| amp_0_gain_0.5 | L | level_delta_db | -19.71 | -14.09 | 5.62 | info |  |
| amp_0_gain_0.5 | 220 Hz −18 | rms_220_db | -18.01 | -14.27 | 3.73 | info |  |
| amp_0_gain_0.5 | 220 Hz −18 | thd_220_db | -13.46 | -30.05 | -16.59 | info |  |
| amp_0_gain_0.5 | 220 Hz −36→−6 | compression_db | -16.87 | -8.04 | 8.83 | info |  |
| amp_0_gain_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_gain_0.75 | LR | peak_dbfs | -4.87 | -1.45 | 3.42 | ≤0 | pass |
| amp_0_gain_0.75 | L | level_delta_db | -18.73 | -13.26 | 5.47 | info |  |
| amp_0_gain_0.75 | 220 Hz −18 | rms_220_db | -17.16 | -12.27 | 4.90 | info |  |
| amp_0_gain_0.75 | 220 Hz −18 | thd_220_db | -8.65 | -27.10 | -18.45 | info |  |
| amp_0_gain_0.75 | 220 Hz −36→−6 | compression_db | -24.06 | -10.36 | 13.70 | info |  |
| amp_0_gain_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_gain_1 | LR | peak_dbfs | -5.04 | -1.36 | 3.67 | ≤0 | pass |
| amp_0_gain_1 | L | level_delta_db | -18.37 | -12.75 | 5.62 | info |  |
| amp_0_gain_1 | 220 Hz −18 | rms_220_db | -17.23 | -10.97 | 6.26 | info |  |
| amp_0_gain_1 | 220 Hz −18 | thd_220_db | -6.73 | -24.39 | -17.67 | info |  |
| amp_0_gain_1 | 220 Hz −36→−6 | compression_db | -26.97 | -12.18 | 14.79 | info |  |
| amp_0_imd_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_imd_0 | LR | peak_dbfs | -90.83 | -11.02 | 79.81 | ≤0 | pass |
| amp_0_imd_0 | L | level_delta_db | -90.87 | -22.83 | 68.03 | info |  |
| amp_0_imd_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_imd_0.5 | LR | peak_dbfs | -10.19 | -5.06 | 5.12 | ≤0 | pass |
| amp_0_imd_0.5 | L | level_delta_db | -18.87 | -14.71 | 4.17 | info |  |
| amp_0_imd_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_0_imd_1 | LR | peak_dbfs | -7.19 | -3.72 | 3.46 | ≤0 | pass |
| amp_0_imd_1 | L | level_delta_db | -16.83 | -12.66 | 4.17 | info |  |
| cab_0_dynamic57 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_0_dynamic57 | LR | peak_dbfs | -39.16 | -37.56 | 1.59 | ≤0 | pass |
| cab_0_dynamic57 | L | level_delta_db | -84.83 | -82.23 | 2.60 | info |  |
| cab_0_dynamic57 | centroid | centroid_hz | 3057.32 | 2178.35 | -878.97 | info |  |
| cab_0_dynamic57 | IR −60 dB | ir_ms | 20.85 | 19.75 | -1.10 | |Δ|≤5 | pass |
| cab_0_dynamic57 | gain | cab_gain_db | -14.00 | -12.65 | 1.35 | info |  |
| amp_cab_0_central | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_cab_0_central | LR | peak_dbfs | -13.91 | -7.75 | 6.16 | ≤0 | pass |
| amp_cab_0_central | L | level_delta_db | -27.71 | -21.29 | 6.42 | info |  |
| amp_cab_0_central | 220 Hz −18 | rms_220_db | -23.24 | -19.55 | 3.70 | info |  |
| amp_cab_0_central | 220 Hz −18 | thd_220_db | -16.20 | -31.99 | -15.79 | info |  |
| amp_cab_0_central | 220 Hz −36→−6 | compression_db | -17.25 | -8.06 | 9.19 | info |  |
| amp_1_gain_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_gain_0 | LR | peak_dbfs | -54.22 | -16.09 | 38.13 | ≤0 | pass |
| amp_1_gain_0 | L | level_delta_db | -83.84 | -28.62 | 55.22 | info |  |
| amp_1_gain_0 | 220 Hz −18 | rms_220_db | -84.59 | -25.39 | 59.20 | info |  |
| amp_1_gain_0 | 220 Hz −18 | thd_220_db | -11.66 | -25.72 | -14.06 | info |  |
| amp_1_gain_0 | 220 Hz −36→−6 | compression_db | -30.00 | -11.03 | 18.97 | info |  |
| amp_1_gain_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_gain_0.25 | LR | peak_dbfs | -13.99 | -12.57 | 1.41 | ≤0 | pass |
| amp_1_gain_0.25 | L | level_delta_db | -24.44 | -23.23 | 1.21 | info |  |
| amp_1_gain_0.25 | 220 Hz −18 | rms_220_db | -20.42 | -20.25 | 0.16 | info |  |
| amp_1_gain_0.25 | 220 Hz −18 | thd_220_db | -17.38 | -13.07 | 4.31 | info |  |
| amp_1_gain_0.25 | 220 Hz −36→−6 | compression_db | -18.39 | -27.32 | -8.93 | info |  |
| amp_1_gain_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_gain_0.5 | LR | peak_dbfs | -13.76 | -11.93 | 1.83 | ≤0 | pass |
| amp_1_gain_0.5 | L | level_delta_db | -22.05 | -21.71 | 0.34 | info |  |
| amp_1_gain_0.5 | 55 Hz -48 dBFS | rst_quiet_55_db | -46.32 | -44.71 | 1.61 | |Δ|≤3 | pass |
| amp_1_gain_0.5 | 55 Hz -36 dBFS | rst_quiet_55_db | -34.33 | -32.85 | 1.48 | |Δ|≤3 | pass |
| amp_1_gain_0.5 | 220 Hz −18 | rms_220_db | -19.63 | -19.79 | -0.15 | info |  |
| amp_1_gain_0.5 | 220 Hz −18 | thd_220_db | -13.34 | -11.95 | 1.39 | info |  |
| amp_1_gain_0.5 | 220 Hz −36→−6 | compression_db | -29.48 | -29.58 | -0.10 | info |  |
| amp_1_gain_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_gain_0.75 | LR | peak_dbfs | -13.66 | -11.45 | 2.21 | ≤0 | pass |
| amp_1_gain_0.75 | L | level_delta_db | -21.40 | -21.06 | 0.34 | info |  |
| amp_1_gain_0.75 | 220 Hz −18 | rms_220_db | -19.57 | -19.65 | -0.08 | info |  |
| amp_1_gain_0.75 | 220 Hz −18 | thd_220_db | -13.25 | -11.84 | 1.41 | info |  |
| amp_1_gain_0.75 | 220 Hz −36→−6 | compression_db | -29.85 | -29.88 | -0.03 | info |  |
| amp_1_gain_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_gain_1 | LR | peak_dbfs | -12.70 | -11.27 | 1.43 | ≤0 | pass |
| amp_1_gain_1 | L | level_delta_db | -21.08 | -20.70 | 0.38 | info |  |
| amp_1_gain_1 | 220 Hz −18 | rms_220_db | -19.56 | -19.60 | -0.04 | info |  |
| amp_1_gain_1 | 220 Hz −18 | thd_220_db | -13.24 | -11.83 | 1.41 | info |  |
| amp_1_gain_1 | 220 Hz −36→−6 | compression_db | -29.95 | -29.95 | 0.00 | info |  |
| amp_1_imd_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_imd_0 | LR | peak_dbfs | -54.22 | -17.25 | 36.98 | ≤0 | pass |
| amp_1_imd_0 | L | level_delta_db | -83.60 | -27.22 | 56.38 | info |  |
| amp_1_imd_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_imd_0.5 | LR | peak_dbfs | -13.70 | -12.34 | 1.35 | ≤0 | pass |
| amp_1_imd_0.5 | L | level_delta_db | -19.73 | -19.09 | 0.64 | info |  |
| amp_1_imd_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_1_imd_1 | LR | peak_dbfs | -13.55 | -12.18 | 1.38 | ≤0 | pass |
| amp_1_imd_1 | L | level_delta_db | -19.46 | -18.68 | 0.77 | info |  |
| cab_1_dynamic57 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_1_dynamic57 | LR | peak_dbfs | -38.87 | -37.89 | 0.98 | ≤0 | pass |
| cab_1_dynamic57 | L | level_delta_db | -84.84 | -82.89 | 1.95 | info |  |
| cab_1_dynamic57 | centroid | centroid_hz | 2533.73 | 2622.27 | 88.54 | info |  |
| cab_1_dynamic57 | IR −60 dB | ir_ms | 20.98 | 20.15 | -0.83 | |Δ|≤5 | pass |
| cab_1_dynamic57 | gain | cab_gain_db | -14.01 | -13.31 | 0.70 | info |  |
| amp_cab_1_central | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_cab_1_central | LR | peak_dbfs | -13.39 | -10.80 | 2.59 | ≤0 | pass |
| amp_cab_1_central | L | level_delta_db | -26.07 | -24.69 | 1.39 | info |  |
| amp_cab_1_central | 220 Hz −18 | rms_220_db | -22.51 | -23.00 | -0.49 | info |  |
| amp_cab_1_central | 220 Hz −18 | thd_220_db | -17.41 | -16.97 | 0.45 | info |  |
| amp_cab_1_central | 220 Hz −36→−6 | compression_db | -29.70 | -29.73 | -0.03 | info |  |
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
| cab_2_dynamic57 | LR | peak_dbfs | -39.61 | -39.87 | -0.26 | ≤0 | pass |
| cab_2_dynamic57 | L | level_delta_db | -84.80 | -82.44 | 2.36 | info |  |
| cab_2_dynamic57 | centroid | centroid_hz | 2550.32 | 2034.28 | -516.05 | info |  |
| cab_2_dynamic57 | IR −60 dB | ir_ms | 21.02 | 20.75 | -0.27 | |Δ|≤5 | pass |
| cab_2_dynamic57 | gain | cab_gain_db | -13.97 | -12.86 | 1.11 | info |  |
| amp_cab_2_central | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| amp_cab_2_central | LR | peak_dbfs | -13.62 | -17.41 | -3.79 | ≤0 | pass |
| amp_cab_2_central | L | level_delta_db | -26.76 | -28.85 | -2.09 | info |  |
| amp_cab_2_central | 220 Hz −18 | rms_220_db | -22.85 | -28.19 | -5.34 | info |  |
| amp_cab_2_central | 220 Hz −18 | thd_220_db | -15.58 | -10.76 | 4.83 | info |  |
| amp_cab_2_central | 220 Hz −36→−6 | compression_db | -30.25 | -30.32 | -0.07 | info |  |
| s3_cln_knob37_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob37_0 | LR | peak_dbfs | — | -8.80 | — | ≤0 | pass |
| s3_cln_knob37_0 | band 82 Hz | knob_band_db | -27.98 | -19.86 | 8.12 | info |  |
| s3_cln_knob37_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob37_1 | LR | peak_dbfs | — | -4.31 | — | ≤0 | pass |
| s3_cln_knob37_1 | band 82 Hz | knob_band_db | -15.22 | -7.99 | 7.23 | info |  |
| s3_cln_knob38_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob38_0 | LR | peak_dbfs | — | -8.96 | — | ≤0 | pass |
| s3_cln_knob38_0 | band 880 Hz | knob_band_db | -21.18 | -23.14 | -1.96 | info |  |
| s3_cln_knob38_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob38_1 | LR | peak_dbfs | — | -8.54 | — | ≤0 | pass |
| s3_cln_knob38_1 | band 880 Hz | knob_band_db | -16.14 | -15.23 | 0.91 | info |  |
| s3_cln_knob39_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob39_0 | LR | peak_dbfs | — | -10.42 | — | ≤0 | pass |
| s3_cln_knob39_0 | band 3520 Hz | knob_band_db | -22.23 | -17.71 | 4.52 | info |  |
| s3_cln_knob39_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_cln_knob39_1 | LR | peak_dbfs | — | -3.27 | — | ≤0 | pass |
| s3_cln_knob39_1 | band 3520 Hz | knob_band_db | -13.28 | -6.69 | 6.59 | info |  |
| s3_rst_knob42_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob42_0 | LR | peak_dbfs | — | -15.19 | — | ≤0 | pass |
| s3_rst_knob42_0 | band 82 Hz | knob_band_db | -22.37 | -20.51 | 1.86 | info |  |
| s3_rst_knob42_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob42_1 | LR | peak_dbfs | — | -6.74 | — | ≤0 | pass |
| s3_rst_knob42_1 | band 82 Hz | knob_band_db | -16.49 | -9.57 | 6.92 | info |  |
| s3_rst_knob43_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob43_0 | LR | peak_dbfs | — | -11.62 | — | ≤0 | pass |
| s3_rst_knob43_0 | band 880 Hz | knob_band_db | -27.11 | -27.19 | -0.08 | info |  |
| s3_rst_knob43_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob43_1 | LR | peak_dbfs | — | -11.28 | — | ≤0 | pass |
| s3_rst_knob43_1 | band 880 Hz | knob_band_db | -20.53 | -19.14 | 1.39 | info |  |
| s3_rst_knob44_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob44_0 | LR | peak_dbfs | — | -11.48 | — | ≤0 | pass |
| s3_rst_knob44_0 | band 3520 Hz | knob_band_db | -25.61 | -26.78 | -1.17 | info |  |
| s3_rst_knob44_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob44_1 | LR | peak_dbfs | — | -11.48 | — | ≤0 | pass |
| s3_rst_knob44_1 | band 3520 Hz | knob_band_db | -15.65 | -17.66 | -2.01 | info |  |
| s3_rst_knob46_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob46_0 | LR | peak_dbfs | — | -11.48 | — | ≤0 | pass |
| s3_rst_knob46_0 | band 3520 Hz | knob_band_db | -19.70 | -28.11 | -8.41 | info |  |
| s3_rst_knob46_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob46_1 | LR | peak_dbfs | — | -11.47 | — | ≤0 | pass |
| s3_rst_knob46_1 | band 3520 Hz | knob_band_db | -13.19 | -16.31 | -3.12 | info |  |
| s3_rst_knob47_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob47_0 | LR | peak_dbfs | — | -13.04 | — | ≤0 | pass |
| s3_rst_knob47_0 | band 82 Hz | knob_band_db | -22.88 | -18.77 | 4.11 | info |  |
| s3_rst_knob47_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| s3_rst_knob47_1 | LR | peak_dbfs | — | -8.37 | — | ≤0 | pass |
| s3_rst_knob47_1 | band 82 Hz | knob_band_db | -16.42 | -11.38 | 5.04 | info |  |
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
| cab_pos0_dist0_cln | LR | peak_dbfs | — | -32.38 | — | ≤0 | pass |
| cab_pos0_dist0_cln | centroid | centroid_hz | 3287.00 | 3081.43 | -205.57 | info |  |
| cab_pos0_dist0_cln | IR −60 dB | ir_ms | 20.90 | 19.81 | -1.09 | |Δ|≤5 | pass |
| cab_pos0_dist0_cln | gain | cab_gain_db | -13.96 | -8.31 | 5.65 | info |  |
| cab_pos0_dist1_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist1_cln | LR | peak_dbfs | — | -30.63 | — | ≤0 | pass |
| cab_pos0_dist1_cln | centroid | centroid_hz | 3611.00 | 3480.09 | -130.91 | info |  |
| cab_pos0_dist1_cln | IR −60 dB | ir_ms | 20.50 | 19.81 | -0.69 | |Δ|≤5 | pass |
| cab_pos0_dist1_cln | gain | cab_gain_db | -13.97 | -6.07 | 7.90 | info |  |
| cab_pos0.5_dist0_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist0_cln | LR | peak_dbfs | — | -40.38 | — | ≤0 | pass |
| cab_pos0.5_dist0_cln | centroid | centroid_hz | 2924.00 | 1678.32 | -1245.68 | info |  |
| cab_pos0.5_dist0_cln | IR −60 dB | ir_ms | 20.90 | 19.73 | -1.17 | |Δ|≤5 | pass |
| cab_pos0.5_dist0_cln | gain | cab_gain_db | -13.95 | -14.44 | -0.49 | info |  |
| cab_pos0.5_dist1_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist1_cln | LR | peak_dbfs | — | -38.64 | — | ≤0 | pass |
| cab_pos0.5_dist1_cln | centroid | centroid_hz | 3388.00 | 2133.81 | -1254.19 | info |  |
| cab_pos0.5_dist1_cln | IR −60 dB | ir_ms | 20.50 | 19.96 | -0.54 | |Δ|≤5 | pass |
| cab_pos0.5_dist1_cln | gain | cab_gain_db | -14.00 | -13.65 | 0.35 | info |  |
| cab_pos1_dist0_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist0_cln | LR | peak_dbfs | — | -46.89 | — | ≤0 | pass |
| cab_pos1_dist0_cln | centroid | centroid_hz | 2000.00 | 1026.86 | -973.14 | info |  |
| cab_pos1_dist0_cln | IR −60 dB | ir_ms | 21.00 | 19.65 | -1.35 | |Δ|≤5 | pass |
| cab_pos1_dist0_cln | gain | cab_gain_db | -13.92 | -17.21 | -3.29 | info |  |
| cab_pos1_dist1_cln | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist1_cln | LR | peak_dbfs | — | -46.39 | — | ≤0 | pass |
| cab_pos1_dist1_cln | centroid | centroid_hz | 2511.00 | 1286.62 | -1224.38 | info |  |
| cab_pos1_dist1_cln | IR −60 dB | ir_ms | 20.70 | 20.15 | -0.55 | |Δ|≤5 | pass |
| cab_pos1_dist1_cln | gain | cab_gain_db | -13.93 | -17.25 | -3.32 | info |  |
| cab_pos0_dist0_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist0_rst | LR | peak_dbfs | — | -32.82 | — | ≤0 | pass |
| cab_pos0_dist0_rst | centroid | centroid_hz | 2984.00 | 3523.05 | 539.05 | info |  |
| cab_pos0_dist0_rst | IR −60 dB | ir_ms | 20.90 | 20.08 | -0.82 | |Δ|≤5 | pass |
| cab_pos0_dist0_rst | gain | cab_gain_db | -13.95 | -7.60 | 6.35 | info |  |
| cab_pos0_dist1_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist1_rst | LR | peak_dbfs | — | -31.05 | — | ≤0 | pass |
| cab_pos0_dist1_rst | centroid | centroid_hz | 3272.00 | 3812.02 | 540.02 | info |  |
| cab_pos0_dist1_rst | IR −60 dB | ir_ms | 20.80 | 20.19 | -0.61 | |Δ|≤5 | pass |
| cab_pos0_dist1_rst | gain | cab_gain_db | -13.96 | -4.94 | 9.02 | info |  |
| cab_pos0.5_dist0_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist0_rst | LR | peak_dbfs | — | -40.78 | — | ≤0 | pass |
| cab_pos0.5_dist0_rst | centroid | centroid_hz | 2235.00 | 1826.77 | -408.23 | info |  |
| cab_pos0.5_dist0_rst | IR −60 dB | ir_ms | 21.00 | 20.15 | -0.85 | |Δ|≤5 | pass |
| cab_pos0.5_dist0_rst | gain | cab_gain_db | -13.98 | -15.68 | -1.70 | info |  |
| cab_pos0.5_dist1_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist1_rst | LR | peak_dbfs | — | -39.28 | — | ≤0 | pass |
| cab_pos0.5_dist1_rst | centroid | centroid_hz | 2689.00 | 2650.07 | -38.93 | info |  |
| cab_pos0.5_dist1_rst | IR −60 dB | ir_ms | 20.70 | 20.08 | -0.62 | |Δ|≤5 | pass |
| cab_pos0.5_dist1_rst | gain | cab_gain_db | -13.98 | -14.90 | -0.92 | info |  |
| cab_pos1_dist0_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist0_rst | LR | peak_dbfs | — | -47.70 | — | ≤0 | pass |
| cab_pos1_dist0_rst | centroid | centroid_hz | 1547.00 | 758.46 | -788.54 | info |  |
| cab_pos1_dist0_rst | IR −60 dB | ir_ms | 21.00 | 20.69 | -0.31 | |Δ|≤5 | pass |
| cab_pos1_dist0_rst | gain | cab_gain_db | -13.91 | -18.38 | -4.47 | info |  |
| cab_pos1_dist1_rst | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist1_rst | LR | peak_dbfs | — | -46.67 | — | ≤0 | pass |
| cab_pos1_dist1_rst | centroid | centroid_hz | 1885.00 | 1224.26 | -660.74 | info |  |
| cab_pos1_dist1_rst | IR −60 dB | ir_ms | 20.90 | 19.98 | -0.92 | |Δ|≤5 | pass |
| cab_pos1_dist1_rst | gain | cab_gain_db | -13.92 | -19.53 | -5.61 | info |  |
| cab_pos0_dist0_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist0_hot | LR | peak_dbfs | — | -35.32 | — | ≤0 | pass |
| cab_pos0_dist0_hot | centroid | centroid_hz | 2794.00 | 2651.40 | -142.60 | info |  |
| cab_pos0_dist0_hot | IR −60 dB | ir_ms | 20.90 | 20.27 | -0.63 | |Δ|≤5 | pass |
| cab_pos0_dist0_hot | gain | cab_gain_db | -13.94 | -8.31 | 5.63 | info |  |
| cab_pos0_dist1_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0_dist1_hot | LR | peak_dbfs | — | -33.92 | — | ≤0 | pass |
| cab_pos0_dist1_hot | centroid | centroid_hz | 2912.00 | 2870.78 | -41.22 | info |  |
| cab_pos0_dist1_hot | IR −60 dB | ir_ms | 20.90 | 19.98 | -0.92 | |Δ|≤5 | pass |
| cab_pos0_dist1_hot | gain | cab_gain_db | -13.94 | -6.15 | 7.79 | info |  |
| cab_pos0.5_dist0_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist0_hot | LR | peak_dbfs | — | -42.25 | — | ≤0 | pass |
| cab_pos0.5_dist0_hot | centroid | centroid_hz | 2287.00 | 1612.49 | -674.51 | info |  |
| cab_pos0.5_dist0_hot | IR −60 dB | ir_ms | 21.00 | 20.73 | -0.27 | |Δ|≤5 | pass |
| cab_pos0.5_dist0_hot | gain | cab_gain_db | -13.98 | -14.82 | -0.84 | info |  |
| cab_pos0.5_dist1_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos0.5_dist1_hot | LR | peak_dbfs | — | -41.20 | — | ≤0 | pass |
| cab_pos0.5_dist1_hot | centroid | centroid_hz | 2764.00 | 1964.10 | -799.90 | info |  |
| cab_pos0.5_dist1_hot | IR −60 dB | ir_ms | 21.10 | 20.08 | -1.02 | |Δ|≤5 | pass |
| cab_pos0.5_dist1_hot | gain | cab_gain_db | -13.96 | -13.98 | -0.02 | info |  |
| cab_pos1_dist0_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist0_hot | LR | peak_dbfs | — | -47.10 | — | ≤0 | pass |
| cab_pos1_dist0_hot | centroid | centroid_hz | 1745.00 | 1018.98 | -726.02 | info |  |
| cab_pos1_dist0_hot | IR −60 dB | ir_ms | 21.10 | 21.19 | 0.09 | |Δ|≤5 | pass |
| cab_pos1_dist0_hot | gain | cab_gain_db | -13.91 | -17.73 | -3.82 | info |  |
| cab_pos1_dist1_hot | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| cab_pos1_dist1_hot | LR | peak_dbfs | — | -47.01 | — | ≤0 | pass |
| cab_pos1_dist1_hot | centroid | centroid_hz | 2395.00 | 1272.70 | -1122.30 | info |  |
| cab_pos1_dist1_hot | IR −60 dB | ir_ms | 21.00 | 20.62 | -0.38 | |Δ|≤5 | pass |
| cab_pos1_dist1_hot | gain | cab_gain_db | -13.93 | -17.79 | -3.86 | info |  |
| ampcab_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
