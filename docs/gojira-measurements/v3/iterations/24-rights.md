# 24-rights · Реестр прав и готовность поставки

**ID и зависимости.** 24-rights, зависимостей нет. База `f30991a`, ветка `v3-pool-int`, дата 22.12.2026.
**Что меняем.** Только документы: этот реестр, `THIRD_PARTY_NOTICES.md` в корне, скрипт сверки `24-rights.py`. Код и CMake не менялись.
**Метод.** Состав взят из `CMakeLists.txt`, `cmake/satellites/`, зависимостей компиляции (`.ninja_deps`) и символов бинарников `build-install` (собран из `f30991a`, arm64). Источник ресурсов смотрели по `git log`.

Это технический реестр, а не юридическое заключение. «БЛОКИРУЕТ» значит: распространение остановлено до решения владельца. Локальная разработка этим не затронута.

## Итог

**К распространению не готов ни один пакет.** Общие для всех причины: не подтверждены лицензия JUCE и право на VST3 SDK.

| № | Блокер | Кого касается |
|---|---|---|
| Б1 | Нет подтверждения, по какой лицензии используется JUCE | все пакеты |
| Б2 | Нет подтверждения подписанного договора Steinberg на VST3 SDK 3.7.12 | все VST3 |
| Б3 | Не записаны автор, источник и лицензия 6 прежних изображений и логотипа в векторе | BuzzRig |
| Б4 | В интерфейсе и в именах параметров стоят чужие марки (SSL, Neve, API и другие) | BuzzRig, PolyShift |
| Б5 | Названия и состав секций совпадают с Archetype: Gojira | BuzzRig |
| Б6 | Законы DSP подогнаны по замерам чужих плагинов; условия их EULA не проверены. С `21-hm2` к ним добавлен Helix Stadium Native | BuzzRig, сателлиты Chug, Grind, Shimmer |
| Б7 | Снят карточкой [24-t3k-remove](24-t3k-remove.md): клиент, вход и каталог TONE3000 удалены, плагин не обращается к сети | — |
| Б8 | Снят в коде карточкой [24-notices](24-notices.md): уведомления вложены в каждый пакет и открываются кнопкой LICENSES. Живое окно в хосте не проверено | — |

## Пакеты

| Цель | Форматы | Состав сверх общего |
|---|---|---|
| `BuzzRig` | AU, VST3, Standalone | NeuralAmpModelerCore, Eigen, JSON for Modern C++, FLAC, Ogg Vorbis, 24 изображения |
| `PolyShift` | AU, VST3 | нет |
| `BuzzRigChug` | AU, VST3, Standalone | в Standalone — FLAC, Ogg Vorbis |
| `BuzzRigGate` | AU, VST3, Standalone | в Standalone — FLAC, Ogg Vorbis |
| `BuzzRigGlitch` | AU, VST3, Standalone | в Standalone — FLAC, Ogg Vorbis |
| `BuzzRigGrind` | AU, VST3, Standalone | в Standalone — FLAC, Ogg Vorbis |
| `BuzzRigMultivoicer` | AU, VST3, Standalone | в Standalone — FLAC, Ogg Vorbis |
| `BuzzRigRadio` | AU, VST3, Standalone | в Standalone — FLAC, Ogg Vorbis |
| `BuzzRigShimmer` | AU, VST3, Standalone | в Standalone — FLAC, Ogg Vorbis |
| `BuzzRigSynth` | AU, VST3, Standalone | в Standalone — FLAC, Ogg Vorbis |
| `BuzzRigTranspose` | AU, VST3, Standalone | в Standalone — FLAC, Ogg Vorbis |

Общее для всех: JUCE, HarfBuzz, SheenBidi, libpng, libjpeg, zlib. К AU добавляется AudioUnitSDK, к VST3 — VST3 SDK и PreSonus Plug-In Extensions. `scripts/install_plugins.sh` ставит Standalone только у BuzzRig; у сателлитов этот формат объявлен в CMake и собран.

