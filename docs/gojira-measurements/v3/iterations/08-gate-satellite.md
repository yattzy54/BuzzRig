# 08-gate-satellite · Gate / Key-Input как отдельный плагин

Дата 2026-12-22. База `d24593d` (начато на `5e2b457`, после fast-forward пересобрано и перепроверено). Статус: **PARTIAL** — проверено только офлайн; хосты, auval, прослушивание и Fortin Zuul не проверялись.

## Что сделано

- Цель `BuzzRigGate` (VST3, AU, Standalone; BzOt / BzGt; `com.BuzzOuter.BuzzRigGate`), `cmake/satellites/Gate.cmake`.
- DSP — тот же `src/buzzrig/dsp/KeyGate.h`, что у Studio Gate в BuzzRig; алгоритм и общие файлы не менялись.
- `src/card/modules/GateDesc.h`: `threshold`, `release`, `hold`, `range`, `hpf_sc`, `detector` (`Internal` / `Key-Input (DI)`), `bypass`, `mode` (`Gate` / `Expander`). Диапазоны, шаги, skew и умолчания равны `kg*` BuzzRig.
- Шины: Main 1→1, 2→2, 1→2; опциональный Key mono/stereo, по умолчанию выключен. Без шины Key детектор берёт Main («No Key bus routed - using Internal»). Подключённая тишина остаётся тишиной. PDC 0, хвост 0, host bypass — параметр `bypass` с кроссфейдом 15 мс.
- Редактор на `DesignTokens.h`: пять ручек, переключатели детектора и режима, Bypass, статус Key, GR, Export/Import.

`cmake/satellites/*.cmake` подключается из корневого `CMakeLists.txt` циклом `file(GLOB ...)` + `include`; в этом коммите корневой файл не менялся, подключение — задача интеграции. Из-за правила `*.cmake` в `.gitignore` файл добавлен через `git add -f`.

## Проверки (Release, Ninja)

`./build/buzzrig_gate_satellite_test` — 167 PASS, 0 FAIL. `buzzrig_key_host_test` — 93/0, `buzzrig_chug_satellite_test` — 34/0. VST3, AU, Standalone собраны (без установки). Предупреждений в исходниках сателлита нет (в тесте есть float-equal и int→double).

- **Побитно с `KeyGate`:** 44,1/48/96 кГц, Gate/Expander, Internal/Key, 7 раскладок, блоки 1/64/512/4096/случайные (4096 больше подготовленных 512).
- **С BuzzRig Studio Gate** (остальной тракт выключен, выход BuzzRig выровнен на его PDC 58): при Range/HPF по умолчанию различия не более 1 ULP (в сочетании Expander + Internal 2 отсчёта не побитны, в остальных трёх 0). При изменённых Range/HPF BuzzRig сглаживает их с умолчаний в первых блоках, сателлит стартует сразу с заданных; после 1 с расхождение ≤ 0,54e-6.
- **M3, синтетика, 48 кГц:** bursts 5/20/100 мс — атака 10–90 % 0,312 мс, Hold 12,000 мс, Release 24,98 мс, Range −60,000 dB; Range −10/−30/−90 и Hold 0/50 в допуске; затухающий Key — одно открытие и одно закрытие; гистерезис 4,75 dB (шаг уровня 0,25 dB, закрытие −46,5); HPF 55/120/400 Гц — около 3,0 dB на частоте среза; Expander 0/−3/−13/−23 dB (допуск 0,4); шум+тон на Main подавлен на 60 dB между bursts и не изменён внутри.
- **Key:** тишина, снятие и возврат шины, перестановка каналов Key и Main, противофазный stereo Key, Internal игнорирует Key.
- **Standalone без Key:** `disableNonMainBuses()` + `juce::AudioProcessorPlayer` с фиктивным устройством 1/2, 2/2, 1/1 — Key-Input побитно равен Internal. Само приложение с реальным устройством не запускалось.
- Параметры, JSON (атомарный отказ), state, bypass, 0 аллокаций `operator new` в `processBlock`, редактор (снимок просмотрен).

## Не проверено

- AU/VST3 в REAPER или другом хосте: сканирование, маршрутизация Key, восстановление проекта, automation; auval. AU в REAPER может подать тишину на неподключённый Key (08-key-host) — при выбранном Key-Input гейт тогда закрыт.
- Сравнение с Fortin Zuul, прослушивание на DI и реампе.
- Запуск Standalone, CPU, масштабирование окна, клавиатурная доступность. CLAP не подключён.
