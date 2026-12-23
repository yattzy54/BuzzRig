# 20-multi-int · Multivoicer в BuzzRig

База `e3464a0`, ветка `codex/20-multi-int`, 23.12.2026. Зависит от [20-sat](20-sat.md) и `18-tracker` (R33: подключать до приёмки трекера, по умолчанию выключенным). Статус: **PARTIAL**, хост и слух не проверены.

- **Коммит 1, для main:** `src/buzzrig/dsp/MultivoicerStage.h`, `tests/buzzrig_multivoicer_int_test.cpp`, блок теста в `CMakeLists.txt`, этот отчёт. Описание параметров (`src/card/MultivoicerCard.h`) и карточка (`CreativeCards.h`) уже были, не менялись. Ядро `Multivoicer.h` не менялось.
- **Коммит 2, `TRIAL`, не для main:** подключение к процессору и редактору, временный `versionHint` 90, тест всей цепочки. Цифры ниже с пометкой «цепочка» получены на нём.

## Решения

- **Место.** PRE после OCT и перед Drive, POST после Radio и перед EQ End. Обе точки вызываются каждый блок, работает одна. `Multivoicer::processSlot()` не используется: он сбрасывает линию сухого сигнала в момент включения на новом месте, а она заполняется дольше (511 отсчётов), чем идёт фейд (480). Обвязка ведёт переключение сама поверх `process()`.
- **Включение.** Линия задержки сначала заполняется неслышно, затем фейд 10 мс. Смена места — это выключение и включение на новом месте: около 35 мс гитара звучит без голосов и без задержки модуля. Удвоения нет.
- **Анализ.** Ноты берутся с чистого DI до гейтов и Transpose и задерживаются до места обработки. MIDI-события задерживаются так же.
- **Transpose.** Учитывается один раз. KEY — тональность того, что звучит: ядро получает сыгранную ноту и тональность, сдвинутую на −Transpose. Ноты MIDI тоже звучат как нажаты. При смене Transpose удерживаемые MIDI-ноты отпускаются, их нужно нажать снова.
- **Моно и PRE.** В моно усилитель читает только левый канал. Разведённые вправо голоса пропали бы, поэтому здесь они суммируются, как в сателлите на моношине.
- **MIDI.** Берутся только ноты и CC64, 120, 121, 123. CC1 и CC11 (BEND) и MIDI Learn читают тот же буфер раньше.
- **Голоса гаснут** при выключении, остановке транспорта, загрузке проекта и смене стороны A/B. Заглушение тюнером и смена программы забывают и звук, и удерживаемые ноты.
- **PDC** растёт на 511 / 511 / 1023 отсчёта (44,1 / 48 / 96 кГц), только пока модуль включён, одинаково на PRE и POST.

## Проверки

Критерии записаны в заголовках обоих тестов до первого запуска. Release arm64, CTest, DI A01 с SHA-256 `73c4506c…`.

