# 16-ui-nav · порядок вкладок, шапка и фокус

**Итог.** Двенадцать вкладок в порядке R45, R51 и R67, новый блок пресетов и RIG A/B, выбор вкладки отделён от выключателя секции, `Esc` возвращает фокус. Звук, параметры и процессор не менялись. Предлагаемый статус: **partial** — хост смотрит владелец, часть областей нажатия шапки ждёт `16-ui-gate`.

- **База:** `7394221` (16-ui-states), ветка `v3-ui`, 24.12.2026, Release, Ninja, arm64.
- **Файлы:** `BuzzRigEditor.*`, `ui/HardwareWidgets.h`, `ui/PageSwitch.h`, `ui/TipTexts.h`, тесты `integration_ui` и `pedal_ui`.

## Что сделано

* Вкладки `PRE-FX · PITCH · SYNTH · NAM · DRIVE · MOD · AMP · EQ · CAB · IR · POST-FX · CREATIVE`, открывается AMP.
* Точка секции видна всегда, область нажатия 24 × 24; у CAB и IR выключатель общий; у SYNTH, NAM и CREATIVE точки нет.
* Вкладки и точки достижимы клавиатурой и имеют имена и роли.
* **NAM:** сюда переехала нынешняя полоска Pedal NAM. Четыре педали сделает `16-ui-nam`.
* **IR:** бывшие вторая и третья страницы CAB (слоты C–F с выравниванием и IR Ball). Слоты A и B пока на CAB.
* Пресеты: стрелки, `FACTORY` / `USER PRESET` и `CHANGED`, `SAVE`, `LOAD`, имя, `RIG A`, `RIG B · EMPTY` и одна кнопка `COPY TO B` / `COPY TO A` от играющей стороны (R64). Вопрос перед заменой прежний.
* Studio Gate ушёл из шапки (R52) в верхний ряд PRE-FX. Педалью его сделает `16-ui-gate`.
* `UI` и `LICENSES` высотой 24 (было 13).

## Параметр → орган

Все параметры остались доступны (`GE2`, `T4b`). Переехали: `kgOn`, `kgMode`, `kgDetector`, `gateAdv` — на PRE-FX; `pedalNamOn`, `pedalNamIn`, `pedalNamOut` и файл Pedal NAM — на NAM; слоты C–F, Align и IR Ball — на IR.

## Проверки

| Проверка | Итог |
|---|---|
| 12 наборов: integration, pedal, gate, ir_slots, ir_sphere, glass_amp, trance_steps, notices, sections, relink, rig_ab, presets | 12 из 12 |
| U01 (`PG1`, `Z` при 100, 150, 200 %), U03 (`PG5`), U04 (`GE`), U06 (`ST`) | PASS в этих наборах |
| Полный CTest | за ведущим |

**Изменённые ожидания** (порядок вкладок R45/R51/R67, R52, R64): `T1b`, `P1`, `V1`, `V7`, `T4`, `T4b`, `AB2`, `AB7`, `Z`, `U2` (`pedal_ui`), эталоны раскладки `U1` для `prefx` и `drive`, переход к IR Ball и Align через вкладку IR.

## Отличия от макета и остаток

* Кнопки `-12`, `LEARN`, `HQ`, `ADV`, `LIMIT`, переключатели GATE и DOUBLER высотой 22, а не 24: мешают ручки. Полный размер после переноса CHUG (`16-ui-gate`).
* Левая и правая части шапки стоят по-прежнему: там ещё CHUG и BOOST (`16-ui-gate`, `16-ui-boost`).
* `MISSING FILES` прежней кнопкой, а не значком со счётом: его место занято кнопкой `SET`.
* `SECOND CAB` ещё виден на IR; убирает `16-ui-amp-cab` (R79).
* `PageSwitch` жив до переделки вкладок (R53).

## НЕ ПРОВЕРЕНО

* REAPER AU/VST3, перетаскивание файлов на вкладке IR, VoiceOver.
* Отрисовка до и после не мерялась.

Картинки: `Pitch-design/v3-ui/16-ui-nav/` — `header-mock-plugin.png`, `tabs.png`.
