# 16-tooltips · всплывающие подсказки

База `72760e6` (`15-radio-int`), ветка `v3-pool-proc6`, 23.12.2026. Файлы: новый `src/buzzrig/ui/TipWindow.h`, `BuzzRigEditor.*`, `ui/IntegrationWidgets.h`, `src/plugin/PluginEditor.*`, `tests/buzzrig_integration_ui_test.cpp`, `tests/buzzrig_notices_ui_test.cpp`. Процессор и DSP не менялись.

## Причина и решение

В JUCE подсказки рисует `TooltipWindow`. Его не было ни в BuzzRig, ни в PolyShift, поэтому `setTooltip` ничего не показывал. У девяти сателлитов подсказок в коде нет, там менять нечего.

* `TipWindow` — одно окно подсказок внутри редактора, лежит на том же холсте 1140 × 780 и масштабируется вместе с ним. Задержка 0,7 с. То же окно стоит в PolyShift.
* Подсказка встаёт под органом, если места нет — над ним, затем сбоку. У ручки не закрываются также подпись и значение.
* Подсказка работает и над вложенными частями органа: поле значения ручки, сегмент переключателя.
* Нажатие мыши прячет подсказку сразу. Таймер редактора прячет её, когда под неподвижным курсором открылись другая вкладка, панель, меню или слой MIDI Learn: сам JUCE в этих случаях её оставляет.
* Слово шире строки (путь к файлу) режется на части. Без этого JUCE терял его конец.

## Результат

`buzzrig_integration_ui_test`, группа TT. На базе TT1 невыполнима: окна подсказок в редакторе нет.

| Проверка | Результат |
|---|---|
| Все вкладки, страницы и обе панели ADV, 100/150/200 %: текст целиком, внутри окна, не на своём органе | проходит, 88 текстов |
| Размещение у четырёх углов и у органа во всю высоту окна | проходит |
| Путь длиной около 200 знаков без пробелов | напечатан весь |
| Неподвижный курсор: через 0,4 с пусто, затем подсказка | проходит |
| Нажатие, удержание, смена вкладки, MIDI Learn, меню | подсказка уходит |
| Закрытие редактора при открытой подсказке, состояние проекта | без сбоев, состояние то же |
| PolyShift: подсказка CHUG внутри окна и не на кнопке | проходит |

Курсор в тесте подставной, редактор стоит в NSView без окна, как у хоста. Проверка «процесс на переднем плане» в тесте отключена. Если во время теста двигают настоящую мышь, JUCE начинает отсчёт заново; такие строки выводятся как `NOT CHECKED`.

Снимки просмотрены: ручка (100 %), угол окна (150 %), кнопка секции (200 %), шаги Trance Gate (100 %), PolyShift.

О1: `24-sections-compare.py`, 31 из 31 побитно. Рендерер базы `9eb1ee64…`, DI A01 `73c4506c…`. О2–О6 не затронуты: параметров, состояния и аудиокода задача не меняет. О7: окно не меняет звук и состояние, проверяет тот же UI-тест. О8: `ctest` 79 из 79, Release.

## НЕ ПРОВЕРЕНО

* REAPER, AU и VST3: появление подсказок от настоящей мыши.

## Остаток

У многих органов подсказок не было и до задачи, новые не добавлялись: ручки OD, DRT, Grind, Fuzz, Phaser, Chorus, Amp, Cab, EQ, Delay, Reverb, Shimmer, WOW, OCT, карточка RADIO, ручки панели STUDIO GATE, кнопки NAM ENGINE, NORM, WEB PICK, TUNER, TAP.

## Изменённые тексты

Убраны внутренние имена (`chugAdv_*`, STFT, HPF, LFO, hysteresis) и устаревшие сведения: CHUG описывался частотой 115 Гц, а после TC-09 ослабляется полоса ниже 226 Гц.

