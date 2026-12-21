# 09-transpose-satellite · сателлит Transpose (BuzzRigTranspose)

Дата 2026-12-22. База: `d24593d`. Статус: **PARTIAL**: ядро, оболочка, пресеты, состояние и M4 по высоте тона проверены офлайн; хост, слух и часть M4 не проверены.

## Сделано

- `src/buzzrig/dsp/TransposeModule.h`: `SplicePitchEngine` (Live) и `PolyPitchEngine` Ultra (HQ) из `polypitch_dsp` в `PitchStage`. Настройки, прогрев (8 / 90 мс), кроссфейды 10 мс и переход Live↔HQ повторяют обвязку Transpose из `BuzzRigProcessor::processBlock`. **Эта обвязка живёт только внутри процессора, поэтому здесь она записана второй раз**; алгоритмы питча не копировались, BuzzRig не менялся. При интеграции BuzzRig стоит перевести на этот класс. Сверх BuzzRig: дробные st и cents, Step, Mix и Bypass против dry, задержанного на PDC текущего качества.
- `src/card/modules/TransposeDesc.h`: `semitones` −12…+12 (шаг 0,01), `cents` −50…+50, `mix` 0…100 (100), `mode` Smooth/Step, `bypass`, `quality` Live/HQ (добавлен после строк §4).
- Step округляет semitones (`std::round`, половины от нуля) до прибавления cents. Live/HQ от Step не зависят.
- `src/satellite/TransposeSatellite{Processor,Editor,Plugin}`, `cmake/satellites/Transpose.cmake` (`*.cmake` в `.gitignore`, добавлен через `git add -f`). `BzOt`/`BzTr`, `com.BuzzOuter.BuzzRigTranspose`, VST3/AU/Standalone, копирование выключено, CLAP не подключён.
- PDC по качеству: Live 58, HQ 1023 отсчёта при 48 кГц. Публикуется из message-потока (prepare, восстановление состояния, таймер 20 Гц), не из аудиоколбэка.
- PolyShift и его ID не менялись: это новый ID на общем ядре. Snap/Formant/Fine PolyShift не перепроверялись (его код не тронут).

## Нет в ядре (не изображается)

- `tonality` (§4, 1000…20000 Гц): ни у одного движка нет обработки транзиентов с верхней границей частоты. Ручки нет; нужна доработка `PolyPitchEngine` (для Live — отдельное решение).
- Formant и Attack не входят в таблицу §4: в HQ зафиксированы значения BuzzRig (0,35 / 0,88), в Live их нет.

## Проверено (Release arm64)

- `buzzrig_transpose_satellite_test`: 76/76. Параметры и шины (1→1, 1→2, 2→2), PDC, 0 st / Mix 0 / Bypass / host bypass = задержанный dry побитно (блоки 32/512/3000), Mix 50 % линеен, законы Smooth/Step, автоматизация всех параметров без NaN, 0 выделений в `processBlock` (счётчик `operator new`), JSON с атомарным отказом, save→open→save, редактор (состояние кнопок и надписей).
- `buzzrig_transpose_parity_test` с DI_A01: 200/200. Побитно равен BuzzRig (всё остальное выключено) при −12/−4/−2/0/+5/+12 st, Live и HQ, блоки 32/64/512/2048, 44,1/48/96 кГц, и при переключении Live↔HQ.
- Собраны `BuzzRigTranspose_VST3`, `_AU`, `_Standalone`.
- Найдено и исправлено по ходу: snapping диапазона JUCE давал −2,0000002 вместо −2, из-за чего выход расходился с BuzzRig (в Live до 0,63 FS из-за других точек склейки). Значения возвращаются на десятичную сетку.

## M4 (частично), `buzzrig_transpose_satellite_test --m4`

48 кГц, блок 512, синус 0,3 FS 82,41 / 220 / 997 Гц, интервалы ±1, 2, 4, 5, 7, 12 и −3 st, анализ 1–3 с.

| Метрика | Live | HQ |
|---|---|---|
| Ошибка высоты при Fine 0, спектральный пик (цель ≤1 ц) | ≤0,01 ц | ≤0,01 ц |
| То же, медиана периода | ≤0,01 ц | ≤0,32 ц |
| Остаток исходной высоты | ≤ −70 дБ | ≤ −70 дБ |
| Всё кроме основной линии | ≤ −76 дБ | ≤ −43 дБ на 82 Гц, ≤ −48 дБ на 220 Гц, ≤ −78 дБ на 997 Гц |
| Биения, RMS 50 мс max/min | ≤0,47 дБ | ≤0,42 дБ |

Cents ±50 при 0 и −2 st на 220 Гц: ошибка пика ≤0,01 ц.

Из M4 **не выполнено**: аккорды, тремоло, бенды, спектр атаки, Mix 50 на реальном материале (фленжинг при −2/−4), сравнение с Gojira X, слепое прослушивание Live/HQ. Синус не выявляет эти артефакты.

## Не проверено и ограничения

- REAPER / другой хост, `auval`, `pluginval` (ничего не устанавливалось), живое окно и внешний вид редактора, диалоги EXPORT/IMPORT, Standalone не запускался, CPU не измерялся.
- В Live сдвинутый сигнал получает переменную добавочную задержку Splice, поэтому Mix < 100 % выровнен только по заявленной PDC (минимальной).
- При точном сдвиге 0 движок останавливается (как в BuzzRig); автоматизация Smooth, задержавшаяся на 0, заново проходит прогрев на задержанном dry.
- Смена Live/HQ меняет PDC на ходу; поведение хоста не проверено.
- LookAndFeel редактора повторяет Chug-сателлит; общий вынести при интеграции.

## Воспроизведение

Подключить `cmake/satellites/*.cmake` из корневого `CMakeLists.txt`, затем:

```sh
cmake --build build --target buzzrig_transpose_satellite_test buzzrig_transpose_parity_test
./build/buzzrig_transpose_satellite_test --m4
./build/buzzrig_transpose_parity_test docs/archive/v2/ab-verification/work/in/DI_A01.wav
cmake --build build --target BuzzRigTranspose_VST3 BuzzRigTranspose_AU BuzzRigTranspose_Standalone
```
