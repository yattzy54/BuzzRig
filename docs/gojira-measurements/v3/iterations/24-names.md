# 24-names · свои названия вместо чужих

База `306478e`, 23.12.2026. Предлагаемый статус: **partial**, осталась проверка в хосте. Решение R21.

## Что изменилось

| Место | Было | Стало |
|---|---|---|
| EQ | API 550B, SSL 4000 (E 242 Black / G 292 Pink), Neve 1073, MARINAIR | American EQ, British Console (E Black / G Pink), British Vintage, подпись убрана |
| DRIVE | HM-2, DRT, GRIND | Saw, Dirt, Grit |
| PITCH | WOW: Blade, Octave, Fatso, Sub, Fifth | Bend: +2 Oct, +1 Oct, -1 Oct, -2 Oct, Fifth (+7 st) |
| AMP | RUST, HOT | RHYTHM, SOLO; в подсказках и сообщениях «Amp Rhythm», «Amp Solo» |
| Встроенные кабинеты | с RUST и HOT в имени | 4x12 Modern, 4x12 Oversized |
| PolyShift | Octave Blend (POG -12) | Octave Blend (-12) |
| Отдельный плагин | BuzzRig Grind | BuzzRig Grit |

| Программа | Было | Стало |
|---|---|---|
| 0 | Modern Hot Rhythm (High-Gain) | Modern Rhythm (High-Gain) |
| 1 | Rust Crunch (Tight Rhythm) | Crunch Rhythm (Tight) |
| 3 | Octave Dive (WOW +2 Oct) | Octave Dive (Bend +2 Oct) |
| 6 | Soaring Tape Lead (Hot + DLY/REV) | Soaring Tape Lead (DLY/REV) |

Сверх карточки с шильдика EQ убрана подпись «2520 DISCRETE»: это название операционного усилителя API.

ID параметров, порядок вариантов, значения автоматизации, коды плагинов, ID бандла и звук прежние. Слова RUST и HOT на картинках закрыты подписью, нарисованной кодом. Сами картинки меняет `16-amp-glass`.

## Совместимость

* **Проекты BuzzRig** хранят варианты числом, поэтому открываются как раньше.
* **Старый текст** варианта (`RUST`, `SSL 4000`, `Grind`) параметр по-прежнему понимает: его может прислать хост или `buzzrig_render --set`.
* **JSON Grit**: `Grind` читается, записывается `Grit`. Сборки до этой правки новый файл отклонят.
* **Имя встроенного кабинета** пишется в проект текстом. При сравнении сторон A/B оно больше не учитывается, иначе равные стороны старого проекта считались бы разными.
* **Установка** (`install_plugins.sh`) убирает `BuzzRig Grind` только после проверенной установки `BuzzRig Grit`, только с нашим ID бандла и не по ссылке.
* **LICENSES**: раздел Trademarks называет исходные приборы и говорит, что марки принадлежат владельцам и с нами не связаны. Текст нужно показать юристу.

## Проверки