В пакетах, кроме бинарника, лежат `Info.plist`, `PkgInfo`, подпись, у VST3 `moduleinfo.json`, у Standalone `RecentFilesMenuTemplate.nib` из JUCE. Файла лицензий нет ни в одном.

## Сторонний код

Тексты и копирайты собраны в [THIRD_PARTY_NOTICES.md](../../../../THIRD_PARTY_NOTICES.md). Пути даны от `third_party/`, `J` = `JUCE/modules`, `N` = `NeuralAmpModelerCore`.

| Объект | Версия | Пакеты | Лицензия и текст | Что требуется | Основание |
|---|---|---|---|---|---|
| JUCE | 8.0.6, `51a8a6d` | все | AGPLv3 или коммерческая JUCE 8, `JUCE/LICENSE.md` | выбрать лицензию | **БЛОКИРУЕТ (Б1)** |
| VST 3 SDK, `pluginterfaces` | 3.7.12 | VST3 | договор Steinberg или GPLv3, `J/juce_audio_processors/format_types/VST3_SDK/LICENSE.txt` | подписанный договор до выпуска либо GPLv3; правила марки VST | **БЛОКИРУЕТ (Б2)** |
| VST 3 SDK, `base` и `public.sdk` | 3.7.12 | VST3 | текст типа BSD-3, `VST3_SDK/base/LICENSE.txt` | копирайт и текст | текст лицензии |
| PreSonus Plug-In Extensions | 11/2016 | VST3 | общественное достояние, `format_types/pslextensions/ipslcontextinfo.h` | нет | заявление в файле |
| AudioUnitSDK | в составе JUCE, номера в файлах нет | AU | Apache 2.0, `J/juce_audio_plugin_client/AU/AudioUnitSDK/LICENSE.txt` | текст, копирайт, пометка об изменениях | текст лицензии |
| HarfBuzz | 10.1.0 | все | Old MIT, `J/juce_graphics/fonts/harfbuzz/COPYING` | копирайты и текст | текст лицензии |
| SheenBidi | в составе JUCE, номера в файлах нет | все | Apache 2.0, `J/juce_graphics/unicode/sheenbidi/LICENSE` | как у AudioUnitSDK | текст лицензии |
| libpng | 1.6.37 | все | libpng v2, `J/juce_graphics/image_formats/pnglib/LICENSE` | упоминание желательно | текст лицензии |
| Independent JPEG Group's software (libjpeg) | 6b | все | IJG, `J/juce_graphics/image_formats/jpglib/README` | фраза «based in part on the work of the Independent JPEG Group» в документации | текст лицензии |
| zlib | 1.2.3 | все | zlib, `J/juce_core/zip/zlib/README` | упоминание желательно | текст лицензии |
| FLAC | 1.4.3 | BuzzRig, Standalone сателлитов | BSD-3, `J/juce_audio_formats/codecs/flac/Flac Licence.txt` | копирайт и текст | текст лицензии |
| Ogg Vorbis | libvorbis 1.3.7 | BuzzRig, Standalone сателлитов | BSD-3, `J/juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt` | копирайт и текст | текст лицензии |
| NeuralAmpModelerCore | `98e6836` | BuzzRig | MIT, `N/LICENSE` | копирайт и текст | текст лицензии |
| Eigen | 5.0.1, `bc3b398` | BuzzRig | MPL 2.0, `N/Dependencies/eigen/COPYING.MPL2`; в отдельных заголовках BSD, Apache 2.0, Intel | сообщить, где взять исходники этой версии; тексты вложений | текст лицензии; правок в Eigen нет |
| JSON for Modern C++ | 3.12.0 | BuzzRig | MIT, только метка SPDX в `N/Dependencies/nlohmann/json.hpp` | копирайт и текст | текст взят из `LICENSE.MIT` тега v3.12.0 |
| Barlow Condensed | 1.408 | все | SIL OFL 1.1, `scripts/amp-glass/fonts/OFL-BarlowCondensed.txt` | копирайт и текст | текст лицензии |
| JetBrains Mono | 2.211 | все | SIL OFL 1.1, `scripts/amp-glass/fonts/OFL-JetBrainsMono.txt` | копирайт и текст | текст лицензии; Bold выделен из переменного файла |

