# BuzzRig · Личная доска приёмки

24 декабря 2026 года · [Интерактивная версия с экспортом ответов](../../../Pitch-listening/Приёмка/00-BOARD.html)

**Сверено 25.12.2026 со сборкой `bbb0cdc`.** Доску обновляет ведущий после каждой установки плагинов. HTML-версия — снимок от 24.12.2026 и сама не обновляется: при расхождении верь этой доске.

## Что изменилось

- 25.12.2026 · Transpose: переключение HQ без провала; HQ точнее держит интервалы и разделяет две близкие низкие ноты; PolyShift меняет Tracking Mode без выделения памяти — [Строй](host-pitch.md), 5.13–5.16, и [тембр HQ](09-hq-envelope.md). Live не менялся. Повтори 5.3–5.4, 5.12, [RIG A/B](host-rig.md), 2.20, и [Буфер](host-load.md), 3.2 и 3.5
- 25.12.2026 · Усилители CLEAN, RHYTHM и LEAD переделаны по Twin Reverb, Dual Rectifier и SLO-100, BUZZ прежний — [CLEAN](11-clean-twin.md), [RHYTHM](11-rhythm-rectifier.md), [LEAD](11-lead-slo.md). Громкость программ прежняя, кроме Glass Clean: она на 1,4 LU тише
- 25.12.2026 · CAB: DYNAMICS не зависит от Level, Pan, фильтров микрофонов и NORM; Distance у шести микрофонов работает по типу микрофона, свой IR не меняет; расчётные кабинеты лучше складываются с микрофонами — [Кабинет](host-cab.md), 11.5–11.8
- 25.12.2026 · У CHUG убран встроенный саб (SUB MIX), режим ADVANCED больше не добавляет задержку; отдельный SUB остался — [Chug](host-chug.md), 3.3 и 5.1, и [Буфер](host-load.md), 3.3
- 25.12.2026 · FUZZ Vintage очищается при тихой игре, Bass и Treble в процентах, виден пик после педали — [Fuzz](host-fuzz.md), 3.7
- 24.12.2026 · Synth и Multivoicer раньше определяют ноту и слышат самые низкие, E1 и F1 — [Synth](host-synth.md), 5.8 и 0.26, и [Multivoicer](host-multivoicer.md), 5.10 и 0.21
- 24.12.2026 · Multivoicer в BuzzRig: голоса включаются кнопками 1–4; интервал, уровень, панорама, DETUNE и DELAY каждого появятся с новым видом — [Multivoicer](host-multivoicer.md), 0.22
- 24.12.2026 · Пары микрофонов готовы для слепого сравнения — [Кабинет](11-cab-blends.md)
- 24.12.2026 · Можно сравнить свою модель с официальным плагином NAM — [NAM](host-nam.md), 2.42
- 24.12.2026 · DRIVE: пять педалей одной цепочкой, любые вместе; LEGACY и STUDIO убраны — [OD и DIRT](host-drive.md), 2.41, и [SAW](host-saw.md), 2.36
- 24.12.2026 · Микрофоны выровнены по громкости; LINK не сбрасывает микрофон и свой IR — [Кабинет](host-cab.md), 11.3–11.4
- 24.12.2026 · Задержка BuzzRig выросла на 0,46 мс и больше не зависит от педалей — [Компенсация задержки](host-pdc.md)
- 24.12.2026 · Шесть микрофонов в списках CAB A и B — [Кабинет](host-cab.md), 11.1–11.3
- 24.12.2026 · OCT в новом корпусе; при выключенной вкладке педали пишут SECTION OFF. Весь новый вид проверим, когда он будет готов — [Окно](host-ui.md)
- 24.12.2026 · Presence и Depth у RHYTHM работают как у Gojira — [слепая пара](21-presence-shape.md)
- 24.12.2026 · Delay, Reverse Delay, Reverb и Shimmer дозвучивают после выключения — [Delay и Reverb](host-space.md), 13.2–13.4, и [Shimmer](host-shimmer.md), 13.1
- 24.12.2026 · FREEZE у Shimmer можно нажать заранее, он ждёт первую ноту — [Shimmer](host-shimmer.md), 14.1
- 24.12.2026 · Смена IR под звуком без щелчка — [IR](host-ir.md), 3.1
- 24.12.2026 · У голосов отдельного Multivoicer свои настройки — [интервал, уровень, панорама](20-voice-edit.md), [DETUNE и DELAY](20-voice-time.md)
- 24.12.2026 · Pre-EQ больше не зависит от кнопки MOD — [EQ](host-eq.md), 2.34
- 24.12.2026 · `A > B` и `B > A` спрашивают перед заменой — [RIG A/B](host-rig.md), 2.16
- 24.12.2026 · Имя и звёздочка своего пресета — [Программы](host-presets.md), 24.1
- 24.12.2026 · Смена модели усилителя без щелчка, TONE3000 убран — [NAM](host-nam.md), 24.2
- 24.12.2026 · Проверок старых проектов больше нет: поддержка не нужна. Убраны пункты в [Clean](host-clean.md), [NAM](host-nam.md), [EQ](host-eq.md) и [Секции](host-sections.md)

