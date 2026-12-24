# 16-ui-mod-eq · MOD тремя педалями и PRE-EQ на вкладке EQ

**Итог.** MOD — три разные педали с живыми экранами: провалы Phaser, гребёнка Flanger, задержка Chorus. Pre-EQ переехал на вкладку EQ кнопкой PRE-EQ в ряду моделей. Звук не менялся: рендер побитно равен базе. Предлагаемый статус: **partial** — хост, слух и вид смотрит владелец.

- **База:** `16-ui-gate` поверх `fde3d4d` (16-ui-pitch); написано на `1786516`, ветка `v3-ui-b`, 24.12.2026, Release, Ninja, arm64.
- **Файлы:** новые `ui/tabs/ModTab.h`, `ui/tabs/PreEqTab.h`, `tests/buzzrig_mod_eq_ui_test.cpp`; `BuzzRigEditor.*`, `ui/HardwareWidgets.h` (`EqModeSelector`), `ui/TractCards.h`, `CMakeLists.txt`; удалён `ui/FlangerCard.h`. Только чтение фаз LFO: `BuzzRigProcessor.*`, `dsp/BuzzRigEffects.h`, `dsp/Flanger.h`, `dsp/FlangerStage.h`.

## Что сделано

* Педали 356 × 440 по варианту 1 `16-ui-mod-voicer`. Экраны считаются по формулам самих эффектов для тихого сигнала и стоят там, где стоит LFO звука; без сигнала кривая пунктирная и подписано `NO SIGNAL`. На стерео-входе у Flanger и Chorus виден второй канал.
* Три фазы — три атомарных числа, запись раз в блок, без блокировок и выделений.
* `PRE-EQ ›` на MOD открывает EQ. Кнопка `PRE-EQ` показывает рэк из трёх полос и ничего не пишет; нажатие на любую модель возвращает рэк консоли. Точка на кнопке — Pre-EQ играет. FLAT в этом виде обнуляет три GAIN.
* Второй страницы EQ нет (R53): PALM EQ — полоска `PLANNED` справа от усилителей.
* BUZZOUTER на эквалайзерах уже убрал `16-ui-brand`; модели Console EQ не менялись.

## Параметр → орган

| Параметры | До | После |
|---|---|---|
| `phsr*`, `chr*` | ручки на двух карточках MOD | педали Phaser и Chorus |
| `flanger_*` | карточка Flanger | педаль Flanger |
| `preEqOn`, `preEq1…3` Freq, Q, Gain | карточка на MOD | вид PRE-EQ на вкладке EQ |

## Проверки

| Проверка | Итог |
|---|---|
| `mod_eq_ui` (U03, U06, U14: параметры, MIDI Learn, подсказки, состояния, MOD OFF, FLAT) | 18 из 18 |
| `integration_ui` | 321 из 321 после переноса на `16-ui-pitch` |
| `gate_ui`, `pedal_ui`, `sections`, `flanger_stage`, `trance_gate_connect` | 12, 48, 53, 20, 148: сбоев нет |
| `smoke`, `rig_ab`, `presets`, `pre_eq_connect`, `flanger_connect`, `eq_position`, `notices_ui`, `ir_slots_ui`, `input_learn`, `comp_connect`, `limiter_connect` | 11 из 11 |
| Рендер с Phaser, Flanger, Chorus и Pre-EQ, блоки 64 и 512 (вход `DI_A01.wav`, SHA-256 `73c4506c…c801`) | побитно равен базе |
| `git diff --check` | чисто |
| Полный CTest | за ведущим |

**Изменённые ожидания:** `U1` для `mod` и `eq0…3`; `V1` — 12 модулей вместо 15; `P1` — у EQ нет второй страницы; `PG3` — четыре карточки `PLANNED`; `T4b`, `T6b`, `TT`, `GE3` — Pre-EQ на вкладке EQ. Проверки карточек `V11`, `V11b`, `V11c` из общего теста убраны: параметры, «MOD OFF не выключает Pre-EQ» и `SECTION OFF` проверяет `mod_eq_ui`; надписи и подсказки старых проектов не переносились (R96). `flanger_stage` `D4` (раскладка карточки) убран вместе с карточкой.

## Отличия от макета и решения по месту

* Кнопка секции — `MOD` без «● ON»; боковых гнёзд у корпусов нет.
* На виде Pre-EQ нет шильдика BUZZOUTER (R70), ручки и фейдеры — размеров Classic.
* Выше примерно 4 Гц кривая на 30 кадрах дёргается; замена её на одни полосы, предложенная в отчёте макета, не делалась.
* Старый закон «Pre-EQ выключается вместе с MOD» остаётся в процессоре до `24-legacy-remove`; в окне он виден только как `BYPASSED`.
* Карточки личной доски про Pre-EQ и Flanger: органы переехали.

## НЕ ПРОВЕРЕНО

* REAPER AU/VST3, слух, VoiceOver, плавность экранов в живом окне.
* Время отрисовки экранов и CPU не мерялись.

Картинки: `Pitch-design/v3-ui/16-ui-mod-eq/` — `mod-mock-plugin.png`, `pre-eq-mock-plugin.png`, `pre-eq.png`, `eq-classic.png`, `mod-section-off.png`.
