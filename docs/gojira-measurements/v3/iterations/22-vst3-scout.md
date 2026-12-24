# 22-vst3-scout · 23.12.2026

1. Шаг 1 [22-vst3-sdk](../TASKS.md#22-vst3-sdk--juce-с-vst3-sdk-38-или-новее), зависимости 24-bank и 24-names, решение R20.
2. Для закрытой поставки без договора нужен встроенный VST3 SDK ≥ 3.8 с MIT.
3. Только отчёт. Временная замена JUCE в клоне, без правок DSP, проекта и установки.
4. База 0f143e86 и кандидат, Release Ninja, DI_A01.wav, настройки по умолчанию, блоки 64 и 512, весь файл.
5. До проверки заданы критерии — обе цели собираются без правок, вывод --print-params идентичен, заявленная задержка неизменна, импульс ±1 отсчёт, PCM побитно одинаков.

## Версии и права

Все ссылки, состояния репозиториев и измерения ниже проверены 23.12.2026. Даты релизов в таблице — даты коммитов. Источник списка версий — [последний релиз](https://github.com/juce-framework/JUCE/releases/latest) и [теги JUCE](https://github.com/juce-framework/JUCE/tags), сверенные через `git ls-remote --tags`.

| JUCE | Встроенный SDK по kVstVersionString | Основание |
|---|---|---|
| База [8.0.6, 51a8a6d](https://github.com/juce-framework/JUCE/tree/51a8a6d7aeae7326956d747737ccf1575e61e209) | [3.7.12](https://github.com/juce-framework/JUCE/blob/8.0.6/modules/juce_audio_processors/format_types/VST3_SDK/pluginterfaces/vst/vsttypes.h) | [Старые условия](https://github.com/juce-framework/JUCE/blob/8.0.6/modules/juce_audio_processors/format_types/VST3_SDK/LICENSE.txt), ниже порога R20 |
| [8.0.11](https://github.com/juce-framework/JUCE/releases/tag/8.0.11) | 3.8.0 | [Первое обновление до MIT в истории JUCE](https://github.com/juce-framework/JUCE/blob/9.0.7/CHANGE_LIST.md#L142-L147) |
| Последняя 8.x [8.0.18-security](https://github.com/juce-framework/JUCE/tree/8.0.18-security), 07.12.2026, `e929d107f59a7d14d826236bbe66fcc4ee46fdc8` | [3.8.0](https://github.com/juce-framework/JUCE/blob/8.0.18-security/modules/juce_audio_processors_headless/format_types/VST3_SDK/pluginterfaces/vst/vsttypes.h#L27) | [MIT](https://github.com/juce-framework/JUCE/blob/8.0.18-security/modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt), [исправления безопасности](https://github.com/juce-framework/JUCE/blob/8.0.18-security/CHANGE_LIST.md#L6-L13). Кандидат по R20 |
| Последний релиз [9.0.7](https://github.com/juce-framework/JUCE/releases/tag/9.0.7), 07.12.2026, `ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a` | [3.8.0](https://github.com/juce-framework/JUCE/blob/9.0.7/modules/juce_audio_processors_headless/format_types/VST3_SDK/pluginterfaces/vst/vsttypes.h#L27) | [MIT](https://github.com/juce-framework/JUCE/blob/9.0.7/modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt), [JUCE 9](https://github.com/juce-framework/JUCE/blob/9.0.7/LICENSE.md) |

[Портал Steinberg](https://steinbergmedia.github.io/vst3_dev_portal/pages/VST+3+Licensing/Index.html) подтверждает MIT с 3.8. Для закрытого распространения по MIT отдельный договор Steinberg не требуется. Сохранить copyright и разрешение в копиях и существенных частях. Марка и логотип VST необязательны, при использовании действуют правила Steinberg. У VSTGUI и mda отдельные условия. В проверенном каталоге SDK 8.0.18-security таких подкаталогов нет.

### Starter для закрытой поставки

- По [EULA 8](https://juce.com/legal/juce-8-licence/) (изменения 17.07.2025) и [EULA 9](https://juce.com/legal/juce-9-licence/) (10.12.2026), §§1.2, 1.5–1.8, 1.11, 1.13–1.15, Starter бесплатен, бессрочен для соответствующей основной версии, до 20 000 USD включительно за предыдущие 12 месяцев. Владелец обеспечивает отдельное место каждому разработчику зависимого кода и ведёт их учёт. Места не делятся, тарифы одновременно не смешиваются. При превышении лимита перейти на подходящий тариф или немедленно прекратить разработку и распространение. [FAQ JUCE](https://juce.com/get-juce/) требует действующей лицензии весь период распространения закрытых бинарников.
- Для физлица учитываются все поступления от использования JUCE, включая косвенные, пожертвования и спонсорство. Для юрлица — все источники вместе с аффилированными лицами, без вычетов. [§1.2.1 версии 8](https://juce.com/legal/juce-8-licence/) и [§1.2.1 версии 9](https://juce.com/legal/juce-9-licence/). В 9 явно указаны ежедневная проверка скользящего периода, выручка до вычета расходов и курс на день оценки из одного признанного источника.
- [Лицензия 8](https://github.com/juce-framework/JUCE/blob/8.0.18-security/LICENSE.md) не покрывает новую основную версию (§1.15). По [преамбуле 9](https://juce.com/legal/juce-9-licence/) принятые условия 9 охватывают и более ранние версии, иначе для 8 действует её EULA. Скачивание или использование тоже указано как способ принятия, AGPLv3 — отдельная альтернатива. Теги изучены из Git, договоры не подписывались. Применимость Starter к владельцу зависит от лица выпуска и финансов, см. [R20](../TASKS.md#решения-владельца).

### Лицензия SDK дословно

[Steinberg v3.8.0_build_66](https://github.com/steinbergmedia/vst3sdk/blob/v3.8.0_build_66/LICENSE.txt) и корневые LICENSE.txt SDK обеих проверенных версий 8.0.18-security и 9.0.7 побайтно совпали по SHA-256 `d6115b263faa1cdf8c7372d70889c833dde1cec95252e7ee93e4f7d599ec96ca`. У кандидата тот же хеш в base, pluginterfaces и public.sdk. Копия из дерева кандидата.

```text
//-----------------------------------------------------------------------------
MIT License

Copyright (c) 2025, Steinberg Media Technologies GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

//---------------------------------------------------------------------------------
```

## Локальная JUCE в Pitch

На 23.12.2026 HEAD совпал с [gitlink базы](../../../../third_party/JUCE). Изменённых отслеживаемых файлов и правок в индексе нет. Вывод git --no-optional-locks status --short для основной JUCE сохранён без изменений.

```text
?? modules/juce_audio_devices/juce_audio_devices.iml
?? modules/juce_core/native/java/native.iml
?? modules/juce_core/native/javacore/javacore.iml
?? modules/juce_gui_basics/native/java/native3.iml
?? modules/juce_gui_basics/native/javaopt/javaopt2.iml
?? modules/juce_gui_extra/native/java/native2.iml
?? modules/juce_gui_extra/native/javaopt/javaopt.iml
?? modules/juce_opengl/juce_opengl.iml
?? modules/juce_product_unlocking/juce_product_unlocking.iml
?? modules/juce_video/juce_video.iml
```

## Воспроизведение

23.12.2026, macOS 26.6.2 arm64, Apple Clang 21.0.0, CMake 4.5.1. Исходная ревизия `0f143e8684a73be9a6d07b0a527ceb691bf79cfb`. Ветка `codex/22-vst3-scout`. База — копия third_party через rsync без .git, кандидат — чистое дерево тега 8.0.18-security вместо JUCE целиком. В [JUCE_README.md](https://github.com/juce-framework/JUCE/blob/8.0.18-security/modules/juce_audio_processors_headless/format_types/VST3_SDK/JUCE_README.md) отмечены две собственные правки поставщика SDK для clang-tidy. SDK вручную не заменялся.

Локальный DI `docs/archive/v2/ab-verification/work/in/DI_A01.wav`, SHA-256 `73c4506cd9b2585521473174e7871b0bd228a6bfced3a88b8c3de8861ee4c801`, 48 кГц, stereo float32, 2 271 056 кадров. Для импульса — stereo PCM16, 48 кГц, один отсчёт 0,5 в обоих каналах на позиции 48000, по секунде нулей вокруг. Измеряется положение максимума модуля каждого канала относительно входа. Прогрев по умолчанию 1 с, без компенсации. По [интерфейсу рендерера](../../../../tests/buzzrig_render.cpp) для B = 64 и 512 в отдельных чистых каталогах сборки выполнены команды следующего вида.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target buzzrig_tests buzzrig_render -j 4
build/buzzrig_render --print-params > params.tsv
build/buzzrig_render --in "$DI" --out "di$B.wav" --block "$B" --print-latency --state-check --sr-check
build/buzzrig_render --in "$IMP" --out "imp$B.wav" --block "$B" --all-off --print-latency --sr-check
```

У кандидата для CTest задан дополнительный аргумент конфигурации `-DBUZZRIG_TEST_DI="$DI"`, две цели вызываются раздельно, рендерер первым. Сравнение по SHA-256 полного stdout TSV и чанка data WAV для каждой пары одинакового размера блока.

## Офлайн-результаты 23.12.2026

| Проверка | 8.0.6 → 8.0.18-security | Итог |
|---|---|---|
| buzzrig_render | Собран → собран, 0 правок | PASS |
| --print-params | 291 → 291, все 15 170 байт TSV идентичны, включая порядок, диапазоны и значения по умолчанию | PASS |
| --state-check, оба блока | По 0 расхождений параметров и слотов, 58 отсчётов после загрузки и prepare | PASS |
| --print-latency, DI и импульс | 58 → 58 отсчётов (1,20833 мс) | PASS |
| Импульс --all-off, оба блока | L/R 58/58 → 58/58, ошибка 0 | PASS |
| DI 64 и 512, --sr-check | По 2 271 056 кадров, float32 stereo, 48 кГц, все значения конечны. Для каждой пары версий максимум модуля разности 0 на всём файле | PASS |

При сравнении **разных** размеров блока внутри каждой версии максимум разности 4,47035 × 10⁻⁸ (−146,99 дБFS, L, кадр 2 095 203, 43,6500625 с). Эта разница уже была в базе.

SHA-256 из локального прогона `22-vst3-scout-20261223`, без добавления бинарников и записей в Git.

| Объект | SHA-256 |
|---|---|
| buzzrig_render 8.0.6 | `1da5bdcbba69b24f374879a7f1656838ea035913d665fc2bccf04b31d3d8c2e4` |
| buzzrig_render 8.0.18-security | `7b6ccd2333c6fcf7ca1c400c214b4021d844e199d412e6ecc4f86df4a13960eb` |
| TSV обеих версий | `c0b5628b05c57b18938ce49e11bbd8f3958a10ff0925b92fd9e5b6430a7e795e` |
| DI 64, обе версии, data | `614f1ec0e0af832a46919bba31ae7711210b8834b7a223d325482977a33c6622` |
| DI 512, обе версии, data | `0d2fa462a727c2698cebaf8e606eed87c6ef609620d71f177d2e1cc7cbd3dff8` |
| Импульс, обе версии и блока, data | `b768b3cbfcef3847a71c23eeb92cfe8e5efe345d55f40b499f5277e54dc7881c` |

## Сборка и тесты

- **PASS** — обе цели собраны на обеих версиях. Для этих целей требуется 0 правок. Предупреждения кандидата включают устаревший [createWriterFor](../../../../tests/buzzrig_render.cpp#L855) и игнорирование [JUCE_DISPLAY_SPLASH_SCREEN](../../../../CMakeLists.txt#L57). Проверка общего кода в зависимостях тестов не подтверждает сборку форматов.
- **FAIL** — `ctest --test-dir build -j 4 --output-on-failure`, кандидат, 93/94 за 598,15 с, все пять DI прошли. В [buzzrig_fuzz_vintage_test](../../../../tests/buzzrig_fuzz_vintage_test.cpp#L470-L472) Modern при Fuzz 100, 48 кГц, stereo, блок 512 показал 2,130 % при требовании < 2 %. При стандартных настройках 1,809 % на 48 и 3,788 % на 96 кГц укладываются в пороги. В сообщении FAIL тест выводит только последние два режима без значения Fuzz 100.
- [Тест не линкует JUCE](../../../../CMakeLists.txt#L1068-L1069), SHA-256 исполняемого файла до и после одинаковый `6fdbc13759ef318c7432c3b7e17502debf6adda12467a60f09c4e6bd1c3339e3`. [Измеритель](../../../../tests/buzzrig_fuzz_vintage_test.cpp#L393) считает прошедшее время. Общий прогон шёл под нагрузкой, через несколько секунд после него uptime показал 17,78 / 35,59 / 43,28. Для оценки CPU этот прогон непригоден.
- **PASS** — 23.12, 23:42, после окончания соседних сборок и тестов, uptime 4,92 / 23,82 / 51,16. Повтор `ctest --test-dir build -R '^buzzrig_fuzz_vintage_test$' -j 1 -V` прошёл за 5,47 с. Modern 1,653 / 1,622 / 3,279 %, переключение 2,415 %. Пороги не менялись. Повторяли только упавший тест.
- Локальные журналы и данные в `build-22-vst3-scout-20261223/` в корне клона, включая `comparison`, `ctest8`, `retest`. Каталоги сборки перемещены для хранения. Для повторной сборки нужна новая конфигурация. Исходная копия JUCE возвращена на место.

## Как подключить

**Переходить позже, в R5 до 22-host-final.** Ждать появления MIT уже не нужно. [R20](../TASKS.md#решения-владельца) допускает остаться на JUCE 8. Для 22-vst3-sdk проверить актуальность тега, закрепить gitlink 8.0.18-security на e929d107, обновить [генератор](24-rights.py#L15-L36) и [реестр](../../../../THIRD_PARTY_NOTICES.md) с LICENSES. Для SDK и [PreSonus](https://github.com/juce-framework/JUCE/blob/8.0.18-security/modules/juce_audio_processors_headless/format_types/pslextensions/ipslcontextinfo.h) заменить в путях juce_audio_processors на juce_audio_processors_headless. Пересверить остальные встроенные зависимости. Перед поставкой подтвердить применимость Starter, собрать форматы и проверить старые сессии и хост в рамках основной карточки.

## НЕ ПРОВЕРЕНО

Сборка JUCE 9, полный CTest базы, AU/VST3/Standalone, auval, REAPER, старые проекты 00b-*, слух, CPU всей цепочки и финансовое соответствие владельца Starter. Результаты DI ограничены одним входом и настройками по умолчанию. Плагины не устанавливались. Изменений сборки для второго коммита нет.
