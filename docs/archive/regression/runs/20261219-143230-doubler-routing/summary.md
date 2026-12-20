# Регрессия Doubler — doubler-routing

Запуск 20261219-143230, backend `plugin`, бинарник `build/archetype_render` (SHA-256 `500ca01752ea0200…`).
Кейсов: 28 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | failed_points | 0.00 | 59.00 | 59.00 | 0 из 182 | FAIL |

## Кейсы

| Кейс | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| doubler_3 | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 | FAIL |
| doubler_3 | peak_R_db | -16.27 | -18.00 | -1.73 | |Δ|≤0.1 | FAIL |
| doubler_3 | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| doubler_3 | wet_rms_db | 1.36 | -0.00 | -1.36 | |Δ|≤1 | FAIL |
| doubler_3 | corr0 | 0.00 | -0.00 | -0.00 | |Δ|≤0.02 | pass |
| doubler_3 | lag_ms | 3.00 | 3.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_3 | lag_ref_ms | 4.92 | 3.00 | -1.92 | |Δ|≤ (info) |  |
| doubler_3 | lag_spread_ms | 0.00 | 0.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_3 | lag_corr | 1.00 | 1.00 | -0.00 | |Δ|≤0.01 | pass |
| doubler_6 | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 | FAIL |
| doubler_6 | peak_R_db | -16.22 | -18.00 | -1.78 | |Δ|≤0.1 | FAIL |
| doubler_6 | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| doubler_6 | wet_rms_db | 1.36 | 0.00 | -1.36 | |Δ|≤1 | FAIL |
| doubler_6 | corr0 | -0.00 | -0.00 | 0.00 | |Δ|≤0.02 | pass |
| doubler_6 | lag_ms | 6.00 | 6.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_6 | lag_ref_ms | 16.25 | 6.00 | -10.25 | |Δ|≤ (info) |  |
| doubler_6 | lag_spread_ms | 0.00 | 0.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_6 | lag_corr | 1.00 | 1.00 | -0.00 | |Δ|≤0.01 | pass |
| doubler_9 | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 | FAIL |
| doubler_9 | peak_R_db | -16.27 | -18.00 | -1.73 | |Δ|≤0.1 | FAIL |
| doubler_9 | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| doubler_9 | wet_rms_db | 1.36 | -0.00 | -1.36 | |Δ|≤1 | FAIL |
| doubler_9 | corr0 | -0.00 | -0.00 | 0.00 | |Δ|≤0.02 | pass |
| doubler_9 | lag_ms | 9.00 | 9.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_9 | lag_ref_ms | 17.58 | 9.00 | -8.58 | |Δ|≤ (info) |  |
| doubler_9 | lag_spread_ms | 0.00 | 0.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_9 | lag_corr | 1.00 | 1.00 | -0.00 | |Δ|≤0.01 | pass |
| doubler_12 | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 | FAIL |
| doubler_12 | peak_R_db | -14.93 | -18.00 | -3.07 | |Δ|≤0.1 | FAIL |
| doubler_12 | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| doubler_12 | wet_rms_db | 1.36 | -0.00 | -1.36 | |Δ|≤1 | FAIL |
| doubler_12 | corr0 | 0.00 | 0.00 | 0.00 | |Δ|≤0.02 | pass |
| doubler_12 | lag_ms | 12.00 | 12.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_12 | lag_ref_ms | 26.25 | 12.00 | -14.25 | |Δ|≤ (info) |  |
| doubler_12 | lag_spread_ms | 0.00 | 0.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_12 | lag_corr | 1.00 | 1.00 | -0.00 | |Δ|≤0.01 | pass |
| doubler_16 | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 | FAIL |
| doubler_16 | peak_R_db | -16.05 | -18.00 | -1.95 | |Δ|≤0.1 | FAIL |
| doubler_16 | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| doubler_16 | wet_rms_db | 1.36 | 0.00 | -1.36 | |Δ|≤1 | FAIL |
| doubler_16 | corr0 | 0.00 | 0.00 | 0.00 | |Δ|≤0.02 | pass |
| doubler_16 | lag_ms | 16.00 | 16.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_16 | lag_ref_ms | 25.58 | 16.00 | -9.58 | |Δ|≤ (info) |  |
| doubler_16 | lag_spread_ms | 0.00 | 0.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_16 | lag_corr | 1.00 | 1.00 | -0.00 | |Δ|≤0.01 | pass |
| doubler_20 | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 | FAIL |
| doubler_20 | peak_R_db | -16.27 | -18.00 | -1.73 | |Δ|≤0.1 | FAIL |
| doubler_20 | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| doubler_20 | wet_rms_db | 1.36 | 0.00 | -1.36 | |Δ|≤1 | FAIL |
| doubler_20 | corr0 | 0.00 | -0.00 | -0.00 | |Δ|≤0.02 | pass |
| doubler_20 | lag_ms | 20.00 | 20.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_20 | lag_ref_ms | 26.25 | 20.00 | -6.25 | |Δ|≤ (info) |  |
| doubler_20 | lag_spread_ms | 0.00 | 0.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_20 | lag_corr | 1.00 | 1.00 | -0.00 | |Δ|≤0.01 | pass |
| doubler_6_r2 | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 | FAIL |
| doubler_6_r2 | peak_R_db | -15.23 | -18.00 | -2.77 | |Δ|≤0.1 | FAIL |
| doubler_6_r2 | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| doubler_6_r2 | wet_rms_db | 1.36 | 0.00 | -1.36 | |Δ|≤1 | FAIL |
| doubler_6_r2 | corr0 | -0.00 | -0.00 | 0.00 | |Δ|≤0.02 | pass |
| doubler_6_r2 | lag_ms | 6.00 | 6.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_6_r2 | lag_ref_ms | 18.92 | 6.00 | -12.92 | |Δ|≤ (info) |  |
| doubler_6_r2 | lag_spread_ms | 0.00 | 0.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_6_r2 | lag_corr | 1.00 | 1.00 | -0.00 | |Δ|≤0.01 | pass |
| doubler_6_r3 | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 | FAIL |
| doubler_6_r3 | peak_R_db | -16.27 | -18.00 | -1.73 | |Δ|≤0.1 | FAIL |
| doubler_6_r3 | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| doubler_6_r3 | wet_rms_db | 1.36 | 0.00 | -1.36 | |Δ|≤1 | FAIL |
| doubler_6_r3 | corr0 | -0.00 | -0.00 | 0.00 | |Δ|≤0.02 | pass |
| doubler_6_r3 | lag_ms | 6.00 | 6.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_6_r3 | lag_ref_ms | 10.92 | 6.00 | -4.92 | |Δ|≤ (info) |  |
| doubler_6_r3 | lag_spread_ms | 0.00 | 0.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_6_r3 | lag_corr | 1.00 | 1.00 | -0.00 | |Δ|≤0.01 | pass |
| doubler_6_A01 | peak_L_db | -10.98 | -10.99 | -0.01 | |Δ|≤0.1 | pass |
| doubler_6_A01 | peak_R_db | -10.32 | -10.99 | -0.67 | |Δ|≤0.1 | FAIL |
| doubler_6_A01 | dry_L_db | 0.01 | 0.00 | -0.01 | |Δ|≤0.2 | pass |
| doubler_6_A01 | wet_rms_db | 1.28 | 0.00 | -1.28 | |Δ|≤1 | FAIL |
| doubler_6_A01 | corr0 | -0.02 | -0.16 | -0.14 | |Δ|≤0.02 | FAIL |
| doubler_6_A01 | lag_ms | 6.00 | 6.00 | 0.00 | |Δ|≤0.05 | pass |
| doubler_6_A01 | lag_ref_ms | 13.07 | 6.00 | -7.07 | |Δ|≤ (info) |  |
| doubler_6_A01 | lag_spread_ms | 11.98 | 0.00 | -11.98 | |Δ|≤0.05 | FAIL |
| doubler_6_A01 | lag_corr | 0.57 | 1.00 | 0.43 | |Δ|≤0.01 | FAIL |
| doubler_6_A02 | peak_L_db | -8.55 | -8.57 | -0.01 | |Δ|≤0.1 | pass |
| doubler_6_A02 | peak_R_db | -6.82 | -8.57 | -1.74 | |Δ|≤0.1 | FAIL |
| doubler_6_A02 | dry_L_db | 0.01 | 0.00 | -0.01 | |Δ|≤0.2 | pass |
| doubler_6_A02 | wet_rms_db | 1.32 | 0.00 | -1.32 | |Δ|≤1 | FAIL |
| doubler_6_A02 | corr0 | 0.00 | 0.00 | 0.00 | |Δ|≤0.02 | pass |
| doubler_6_A02 | lag_ms | 6.00 | 6.00 | 0.00 | |Δ|≤0.05 | pass |
| doubler_6_A02 | lag_ref_ms | 13.56 | 6.00 | -7.56 | |Δ|≤ (info) |  |
| doubler_6_A02 | lag_spread_ms | 6.70 | 0.00 | -6.70 | |Δ|≤0.05 | FAIL |
| doubler_6_A02 | lag_corr | 0.43 | 1.00 | 0.57 | |Δ|≤0.01 | FAIL |
| doubler_6_A03 | peak_L_db | -10.48 | -10.50 | -0.01 | |Δ|≤0.1 | pass |
| doubler_6_A03 | peak_R_db | -8.85 | -10.50 | -1.65 | |Δ|≤0.1 | FAIL |
| doubler_6_A03 | dry_L_db | 0.02 | 0.00 | -0.02 | |Δ|≤0.2 | pass |
| doubler_6_A03 | wet_rms_db | 1.29 | -0.00 | -1.29 | |Δ|≤1 | FAIL |
| doubler_6_A03 | corr0 | -0.02 | -0.03 | -0.01 | |Δ|≤0.02 | pass |
| doubler_6_A03 | lag_ms | 6.00 | 6.00 | 0.00 | |Δ|≤0.05 | pass |
| doubler_6_A03 | lag_ref_ms | 8.34 | 6.00 | -2.34 | |Δ|≤ (info) |  |
| doubler_6_A03 | lag_spread_ms | 9.32 | 0.00 | -9.32 | |Δ|≤0.05 | FAIL |
| doubler_6_A03 | lag_corr | 0.38 | 1.00 | 0.62 | |Δ|≤0.01 | FAIL |
| doubler_6_A04 | peak_L_db | -15.83 | -15.82 | 0.00 | |Δ|≤0.1 | pass |
| doubler_6_A04 | peak_R_db | -15.19 | -15.82 | -0.64 | |Δ|≤0.1 | FAIL |
| doubler_6_A04 | dry_L_db | 0.01 | 0.00 | -0.01 | |Δ|≤0.2 | pass |
| doubler_6_A04 | wet_rms_db | 1.29 | -0.00 | -1.29 | |Δ|≤1 | FAIL |
| doubler_6_A04 | corr0 | -0.04 | 0.10 | 0.14 | |Δ|≤0.02 | FAIL |
| doubler_6_A04 | lag_ms | 6.00 | 6.00 | 0.00 | |Δ|≤0.05 | pass |
| doubler_6_A04 | lag_ref_ms | 14.78 | 6.00 | -8.78 | |Δ|≤ (info) |  |
| doubler_6_A04 | lag_spread_ms | 9.66 | 0.00 | -9.66 | |Δ|≤0.05 | FAIL |
| doubler_6_A04 | lag_corr | 0.35 | 1.00 | 0.65 | |Δ|≤0.01 | FAIL |
| doubler_6_A05 | peak_L_db | -23.87 | -23.88 | -0.01 | |Δ|≤0.1 | pass |
| doubler_6_A05 | peak_R_db | -22.57 | -23.88 | -1.31 | |Δ|≤0.1 | FAIL |
| doubler_6_A05 | dry_L_db | 0.01 | 0.00 | -0.01 | |Δ|≤0.2 | pass |
| doubler_6_A05 | wet_rms_db | 1.34 | 0.00 | -1.34 | |Δ|≤1 | FAIL |
| doubler_6_A05 | corr0 | 0.08 | -0.09 | -0.17 | |Δ|≤0.02 | FAIL |
| doubler_6_A05 | lag_ms | 6.00 | 6.00 | 0.00 | |Δ|≤0.05 | pass |
| doubler_6_A05 | lag_ref_ms | 12.57 | 6.00 | -6.57 | |Δ|≤ (info) |  |
| doubler_6_A05 | lag_spread_ms | 8.77 | 0.00 | -8.77 | |Δ|≤0.05 | FAIL |
| doubler_6_A05 | lag_corr | 0.98 | 1.00 | 0.02 | |Δ|≤0.01 | FAIL |
| doubler_6_A06 | peak_L_db | -8.30 | -8.32 | -0.01 | |Δ|≤0.1 | pass |
| doubler_6_A06 | peak_R_db | -7.00 | -8.32 | -1.31 | |Δ|≤0.1 | FAIL |
| doubler_6_A06 | dry_L_db | 0.01 | 0.00 | -0.01 | |Δ|≤0.2 | pass |
| doubler_6_A06 | wet_rms_db | 1.27 | -0.00 | -1.27 | |Δ|≤1 | FAIL |
| doubler_6_A06 | corr0 | 0.01 | 0.02 | 0.02 | |Δ|≤0.02 | pass |
| doubler_6_A06 | lag_ms | 6.00 | 6.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_6_A06 | lag_ref_ms | 9.71 | 6.00 | -3.71 | |Δ|≤ (info) |  |
| doubler_6_A06 | lag_spread_ms | 13.94 | 0.00 | -13.94 | |Δ|≤0.05 | FAIL |
| doubler_6_A06 | lag_corr | 0.20 | 1.00 | 0.80 | |Δ|≤0.01 | FAIL |
| mono_route_L | peak_L_db | -23.96 | -24.02 | -0.06 | |Δ|≤0.1 | pass |
| mono_route_L | peak_R_db | -23.96 | -24.02 | -0.06 | |Δ|≤0.1 | pass |
| mono_route_L | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| mono_route_L | wet_rms_db | 0.06 | 0.00 | -0.06 | |Δ|≤1 | pass |
| mono_route_L | corr0 | 1.00 | 1.00 | 0.00 | |Δ|≤0.02 | pass |
| mono_route_R | peak_L_db | -23.96 | -24.02 | -0.06 | |Δ|≤0.1 | pass |
| mono_route_R | peak_R_db | -23.96 | -24.02 | -0.06 | |Δ|≤0.1 | pass |
| mono_route_R | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| mono_route_R | wet_rms_db | 0.06 | 0.00 | -0.06 | |Δ|≤1 | pass |
| mono_route_R | corr0 | 1.00 | 1.00 | 0.00 | |Δ|≤0.02 | pass |
| mono_route_LR | peak_L_db | -17.94 | -18.00 | -0.06 | |Δ|≤0.1 | pass |
| mono_route_LR | peak_R_db | -17.94 | -18.00 | -0.06 | |Δ|≤0.1 | pass |
| mono_route_LR | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| mono_route_LR | wet_rms_db | 0.06 | 0.00 | -0.06 | |Δ|≤1 | pass |
| mono_route_LR | corr0 | 1.00 | 1.00 | 0.00 | |Δ|≤0.02 | pass |
| mono_route_anti | peak_L_db | -150.00 | -150.00 | 0.00 | |Δ|≤0.1 | pass |
| mono_route_anti | peak_R_db | -150.00 | -150.00 | 0.00 | |Δ|≤0.1 | pass |
| mono_route_anti | corr0 | 0.00 | 0.00 | 0.00 | |Δ|≤0.02 | pass |
| stereo_baseline_L | peak_L_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_baseline_L | peak_R_db | -150.00 | -150.00 | 0.00 | |Δ|≤0.1 | pass |
| stereo_baseline_L | dry_L_db | 0.04 | 0.00 | -0.04 | |Δ|≤0.2 | pass |
| stereo_baseline_L | wet_rms_db | -150.00 | -150.00 | 0.00 | |Δ|≤1 | pass |
| stereo_baseline_L | corr0 | 0.00 | 0.00 | 0.00 | |Δ|≤0.02 | pass |
| stereo_doubler_L | peak_L_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_doubler_L | peak_R_db | -150.00 | -150.00 | 0.00 | |Δ|≤0.1 | pass |
| stereo_doubler_L | dry_L_db | 0.04 | 0.00 | -0.04 | |Δ|≤0.2 | pass |
| stereo_doubler_L | wet_rms_db | -150.00 | -150.00 | 0.00 | |Δ|≤1 | pass |
| stereo_doubler_L | corr0 | 0.00 | 0.00 | 0.00 | |Δ|≤0.02 | pass |
| stereo_baseline_R | peak_L_db | -150.00 | -150.00 | 0.00 | |Δ|≤0.1 | pass |
| stereo_baseline_R | peak_R_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_baseline_R | corr0 | 0.00 | 0.00 | 0.00 | |Δ|≤0.02 | pass |
| stereo_doubler_R | peak_L_db | -150.00 | -150.00 | 0.00 | |Δ|≤0.1 | pass |
| stereo_doubler_R | peak_R_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_doubler_R | corr0 | 0.00 | 0.00 | 0.00 | |Δ|≤0.02 | pass |
| stereo_baseline_LR | peak_L_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_baseline_LR | peak_R_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_baseline_LR | dry_L_db | 0.04 | 0.00 | -0.04 | |Δ|≤0.2 | pass |
| stereo_baseline_LR | wet_rms_db | 0.04 | 0.00 | -0.04 | |Δ|≤1 | pass |
| stereo_baseline_LR | corr0 | 1.00 | 1.00 | 0.00 | |Δ|≤0.02 | pass |
| stereo_doubler_LR | peak_L_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_doubler_LR | peak_R_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_doubler_LR | dry_L_db | 0.04 | 0.00 | -0.04 | |Δ|≤0.2 | pass |
| stereo_doubler_LR | wet_rms_db | 0.04 | 0.00 | -0.04 | |Δ|≤1 | pass |
| stereo_doubler_LR | corr0 | 1.00 | 1.00 | 0.00 | |Δ|≤0.02 | pass |
| stereo_baseline_anti | peak_L_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_baseline_anti | peak_R_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_baseline_anti | dry_L_db | 0.04 | 0.00 | -0.04 | |Δ|≤0.2 | pass |
| stereo_baseline_anti | wet_rms_db | 0.04 | 0.00 | -0.04 | |Δ|≤1 | pass |
| stereo_baseline_anti | corr0 | -1.00 | -1.00 | 0.00 | |Δ|≤0.02 | pass |
| stereo_doubler_anti | peak_L_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_doubler_anti | peak_R_db | -17.96 | -18.00 | -0.04 | |Δ|≤0.1 | pass |
| stereo_doubler_anti | dry_L_db | 0.04 | 0.00 | -0.04 | |Δ|≤0.2 | pass |
| stereo_doubler_anti | wet_rms_db | 0.04 | 0.00 | -0.04 | |Δ|≤1 | pass |
| stereo_doubler_anti | corr0 | -1.00 | -1.00 | 0.00 | |Δ|≤0.02 | pass |
| doubler_12_repeat | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 | FAIL |
| doubler_12_repeat | peak_R_db | -16.27 | -18.00 | -1.73 | |Δ|≤0.1 | FAIL |
| doubler_12_repeat | dry_L_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.2 | pass |
| doubler_12_repeat | wet_rms_db | 1.36 | -0.00 | -1.36 | |Δ|≤1 | FAIL |
| doubler_12_repeat | corr0 | -0.00 | 0.00 | 0.00 | |Δ|≤0.02 | pass |
| doubler_12_repeat | lag_ms | 12.00 | 12.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_12_repeat | lag_ref_ms | 13.92 | 12.00 | -1.92 | |Δ|≤ (info) |  |
| doubler_12_repeat | lag_spread_ms | 0.00 | 0.00 | -0.00 | |Δ|≤0.05 | pass |
| doubler_12_repeat | lag_corr | 1.00 | 1.00 | -0.00 | |Δ|≤0.01 | pass |
| doubler_6_A04_repeat | peak_L_db | -15.83 | -15.82 | 0.00 | |Δ|≤0.1 | pass |
| doubler_6_A04_repeat | peak_R_db | -13.78 | -15.82 | -2.05 | |Δ|≤0.1 | FAIL |
| doubler_6_A04_repeat | dry_L_db | 0.01 | 0.00 | -0.01 | |Δ|≤0.2 | pass |
| doubler_6_A04_repeat | wet_rms_db | 1.29 | -0.00 | -1.29 | |Δ|≤1 | FAIL |
| doubler_6_A04_repeat | corr0 | -0.01 | 0.10 | 0.11 | |Δ|≤0.02 | FAIL |
| doubler_6_A04_repeat | lag_ms | 6.00 | 6.00 | 0.00 | |Δ|≤0.05 | pass |
| doubler_6_A04_repeat | lag_ref_ms | 18.05 | 6.00 | -12.05 | |Δ|≤ (info) |  |
| doubler_6_A04_repeat | lag_spread_ms | 16.66 | 0.00 | -16.66 | |Δ|≤0.05 | FAIL |
| doubler_6_A04_repeat | lag_corr | 0.30 | 1.00 | 0.70 | |Δ|≤0.01 | FAIL |

