# TC-05 · архив предварительных измерений

Итоговые данные и уточнения по динамике приведены в [отчёте TC-05](tc05-low-tunings.md). Ниже сохранено состояние до захвата Thall.

Статус: сторона BuzzRig измерена, сторона Thall Amp **не снята** — `reaper-control` MCP не отвечает (`open_project`: `Timeout waiting for REAPER response`, `dsl_list_tracks`: `Failed to get tracks info`, после попытки запустить REAPER тоже). Нужно: запущенный REAPER с работающим MCP-мостом, затем `open_project` на [tc05_capture.RPP](../thall-chug-tc05/tc05_capture.RPP), `thall amp` по настройкам TC-02 (Shape Power = 1, Gate = 0, остальное выключено, Frequency mid/low/high), Chug 0/50/100 → `40209`, WAV в `thall-chug-tc05/work/`, затем `scripts/slotan` по [chug_slots.csv](../thall-chug-tc05/inputs/chug_slots.csv).

Сборка: `buzzrig_render` SHA-256 `e6972e83…` (после TC-04). Входы: [tc05_chug_in.wav](../thall-chug-tc05/inputs/tc05_chug_in.wav) (90 с: 10 натуральных нот E2/C2/A1/F♯1/E1 × −18/−30 dBFS + 20 сохранённых результатов Transpose E2 → 0/−4/−7/−10/−12, Live и HQ), скрипты в [scripts/](../thall-chug-tc05/scripts/), дельты: [buzzrig-chugonly-deltas.csv](../thall-chug-tc05/buzzrig-chugonly-deltas.csv).

## BuzzRig, Chug-only, Δ основной к Chug 0% (−18 dBFS, дБ)

| Нота (Гц) | 25% | 50% | 75% | 100% | Δ(осн/2-я гарм.) при 100% |
|---|---:|---:|---:|---:|---:|
| E2 82,4 | −1,41 | −2,50 | −2,86 | −2,31 | +1,48 |
| C2 65,4 | −2,19 | −4,24 | −4,97 | −3,67 | −1,01 |
| A1 55,0 | −2,70 | −5,81 | −7,51 | −5,50 | −3,35 |
| F♯1 46,2 | −2,97 | −7,00 | −10,66 | −7,87 | −5,81 |
| E1 41,2 | −3,03 | −7,39 | −12,80 | −9,64 | −7,36 |

Выводы:
1. Потеря основной подтверждена: 2,3…9,6 дБ при 100% (цель ≤ 2 дБ относительно Thall, у которого на 41–82 Гц ≈ 0 дБ по TC-02). Кривая немонотонна (75% хуже 100%) — подтверждает TC-07.
2. Натуральная нота и сохранённый Transpose той же высоты дают одинаковый эффект (расхождение ≤ 0,3 дБ; HQ −4…−10 — до 0,15 дБ по основной): потеря определяется частотой выхода, а не источником/режимом.
3. Полная цепь (E2, −12, 100%): Live −9,6 дБ, HQ −10,2 дБ по основной при −18 dBFS — согласуется с изолированным Chug.
4. Причина — статический HPF 68 Гц (Q 0,78) в `ChugShaper` ([BuzzRigEffects.cpp](../../../src/buzzrig/dsp/BuzzRigEffects.cpp)) и колокол 185 Гц/−5 дБ; изменение фильтра пока не вносилось (по плану — после сравнения с Thall).
