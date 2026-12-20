# Регрессия Delay — plugin-delay

Запуск 20261219-153630, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `cec5cc78eef36f45…`).
Кейсов: 50 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 250 | pass |

## Сводка Delay

- `first_repeat_ms`: |Δ| max = 0.27 мс (n=90)
- `repeat_level_db` (active): |Δ| median = 0.21 dB, max = 0.79 dB (n=155)
- `repeat_level_db` (info): |Δ| median = 0.60 dB, max = 5.99 dB (n=338)

## Стабильность Feedback 100 %

| Кейс | Метрика | Эталон / Нач. | Кандидат / Кон. | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| stereo_delay_anti | silence_db | -600.00 | -600.00 | 0.00 | ≤-120 | pass |
| stab_imp_pp1 | stability_peak_dbfs | 0.00 | -12.00 | -12.00 | ≤0 | pass |
| stab_imp_pp1 | stability_growth_db | -58.42 | -106.07 | -47.65 | ≤1 | pass |
| stab_imp_pp0 | stability_peak_dbfs | 0.00 | -12.00 | -12.00 | ≤0 | pass |
| stab_imp_pp0 | stability_growth_db | -58.17 | -137.06 | -78.89 | ≤1 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