`lag_ms`: эталон-колонка = Spread (мс) кейса, эталон сам выбирает случайную задержку 4,9–26 мс (`lag_ref_ms` — для справки). `dry_L_db`/`wet_rms_db` — RMS канала относительно ожидаемого сухого сигнала ((L+R)/2 в Mono, L в Stereo). Уровни ниже −150 dB считаются тишиной (−150).

## Непройденные точки (59)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| doubler_6_A05 | plugin |  | - | corr0 | 0.08 | -0.09 | -0.17 | |Δ|≤0.02 |
| doubler_6_A01 | plugin |  | - | corr0 | -0.02 | -0.16 | -0.14 | |Δ|≤0.02 |
| doubler_6_A04 | plugin |  | - | corr0 | -0.04 | 0.10 | 0.14 | |Δ|≤0.02 |
| doubler_6_A04_repeat | plugin |  | - | corr0 | -0.01 | 0.10 | 0.11 | |Δ|≤0.02 |
| doubler_6_A06 | plugin |  | - | lag_corr | 0.20 | 1.00 | 0.80 | |Δ|≤0.01 |
| doubler_6_A04_repeat | plugin |  | - | lag_corr | 0.30 | 1.00 | 0.70 | |Δ|≤0.01 |
| doubler_6_A04 | plugin |  | - | lag_corr | 0.35 | 1.00 | 0.65 | |Δ|≤0.01 |
| doubler_6_A03 | plugin |  | - | lag_corr | 0.38 | 1.00 | 0.62 | |Δ|≤0.01 |
| doubler_6_A02 | plugin |  | - | lag_corr | 0.43 | 1.00 | 0.57 | |Δ|≤0.01 |
| doubler_6_A01 | plugin |  | - | lag_corr | 0.57 | 1.00 | 0.43 | |Δ|≤0.01 |
| doubler_6_A05 | plugin |  | - | lag_corr | 0.98 | 1.00 | 0.02 | |Δ|≤0.01 |
| doubler_6_A04_repeat | plugin |  | - | lag_spread_ms | 16.66 | 0.00 | -16.66 | |Δ|≤0.05 |
| doubler_6_A06 | plugin |  | - | lag_spread_ms | 13.94 | 0.00 | -13.94 | |Δ|≤0.05 |
| doubler_6_A01 | plugin |  | - | lag_spread_ms | 11.98 | 0.00 | -11.98 | |Δ|≤0.05 |
| doubler_6_A04 | plugin |  | - | lag_spread_ms | 9.66 | 0.00 | -9.66 | |Δ|≤0.05 |
| doubler_6_A03 | plugin |  | - | lag_spread_ms | 9.32 | 0.00 | -9.32 | |Δ|≤0.05 |
| doubler_6_A05 | plugin |  | - | lag_spread_ms | 8.77 | 0.00 | -8.77 | |Δ|≤0.05 |
| doubler_6_A02 | plugin |  | - | lag_spread_ms | 6.70 | 0.00 | -6.70 | |Δ|≤0.05 |
| doubler_3 | plugin |  | - | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 |
| doubler_6 | plugin |  | - | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 |
| doubler_9 | plugin |  | - | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 |
| doubler_12 | plugin |  | - | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 |
| doubler_16 | plugin |  | - | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 |
| doubler_20 | plugin |  | - | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 |
| doubler_6_r2 | plugin |  | - | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 |
| doubler_6_r3 | plugin |  | - | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 |
| doubler_12_repeat | plugin |  | - | peak_L_db | -17.57 | -18.00 | -0.43 | |Δ|≤0.1 |
| doubler_12 | plugin |  | - | peak_R_db | -14.93 | -18.00 | -3.07 | |Δ|≤0.1 |
| doubler_6_r2 | plugin |  | - | peak_R_db | -15.23 | -18.00 | -2.77 | |Δ|≤0.1 |
| doubler_6_A04_repeat | plugin |  | - | peak_R_db | -13.78 | -15.82 | -2.05 | |Δ|≤0.1 |
| doubler_16 | plugin |  | - | peak_R_db | -16.05 | -18.00 | -1.95 | |Δ|≤0.1 |
| doubler_6 | plugin |  | - | peak_R_db | -16.22 | -18.00 | -1.78 | |Δ|≤0.1 |
| doubler_6_A02 | plugin |  | - | peak_R_db | -6.82 | -8.57 | -1.74 | |Δ|≤0.1 |
| doubler_3 | plugin |  | - | peak_R_db | -16.27 | -18.00 | -1.73 | |Δ|≤0.1 |
| doubler_9 | plugin |  | - | peak_R_db | -16.27 | -18.00 | -1.73 | |Δ|≤0.1 |
| doubler_20 | plugin |  | - | peak_R_db | -16.27 | -18.00 | -1.73 | |Δ|≤0.1 |
| doubler_6_r3 | plugin |  | - | peak_R_db | -16.27 | -18.00 | -1.73 | |Δ|≤0.1 |
| doubler_12_repeat | plugin |  | - | peak_R_db | -16.27 | -18.00 | -1.73 | |Δ|≤0.1 |
| doubler_6_A03 | plugin |  | - | peak_R_db | -8.85 | -10.50 | -1.65 | |Δ|≤0.1 |
| doubler_6_A06 | plugin |  | - | peak_R_db | -7.00 | -8.32 | -1.31 | |Δ|≤0.1 |
| doubler_6_A05 | plugin |  | - | peak_R_db | -22.57 | -23.88 | -1.31 | |Δ|≤0.1 |
| doubler_6_A01 | plugin |  | - | peak_R_db | -10.32 | -10.99 | -0.67 | |Δ|≤0.1 |
| doubler_6_A04 | plugin |  | - | peak_R_db | -15.19 | -15.82 | -0.64 | |Δ|≤0.1 |
| doubler_12 | plugin |  | - | wet_rms_db | 1.36 | -0.00 | -1.36 | |Δ|≤1 |
| doubler_6_r2 | plugin |  | - | wet_rms_db | 1.36 | 0.00 | -1.36 | |Δ|≤1 |
| doubler_16 | plugin |  | - | wet_rms_db | 1.36 | 0.00 | -1.36 | |Δ|≤1 |
| doubler_6 | plugin |  | - | wet_rms_db | 1.36 | 0.00 | -1.36 | |Δ|≤1 |
| doubler_9 | plugin |  | - | wet_rms_db | 1.36 | -0.00 | -1.36 | |Δ|≤1 |
| doubler_12_repeat | plugin |  | - | wet_rms_db | 1.36 | -0.00 | -1.36 | |Δ|≤1 |
| doubler_3 | plugin |  | - | wet_rms_db | 1.36 | -0.00 | -1.36 | |Δ|≤1 |
| doubler_20 | plugin |  | - | wet_rms_db | 1.36 | 0.00 | -1.36 | |Δ|≤1 |
| doubler_6_r3 | plugin |  | - | wet_rms_db | 1.36 | 0.00 | -1.36 | |Δ|≤1 |
| doubler_6_A05 | plugin |  | - | wet_rms_db | 1.34 | 0.00 | -1.34 | |Δ|≤1 |
| doubler_6_A02 | plugin |  | - | wet_rms_db | 1.32 | 0.00 | -1.32 | |Δ|≤1 |
| doubler_6_A04 | plugin |  | - | wet_rms_db | 1.29 | -0.00 | -1.29 | |Δ|≤1 |
| doubler_6_A04_repeat | plugin |  | - | wet_rms_db | 1.29 | -0.00 | -1.29 | |Δ|≤1 |
| doubler_6_A03 | plugin |  | - | wet_rms_db | 1.29 | -0.00 | -1.29 | |Δ|≤1 |
| doubler_6_A01 | plugin |  | - | wet_rms_db | 1.28 | 0.00 | -1.28 | |Δ|≤1 |
| doubler_6_A06 | plugin |  | - | wet_rms_db | 1.27 | -0.00 | -1.27 | |Δ|≤1 |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
