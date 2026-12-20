# Регрессия Transpose — plugin

Запуск 20261219-135300, backend `plugin`, бинарник `build/archetype_render` (SHA-256 `70254292fd863643…`).
Кейсов: 25 (^tr_[+-]\d\d$), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Сводка по группам

| Режим | Formant | Chug | мед. \|ΔRMS\| 82–3520, dB | макс. \|ΔRMS\| 82–3520 | макс. \|ΔRMS\| все | макс. \|cent\| все (эталон) | макс. \|cent\| 41–73 (эталон) | мед. Δresidual, dB | Итог |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| plugin |  | 0 | 0.05 | 1.09 | 5.44 | 55.13 (2.54) | 55.13 (2.54) | 4.02 | FAIL |

## Непройденные точки (26)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| tr_+08 | plugin |  | 41.2Hz | pitch_cents | 0.51 | -54.39 | 53.88 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+05 | plugin |  | 41.2Hz | pitch_cents | 0.17 | -54.05 | 53.88 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-04 | plugin |  | 41.2Hz | pitch_cents | 0.49 | -54.22 | 53.72 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-01 | plugin |  | 41.2Hz | pitch_cents | 0.22 | -53.93 | 53.72 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+07 | plugin |  | 41.2Hz | pitch_cents | 0.38 | -54.10 | 53.72 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-10 | plugin |  | 41.2Hz | pitch_cents | 1.43 | -55.13 | 53.69 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+09 | plugin |  | 41.2Hz | pitch_cents | 0.29 | -53.98 | 53.68 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+06 | plugin |  | 41.2Hz | pitch_cents | 0.08 | -53.75 | 53.67 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+11 | plugin |  | 41.2Hz | pitch_cents | 0.17 | -53.83 | 53.66 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+03 | plugin |  | 41.2Hz | pitch_cents | -0.25 | -53.89 | 53.65 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+01 | plugin |  | 41.2Hz | pitch_cents | -0.20 | -53.82 | 53.61 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+12 | plugin |  | 41.2Hz | pitch_cents | -0.18 | -53.78 | 53.60 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-02 | plugin |  | 41.2Hz | pitch_cents | 0.47 | -54.04 | 53.57 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+04 | plugin |  | 41.2Hz | pitch_cents | 0.13 | -53.69 | 53.56 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+10 | plugin |  | 41.2Hz | pitch_cents | 0.23 | -53.71 | 53.48 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-06 | plugin |  | 41.2Hz | pitch_cents | 0.77 | -54.01 | 53.24 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-03 | plugin |  | 41.2Hz | pitch_cents | 0.66 | -53.71 | 53.04 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-05 | plugin |  | 41.2Hz | pitch_cents | 1.17 | -54.00 | 52.84 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+02 | plugin |  | 41.2Hz | pitch_cents | 0.59 | -53.29 | 52.70 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-08 | plugin |  | 41.2Hz | pitch_cents | 1.41 | -53.80 | 52.39 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-07 | plugin |  | 41.2Hz | pitch_cents | 1.14 | -53.41 | 52.27 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-11 | plugin |  | 41.2Hz | pitch_cents | 1.73 | -53.84 | 52.11 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-09 | plugin |  | 41.2Hz | pitch_cents | 1.88 | -52.84 | 50.96 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-12 | plugin |  | 41.2Hz | pitch_cents | 2.54 | -53.28 | 50.74 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-12 | plugin |  | 82.41Hz | rms_db | -20.98 | -22.07 | -1.09 | |Δ|≤1 [82–3520 Hz] |
| tr_-11 | plugin |  | 82.41Hz | rms_db | -21.00 | -22.00 | -1.00 | |Δ|≤1 [82–3520 Hz] |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
