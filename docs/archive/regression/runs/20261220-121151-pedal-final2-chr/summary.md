# Регрессия CHR — pedal-final2-chr

Запуск 20261220-121151, backend `plugin`, бинарник `/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final` (SHA-256 `8e28f73136e8bc3b…`).
Кейсов: 45 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 109 | pass |

## Агрегаты CHR по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 109 | pass |

## Кейсы CHR

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| chorus_28_0_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_28_0_S7_noise | L | level_delta_db | -21.08 | -21.23 | -0.15 | info |  |
| chorus_28_0_S7_noise | LFO | lfo_hz | 0.12 | 0.12 | 0.04 | |Δ%|≤1 | pass |
| chorus_28_0_S7_noise | dry | g_dry | 1.00 | 1.00 | 0.00 | |Δ|≤0.05 | pass |
| chorus_28_0_S7_noise | wet/dry | wet_dry_db | -2.98 | -3.37 | -0.39 | |Δ|≤1 | pass |
| chorus_28_0_S7_noise | feedback | g2_over_gw | -0.37 | -0.36 | 0.01 | |Δ|≤0.1 | pass |
| chorus_28_0_S7_noise | LFO | lfo_amp_ms | 2.18 | 2.16 | -0.02 | info |  |
| chorus_28_0_S7_noise | delay | base_delay_ms | 2.34 | 3.25 | 0.91 | info |  |
| chorus_28_0_S7_noise | L/R | corr_lr | 1.00 | 0.68 | -0.32 | info |  |
| chorus_28_0_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_28_0_S7_tone | L | level_delta_db | -17.28 | -19.11 | -1.83 | info |  |
| chorus_28_0_S7_tone | 997 Hz | carrier_dbfs | -17.39 | -18.12 | -0.73 | |Δ|≤1 (info) |  |
| chorus_28_0_S7_tone | sideband | dom_sb_df_hz | -1.45 | -1.45 | 0.00 | info |  |
| chorus_28_0_S7_tone | L/R | corr_lr | 1.00 | 0.69 | -0.31 | info |  |
| chorus_28_0.25_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_28_0.25_S7_noise | L | level_delta_db | -21.08 | -21.22 | -0.15 | info |  |
| chorus_28_0.25_S7_noise | LFO | lfo_hz | 0.43 | 0.43 | 0.04 | |Δ%|≤1 | pass |
| chorus_28_0.25_S7_noise | dry | g_dry | 1.00 | 1.00 | -0.00 | |Δ|≤0.05 | pass |
| chorus_28_0.25_S7_noise | wet/dry | wet_dry_db | -2.98 | -3.35 | -0.37 | |Δ|≤1 | pass |
| chorus_28_0.25_S7_noise | feedback | g2_over_gw | -0.37 | -0.36 | 0.01 | |Δ|≤0.1 | pass |
| chorus_28_0.25_S7_noise | LFO | lfo_amp_ms | 2.08 | 2.07 | -0.01 | info |  |
| chorus_28_0.25_S7_noise | delay | base_delay_ms | 2.28 | 3.25 | 0.97 | info |  |
| chorus_28_0.25_S7_noise | L/R | corr_lr | 1.00 | 0.68 | -0.32 | info |  |
| chorus_28_0.25_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_28_0.25_S7_tone | L | level_delta_db | -17.87 | -19.19 | -1.32 | info |  |
| chorus_28_0.25_S7_tone | 997 Hz | carrier_dbfs | -18.05 | -18.20 | -0.15 | |Δ|≤1 (info) |  |
| chorus_28_0.25_S7_tone | sideband | dom_sb_df_hz | -5.17 | -5.17 | -0.00 | info |  |
| chorus_28_0.25_S7_tone | L/R | corr_lr | 1.00 | 0.69 | -0.31 | info |  |
| chorus_28_0.5_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_28_0.5_S7_noise | L | level_delta_db | -21.08 | -21.23 | -0.16 | info |  |
| chorus_28_0.5_S7_noise | LFO | lfo_hz | 1.87 | 1.87 | -0.04 | |Δ%|≤1 | pass |
| chorus_28_0.5_S7_noise | dry | g_dry | 1.00 | 1.00 | -0.00 | |Δ|≤0.05 | pass |
| chorus_28_0.5_S7_noise | wet/dry | wet_dry_db | -2.98 | -3.38 | -0.40 | |Δ|≤1 | pass |
| chorus_28_0.5_S7_noise | feedback | g2_over_gw | -0.31 | -0.30 | 0.02 | |Δ|≤0.1 | pass |
| chorus_28_0.5_S7_noise | LFO | lfo_amp_ms | 1.80 | 1.86 | 0.06 | info |  |
| chorus_28_0.5_S7_noise | delay | base_delay_ms | 2.02 | 3.25 | 1.23 | info |  |
| chorus_28_0.5_S7_noise | L/R | corr_lr | 1.00 | 0.69 | -0.31 | info |  |
| chorus_28_0.5_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_28_0.5_S7_tone | L | level_delta_db | -18.28 | -19.13 | -0.85 | info |  |
| chorus_28_0.5_S7_tone | 997 Hz | carrier_dbfs | -18.83 | -18.21 | 0.62 | |Δ|≤1 | pass |
| chorus_28_0.5_S7_tone | sideband | dom_sb_df_hz | -18.71 | -18.71 | 0.01 | info |  |
| chorus_28_0.5_S7_tone | L/R | corr_lr | 1.00 | 0.57 | -0.43 | info |  |
| chorus_28_0.75_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_28_0.75_S7_noise | L | level_delta_db | -21.08 | -21.22 | -0.14 | info |  |
| chorus_28_0.75_S7_noise | LFO | lfo_hz | 4.93 | 4.93 | -0.00 | |Δ%|≤1 | pass |
| chorus_28_0.75_S7_noise | dry | g_dry | 1.00 | 1.00 | 0.00 | |Δ|≤0.05 | pass |
| chorus_28_0.75_S7_noise | wet/dry | wet_dry_db | -2.97 | -3.34 | -0.37 | |Δ|≤1 | pass |
| chorus_28_0.75_S7_noise | feedback | g2_over_gw | -0.27 | -0.26 | 0.01 | |Δ|≤0.1 | pass |
| chorus_28_0.75_S7_noise | LFO | lfo_amp_ms | 1.33 | 1.05 | -0.29 | info |  |
| chorus_28_0.75_S7_noise | delay | base_delay_ms | 7.12 | 3.25 | -3.87 | info |  |
| chorus_28_0.75_S7_noise | L/R | corr_lr | 1.00 | 0.68 | -0.32 | info |  |
| chorus_28_0.75_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_28_0.75_S7_tone | L | level_delta_db | -17.96 | -19.58 | -1.62 | info |  |
| chorus_28_0.75_S7_tone | 997 Hz | carrier_dbfs | -18.37 | -18.60 | -0.23 | |Δ|≤1 (info) |  |
| chorus_28_0.75_S7_tone | sideband | dom_sb_df_hz | -34.52 | 24.64 | 59.16 | info |  |
| chorus_28_0.75_S7_tone | L/R | corr_lr | 1.00 | 0.55 | -0.45 | info |  |
| chorus_28_1_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_28_1_S7_noise | L | level_delta_db | -21.08 | -21.21 | -0.13 | info |  |
| chorus_28_1_S7_noise | LFO | lfo_hz | 10.00 | 10.00 | 0.00 | |Δ%|≤1 | pass |
| chorus_28_1_S7_noise | dry | g_dry | 1.00 | 1.00 | 0.00 | |Δ|≤0.05 | pass |
| chorus_28_1_S7_noise | wet/dry | wet_dry_db | -2.98 | -3.30 | -0.33 | |Δ|≤1 | pass |
| chorus_28_1_S7_noise | feedback | g2_over_gw | -0.33 | -0.29 | 0.04 | |Δ|≤0.1 | pass |
| chorus_28_1_S7_noise | LFO | lfo_amp_ms | 0.43 | 0.40 | -0.03 | info |  |
| chorus_28_1_S7_noise | delay | base_delay_ms | 0.54 | 3.25 | 2.71 | info |  |
| chorus_28_1_S7_noise | L/R | corr_lr | 1.00 | 0.69 | -0.31 | info |  |
| chorus_28_1_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_28_1_S7_tone | L | level_delta_db | -19.00 | -18.94 | 0.06 | info |  |
| chorus_28_1_S7_tone | 997 Hz | carrier_dbfs | -19.83 | -17.95 | 1.88 | |Δ|≤1 (info) |  |
| chorus_28_1_S7_tone | sideband | dom_sb_df_hz | -20.01 | -20.01 | 0.00 | info |  |
| chorus_28_1_S7_tone | L/R | corr_lr | 1.00 | 0.52 | -0.48 | info |  |
| chorus_29_0_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_29_0_S7_noise | L | level_delta_db | -21.07 | -20.89 | 0.18 | info |  |
| chorus_29_0_S7_noise | LFO | lfo_hz | 1.87 | 1.57 | -0.30 | |Δ%|≤1 (info) |  |
| chorus_29_0_S7_noise | dry | g_dry | 1.00 | 1.00 | 0.00 | |Δ|≤0.05 | pass |
| chorus_29_0_S7_noise | wet/dry | wet_dry_db | -2.96 | -2.37 | 0.59 | |Δ|≤1 | pass |
| chorus_29_0_S7_noise | feedback | g2_over_gw | -0.37 | -0.36 | 0.01 | |Δ|≤0.1 | pass |
| chorus_29_0_S7_noise | LFO | lfo_amp_ms | 0.20 | 0.00 | -0.20 | info |  |
| chorus_29_0_S7_noise | delay | base_delay_ms | 0.31 | 1.50 | 1.19 | info |  |
| chorus_29_0_S7_noise | L/R | corr_lr | 1.00 | 1.00 | 0.00 | info |  |
| chorus_29_0_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_29_0_S7_tone | L | level_delta_db | -16.77 | -14.69 | 2.08 | info |  |
| chorus_29_0_S7_tone | 997 Hz | carrier_dbfs | -15.59 | -11.80 | 3.79 | |Δ|≤1 (info) |  |
| chorus_29_0_S7_tone | sideband | dom_sb_df_hz | -1.88 | 0.00 | 1.88 | info |  |
| chorus_29_0_S7_tone | L/R | corr_lr | 1.00 | 1.00 | 0.00 | info |  |
| chorus_29_0.25_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_29_0.25_S7_noise | L | level_delta_db | -21.07 | -21.21 | -0.14 | info |  |
| chorus_29_0.25_S7_noise | LFO | lfo_hz | 1.87 | 1.87 | -0.04 | |Δ%|≤1 | pass |
| chorus_29_0.25_S7_noise | dry | g_dry | 1.00 | 1.00 | -0.00 | |Δ|≤0.05 | pass |
| chorus_29_0.25_S7_noise | wet/dry | wet_dry_db | -2.97 | -3.32 | -0.35 | |Δ|≤1 | pass |
| chorus_29_0.25_S7_noise | feedback | g2_over_gw | -0.36 | -0.34 | 0.02 | |Δ|≤0.1 | pass |
| chorus_29_0.25_S7_noise | LFO | lfo_amp_ms | 1.00 | 1.22 | 0.22 | info |  |
| chorus_29_0.25_S7_noise | delay | base_delay_ms | 1.16 | 2.38 | 1.21 | info |  |
| chorus_29_0.25_S7_noise | L/R | corr_lr | 1.00 | 0.68 | -0.32 | info |  |
| chorus_29_0.25_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_29_0.25_S7_tone | L | level_delta_db | -19.07 | -18.53 | 0.55 | info |  |
| chorus_29_0.25_S7_tone | 997 Hz | carrier_dbfs | -19.80 | -17.46 | 2.35 | |Δ|≤1 (info) |  |
| chorus_29_0.25_S7_tone | sideband | dom_sb_df_hz | 11.21 | 11.21 | -0.00 | info |  |
| chorus_29_0.25_S7_tone | L/R | corr_lr | 1.00 | 0.60 | -0.40 | info |  |
| chorus_29_0.75_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_29_0.75_S7_noise | L | level_delta_db | -21.08 | -21.22 | -0.14 | info |  |
| chorus_29_0.75_S7_noise | LFO | lfo_hz | 1.87 | 1.87 | -0.04 | |Δ%|≤1 | pass |
| chorus_29_0.75_S7_noise | dry | g_dry | 1.00 | 1.00 | -0.00 | |Δ|≤0.05 | pass |
| chorus_29_0.75_S7_noise | wet/dry | wet_dry_db | -2.99 | -3.33 | -0.34 | |Δ|≤1 | pass |
| chorus_29_0.75_S7_noise | feedback | g2_over_gw | -0.31 | -0.26 | 0.05 | |Δ|≤0.1 | pass |
| chorus_29_0.75_S7_noise | LFO | lfo_amp_ms | 1.80 | 2.25 | 0.45 | info |  |
| chorus_29_0.75_S7_noise | delay | base_delay_ms | 3.03 | 4.13 | 1.10 | info |  |
| chorus_29_0.75_S7_noise | L/R | corr_lr | 1.00 | 0.68 | -0.32 | info |  |
| chorus_29_0.75_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_29_0.75_S7_tone | L | level_delta_db | -18.28 | -19.43 | -1.15 | info |  |
| chorus_29_0.75_S7_tone | 997 Hz | carrier_dbfs | -18.83 | -18.57 | 0.26 | |Δ|≤1 (info) |  |
| chorus_29_0.75_S7_tone | sideband | dom_sb_df_hz | -18.71 | -24.32 | -5.60 | info |  |
| chorus_29_0.75_S7_tone | L/R | corr_lr | 1.00 | 0.63 | -0.37 | info |  |
| chorus_29_1_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_29_1_S7_noise | L | level_delta_db | -21.09 | -21.22 | -0.13 | info |  |
| chorus_29_1_S7_noise | LFO | lfo_hz | 1.87 | 1.87 | -0.04 | |Δ%|≤1 | pass |
| chorus_29_1_S7_noise | dry | g_dry | 1.00 | 1.00 | 0.00 | |Δ|≤0.05 | pass |
| chorus_29_1_S7_noise | wet/dry | wet_dry_db | -2.99 | -3.32 | -0.33 | |Δ|≤1 | pass |
| chorus_29_1_S7_noise | feedback | g2_over_gw | -0.27 | -0.22 | 0.05 | |Δ|≤0.1 | pass |
| chorus_29_1_S7_noise | LFO | lfo_amp_ms | 1.80 | 2.51 | 0.71 | info |  |
| chorus_29_1_S7_noise | delay | base_delay_ms | 4.03 | 5.00 | 0.97 | info |  |
| chorus_29_1_S7_noise | L/R | corr_lr | 1.00 | 0.68 | -0.32 | info |  |
| chorus_29_1_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_29_1_S7_tone | L | level_delta_db | -18.28 | -18.05 | 0.23 | info |  |
| chorus_29_1_S7_tone | 997 Hz | carrier_dbfs | -18.83 | -16.83 | 2.00 | |Δ|≤1 (info) |  |
| chorus_29_1_S7_tone | sideband | dom_sb_df_hz | -18.71 | -13.10 | 5.62 | info |  |
| chorus_29_1_S7_tone | L/R | corr_lr | 1.00 | 0.64 | -0.36 | info |  |
| chorus_30_0_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_30_0_S7_noise | L | level_delta_db | -21.26 | -21.39 | -0.13 | info |  |
| chorus_30_0_S7_noise | LFO | lfo_hz | 1.87 | 1.87 | -0.04 | |Δ%|≤1 | pass |
| chorus_30_0_S7_noise | dry | g_dry | 1.00 | 1.00 | -0.00 | |Δ|≤0.05 | pass |
| chorus_30_0_S7_noise | wet/dry | wet_dry_db | -3.54 | -3.90 | -0.36 | |Δ|≤1 | pass |
| chorus_30_0_S7_noise | feedback | g2_over_gw | -0.02 | 0.00 | 0.02 | |Δ|≤0.1 | pass |
| chorus_30_0_S7_noise | LFO | lfo_amp_ms | 1.80 | 1.86 | 0.06 | info |  |
| chorus_30_0_S7_noise | delay | base_delay_ms | 2.03 | 3.25 | 1.22 | info |  |
| chorus_30_0_S7_noise | L/R | corr_lr | 1.00 | 0.71 | -0.29 | info |  |
| chorus_30_0_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_30_0_S7_tone | L | level_delta_db | -18.52 | -19.36 | -0.84 | info |  |
| chorus_30_0_S7_tone | 997 Hz | carrier_dbfs | -18.79 | -18.25 | 0.55 | |Δ|≤1 (info) |  |
| chorus_30_0_S7_tone | sideband | dom_sb_df_hz | -18.71 | 18.69 | 37.40 | info |  |
| chorus_30_0_S7_tone | L/R | corr_lr | 1.00 | 0.61 | -0.39 | info |  |
| chorus_30_0.25_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_30_0.25_S7_noise | L | level_delta_db | -21.22 | -21.36 | -0.14 | info |  |
| chorus_30_0.25_S7_noise | LFO | lfo_hz | 1.87 | 1.87 | -0.04 | |Δ%|≤1 | pass |
| chorus_30_0.25_S7_noise | dry | g_dry | 1.00 | 1.00 | -0.00 | |Δ|≤0.05 | pass |
| chorus_30_0.25_S7_noise | wet/dry | wet_dry_db | -3.41 | -3.78 | -0.38 | |Δ|≤1 | pass |
| chorus_30_0.25_S7_noise | feedback | g2_over_gw | -0.17 | -0.15 | 0.02 | |Δ|≤0.1 | pass |
| chorus_30_0.25_S7_noise | LFO | lfo_amp_ms | 1.80 | 1.86 | 0.06 | info |  |
| chorus_30_0.25_S7_noise | delay | base_delay_ms | 2.02 | 3.25 | 1.23 | info |  |
| chorus_30_0.25_S7_noise | L/R | corr_lr | 1.00 | 0.71 | -0.29 | info |  |
| chorus_30_0.25_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_30_0.25_S7_tone | L | level_delta_db | -18.51 | -19.30 | -0.79 | info |  |
| chorus_30_0.25_S7_tone | 997 Hz | carrier_dbfs | -18.83 | -18.22 | 0.61 | |Δ|≤1 (info) |  |
| chorus_30_0.25_S7_tone | sideband | dom_sb_df_hz | -18.71 | 18.69 | 37.40 | info |  |
| chorus_30_0.25_S7_tone | L/R | corr_lr | 1.00 | 0.60 | -0.40 | info |  |
| chorus_30_0.75_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_30_0.75_S7_noise | L | level_delta_db | -20.77 | -20.94 | -0.17 | info |  |
| chorus_30_0.75_S7_noise | LFO | lfo_hz | 1.87 | 1.87 | -0.04 | |Δ%|≤1 | pass |
| chorus_30_0.75_S7_noise | dry | g_dry | 1.00 | 1.00 | -0.00 | |Δ|≤0.05 | pass |
| chorus_30_0.75_S7_noise | wet/dry | wet_dry_db | -2.13 | -2.52 | -0.39 | |Δ|≤1 | pass |
| chorus_30_0.75_S7_noise | feedback | g2_over_gw | -0.46 | -0.44 | 0.02 | |Δ|≤0.1 | pass |
| chorus_30_0.75_S7_noise | LFO | lfo_amp_ms | 1.85 | 1.92 | 0.06 | info |  |
| chorus_30_0.75_S7_noise | delay | base_delay_ms | 3.97 | 4.37 | 0.40 | info |  |
| chorus_30_0.75_S7_noise | L/R | corr_lr | 1.00 | 0.64 | -0.36 | info |  |
| chorus_30_0.75_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_30_0.75_S7_tone | L | level_delta_db | -17.70 | -18.76 | -1.06 | info |  |
| chorus_30_0.75_S7_tone | 997 Hz | carrier_dbfs | -18.82 | -18.23 | 0.59 | |Δ|≤1 (info) |  |
| chorus_30_0.75_S7_tone | sideband | dom_sb_df_hz | -18.71 | -18.71 | 0.01 | info |  |
| chorus_30_0.75_S7_tone | L/R | corr_lr | 1.00 | 0.51 | -0.49 | info |  |
| chorus_30_1_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_30_1_S7_noise | L | level_delta_db | -20.04 | -20.27 | -0.22 | info |  |
| chorus_30_1_S7_noise | LFO | lfo_hz | 1.87 | 1.87 | -0.04 | |Δ%|≤1 | pass |
| chorus_30_1_S7_noise | dry | g_dry | 1.00 | 1.00 | -0.00 | |Δ|≤0.05 | pass |
| chorus_30_1_S7_noise | wet/dry | wet_dry_db | -0.42 | -0.85 | -0.42 | |Δ|≤1 | pass |
| chorus_30_1_S7_noise | feedback | g2_over_gw | -0.64 | -0.60 | 0.03 | |Δ|≤0.1 | pass |
| chorus_30_1_S7_noise | LFO | lfo_amp_ms | 2.24 | 2.20 | -0.04 | info |  |
| chorus_30_1_S7_noise | delay | base_delay_ms | 9.58 | 8.49 | -1.09 | info |  |
| chorus_30_1_S7_noise | L/R | corr_lr | 1.00 | 0.55 | -0.45 | info |  |
| chorus_30_1_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_30_1_S7_tone | L | level_delta_db | -16.25 | -17.88 | -1.63 | info |  |
| chorus_30_1_S7_tone | 997 Hz | carrier_dbfs | -18.80 | -18.28 | 0.53 | |Δ|≤1 (info) |  |
| chorus_30_1_S7_tone | sideband | dom_sb_df_hz | -18.71 | 18.69 | 37.40 | info |  |
| chorus_30_1_S7_tone | L/R | corr_lr | 1.00 | 0.40 | -0.60 | info |  |
| chorus_31_0_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_31_0_S7_noise | L | level_delta_db | -22.85 | -22.88 | -0.03 | info |  |
| chorus_31_0_S7_noise | LFO | lfo_hz | 0.00 | 0.00 | 0.00 | |Δ%|≤1 (info) |  |
| chorus_31_0_S7_noise | dry | g_dry | 1.00 | 1.00 | 0.00 | |Δ|≤0.05 | pass |
| chorus_31_0_S7_noise | wet/dry | wet_dry_lin | 0.00 | 0.00 | 0.00 | |Δ|≤0.05 | pass |
| chorus_31_0_S7_noise | feedback | g2_over_gw | 0.00 | 0.00 | 0.00 | |Δ|≤0.1 | pass |
| chorus_31_0_S7_noise | LFO | lfo_amp_ms | 0.00 | 0.00 | 0.00 | info |  |
| chorus_31_0_S7_noise | delay | base_delay_ms | 0.00 | 0.00 | 0.00 | info |  |
| chorus_31_0_S7_noise | L/R | corr_lr | 1.00 | 1.00 | 0.00 | info |  |
| chorus_31_0_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_31_0_S7_tone | L | level_delta_db | -21.14 | -21.12 | 0.03 | info |  |
| chorus_31_0_S7_tone | 997 Hz | carrier_dbfs | -18.22 | -18.23 | -0.01 | |Δ|≤1 | pass |
| chorus_31_0_S7_tone | sideband | dom_sb_df_hz | 0.00 | 0.00 | 0.00 | info |  |
| chorus_31_0_S7_tone | L/R | corr_lr | 1.00 | 1.00 | 0.00 | info |  |
| chorus_31_0.25_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_31_0.25_S7_noise | L | level_delta_db | -22.71 | -22.75 | -0.04 | info |  |
| chorus_31_0.25_S7_noise | LFO | lfo_hz | 1.87 | 1.87 | -0.04 | |Δ%|≤1 | pass |
| chorus_31_0.25_S7_noise | dry | g_dry | 1.00 | 1.00 | -0.00 | |Δ|≤0.05 | pass |
| chorus_31_0.25_S7_noise | wet/dry | wet_dry_db | -15.02 | -15.42 | -0.40 | |Δ|≤1 | pass |
| chorus_31_0.25_S7_noise | feedback | g2_over_gw | -0.31 | -0.30 | 0.02 | |Δ|≤0.1 | pass |
| chorus_31_0.25_S7_noise | LFO | lfo_amp_ms | 1.80 | 1.86 | 0.06 | info |  |
| chorus_31_0.25_S7_noise | delay | base_delay_ms | 2.02 | 3.25 | 1.23 | info |  |
| chorus_31_0.25_S7_noise | L/R | corr_lr | 1.00 | 0.97 | -0.03 | info |  |
| chorus_31_0.25_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_31_0.25_S7_tone | L | level_delta_db | -21.00 | -20.96 | 0.04 | info |  |
| chorus_31_0.25_S7_tone | 997 Hz | carrier_dbfs | -18.37 | -18.23 | 0.14 | |Δ|≤1 | pass |
| chorus_31_0.25_S7_tone | sideband | dom_sb_df_hz | -18.71 | -18.71 | 0.01 | info |  |
| chorus_31_0.25_S7_tone | L/R | corr_lr | 1.00 | 0.96 | -0.04 | info |  |
| chorus_31_0.5_S7_noise | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_31_0.5_S7_noise | L | level_delta_db | -22.33 | -22.40 | -0.07 | info |  |
| chorus_31_0.5_S7_noise | LFO | lfo_hz | 1.87 | 1.87 | -0.04 | |Δ%|≤1 | pass |
| chorus_31_0.5_S7_noise | dry | g_dry | 1.00 | 1.00 | -0.00 | |Δ|≤0.05 | pass |
| chorus_31_0.5_S7_noise | wet/dry | wet_dry_db | -9.00 | -9.40 | -0.40 | |Δ|≤1 | pass |
| chorus_31_0.5_S7_noise | feedback | g2_over_gw | -0.31 | -0.30 | 0.02 | |Δ|≤0.1 | pass |
| chorus_31_0.5_S7_noise | LFO | lfo_amp_ms | 1.80 | 1.86 | 0.06 | info |  |
| chorus_31_0.5_S7_noise | delay | base_delay_ms | 2.02 | 3.25 | 1.23 | info |  |
| chorus_31_0.5_S7_noise | L/R | corr_lr | 1.00 | 0.90 | -0.10 | info |  |
| chorus_31_0.5_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_31_0.5_S7_tone | L | level_delta_db | -20.35 | -20.53 | -0.18 | info |  |
| chorus_31_0.5_S7_tone | 997 Hz | carrier_dbfs | -18.52 | -18.23 | 0.30 | |Δ|≤1 | pass |
| chorus_31_0.5_S7_tone | sideband | dom_sb_df_hz | -18.71 | -18.71 | 0.01 | info |  |
| chorus_31_0.5_S7_tone | L/R | corr_lr | 1.00 | 0.85 | -0.15 | info |  |
| chorus_31_0.75_S7_tone | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_31_0.75_S7_tone | L | level_delta_db | -19.38 | -19.89 | -0.51 | info |  |
| chorus_31_0.75_S7_tone | 997 Hz | carrier_dbfs | -18.67 | -18.22 | 0.45 | |Δ|≤1 | pass |
| chorus_31_0.75_S7_tone | sideband | dom_sb_df_hz | -18.71 | -18.71 | 0.01 | info |  |
| chorus_31_0.75_S7_tone | L/R | corr_lr | 1.00 | 0.71 | -0.29 | info |  |
| chorus_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_mid_A01 | L | level_delta_db | -34.71 | -34.37 | 0.35 | info |  |
| chorus_mid_A01 | L/R | corr_lr | 1.00 | 0.61 | -0.39 | info |  |
| chorus_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_mid_A02 | L | level_delta_db | -29.46 | -28.54 | 0.92 | info |  |
| chorus_mid_A02 | L/R | corr_lr | 1.00 | 0.62 | -0.38 | info |  |
| chorus_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_mid_A04 | L | level_delta_db | -35.50 | -35.81 | -0.31 | info |  |
| chorus_mid_A04 | L/R | corr_lr | 1.00 | 0.63 | -0.37 | info |  |
| chorus_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_mid_A05 | L | level_delta_db | -43.38 | -43.30 | 0.08 | info |  |
| chorus_mid_A05 | L/R | corr_lr | 1.00 | 0.62 | -0.38 | info |  |
| chorus_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| chorus_mid_A06 | L | level_delta_db | -26.24 | -25.66 | 0.58 | info |  |
| chorus_mid_A06 | L/R | corr_lr | 1.00 | 0.63 | -0.37 | info |  |
| stereo_chorus_L | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| stereo_chorus_L | L | level_delta_db | -71.26 | -70.36 | 0.90 | info |  |
| stereo_chorus_L | echo1 | imp_echo1_dt_ms | 0.69 | 1.90 | 1.21 | info |  |
| stereo_chorus_L | L/R | corr_lr | 0.00 | 0.00 | 0.00 | info |  |
| stereo_chorus_R | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| stereo_chorus_R | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| stereo_chorus_R | echo1 | imp_echo1_dt_ms | 0.69 | 4.67 | 3.98 | info |  |
| stereo_chorus_R | L/R | corr_lr | 0.00 | 0.00 | 0.00 | info |  |
| stereo_chorus_LR | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| stereo_chorus_LR | L | level_delta_db | -71.26 | -70.36 | 0.90 | info |  |
| stereo_chorus_LR | echo1 | imp_echo1_dt_ms | 0.69 | 1.90 | 1.21 | info |  |
| stereo_chorus_LR | L/R | corr_lr | 1.00 | 0.89 | -0.11 | info |  |
| stereo_chorus_anti | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| stereo_chorus_anti | L | level_delta_db | -71.26 | -70.36 | 0.90 | info |  |
| stereo_chorus_anti | echo1 | imp_echo1_dt_ms | 0.69 | 1.90 | 1.21 | info |  |
| stereo_chorus_anti | L/R | corr_lr | -1.00 | -0.89 | 0.11 | info |  |

## Непройденные точки (0)

Нет.

## Замечания

- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-442b22644b2779e9-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121151-pedal-final2-chr/chorus_mid_A03_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'chrOn=1', '--set', 'chrRate=1.87', '--set', 'chrDepth=5', '--set', 'chrFb=5', '--set', 'chrMix=10', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-c0f9ecfc0e12d001-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121151-pedal-final2-chr/chorus_31_0.75_S7_noise_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'chrOn=1', '--set', 'chrRate=1.87', '--set', 'chrDepth=5', '--set', 'chrFb=5', '--set', 'chrMix=7.5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-c0f9ecfc0e12d001-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121151-pedal-final2-chr/chr_alloc_check_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1', '--set', 'preFxSecOn=1', '--set', 'chrOn=1', '--set', 'chrRate=10', '--set', 'chrDepth=10', '--set', 'chrFb=10', '--set', 'chrMix=10', '--alloc-check'] returned non-zero exit status 1.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