Есть в `third_party/`, но в пакеты не входит: AudioDSPTools (`0827c6c`), примеры моделей и звука NAM Core, QuickJS/CHOC, Box2D, LV2, AAX SDK, Oboe, GLEW, ASIO. Среди зависимостей компиляции целей поставки и в символах бинарников их нет. Системные библиотеки macOS (Accelerate, CoreAudio, WebKit и другие) подключаются динамически и не поставляются.

## Встроенные изображения

Прежние 6 файлов (четыре таблички `plate_*.png` удалены в [24-t3k-remove](24-t3k-remove.md)) собирает `juce_add_binary_data(BuzzRigAssets)`; из пакетов поставки они есть только в BuzzRig. Источник по Git: `5d77cd4` — первый коммит, `ff639fe` — перекраска 21.12.2026. **Автор, программа, исходник и лицензия нигде не записаны**, в метаданных их тоже нет, поэтому каждая строка блокирует распространение, решение владельца (Б3).

| Файл | SHA-256, начало | Коммиты | Что на изображении |
|---|---|---|---|
| `src/buzzrig/assets/hive_hex_mesh.jpg` | `336b3210b81e` | `5d77cd4` | фактура сетки |
| `src/buzzrig/assets/eq_header_badge.png` | `32eb03602965` | `5d77cd4` | надпись BUZZOUTER, пчела в шестиугольнике |
| `src/buzzrig/assets/eq_rack_ear_l.png` | `fdc0591895a3` | `5d77cd4` | ухо рэковой стойки |
| `src/buzzrig/assets/eq_rack_ear_r.png` | `b2a271e3b4d4` | `5d77cd4` | ухо рэковой стойки |
| `src/buzzrig/assets/pedal_wow_treadle.png` | `fd98c1f24017` | `5d77cd4` | площадка педали WOW |
| `src/buzzrig/assets/pedal_drt_window.png` | `c2281ad24f07` | `5d77cd4` | окно педали DRT со знаком в пятиугольнике, **происхождение знака неизвестно** |

### Усилители Glass Core (`16-amp-glass`, 23.12.2026)

18 картинок нового вида страницы AMP, тоже в `BuzzRigAssets`. **Происхождение записано:** процедурный рендер, геометрия, материалы и свет описаны кодом `scripts/amp-glass/render/`, собираются командой `scripts/amp-glass/build.sh`, полные суммы в `scripts/amp-glass/SHA256SUMS`. Код рендера написан в этом проекте с помощью Claude (Anthropic). По записям автора макета, фотографий, чужих моделей, текстур, стоков, логотипов и картинок из генеративных моделей изображений нет, прежние картинки плагина не использованы. Перед выпуском ответственный за юридические вопросы проверяет условия использования кода от Claude и сходство с Hughes & Kettner (R35).