## Первые десять минут

1. [Голоса](20-multi-int.md) — сравни атаку в 01–03 и проверь ноты в 06.
2. [Синтезатор](19-synth-int.md) — где он ошибается при смене ноты?
3. [BOOST](24-lead.md) — включение на 8 с и выключение на 18 с. Достаточно ли прибавки в варианте b?

Начни с тихой громкости. Нажми название задачи, выбери файлы внутри карточки и впиши ответ внизу. Ставь галочку, когда записал решение. Можно вести ответы в HTML и скачать TXT. Две версии доски независимы.

Проекты и WAV остаются в соседней папке `Pitch-listening`, слепые пары Live — в `Pitch/build-orch-m3/live09/listen`. Примеры отражают этап разработки на момент записи. Внешний вид и положение ручек в установленной версии могли измениться. Для актуальной версии сверяй результат в REAPER на копии проекта. Нужные для ряда проверок MIDI, гитару и модели можно подключать по мере готовности.


## Готовые WAV · 13

- [ ] [Multivoicer · атака и гармония](20-multi-int.md)
- [ ] [Synth · точность нот](19-synth-int.md)
- [ ] [BOOST · переход к соло](24-lead.md)
- [ ] [Flanger · движение и пики](25-flanger.md)
- [ ] [Air · верхняя октава](25-air.md)
- [ ] [Chord Hold · удержание аккорда](25-freeze.md)
- [ ] [Grain Cloud · плотность шлейфа](25-cloud.md)
- [ ] [Bitcrusher · полезный диапазон](26-crush.md)
- [ ] [18 программ · баланс громкости](24-presets.md)
- [ ] [IR Ball · плавность переходов](11-ir-sphere.md)
- [ ] [CAB · мотор динамика, вслепую](11-cab-motor.md)
- [ ] [CAB · нагрев катушки, вслепую](11-cab-heat.md)
- [ ] [CAB · угол микрофона, вслепую](11-cab-capsule.md)

## Слепые сравнения · 13

- [ ] [Chug · низ на глушении](00d-chug-research.md)
- [ ] [Transpose HQ · повторный удар](09-hq-retouch.md)
- [ ] [Transpose HQ · тембр гитары](09-hq-envelope.md)
- [ ] [Transpose Live · двойная атака](09-live.md)
- [ ] [Fuzz Modern · резкость](06-modern-fit4.md)
- [ ] [Rhythm · Presence и Depth](21-presence-shape.md)
- [ ] [Кабинет · пары микрофонов](11-cab-blends.md)
- [ ] [Перегруз · шум в паузах](11-amp-double.md)
- [ ] [Clean · весь тракт](11-cln-cab.md)
- [ ] [Усилители · BUZZ](11-amp-voices-BUZZ.md)
- [ ] [Усилители · LEAD по SLO-100](11-lead-slo.md)
- [ ] [Усилители · RHYTHM по Dual Rectifier](11-rhythm-rectifier.md)
- [ ] [Усилители · CLEAN по Twin Reverb](11-clean-twin.md)

