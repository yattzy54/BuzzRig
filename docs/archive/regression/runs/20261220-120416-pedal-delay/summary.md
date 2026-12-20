# Регрессия Delay — pedal-delay

Запуск 20261220-120416, backend `plugin`, бинарник `/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.v2` (SHA-256 `3e316fadf1647deb…`).
Кейсов: 56 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 262 | pass |

## Сводка Delay

- `first_repeat_ms`: |Δ| max = 0.27 мс (n=90)
- `repeat_level_db` (active): |Δ| median = 0.21 dB, max = 0.79 dB (n=155)
- `repeat_level_db` (info): |Δ| median = 0.60 dB, max = 5.99 dB (n=338)

## Стабильность Feedback 100 %

| Кейс | Метрика | Эталон / Нач. | Кандидат / Кон. | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| stereo_delay_anti | silence_db | -600.00 | -600.00 | 0.00 | ≤-120 | pass |
| stab_di_pp0_drive0 | stability_peak_dbfs | 0.00 | -9.76 | -9.76 | ≤0 | pass |
| stab_di_pp0_drive0 | stability_growth_db | -23.75 | -100.92 | -77.16 | ≤1 | pass |
| stab_di_pp0_drive4 | stability_peak_dbfs | 0.00 | -10.36 | -10.36 | ≤0 | pass |
| stab_di_pp0_drive4 | stability_growth_db | -24.29 | -103.99 | -79.70 | ≤1 | pass |
| stab_di_pp0_drive10 | stability_peak_dbfs | 0.00 | -9.56 | -9.56 | ≤0 | pass |
| stab_di_pp0_drive10 | stability_growth_db | -25.40 | -106.74 | -81.35 | ≤1 | pass |
| stab_di_pp1_drive0 | stability_peak_dbfs | 0.00 | -10.79 | -10.79 | ≤0 | pass |
| stab_di_pp1_drive0 | stability_growth_db | -25.54 | -67.47 | -41.93 | ≤1 | pass |
| stab_di_pp1_drive4 | stability_peak_dbfs | 0.00 | -11.17 | -11.17 | ≤0 | pass |
| stab_di_pp1_drive4 | stability_growth_db | -25.71 | -70.25 | -44.54 | ≤1 | pass |
| stab_di_pp1_drive10 | stability_peak_dbfs | 0.00 | -11.60 | -11.60 | ≤0 | pass |
| stab_di_pp1_drive10 | stability_growth_db | -26.09 | -72.45 | -46.37 | ≤1 | pass |
| stab_imp_pp1 | stability_peak_dbfs | 0.00 | -12.00 | -12.00 | ≤0 | pass |
| stab_imp_pp1 | stability_growth_db | -58.42 | -106.07 | -47.65 | ≤1 | pass |
| stab_imp_pp0 | stability_peak_dbfs | 0.00 | -12.00 | -12.00 | ≤0 | pass |
| stab_imp_pp0 | stability_growth_db | -58.17 | -137.06 | -78.89 | ≤1 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