| Файл | SHA-256, начало | Что на изображении |
|---|---|---|
| `src/buzzrig/assets/amp-body-clean-on.jpg` | `20c3935f20e4` | CLEAN, включён: корпус, стекло, лампы, пустая табличка |
| `src/buzzrig/assets/amp-body-clean-off.jpg` | `feb1e53af5cf` | CLEAN, выключен: корпус, стекло, лампы, пустая табличка |
| `src/buzzrig/assets/amp-body-rhythm-on.jpg` | `417cfe78baaf` | RHYTHM, включён: корпус, стекло, лампы, пустая табличка |
| `src/buzzrig/assets/amp-body-rhythm-off.jpg` | `0751e0aef424` | RHYTHM, выключен: корпус, стекло, лампы, пустая табличка |
| `src/buzzrig/assets/amp-body-solo-on.jpg` | `dd5cc4c41bfe` | SOLO, включён: корпус, стекло, лампы, пустая табличка |
| `src/buzzrig/assets/amp-body-solo-off.jpg` | `9db4b618d941` | SOLO, выключен: корпус, стекло, лампы, пустая табличка |
| `src/buzzrig/assets/amp-body-buzz-on.jpg` | `d332091ed5d9` | BUZZ, включён: корпус, стекло, лампы, пустая табличка |
| `src/buzzrig/assets/amp-body-buzz-off.jpg` | `cf57acbea5b7` | BUZZ, выключен: корпус, стекло, лампы, пустая табличка |
| `src/buzzrig/assets/amp-knobs-clean-on.png` | `752b73a43ce5` | CLEAN, включён: колпаки ручек без рисок |
| `src/buzzrig/assets/amp-knobs-rhythm-on.png` | `631c6b90c261` | RHYTHM, включён: колпаки ручек без рисок |
| `src/buzzrig/assets/amp-knobs-solo-on.png` | `95214f457465` | SOLO, включён: колпаки ручек без рисок |
| `src/buzzrig/assets/amp-knobs-buzz-on.png` | `5314b157e49c` | BUZZ, включён: колпаки ручек без рисок |
| `src/buzzrig/assets/amp-knobs-off.png` | `5abf9fc49a19` | все усилители, выключен: колпаки ручек без рисок |
| `src/buzzrig/assets/amp-lamp-clean-on.png` | `19532d1326dd` | CLEAN, включён: индикатор POWER |
| `src/buzzrig/assets/amp-lamp-rhythm-on.png` | `ca3a8526fddb` | RHYTHM, включён: индикатор POWER |
| `src/buzzrig/assets/amp-lamp-solo-on.png` | `2ae3ff3db836` | SOLO, включён: индикатор POWER |
| `src/buzzrig/assets/amp-lamp-buzz-on.png` | `fda6e130ddb0` | BUZZ, включён: индикатор POWER |
| `src/buzzrig/assets/amp-lamp-off.png` | `aaa270681f5e` | все усилители, выключен: индикатор POWER |

### Кабинеты и микрофоны CAB (`16-ui-amp-cab`, 24.12.2026)

34 картинки вкладки CAB в `BuzzRigAssets`. **Происхождение записано:** процедурный рендер `scripts/cab-art/` (`build.sh`), код написан в этом проекте с помощью Claude (Anthropic). Фотографий, чужих моделей, текстур, стоков, логотипов и картинок из генеративных моделей по отчёту `16-ui-cab-art` нет. Перед выпуском ответственный за юридические вопросы проверяет сходство микрофонов и кабинетов с чужими изделиями (R35).

| Файл | SHA-256 | Что это |
|---|---|---|
| `src/buzzrig/assets/cab-art/cab-buzz-pair.jpg` | `29830f94a52b` | кабинет |
| `src/buzzrig/assets/cab-art/cab-buzz.jpg` | `fde9ef4705e4` | кабинет |
| `src/buzzrig/assets/cab-art/cab-clean-pair.jpg` | `755686b8150d` | кабинет |
| `src/buzzrig/assets/cab-art/cab-clean.jpg` | `4a6a248630ea` | кабинет |
| `src/buzzrig/assets/cab-art/cab-modern-pair.jpg` | `3bf69d3c22bd` | кабинет |
| `src/buzzrig/assets/cab-art/cab-modern.jpg` | `3ed1d0ab630c` | кабинет |
| `src/buzzrig/assets/cab-art/cab-neutral-pair.jpg` | `ceae47822e8e` | кабинет |
| `src/buzzrig/assets/cab-art/cab-neutral.jpg` | `76e4e10088d6` | кабинет |
| `src/buzzrig/assets/cab-art/cab-oversized-pair.jpg` | `784caef4c8a4` | кабинет |
| `src/buzzrig/assets/cab-art/cab-oversized.jpg` | `6d41e36a1331` | кабинет |
| `src/buzzrig/assets/cab-art/mic-broadcast.png` | `c7661deffa81` | микрофон |
| `src/buzzrig/assets/cab-art/mic-condenser.png` | `ae0c8b71a6cb` | микрофон |
| `src/buzzrig/assets/cab-art/mic-dynamic.png` | `7118d222edb2` | микрофон |
| `src/buzzrig/assets/cab-art/mic-large.png` | `84ccc7950a80` | микрофон |
| `src/buzzrig/assets/cab-art/mic-ribbon.png` | `ace58c15efcc` | микрофон |
| `src/buzzrig/assets/cab-art/mic-supercardioid.png` | `c9b47b5a9fd6` | микрофон |
| `src/buzzrig/assets/cab-art/shadow-broadcast-0.png` | `89b4eb4ffbd3` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-broadcast-1.png` | `6d24a725a732` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-broadcast-2.png` | `8c9cf09f2dff` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-condenser-0.png` | `4d897fa2406d` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-condenser-1.png` | `1e797004834e` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-condenser-2.png` | `77c6ebda5cef` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-dynamic-0.png` | `411dc4167484` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-dynamic-1.png` | `d8be5d1d2218` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-dynamic-2.png` | `41d4be76b186` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-large-0.png` | `482093e9eac0` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-large-1.png` | `8ce1c93daca0` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-large-2.png` | `55fc99871f47` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-ribbon-0.png` | `66d75e24743b` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-ribbon-1.png` | `29f8b888ac5d` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-ribbon-2.png` | `0058fee90015` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-supercardioid-0.png` | `cbcf5cd8cd7d` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-supercardioid-1.png` | `1eeca6729409` | тень микрофона |
| `src/buzzrig/assets/cab-art/shadow-supercardioid-2.png` | `78759cb7f463` | тень микрофона |