| Проверка | Результат |
|---|---|
| Проекты BuzzRig, сохранённые базой, в новой сборке: программы 0–17, 4 канала AMP, 4 EQ и тип G, 5 режимов Bend, педали и режимы Grit, кабинеты, A/B; 48 кГц, блок 256 | 47 из 47: звук побитно, значения, программа и пометка изменения те же. Первое сохранение отличается только именем встроенного кабинета, второе побитно равно первому |
| Состояние и JSON сателлита из базы, экспорт – импорт – экспорт | 18 из 18 |
| `--print-params` | 58 строк, только имя и варианты; число и порядок вариантов, диапазоны, значения по умолчанию прежние |
| `--set` старым и новым текстом, `--state-check`, DI A01 `73c4506cd9b2`, блок 512 | 3 набора, рендеры базы и новой сборки побитно равны; расхождений параметров и слотов 0 |
| `00b-*.py` против базы | во временной копии 6 из 6, звук и параметры без отличий. В репозитории скрипты останавливались и до этой правки (проверка реестра; `sha256` и `fileSize` из `24-relink`). Теперь их остановят ещё новые имена параметров и кабинетов |
| Новый `buzzrig_old_names_test` | 17 из 17. Без чтения старых имён и без правки сравнения A/B падают 8 проверок |
| Удаление старого бандла, временная папка | 6 случаев: обновление, повтор, чужой ID бандла, в сборке только старый бандл, плохая подпись, ссылка. Удаляет только в первом |
| Коды Grit в `Info.plist` | `aufx` / `BzGr` / `BzOt` и ID бандла прежние |
| CTest, `-j 4`, с DI | 87 из 88. Упал `buzzrig_integration_ui_test`: 2 проверки (U1, V2) ждали старые подписи. После правки теста он прошёл отдельно: 247 PASS, 0 FAIL. Полный прогон не повторялся, код плагинов после него не менялся |
| U1, раскладка 13 страниц | отличается одна строка: подпись кнопки «BUILT-IN AMP CLEAN ENGINE»; места, фокус и MIDI Learn прежние |
| Снимки 100 % | по 27 до и после, все «после» просмотрены: обрезанных текстов и старых слов нет. `/Volumes/yattzy/ReaperProjects/Pitch-design/24-names/` |
| `24-rights.py` | 7 из 7 |

## Где старые слова остались

В строках кода их 13, на экране ни одной:

* таблицы старых имён для чтения: `BuzzRigProcessor.cpp` (`getOldChoiceNames`), `GrindDesc.h`;
* тип состояния `GRIND_SATELLITE`, имя цели CMake, старое имя бандла в `install_plugins.sh`.

Кроме строк: ID параметров и модуля, имена классов и файлов, комментарии об измеренных приборах, рисунок `plate_rust.png`, `plate_hot.png`, `amp_rust_badge_band.jpg`, `amp_hot_badge_band.jpg` под закрывающей подписью. LICENSES называет приборы намеренно. TONE3000 убирает `24-t3k-remove`, имя программы 9 — другая задача.

## НЕ ПРОВЕРЕНО

* REAPER и Logic: находит ли старый проект плагин под именем `BuzzRig Grit` (AU и VST3), остаётся ли автоматизация, как показаны новые имена параметров.
* Настоящая установка: удаление старого бандла проверено только на временной папке.
* Standalone Grit: файл настроек называется по имени плагина, поэтому прежние настройки звуковой карты, вероятно, не подхватятся.
* Открытые выпадающие списки на снимках: сами тексты проверены по `--print-params` и тестами.
* Прослушивание не проводилось: звук побитно прежний.

## Все отличия `--print-params`

58 строк, отличаются только имя и варианты.