## REAPER · 40

- [ ] [Открытие AU и VST3 · первая атака](host-start.md)
- [ ] [Компенсация задержки · 44 секунды](host-pdc.md)
- [ ] [Synth · трекинг и остановка MIDI](host-synth.md)
- [ ] [Clean · новый кабинет](host-clean.md)
- [ ] [BOOST · переключение и педаль](host-boost.md)
- [ ] [Программы · звук и сохранение](host-presets.md)
- [ ] [RIG A/B · переходы и восстановление](host-rig.md)
- [ ] [IR · загрузка и управление слотами](host-ir.md)
- [ ] [IR · ALIGN и отмена](host-align.md)
- [ ] [IR Ball · вращение и автоматизация](host-ball.md)
- [ ] [Кабинет · микрофоны, динамика и 96 кГц](host-cab.md)
- [ ] [Пропавшие NAM и IR · восстановление](host-missing.md)
- [ ] [NAM · смена модели и тишина](host-nam.md)
- [ ] [Буфер · HQ, NAM и Chug](host-load.md)
- [ ] [BEND · возврат педали](host-bend.md)
- [ ] [Chug · переключение и низ](host-chug.md)
- [ ] [SUB · вес и гейты](host-sub.md)
- [ ] [SAW · характер и уровень](host-saw.md)
- [ ] [OD и DIRT · низ и атака](host-drive.md)
- [ ] [Fuzz · хвосты Vintage и Modern](host-fuzz.md)
- [ ] [Grit · режимы и сохранение](host-grit.md)
- [ ] [Gate · ключ и экспандер](host-gate.md)
- [ ] [Transpose и PolyShift · строй](host-pitch.md)
- [ ] [Radio · фильтры и шум](host-radio.md)
- [ ] [Glitch · темп, цикл и автоматизация](host-glitch.md)
- [ ] [Flanger, Air, Hold, Cloud и Crush · повторное открытие](host-effects.md)
- [ ] [Tremolo, Trance Gate и Reverse Delay · темп](host-tempo.md)
- [ ] [Doubler · моно и стерео](host-double.md)
- [ ] [Компрессор · атака](host-comp.md)
- [ ] [EQ · позиция и PRE-EQ](host-eq.md)
- [ ] [Лимитер · пики и атака](host-limit.md)
- [ ] [Паузы · тюнер и хвосты](host-mute.md)
- [ ] [Секции · выключатели вкладок](host-sections.md)
- [ ] [Автоматизация · Touch, Latch, MIDI](host-auto.md)
- [ ] [Отдельные плагины · обмен пресетами](host-sats.md)
- [ ] [Долгий прогон · стабильность](host-long.md)
- [ ] [Delay и Reverb · затухание](host-space.md)
- [ ] [Shimmer · захват и смена высоты](host-shimmer.md)
- [ ] [Голоса Multivoicer · интервал, уровень и панорама](20-voice-edit.md)
- [ ] [Голоса Multivoicer · DETUNE и DELAY](20-voice-time.md)

## Лучше подождать · 3

Эти эффекты скоро изменятся. Проверка сейчас не пропадёт, но её придётся повторить.

- [ ] [Multivoicer · живая гитара и MIDI](host-multivoicer.md) — ручки каждого голоса появятся в BuzzRig с новым видом
- [ ] [Pedal NAM · модель перед усилителем](host-pedal.md) — четыре NAM-педали вместо одной
- [ ] [Окно · масштаб, подсказки и клавиатура](host-ui.md) — новый вид всех вкладок