### Шрифты

Собирает `juce_add_binary_data(BuzzRigFonts)`, входят во все 11 целей: ими пользуется `DesignTokens.h`. Лицензия обоих семейств — SIL OFL 1.1: копирайт и текст обязательны (они в `THIRD_PARTY_NOTICES.md`), продавать шрифт отдельно нельзя. Зарезервированных имён в текстах лицензий нет.

| Файл | SHA-256, начало | Источник |
|---|---|---|
| `src/buzzrig/assets/BarlowCondensed-Medium.ttf` | `262bd143292c` | Barlow Condensed 1.408, без изменений |
| `src/buzzrig/assets/BarlowCondensed-SemiBold.ttf` | `7b619d14bc23` | Barlow Condensed 1.408, без изменений |
| `src/buzzrig/assets/JetBrainsMono-wght.ttf` | `48715a42ec24` | JetBrains Mono 2.211, исходный переменный файл, в интерфейсе это начертание Regular |
| `src/buzzrig/assets/JetBrainsMono-Bold.ttf` | `737dfb623d53` | статичный Bold из этого файла, `scripts/amp-glass/tools/static_font.py` |

### Текст уведомлений

Кроме изображений и шрифтов, во все 11 целей встроен текст уведомлений для окна LICENSES ([24-notices](24-notices.md)). Файл собран `24-rights.py --write` из файлов лицензий, прав владельца не требует. После пересборки текста обнови начало SHA-256.

| Файл | SHA-256, начало | Что это |
|---|---|---|
| `THIRD_PARTY_NOTICES.md` | `eb60334a8220` | уведомления сторонних компонентов |

## Прочее содержимое

| Объект | Где | Состояние |
|---|---|---|
| Логотип BUZZOUTER и знак с пчелой, контуры SVG | `src/buzzrig/ui/BuzzOuterBranding.h`, с `5d77cd4` | автор и права не записаны: **БЛОКИРУЕТ (Б3)** |
| Шрифты | `DesignTokens.h` | с `16-amp-glass` встроены Barlow Condensed и JetBrains Mono, см. выше. Кнопки, списки, меню и поля значений берут их через `EmbeddedFontLook.h`. Исключение: в Barlow Condensed нет кириллицы, такие буквы в именах файлов и пресетов рисует шрифт системы |
| Модели NAM | — | не встроены |
| IR | `DualCabIR.cpp` | файлов нет, четыре кабинета считает код. Кабинет Rust подогнан к «reference RST Dynamic 57»: Б6. В названиях есть «Dynamic 57 + 421» (намёк на микрофоны): Б4 |
| Заводские пресеты | BuzzRig 9, PolyShift 11, Synth, Glitch | только значения параметров. Имена с чужими марками — в Б4 |
| Стороннего кода в `src/` | поиск по копирайтам, SPDX и названиям известных DSP-библиотек | не найдено; происхождение каждого алгоритма этим не доказано |
| Набор IR по решению R5 (CC BY 4.0) | `11-cab-mics` | пока не встроен. При добавлении внести автора и лицензию сюда и в уведомления |