| Проверка | Результат |
|---|---|
| Обвязка = сателлит, PRE и POST, Diatonic и MIDI, звук вовремя и с опозданием, stereo и mono; 44,1/48/96 кГц, блоки 1/64/512/4096/неравные | PASS, побитно, 204 случая |
| Выключен: буфер не меняется | PASS, побитно |
| Постоянный сигнал при вкл/выкл и PRE ↔ POST: нет провала и удвоения, допуск 1e-4 | PASS |
| Щелчки на синусе, предел 1,25 от стационарного шага | PASS, обвязка до 1,24; цепочка до 1,13 |
| Transpose −12…+7: голоса = гармония звучащей ноты | PASS, 30 случаев |
| Note-off, sustain, all-notes-off, остановка, загрузка проекта, поток MIDI сверх очереди | PASS |
| Цепочка: POST = ядро за ригом; PRE = риг, в который подан гармонизированный DI; весь риг, все форматы | PASS, побитно |
| Цепочка: то же на DI A01, 4 голоса, весь риг | PASS, побитно, PRE и POST |
| Цепочка: импульс = PDC на трёх частотах, PRE и POST; после выключения PDC возвращается | PASS, ±0 |
| Цепочка, MIX 0: SUB, Studio Gate, Trance Gate, Tremolo с темпом хоста и Glitch только опаздывают на задержку модуля | PASS |
| Studio Gate с новой задержкой, `buzzrig_key_host_test` | PASS, 97 из 97, добавлены PRE и POST |
| О1: старая сборка против новой, модуль выключен. DI A01 и A03; 44,1/48/96 кГц, блоки 64 и 512, семь программ, набор с гейтом и SUB, старый проект | PASS, SHA-256 совпали, 14 пар |
| О2: выделения памяти в `processBlock`, модуль включён, SysEx, автоматизация | PASS, 0 |
| О6: сохранение, старый проект поверх включённого, программы, стороны A/B | PASS |
| О7: девять органов, MIDI Learn, автоматизация, окно 100/150/200 % | PASS, `buzzrig_integration_ui_test` 258 из 258 |
| О8: полный CTest | PASS, 99 из 99, на коммите `TRIAL`. В первом прогоне было 97: `buzzrig_multivoicer_connect_test_di` упал из-за ошибки эталона в тесте (см. ниже), `buzzrig_fuzz_vintage_test` — на бюджете CPU под нагрузкой, код Fuzz не менялся |
| CPU | 48 кГц: 1,0 % без модуля, 3,6 / 5,4 / 7,2 / 9,0 % на 1 / 2 / 3 / 4 голосах, p99 до 11,4 %. 96 кГц: 2,7 %, затем 6,9 / 10,0 / 13,0 / 16,1 %, p99 до 19,6 %. Доля реального времени, почти пустой риг, блок 512. Сборок рядом не было, load average за минуту 2,5 |

Тест обвязки: 39 из 39. Тест цепочки: 77 из 77 с DI A01.

**Что исправлено в тестах после первого запуска.** Допуски на щелчки и паритет прежние.
- Щелчки: стационарный шаг мерился по 0,17 с, а биения расстроенных голосов длятся до 0,6 с. Окно увеличено.
- SUB на PRE: в базе при пустой цепочке SUB сам опаздывает на задержку своего голоса, выровнять его нечем (`SubBlock.h`, раздел Timing). С PRE основной сигнал позже, и SUB становится выровнен точнее. В сравнении в обоих ригах включён OCT.
- Полный риг: порог «голоса слышны» сделан относительным, сигнал был тише прежнего порога. Значения по умолчанию после загрузки старого проекта сравниваются с точностью 1e-3, как у Radio: текст состояния округляет.
- Паритет PRE: эталон запускал ядро без 58 отсчётов тишины, на которые DI приходит к нему позже в цепочке. Кадры трекера начинались с другого места, и ноты сменялись не в тот же отсчёт. Эталон теперь получает ту же тишину. Заодно тест требует, чтобы голоса звучали: прежний синтетический сигнал с разными нотами в каналах этого не гарантировал.
- D4 и D5 в `buzzrig_integration_ui_test` проверяли неподключённые карточки CREATIVE. Таких больше нет, проверки стали пустыми, их можно убрать.

## Находки

1. **Дефект ядра.** `Multivoicer::reset()` не сбрасывает `sounding_`. После сброса посреди ноты голос остаётся открытым: через 0,5 с тишины `voiceNote(0)` = 56 вместо −1. Сателлит этому подвержен. Обвязка обходит это коротким прогоном тишины с bypass. Правильная правка — `sounding_ = false;` в `reset()`, отдельной задачей.
2. **Громкость.** MIX линейный. На мелодии A04 включение POST убавляет громкость на 2,9 LU при MIX 45 %, 1,7 при 20 % и 2,3 при 70 %. На PRE усилитель это сглаживает: +0,4 LU. Ядро не менял: решать владельцу.
3. KEY по умолчанию G#. Без настройки под песню Diatonic даст ноты чужой тональности.

## Как подключить

Готовые правки — в коммите `TRIAL`. По порядку:

