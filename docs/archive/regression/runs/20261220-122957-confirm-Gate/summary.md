# Регрессия Gate — confirm-Gate

Запуск 20261220-122957, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `a8a715f74870ffa7…`).
Кейсов: 14 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 45 | pass |

## Кейсы Gate

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| gate_-72_220 | open_max@-57dB | gain_curve_db | -0.18 | -0.25 | -0.07 | |Δ|≤0.5 | pass |
| gate_-72_220 | trans_max@-78dB | gain_curve_db | -24.68 | -21.93 | 2.75 | |Δ|≤0.5 (info) |  |
| gate_-72_220 | open | open_close_level_dbfs | -60.00 | -60.00 | 0.00 | |Δ|≤1 | pass |
| gate_-72_220 | close | open_close_level_dbfs | -61.00 | -61.00 | 0.00 | |Δ|≤1 | pass |
| gate_-72_220 | hysteresis | hysteresis_db | 1.00 | 1.00 | 0.00 | |Δ|≤1 | pass |
| gate_-60_82 | open_max@-48dB | gain_curve_db | -0.06 | -0.13 | -0.07 | |Δ|≤0.5 | pass |
| gate_-60_82 | trans_max@-65dB | gain_curve_db | -16.32 | -16.78 | -0.46 | |Δ|≤0.5 (info) |  |
| gate_-60_82 | open | open_close_level_dbfs | -52.00 | -51.00 | 1.00 | |Δ|≤1 | pass |
| gate_-60_82 | close | open_close_level_dbfs | -53.00 | -52.00 | 1.00 | |Δ|≤1 | pass |
| gate_-60_82 | hysteresis | hysteresis_db | 1.00 | 1.00 | 0.00 | |Δ|≤1 | pass |
| gate_-60_220 | open_max@-48dB | gain_curve_db | -0.05 | -0.12 | -0.07 | |Δ|≤0.5 | pass |
| gate_-60_220 | trans_max@-65dB | gain_curve_db | -16.29 | -16.78 | -0.49 | |Δ|≤0.5 (info) |  |
| gate_-60_220 | open | open_close_level_dbfs | -52.00 | -51.00 | 1.00 | |Δ|≤1 | pass |
| gate_-60_220 | close | open_close_level_dbfs | -53.00 | -52.00 | 1.00 | |Δ|≤1 | pass |
| gate_-60_220 | hysteresis | hysteresis_db | 1.00 | 1.00 | 0.00 | |Δ|≤1 | pass |
| gate_-60_1000 | open_max@-50dB | gain_curve_db | -1.17 | -1.08 | 0.09 | |Δ|≤0.5 | pass |
| gate_-60_1000 | trans_max@-65dB | gain_curve_db | -16.27 | -16.74 | -0.47 | |Δ|≤0.5 (info) |  |
| gate_-60_1000 | open | open_close_level_dbfs | -51.00 | -52.00 | -1.00 | |Δ|≤1 | pass |
| gate_-60_1000 | close | open_close_level_dbfs | -52.00 | -53.00 | -1.00 | |Δ|≤1 | pass |
| gate_-60_1000 | hysteresis | hysteresis_db | 1.00 | 1.00 | 0.00 | |Δ|≤1 | pass |
| gate_-48_220 | open_max@-43dB | gain_curve_db | -2.74 | -2.81 | -0.07 | |Δ|≤0.5 | pass |
| gate_-48_220 | trans_max@-56dB | gain_curve_db | -16.81 | -17.61 | -0.79 | |Δ|≤0.5 (info) |  |
| gate_-48_220 | open | open_close_level_dbfs | -43.00 | -43.00 | 0.00 | |Δ|≤1 | pass |
| gate_-48_220 | close | open_close_level_dbfs | -44.00 | -44.00 | 0.00 | |Δ|≤1 | pass |
| gate_-48_220 | hysteresis | hysteresis_db | 1.00 | 1.00 | 0.00 | |Δ|≤1 | pass |
| gate_-36_220 | open_max@-31dB | gain_curve_db | -0.11 | -0.21 | -0.10 | |Δ|≤0.5 | pass |
| gate_-36_220 | trans_max@-46dB | gain_curve_db | -16.00 | -17.15 | -1.15 | |Δ|≤0.5 (info) |  |
| gate_-36_220 | open | open_close_level_dbfs | -34.00 | -34.00 | 0.00 | |Δ|≤1 | pass |
| gate_-36_220 | close | open_close_level_dbfs | -35.00 | -35.00 | 0.00 | |Δ|≤1 | pass |
| gate_-36_220 | hysteresis | hysteresis_db | 1.00 | 1.00 | 0.00 | |Δ|≤1 | pass |
| gate_-24_220 | open_max@-20dB | gain_curve_db | -0.43 | -0.64 | -0.20 | |Δ|≤0.5 | pass |
| gate_-24_220 | trans_max@-37dB | gain_curve_db | -24.78 | -22.22 | 2.55 | |Δ|≤0.5 (info) |  |
| gate_-24_220 | open | open_close_level_dbfs | -22.00 | -22.00 | 0.00 | |Δ|≤1 | pass |
| gate_-24_220 | close | open_close_level_dbfs | -23.00 | -23.00 | 0.00 | |Δ|≤1 | pass |
| gate_-24_220 | hysteresis | hysteresis_db | 1.00 | 1.00 | 0.00 | |Δ|≤1 | pass |
| gate_m60_A02 | open_med_abs | gain_curve_db | 0.00 | 0.02 | 0.02 | |Δ|≤0.5 | pass |
| gate_m60_A02 | open_max_abs | gain_curve_db | 0.00 | 1.75 | 1.75 | |Δ|≤0.5 (info) |  |
| gate_m60_A02 | trans_med | di_transition_db | 0.00 | -0.02 | -0.02 | |Δ|≤ (info) |  |
| gate_m60_A02 | trans_p90_abs | di_transition_db | 0.00 | 0.02 | 0.02 | |Δ|≤ (info) |  |
| gate_m60_A05 | open_med_abs | gain_curve_db | 0.00 | 0.01 | 0.01 | |Δ|≤0.5 | pass |
| gate_m60_A05 | open_max_abs | gain_curve_db | 0.00 | 2.74 | 2.74 | |Δ|≤0.5 (info) |  |
| gate_m60_A05 | trans_med | di_transition_db | 0.00 | -0.02 | -0.02 | |Δ|≤ (info) |  |
| gate_m60_A05 | trans_p90_abs | di_transition_db | 0.00 | 0.17 | 0.17 | |Δ|≤ (info) |  |
| dynamic_gate_0 | atk_b0 | attack_release_ms | — | 0.00 | — | |Δ|≤ (info) |  |
| dynamic_gate_0 | b1 | gain_curve_db | 0.02 | 0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0 | atk_b1 | attack_release_ms | 3.00 | 0.00 | -3.00 | |Δ|≤ (info) |  |
| dynamic_gate_0 | b2 | gain_curve_db | 0.02 | 0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0 | atk_b2 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0 | b3 | gain_curve_db | 0.02 | 0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0 | atk_b3 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0 | b4 | gain_curve_db | 0.02 | 0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0 | atk_b4 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0 | b5 | gain_curve_db | 0.02 | 0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0 | atk_b5 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0 | rel_s0 | attack_release_ms | 319.00 | — | — | |Δ|≤ (info) |  |
| dynamic_gate_0.25 | atk_b0 | attack_release_ms | — | 14.00 | — | |Δ|≤ (info) |  |
| dynamic_gate_0.25 | atk_b1 | attack_release_ms | 11.00 | 10.00 | -1.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.25 | b2 | gain_curve_db | 0.02 | -0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0.25 | atk_b2 | attack_release_ms | 2.00 | 3.00 | 1.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.25 | b3 | gain_curve_db | 0.02 | 0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0.25 | atk_b3 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.25 | b4 | gain_curve_db | 0.02 | -0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0.25 | atk_b4 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.25 | b5 | gain_curve_db | 0.02 | 0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0.25 | atk_b5 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.25 | rel_s0 | attack_release_ms | 476.00 | 478.00 | 2.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.5 | atk_b1 | attack_release_ms | 16.00 | 15.00 | -1.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.5 | atk_b2 | attack_release_ms | 11.00 | 11.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.5 | b3 | gain_curve_db | 0.02 | 0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0.5 | atk_b3 | attack_release_ms | 2.00 | 3.00 | 1.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.5 | b4 | gain_curve_db | 0.02 | -0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0.5 | atk_b4 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.5 | b5 | gain_curve_db | 0.02 | -0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0.5 | atk_b5 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.5 | rel_s0 | attack_release_ms | 1410.00 | 1407.00 | -3.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.5 | rel_s1 | attack_release_ms | 24.00 | — | — | |Δ|≤ (info) |  |
| dynamic_gate_0.75 | atk_b3 | attack_release_ms | 12.00 | 13.00 | 1.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.75 | b4 | gain_curve_db | 0.02 | 0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0.75 | atk_b4 | attack_release_ms | 3.00 | 4.00 | 1.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.75 | b5 | gain_curve_db | 0.02 | -0.00 | -0.02 | |Δ|≤0.5 | pass |
| dynamic_gate_0.75 | atk_b5 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.75 | rel_s0 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_0.75 | rel_s1 | attack_release_ms | 24.00 | 33.00 | 9.00 | |Δ|≤ (info) |  |
| dynamic_gate_1 | atk_b4 | attack_release_ms | 20.00 | 15.00 | -5.00 | |Δ|≤ (info) |  |
| dynamic_gate_1 | b5 | gain_curve_db | -1.97 | -2.08 | -0.11 | |Δ|≤0.5 | pass |
| dynamic_gate_1 | atk_b5 | attack_release_ms | 15.00 | 13.00 | -2.00 | |Δ|≤ (info) |  |
| dynamic_gate_1 | rel_s0 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |
| dynamic_gate_1 | rel_s1 | attack_release_ms | 0.00 | 0.00 | 0.00 | |Δ|≤ (info) |  |

Примечание: в `gate-curve.csv` эталон имеет симметричную кривую экспандера (`dn − up = 0.00 dB`), а `1 dB` разница `open − close` в `gate-thresholds.csv` определяется шагом ступеней S6 (1 dB).

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