## Чужие названия (Б4, Б5)

| Что видно пользователю | Где | Чьё |
|---|---|---|
| Режимы EQ «API 550B», «SSL 4000», «Neve 1073»; подписи «MARINAIR», «E-242 BLACK», «G-292 PINK» | `BuzzRigProcessor.cpp:178`, `BuzzRigEditor.cpp:1878`, `HardwareWidgets.h:627` | API, Solid State Logic, Neve, Marinair |
| Имена параметров хоста «API …», «Neve …», «SSL …» | `BuzzRigProcessor.cpp:181–221` | те же |
| «HM-2» на странице DRIVE | `TractCards.h:126`, `BuzzRigEditor.h:400` | Boss (Roland) |
| Пресет PolyShift «Octave Blend (POG -12)» | `PluginProcessor.cpp` | Electro-Harmonix |
| Пресеты «TONE3000 Neutral Rig», «BuzzOuter Signature (T3K Amp + Custom IR)» | `BuzzRigProcessor.cpp` | TONE3000 |
| Усилители CLEAN, RUST, HOT; секции WOW, OCT, OD, DRT, PHSR, CHR; режим WOW «Fatso», «Blade» | процессор, редактор, изображения | те же усилители и секции перечислены на [странице Archetype: Gojira](https://neuraldsp.com/plugins/archetype-gojira); «Fatso», «Blade 1/2» — в замерах `docs/archive/RESULTS.md` |

**23.12.2026:** названия железа и секций заменены в [24-names](24-names.md), таблица описывает состояние до замены. Программы с TONE3000 в названии переименованы в [24-t3k-remove](24-t3k-remove.md).

Имена исполнителей и Neural DSP в интерфейс не выведены, только в комментарии кода и документы. Регистрация марок по странам не проверялась. Замену видимых имён можно сделать без смены ID параметров и порядка вариантов, но имена параметров в хосте изменятся.

## Подгонка по чужим плагинам (Б6)

В коде прямо указаны источники замеров: Gojira X (законы OD и DRT, `BuzzRigEffects.h:176–219`), Thall Amp 1.1.2 (`ChugShaper.h:16`, `:155`), Fortin Grind (`GrindPedal.h:16`, `:47`), «reference» без имени для реверберации (`ReverbEngine.cpp:308`, `:531`), ручек, усилителей и кабинета. В пакет попадают подобранные константы, записи чужих плагинов не поставляются. Допускают ли такое использование EULA этих продуктов — **НЕ ПРОВЕРЕНО**: публичный адрес EULA Neural DSP найти не удалось (шесть вероятных адресов дали 404), EULA остальных не искали. Решение владельца.

## Условия, прочитанные 22.12.2026

**[JUCE 8 EULA](https://juce.com/legal/juce-8-licence/)** (последняя правка 17.07.2025). Starter — бесплатно, доход до 20 000 USD в год; Indie — до 300 000 USD, 40 USD в месяц или 800 USD бессрочно за место; Pro — без предела, 175 USD в месяц или 3 500 USD. Место нужно каждому, кто меняет зависящий от JUCE код (п. 1.7). Пункт 2.3 запрещает подводить JUCE под открытую лицензию с раскрытием кода. Второй путь — AGPLv3, но в `README.md` стоит «Proprietary / All rights reserved», эти варианты несовместимы без решения владельца. Флаг `JUCE_DISPLAY_SPLASH_SCREEN=0` в CMake есть; требования показывать заставку в тексте EULA не найдено.

**VST 3.** Для 3.7.12 `LICENSE.txt` требует подписанный договор до публикации под закрытой лицензией. [Портал Steinberg](https://steinbergmedia.github.io/vst3_dev_portal/pages/VST+3+Licensing/Index.html) сообщает, что с версии 3.8 SDK под MIT. Обновление JUCE до выпуска с таким SDK может снять Б2; какая версия его содержит, не проверено. Использование марки VST регулируют [правила](https://steinbergmedia.github.io/vst3_dev_portal/pages/VST+3+Licensing/Usage+guidelines.html).

**TONE3000 (до [24-t3k-remove](24-t3k-remove.md), теперь в сборке этого нет).** [Условия API](https://www.tone3000.com/api/terms) от 17.11.2026, [требования к оформлению](https://www.tone3000.com/api). Сверка с кодом:

| Условие | В коде | Вердикт |
|---|---|---|
| Компании нужен коммерческий договор и согласование до публикации; независимому разработчику — нет | статус владельца не определён | решение владельца |
| Независимым доступны `select_tone`, `load_tone` и списки favorited, downloaded, created, trending, latest; поиск — по договору или при входе через Device Authorization | `searchTones` вызывает `/api/v1/tones/search`, вход идёт через браузер | FAIL для независимого доступа |
| Ключ обозначает приложение | в `T3KClient.h:34` «community» ключ с первого коммита, владелец не указан. Такой ключ разрешено хранить в клиенте, это не секрет | неизвестно, чей |
| «Powered by TONE3000», официальный логотип | только текст «TONE3000» | FAIL |
| Экран партнёрства до входа, картинка тона и аватар автора в списке, знак на загруженном блоке | нет | FAIL |
| Не скрывать автора и лицензию тона | автор показан, поле `license` не читается и не показывается | FAIL по лицензии |
| Не встраивать и не выгружать каталог заранее | модели качаются по выбору пользователя, в пакете их нет | PASS по коду |
| Не распространять скачанное | состояние и пресеты хранят путь к файлу, не веса | PASS по коду |
| Удалять данные пользователя по отзыву доступа | DISCONNECT удаляет `auth.json`, кэш моделей остаётся | вопрос к TONE3000 |

Каталог удалён, выполнять требования к оформлению не нужно.

## Материалы в Git, не входящие в пакеты

Девять макетов `v3/*.jpeg` (с `dc3d704`) без записанного источника, снимки интерфейса, проекты REAPER `docs/archive/**/*.RPP`, которые могут содержать состояние чужих плагинов, таблицы замеров. Если репозиторий открыт или будет открыт, это отдельное распространение: решение владельца. Доступность репозитория не проверялась.

## Проверки

```sh
python3 docs/gojira-measurements/v3/iterations/24-rights.py --third-party /path/to/third_party
```

| Проверка | Результат |
|---|---|
| Ресурсы `juce_add_binary_data` есть в реестре, SHA-256 совпадает | PASS, 17 из 17 |
| Файлы в `assets/` встроены, лишних нет | PASS, 17 |
| Цели `juce_add_plugin` и форматы совпадают с таблицей пакетов | PASS, 11 |
| Коммиты сабмодулей JUCE и NAM Core | PASS, 2 |
| Компоненты уведомлений есть в реестре, тексты равны файлам лицензий | PASS, 14 |
| Контроль: новый ресурс, чужой SHA, удалённая строка, лишний формат, изменённый копирайт | пять FAIL, как и должно быть |

Компоненты по пакетам сверены вручную по символам 32 бинарников (`nm`): FLAC и Vorbis есть только в BuzzRig и Standalone сателлитов, NAM Core и Eigen — только в BuzzRig. SheenBidi в BuzzRig и PolyShift символов не оставил (LTO), указан по зависимостям компиляции. Скрипт эту часть не проверяет.

## Остаток

1. Решения владельца по Б1–Б6.
2. Б8: сделано в [24-notices](24-notices.md), осталось посмотреть окно LICENSES в хосте.
3. После решений обновить столбец «Основание», перед выпуском повторить сверку на сборке `22-release`.

**НЕ ПРОВЕРЕНО:** Windows и Linux, x86_64, EULA измеренных плагинов, реестры товарных знаков, наличие договоров у владельца. Хост и слух не нужны: звук не менялся.