| ID | Имя | Варианты |
|---|---|---|
| `wowOn` | WOW On → Bend On |  |
| `wowMode` | WOW Mode → Bend Mode | 0=Blade (+2 Oct); 1=Octave (+1 Oct); 2=Fatso (-1 Oct); 3=Sub (-2 Oct); 4=Fifth (+7 st) → 0=+2 Oct; 1=+1 Oct; 2=-1 Oct; 3=-2 Oct; 4=Fifth (+7 st) |
| `wowPedal` | WOW Pedal → Bend Pedal |  |
| `wowMix` | WOW Mix → Bend Mix |  |
| `grindOn` | Grind On → Grit On |  |
| `grindMode` | Grind Mode → Grit Mode | 0=Pre-EQ; 1=Grind; 2=Tight Mid → 0=Pre-EQ; 1=Grit; 2=Tight Mid |
| `grindBoost` | Grind Boost → Grit Boost |  |
| `grindSat` | Grind Saturation → Grit Saturation |  |
| `grindTrim` | Grind Trim → Grit Trim |  |
| `drtOn` | DRT On → Dirt On |  |
| `drtDist` | DRT Dist → Dirt Dist |  |
| `drtFilter` | DRT Filter → Dirt Filter |  |
| `drtLevel` | DRT Level → Dirt Level |  |
| `ampChannel` | Amp Channel, имя прежнее | 0=CLEAN; 1=RUST; 2=HOT; 3=BUZZ → 0=CLEAN; 1=RHYTHM; 2=SOLO; 3=BUZZ |
| `eqMode` | EQ Mode, имя прежнее | 0=Classic; 1=API 550B; 2=SSL 4000; 3=Neve 1073 → 0=Classic; 1=American EQ; 2=British Console; 3=British Vintage |
| `apiLfFreq` | API LF Freq → American EQ LF Freq |  |
| `apiLfGain` | API LF Gain → American EQ LF Gain |  |
| `apiLfPeak` | API LF Peak → American EQ LF Peak |  |
| `apiLmfFreq` | API LMF Freq → American EQ LMF Freq |  |
| `apiLmfGain` | API LMF Gain → American EQ LMF Gain |  |
| `apiHmfFreq` | API HMF Freq → American EQ HMF Freq |  |
| `apiHmfGain` | API HMF Gain → American EQ HMF Gain |  |
| `apiHfFreq` | API HF Freq → American EQ HF Freq |  |
| `apiHfGain` | API HF Gain → American EQ HF Gain |  |
| `apiHfPeak` | API HF Peak → American EQ HF Peak |  |
| `apiFilter` | API Filter → American EQ Filter |  |
| `apiOut` | API Output → American EQ Output |  |
| `neveHpf` | Neve HPF → British Vintage HPF |  |
| `neveLfFreq` | Neve LF Freq → British Vintage LF Freq |  |
| `neveLfGain` | Neve LF Gain → British Vintage LF Gain |  |
| `neveMidFreq` | Neve Mid Freq → British Vintage Mid Freq |  |
| `neveMidGain` | Neve Mid Gain → British Vintage Mid Gain |  |
| `neveHfGain` | Neve HF Gain → British Vintage HF Gain |  |
| `neveInput` | Neve Input → British Vintage Input |  |
| `neveOut` | Neve Output → British Vintage Output |  |
| `sslType` | SSL Type → British Console Type | 0=E (242 Black); 1=G (292 Pink) → 0=E Black; 1=G Pink |
| `sslHpf` | SSL HPF → British Console HPF |  |
| `sslLpf` | SSL LPF → British Console LPF |  |
| `sslLfFreq` | SSL LF Freq → British Console LF Freq |  |
| `sslLfGain` | SSL LF Gain → British Console LF Gain |  |
| `sslLfBell` | SSL LF Bell → British Console LF Bell |  |
| `sslLmfFreq` | SSL LMF Freq → British Console LMF Freq |  |
| `sslLmfGain` | SSL LMF Gain → British Console LMF Gain |  |
| `sslLmfQ` | SSL LMF Q → British Console LMF Q |  |
| `sslLmfDiv3` | SSL LMF /3 → British Console LMF /3 |  |
| `sslHmfFreq` | SSL HMF Freq → British Console HMF Freq |  |
| `sslHmfGain` | SSL HMF Gain → British Console HMF Gain |  |
| `sslHmfQ` | SSL HMF Q → British Console HMF Q |  |
| `sslHmfMul3` | SSL HMF x3 → British Console HMF x3 |  |
| `sslHfFreq` | SSL Hf Freq → British Console HF Freq |  |
| `sslHfGain` | SSL HF Gain → British Console HF Gain |  |
| `sslHfBell` | SSL HF Bell → British Console HF Bell |  |
| `driveSel` | Drive Select, имя прежнее | 0=OD; 1=DRT; 2=Grind; 3=Fuzz → 0=OD; 1=Dirt; 2=Grit; 3=Fuzz |
| `hm2On` | HM-2 On → Saw On |  |
| `hm2Drive` | HM-2 Drive → Saw Drive |  |
| `hm2Bass` | HM-2 Bass → Saw Bass |  |
| `hm2Treble` | HM-2 Treble → Saw Treble |  |
| `hm2Level` | HM-2 Level → Saw Level |  |
