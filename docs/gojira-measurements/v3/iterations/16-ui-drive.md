# 16-ui-drive · пять педалей DRIVE на одном экране

**Итог.** GRIT, OD, DIRT, FUZZ и SAW стоят на общих корпусах в порядке тракта, у каждой свой ON. Звук, параметры и процессор не менялись. Предлагаемый статус: **partial** — хост и слух.

- **База:** `28acbb5` (16-ui-nam) на `main` с `07-drive-chain`, ветка `v3-ui`, 24.12.2026, Release, Ninja, arm64.
- **Файлы:** новый `ui/tabs/DriveTab.h`; `BuzzRigEditor.*`, `ui/TipTexts.h`, `CMakeLists.txt`, `tests/buzzrig_integration_ui_test.cpp`.

## Что сделано

* Вторая страница DRIVE и её переключатель убраны (R53, R99).
* SAW — обычная педаль с той же отделкой и своим футсвитчем вместо отдельной карточки.
* Режимы GRIT и FUZZ — рычажки (R68), насыщение GRIT — кнопка с лампой `SATURATE`.
* Карточки `PLANNED` «NAM CAPTURE» и «PEDAL CHAIN» убраны: цепочка педалей уже есть на вкладке NAM, в принятом макете DRIVE их нет.
* При выключенной секции — `SECTION OFF`, `SAVED ON / OFF`, лампы тёмные.

## Параметр → орган

Все прежние параметры DRIVE на одной вкладке: `grindOn/Mode/Sat/Boost/Trim`, `odOn/Drive/Tone/Level`, `drtOn/Dist/Filter/Level`, `fuzzOn/Mode/Amount/Bass/Treble/Level`, `hm2On/Drive/Level/Bass/Treble`.

## Проверки

| Проверка | Итог |
|---|---|
| `V12`: все пять педалей на экране по порядку, футсвитчи на одной линии, MIDI Learn | PASS |
| U06 (`ST1`), U14 (`GE`), U01 (`PG1`) | PASS |
| integration, pedal, sections | 3 из 3 |
| Полный CTest | за ведущим |

**Изменённые ожидания** (R53, R99): `V1` — 15 модулей вместо 18; `PG3` — 5 неподключённых вместо 7; `V12` заменил проверки карточки SAW (`V12`, `V13`, сравнение страницы); `P1` — у DRIVE нет страниц; `T3e` смотрит только корпус FUZZ; эталон раскладки `drive`.

## Отличия от макета и остаток

* Шестое место свободно: педаль BOOST ставит `16-ui-boost`.
* Кнопка секции подписана `DRIVE`, в макете `DRIVE ON`: прежнее поведение кнопок секций.

## НЕ ПРОВЕРЕНО

* REAPER AU/VST3, перетаскивание ручек и рычажков в живом окне.
* Отрисовка до и после не мерялась.

Картинки: `Pitch-design/v3-ui/16-ui-drive/drive-mock-plugin.png`.
