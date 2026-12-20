# Delay — Проверка этапа 3

Дата: 2026-12-19

## Регрессия `check_delay.py`

Команда:
```bash
cd /Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/docs/gojira-measurements/regression
python3 -I check_delay.py --scratch "$S/dly-check"
```

Сводка:
- **Итог**: **PASS** (246/246 активных проверок PASS, 0 FAIL; 338 информационных строк)
- **Кейсы**: 48
- **`first_repeat_ms` |Δ| max**: `0.292 ms` (n=90, допуск `±1 ms`)
- **`repeat_level_db` (active) |Δ|**: median `0.21 dB`, max `0.79 dB` (n=155, допуск `±1 dB`)
- **`repeat_level_db` (info) |Δ|**: median `0.61 dB`, max `5.94 dB` (n=338)

## Стабильность при Feedback 100% (`STAB`)

| Кейс | Peak (dBFS) | ≥0 dBFS | RMS max (first 10 s) | RMS (last 10 s) | Статус |
|---|---:|---:|---:|---:|---|
| `stab_di_pp0_drive0` | -9.76 | 0 | -23.8 dB | -100.9 dB | PASS |
| `stab_di_pp0_drive4` | -10.33 | 0 | -24.3 dB | -104.0 dB | PASS |
| `stab_di_pp0_drive10` | -9.54 | 0 | -25.4 dB | -106.8 dB | PASS |
| `stab_di_pp1_drive0` | -10.79 | 0 | -25.5 dB | -67.5 dB | PASS |
| `stab_di_pp1_drive4` | -11.17 | 0 | -25.7 dB | -70.2 dB | PASS |
| `stab_di_pp1_drive10` | -11.60 | 0 | -26.1 dB | -72.4 dB | PASS |
| `stab_imp_pp1` | -12.00 | 0 | -58.4 dB | -106.1 dB | PASS |
| `stab_imp_pp0` | -12.00 | 0 | -58.2 dB | -137.1 dB | PASS |

## Allocation check (`archetype_render --alloc-check`)

Во всех режимах (188 блоков на прогон, `alloc_check_probe_active = 1`):

| Режим | `new` calls | Блоков с аллокациями | Статус |
|---|---:|---:|---|
| Free, `dlyPingPong=0`, `dlyFb=50` | 0 | 0 | PASS |
| Free, `dlyPingPong=1`, `dlyFb=100` | 0 | 0 | PASS |
| Host Sync 1/8D (`dlyNote=4`), `--bpm 80` | 0 | 0 | PASS |
| Host Sync 1/8D (`dlyNote=4`), `--bpm 120` | 0 | 0 | PASS |
| Host Sync 1/8D (`dlyNote=4`), `--bpm 160` | 0 | 0 | PASS |

## Замечания / DSP-правки

Расхождений за пределами допусков нет. Блокеры отсутствуют.