1. `BuzzRigProcessor.h`: ID `mv_*`, `MultivoicerStage multivoicer_`, `chainLatency_` — PDC без этого модуля.
2. `createParameterLayout()`: `MultivoicerStage::append(p, "mv_", HINT, error)` в самом конце. **Hint 90 заменить настоящим.** Если раньше войдёт `19-synth-int`, поправить порядок в T10b и в `buzzrig_cab_slots_connect_test` P1.
3. `prepare` в конструкторе и `prepareToPlay`, `reset` в `releaseResources` и `forgetAudio`, `requestRelease` в `restoreRig`.
4. `updateReportedLatency()`: сохранить `chainLatency_`, затем прибавить задержку, если модуль включён.
5. `processBlock`: `capture()` после ветки заглушения и до гейтов; `process(Pre)` после OCT; `process(Post)` после Radio.
6. **Всё, что выравнивается по PDC** (Studio Gate, SUB, Tremolo, Glitch), берёт `chainLatency_` плюс задержка модуля, только если он на PRE. С `lastReportedLatency_` на POST они уедут на 511 отсчётов.
7. `completeRigXml`: девять ID. Программам ничего не нужно: они ставят значения по умолчанию.
8. Редактор: `connectControl` для девяти органов, `refreshMultivoicerCard()`, тексты ниже.

`19-synth-int` тоже переносит `transposeSt` выше по `processBlock`: при слиянии оставить одно объявление.

### Подсказки

| Орган | Текст |
|---|---|
| MODE | Diatonic adds notes of your key, Chordal keeps the same interval on every note, MIDI sings the keys you hold |
| POSITION | PRE = the voices go through the drive and the amp with the guitar; POST = clean voices after all effects |
| KEY | the key of your part as it sounds, with TRANSPOSE included. Diatonic uses it to pick the notes. No effect in Chordal and MIDI |
| SCALE | Diatonic takes the third and the fifth from this scale. Chordal takes the size of its fixed third and fifth from it |
| VOICES | how many voices sing: third, fifth, octave up, octave down, in this order. In MIDI: how many held keys sound |
| DETUNE / SPREAD | turn right for a wider, looser choir: the voices drift off pitch and move left and right |
| MIX | balance of the guitar and the voices. 100 % = only the voices, 0 % = only the guitar. Play single notes, not chords |
| HUMANIZE | lets the voices come in slightly late, each by its own amount: OFF, LOW up to 5 ms, HIGH up to 15 ms |
| BYPASS | lit = the voices are off. Click to switch them on. This adds about 11 ms of latency |

### Заводские настройки, предложение

| Имя | Настройки |
|---|---|
| Twin Lead | Diatonic, 1 голос, DETUNE 0, MIX 40, HUMANIZE Low, POST |
| Harmony Stack | Diatonic, 3 голоса, DETUNE 15, MIX 45, HUMANIZE Low, POST |
| Wide Choir | Diatonic, 4 голоса, DETUNE 50, MIX 60, HUMANIZE High, POST |
| Power Riff | Chordal, 2 голоса, DETUNE 15, MIX 50, HUMANIZE Low, PRE |

Примеры и вопросы владельцу: `/Volumes/yattzy/ReaperProjects/Pitch-listening/20-multi-int/`. Мелодия DI_A04 (`18a4d113…`) и рифф DI_A02 (`efedd7e1…`), программа 0, 48 кГц, блок 512, −23,0 LUFS.

## НЕ ПРОВЕРЕНО

- Хост: REAPER, AU и VST3, `auval`, MIDI-клавиатура вживую, PDC в проекте.
- Слух: диапазоны и начальные значения оценены только по громкости и распознанным нотам.
- Точность распознавания на DI: разметки нот нет (`18-di-labels`). Опоздание голосов около 50 мс и ошибки октав относятся к `18-tracker-latency`.
- Аккорды на входе: трекер одноголосный.
- Модель NAM с другой частотой вместе с Multivoicer.
- Блоки длиннее одной секунды: анализ тогда идёт по сигналу на месте обработки.
- Совместная работа с `19-synth-int`.

## Перенос в main, 24.12.2026

Подключение из коммита `TRIAL` взято как есть поверх `16-gestures`, `versionHint` 13 (12 занят слотами IR в установленной сборке). Полный CTest повторён на объединённом коде.