| Было | Стало |
|---|---|
| PITCH HQ: Ultra STFT engine (~21 ms latency, mild formant preservation) vs Live low-latency engine (~1.2 ms) | HQ: a cleaner engine for TRANSPOSE that adds about 21 ms of latency. Off = Live, about 1.2 ms |
| CHUG: Filters subsonic rumble (20 Hz HPF) and dynamically controls palm-mute boom (115 Hz) | CHUG: tightens palm mutes. Each hit ducks the lows below about 230 Hz, and rumble below 20 Hz is cut. Works with the Legacy engine (ADV) |
| DOUBLER SPREAD: R = delayed copy (3-20 ms), L stays dry. Mono input mode only | DOUBLER: the right channel plays a copy 3 to 20 ms late, the left stays as it is. Only with INPUT MODE set to Mono |
| LIMITER on / off: after OUTPUT, no latency. It holds the sample peak at the ceiling; peaks between samples can be higher | LIMIT on / off: keeps the sample peak after OUTPUT below CEILING. Adds no latency. Peaks between samples can be a little higher |
| LIMITER CEILING: highest sample peak, dBFS. Above -1 dBFS the safety clipper behind it starts to round the peaks | CEILING: the highest level the limiter lets through, dBFS. Above -1 dBFS the peaks also get slightly clipped |
| LIMITER gain reduction, dB (largest of the last half second) | GR: how far the limiter turns the level down, dB. Shows the largest value of the last half second |
| LEARN: play palm mutes and chords for 4 s, then INPUT is set to the target peak level. | LEARN: play palm mutes and chords for 4 seconds, and INPUT is set so that your peaks reach the target. |
| STUDIO GATE: independent-detector gate after the Amp (replaces the GATE knob gate) | STUDIO GATE on / off: listens to the clean guitar and mutes the sound after the Amp. While it is on, the GATE knob does nothing |
| GATE MODE: Gate = hysteresis gate with Range; Expander = soft 2:1 expander, no hysteresis | GATE MODE: Gate shuts down to RANGE when you stop. Expander turns quiet playing down gradually, 2 : 1 |
| Detector source. Click: Internal (DI) <-> Key-Input. KEY SILENT = Key bus connected but silent (the gate stays closed); NO KEY - DI = no Key bus routed, the DI drives the detector | What opens the gate: your guitar (DI) or the Key input of the plug-in. Click to switch. KEY SILENT: nothing plays on the Key input, the gate stays shut. NO KEY: the host sends no Key input, the guitar is used |
| What to do with the Cab section when an Amp + Cab capture is loaded: ask, always switch it off, or always keep it | When a loaded capture already contains a cabinet: ask, always switch the CAB section off, or always keep it on |
| DLY SYNC: off = Free (TIME knob / TAP TEMPO), on = host tempo x note value | DELAY SYNC: on = the echo follows the host tempo and the note value. Off = the TIME knob or TAP |
| DLY NOTE: note value used when SYNC = host tempo | DELAY NOTE: time between echoes as a note value. Used while SYNC is on |
| REV algorithm: Legacy includes Shimmer; Room, Hall and Plate are base reverbs | REVERB TYPE. The SHIMMER knob of this pedal works only with Legacy |
| CHUG ADVANCED: Chug / Low Cut / Focus Freq / Out Trim / Tight-Wide, engine select and PDC | CHUG settings: choose the Legacy or the Advanced engine and set up the Advanced one |
| SUB MIX: lower-octave voice used by this project (0 % = off). Takes effect with the Advanced engine | SUB MIX: a lower octave that this project uses. 0 % = off. Works only with the Advanced engine |
| Engine: off = Legacy Chug (chug), on = Advanced (chugAdv_*, adds latency 53/58/115 smp at 44.1/48/96 kHz) | ADVANCED on = the knobs of this panel shape the palm mutes, latency grows by about 1.2 ms. Off = Legacy, the CHUG knob of the top bar |
| Tight (off) / Wide (on) | How wide the band around FOCUS FREQ is: Tight or Wide |
| Legacy: Grind, OD and DRT in series, each with its own switch. Studio: one of OD / DRT / GRIND / FUZZ, or HM-2 (page 2) | LAYOUT: Legacy = GRIND, OD and DRT one after another, each with its own switch. Studio = only the pedal chosen in the next list, or HM-2 (page 2) |
| HM-2 on / off. Studio layout: it replaces the pedal selected on page 1; off brings that pedal back. Legacy layout: no sound | HM-2 on / off. It takes the place of the pedal selected on page 1. Works only in the Studio layout |
| SUB: clean octave down below 125 Hz, added after the Cab, past the Amp. Closes with the gate. 0 % = off | SUB: a clean octave below your guitar, added after the CAB without distortion. The gate closes it too. 0 % = off |
| PRE-EQ on / off: three bell bands after the Chorus, before the Amp. At 0 dB a band changes nothing | PRE-EQ on / off: three bands in front of the Amp. A band at 0 dB changes nothing |
| COMP MODE: VCA = fixed release, Opt = release grows with the length of the compression | COMP MODE: VCA lets go at the set RELEASE. Opt lets go more slowly after long compression |
| COMP THRESHOLD: level where compression starts | THRESHOLD: the level above which the compressor works |
| COMP RATIO: how much the level above the threshold is reduced | RATIO: how strongly everything above THRESHOLD is turned down |
| COMP MIX: 0 % = dry only, 100 % = compressed only (parallel compression) | MIX: 0 % = only the clean guitar, 100 % = only the compressed one |
| COMP ATTACK: how fast the gain goes down | ATTACK: how fast the compressor turns the level down |
| COMP RELEASE: how fast the gain comes back | RELEASE: how fast the level comes back |
| COMP MAKEUP: gain of the compressed signal only | MAKEUP: level of the compressed sound. The clean part of MIX stays as it is |
| TREM MODE: Standard = volume, Harmonic = lows and highs in turns (700 Hz), Stereo = L / R offset | TREMOLO MODE: Standard moves the volume, Harmonic moves lows and highs in turns, Stereo moves left and right apart by PHASE |
| TREM SHAPE: LFO waveform | TREMOLO SHAPE: how the level moves. Sine is smooth, Square switches, Saw fades out and jumps back |
| TREM NOTE: LFO period when SYNC = host tempo | TREMOLO NOTE: length of one swing as a note value. Used while SYNC is on |
| TREM SYNC: off = Free (RATE knob), on = host tempo x note value | TREMOLO SYNC: on = follows the host tempo and the note value. Off = the RATE knob |
| TREM RATE: LFO frequency when SYNC = Free | RATE: swings per second. Used while SYNC is off |
| TREM DEPTH: 0 % = dry, 100 % = down to silence | DEPTH: how far the level drops. 100 % = down to silence |
| TREM PHASE: how far the right channel runs ahead (Stereo mode) | PHASE: how far the right channel runs ahead of the left. Only in Stereo mode |
| REVERSE NOTE: fragment length when SYNC = host tempo (limited to 100..2000 ms) | REVERSE NOTE: length of one reversed piece as a note value, 100 to 2000 ms. Used while SYNC is on |
| REVERSE SYNC: off = Free (TIME knob), on = host tempo x note value | REVERSE SYNC: on = follows the host tempo and the note value. Off = the TIME knob |
| REVERSE TIME: length of one reversed fragment when SYNC = Free | TIME: length of one reversed piece. Used while SYNC is off |
| REVERSE FEEDBACK: each repeat is reversed again | FEEDBACK: how many times it repeats. Each repeat is reversed again |
| REVERSE MIX: dry stays at full level up to 75 %, 100 % = wet only | MIX: the guitar keeps its level up to 75 %. 100 % = only the reversed sound |
| REVERSE LO CUT: high-pass inside the repeats | LO CUT: removes lows from the repeats |
| REVERSE HI CUT: low-pass inside the repeats | HI CUT: removes highs from the repeats |
| DOUBLER position: Legacy = after the Cab, Studio = end of the chain (after Delay / Reverb) | Where the DOUBLER stands: right after the CAB, or at the end of the chain after Delay and Reverb |
| STUDIO GATE settings: threshold, release, hold, range, detector HPF, bypass | STUDIO GATE settings: threshold, release, hold, range and the filter of the detector |
| Save the whole rig as a preset file | SAVE: write the whole rig to a preset file |
| Load a preset file. MIDI Learn and window scale are kept | LOAD: open a preset file. MIDI Learn and the window size stay as they are |
| MIDI LEARN: click a framed control, then move a controller. Right-click removes. CC1 / CC11 stay on WOW | MIDI LEARN: click a framed control, then move a controller. A right-click on a frame removes its controller. CC 1 and CC 11 always move WOW |
| Window scale: 100 / 150 / 200 % | Window size. Click: 100, 150 or 200 % |
| STEPS: length of the pattern | STEPS: length of the pattern, 16 or 32 steps |
| RATE: note value of one step, at the host tempo | RATE: length of one step as a note value, at the host tempo |
| TRIGGER: Host = the pattern follows the song position; Input = it restarts on each attack of the guitar | TRIGGER: Host = the pattern follows the song. Input = it starts again with each note you pick |
| GATE ATTACK: how fast a step opens (never longer than the step) | ATTACK: how fast a step opens |
| GATE RELEASE: how fast a step closes (never longer than the step) | RELEASE: how fast a step closes |
| GATE SWING: delays every second step | SWING: plays every second step later |
| GATE MIX: 0 % = no gating, 100 % = the step levels as drawn | MIX: 0 % = the pattern is not heard, 100 % = the steps as drawn |
| GATE THRESHOLD: level of an attack that restarts the pattern (Trigger = Input) | THRESHOLD: how hard you have to pick to start the pattern again. Only with TRIGGER set to Input |
| LEARN target: peaks at N dBFS. Click: -18 / -12 / -6 | Target of LEARN: your peaks reach N dBFS. Click: -18, -12 or -6 |
| : knobs, NAM and IR. INPUT, GATE, OUTPUT, LIMIT and the tuner stay common | : knobs, NAM and IR. INPUT, both gates, OUTPUT, LIMIT and the tuner mute are shared by A and B |
| is empty. Click: it starts as a copy of the playing rig | is empty. Click to start it as a copy of the rig you hear |
| : knobs, NAM and IR. Replaces rig | : knobs, NAM and IR. This overwrites rig |
| DRIVE page 2: HM-2 (Studio layout). NAM capture and Pedal NAM chain are not connected yet | DRIVE page 2: HM-2 for the Studio layout. NAM capture and the pedal chain are planned and do nothing yet |
| AMP page 1: the amp channels | AMP page 1: the amp and its NAM captures |
| AMP page 2: NAM Amp, Piezo, second amp. Not connected yet | AMP page 2: NAM Amp, Piezo and a second amp. Planned, they do nothing yet |
| CAB page 1: Cab A and B | CAB page 1: cabinets A and B |
| CAB page 2: IR slots C-F, Align, second cab. Not connected yet | CAB page 2: IR slots C to F, Align and a second cab. Planned, they do nothing yet |
| EQ page 2: Palm EQ. Not connected yet | EQ page 2: Palm EQ. Planned, it does nothing yet |
| POST-FX page 2: Tremolo (runs before the Delay), Reverse Delay (runs after it) | POST-FX page 2: Tremolo (before the Delay) and Reverse Delay (after it) |
| CPU: processBlock time / block time, average and peak. PDC: latency reported to the host. OS: internal oversampling of the running blocks on this tab ( … ). DI / KEY: input peak | CPU: load of this plug-in, average and peak. PDC: latency the host compensates. OS: oversampling of the effects that run on this tab ( … ). IN: peaks of the guitar (DI) and the Key input, dBFS |
| CHUG: Tightens sub-bass (68 Hz HPF), dynamically tames palm-mute low-mid boom (185 Hz), and sharpens pick attack | CHUG: tightens palm mutes. Cuts the lowest bass, tames the boom and sharpens the pick attack |
| EQ page 1: the four console equalisers | EQ page 1: Classic, API, SSL and Neve, and the place of the EQ |
| (кнопки секций) … are both off by their shared switch (host parameter …), as older projects and their automation do; a click turns on this section only | … are switched off together, as older projects do (host parameter …). A click then turns on only this one |
| (статус внизу окна) текст старой ошибки оставался навсегда | полный текст того, что в строке сейчас |
