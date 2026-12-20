# Регрессия OD — pedal-final-od

Запуск 20261220-121056, backend `plugin`, бинарник `/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final` (SHA-256 `8e28f73136e8bc3b…`).
Кейсов: 32 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | tone_direction_db | 15.99 | 16.13 | 0.14 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | 15.44 | 16.14 | 0.70 | знак как у эталона, |cand|≥1 | pass |
| plugin | even_h2_max_dbc | -17.54 | -30.44 | -12.91 | ≥-50 | pass |
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 18 | pass |

## Агрегаты OD по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | drive 0 | tone_direction_db | 15.99 | 16.13 | 0.14 | знак как у эталона, |cand|≥1 | pass |
| * | drive 0.5 | tone_direction_db | 15.44 | 16.14 | 0.70 | знак как у эталона, |cand|≥1 | pass |
| * | S3 220/1000 Hz | even_h2_max_dbc | -17.54 | -30.44 | -12.91 | ≥-50 | pass |
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 18 | pass |

## Кейсы OD

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| pedal_17_0_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_0 | L | level_delta_db | -28.88 | -27.77 | 1.11 | info |  |
| pedal_17_0_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.98 | 0.98 | info |  |
| pedal_17_0_0 | S3 | thd_delta_median_db | 0.00 | 2.12 | 2.12 | info |  |
| pedal_17_0_0 | 220Hz −60→−3 | compression_db | -6.82 | -8.06 | -1.24 | info |  |
| pedal_17_0_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_0.5 | L | level_delta_db | -26.88 | -26.78 | 0.10 | info |  |
| pedal_17_0_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.52 | 1.52 | info |  |
| pedal_17_0_0.5 | S3 | thd_delta_median_db | 0.00 | 2.61 | 2.61 | info |  |
| pedal_17_0_0.5 | 220Hz −60→−3 | compression_db | -6.81 | -8.06 | -1.25 | info |  |
| pedal_17_0_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_1 | L | level_delta_db | -23.06 | -26.46 | -3.40 | info |  |
| pedal_17_0_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 2.71 | 2.71 | info |  |
| pedal_17_0_1 | S3 | thd_delta_median_db | 0.00 | 1.21 | 1.21 | info |  |
| pedal_17_0_1 | 220Hz −60→−3 | compression_db | -6.77 | -8.06 | -1.29 | info |  |
| pedal_17_0_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_S4_-18 | L | level_delta_db | -30.96 | -30.37 | 0.59 | info |  |
| pedal_17_0_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_S5 | L | level_delta_db | -26.88 | -27.48 | -0.60 | info |  |
| pedal_17_0_S5 | S5 | imd_abs_delta_median_db | 0.00 | 5.46 | 5.46 | info |  |
| pedal_17_0.5_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_0 | L | level_delta_db | -28.27 | -27.36 | 0.91 | info |  |
| pedal_17_0.5_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.08 | 1.08 | info |  |
| pedal_17_0.5_0 | S3 | thd_delta_median_db | 0.00 | -1.50 | -1.50 | info |  |
| pedal_17_0.5_0 | 220Hz −60→−3 | compression_db | -28.52 | -28.28 | 0.24 | info |  |
| pedal_17_0.5_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_0.5 | L | level_delta_db | -26.38 | -26.39 | -0.01 | info |  |
| pedal_17_0.5_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.34 | 1.34 | info |  |
| pedal_17_0.5_0.5 | S3 | thd_delta_median_db | 0.00 | 0.17 | 0.17 | info |  |
| pedal_17_0.5_0.5 | 220Hz −60→−3 | compression_db | -28.50 | -28.27 | 0.23 | info |  |
| pedal_17_0.5_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_1 | L | level_delta_db | -22.71 | -26.08 | -3.37 | info |  |
| pedal_17_0.5_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.87 | 1.87 | info |  |
| pedal_17_0.5_1 | S3 | thd_delta_median_db | 0.00 | -0.86 | -0.86 | info |  |
| pedal_17_0.5_1 | 220Hz −60→−3 | compression_db | -28.45 | -28.27 | 0.18 | info |  |
| pedal_17_0.5_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_S4_-18 | L | level_delta_db | -29.67 | -29.42 | 0.26 | info |  |
| pedal_17_0.5_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_S5 | L | level_delta_db | -25.90 | -26.62 | -0.72 | info |  |
| pedal_17_0.5_S5 | S5 | imd_abs_delta_median_db | 0.00 | 4.13 | 4.13 | info |  |
| pedal_17_1_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_0.5 | L | level_delta_db | -26.34 | -26.34 | -0.00 | info |  |
| pedal_17_1_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.32 | 1.32 | info |  |
| pedal_17_1_0.5 | S3 | thd_delta_median_db | 0.00 | 0.60 | 0.60 | info |  |
| pedal_17_1_0.5 | 220Hz −60→−3 | compression_db | -32.78 | -32.78 | 0.00 | info |  |
| pedal_17_1_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_S4_-18 | L | level_delta_db | -29.60 | -29.37 | 0.23 | info |  |
| pedal_17_1_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_S5 | L | level_delta_db | -25.86 | -26.57 | -0.71 | info |  |
| pedal_17_1_S5 | S5 | imd_abs_delta_median_db | 0.00 | 3.99 | 3.99 | info |  |
| pedal_17_0.25_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_17_0.25_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_17_0.25_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_17_0.25_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |

## Непройденные точки (0)

Нет.

## Замечания

- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-2a454f764dba2e7c-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/od_mid_A02_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=5', '--set', 'odLevel=5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-2b65506844ad6d33-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/od_mid_A06_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=5', '--set', 'odLevel=5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/od_alloc_check_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=10', '--set', 'odTone=10', '--set', 'odLevel=5', '--alloc-check'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_0.25_level_0.25_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=2.5', '--set', 'odLevel=2.5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_0.25_level_0.5_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=2.5', '--set', 'odLevel=5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_0.25_level_0.75_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=2.5', '--set', 'odLevel=7.5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_0.25_level_1_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=2.5', '--set', 'odLevel=10', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_0.75_level_0.25_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=7.5', '--set', 'odLevel=2.5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_0.75_level_0.5_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=7.5', '--set', 'odLevel=5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_0.75_level_0.75_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=7.5', '--set', 'odLevel=7.5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_0.75_level_0_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=7.5', '--set', 'odLevel=0', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_0.75_level_1_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=7.5', '--set', 'odLevel=10', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_1_0_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=10', '--set', 'odLevel=5', '--set', 'odTone=0', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-35ee7560c517df67-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/pedal_17_1_1_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=10', '--set', 'odLevel=5', '--set', 'odTone=10', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-442b22644b2779e9-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/od_mid_A03_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=5', '--set', 'odLevel=5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-4b774839689a6202-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/od_mid_A04_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=5', '--set', 'odLevel=5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-786cabdb63aa86df-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/od_mid_A05_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=5', '--set', 'odLevel=5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.
- рендер/анализ не удался: Command ['/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final', '--in', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/in-b35dc9a6364ed1c3-u.wav', '--out', '/private/tmp/claude-501/s/724825147025/scratchpad/pedal-regress/20261220-121056-pedal-final-od/od_mid_A01_plugin_f_c0.wav', '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', 'odDrive=5', '--set', 'odLevel=5', '--set', 'odTone=5', '--set', 'chug=0', '--set', 'stereoIn=0', '--set', 'tunerMute=0', '--set', 'revDark=0', '--set', 'ampUseNam=1', '--set', 'ampNormNam=1'] returned non-zero exit status 1.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
