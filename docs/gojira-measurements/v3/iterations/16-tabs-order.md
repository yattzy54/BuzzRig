# 16-tabs-order · порядок и состав вкладок

Дата 2026-12-22. **Сделано и проверено офлайн (headless).** Хост, живое окно и прослушивание не проверялись: статус `partial`. BOARD и TASKS не менялись.

## Что сделано

* Одиннадцать кнопок по R11: SYNTH · PRE-FX · PITCH · DRIVE · MOD · AMP · EQ · CAB · POST-FX · CREATIVE, за разделителем TONE3000. Порядок задаёт `SignalChainNavBar::Tab`. Слот 68 px (было 74), надписи по краям панели сохранены. Новые значки PITCH и MOD.
* PITCH: WOW и OCT по центру. MOD: Phaser и Chorus по центру. PRE-FX: заглушка «Compressor and Trance Gate are not available in this version» и кнопка секции. SYNTH и CREATIVE без изменений.
* Секции: `pitchSecOn` (WOW, OCT) — PRE-FX и PITCH; `preFxSecOn` (Pedal NAM, drive-педали, Phaser, Chorus) — DRIVE и MOD. Кнопки «WOW + OCT», «WOW + OCT (PITCH)», «DRIVE + MOD». Косая черта и точка в панели на тех же вкладках.
* На PITCH и MOD разведены подписи и значения ручек (наезжали друг на друга).
* Статус `OS`: `Area::PreFx` заменён на `Area::Pitch` и `Area::Mod`. Меняется только текст; обработка, параметры, состояние и пресеты не менялись. Открытая вкладка нигде не сохраняется.
* EQ, все три подозрения подтвердились:
  * «Â·»: узкие литералы без `fromUTF8` (подпись кривой, переключатель SSL, три надписи на панелях);
  * подсветка API 550B при панели Classic: состояние до первого тика таймера, в живом окне около 33 мс;
  * пустой список Doubler: после `changeItemText` `getSelectedId()` возвращал 0.

## Проверки

| Прогон | Результат |
|---|---|
| `buzzrig_integration_ui_test` | 117 PASS, 0 FAIL |
| Мутация: MOD переключает `pitchSecOn`, отменены три правки EQ | 110 PASS, 7 FAIL (B1, Q1–Q3) |
| `params` / `gate_ui` / `routing` | 35 / 12 / 104 PASS, 0 FAIL |
| `amp_cab_choice` / `pedal_ui` / `input_learn` | 66 / 34 / 75 PASS, 0 FAIL |
| `tremolo_connect` / `reverse_delay_connect` / `studio_drive` | 57 / 71 / 34 PASS, 0 FAIL |
| `chug_shell` | 53 PASS, 2 FAIL (известные: порядок и version hint) |
| `o1.sh` против базового рендера | 8 из 8 SAME |

PNG вкладок, выключенных секций, MIDI Learn на MOD и масштаба 150 % просмотрены.

## Для `10-comp-connect` и `23-trance-gate`

Свободно на странице PRE-FX (координаты страницы): Compressor `{20, 52, 400, 420}`, Trance Gate `{440, 52, 680, 420}`. Вместе с карточками поменять: подпись `preFxSecBtn_`, `paintPlaceholderStage`, `case PreFx` в `timerCallback`, `kAreas` и проверку T4.

## Не проверено

* AU/VST3 в хосте, Standalone, мышь и наведение в живом окне, слух.
* Масштаб 200 %: проверены размер окна и попадание мышью, снимок глазами не смотрел.
* У кнопок панели нет фокуса клавиатуры и подсказок, в редакторе нет `TooltipWindow`. Так было и раньше, не добавлял.
* Замечено на неизменённых страницах и не исправлено: DRIVE, значение FUZZ касается подписи BASS; EQ SSL, «LPF 12dB» наложено на надпись панели.
