# 16-test-runner · единый прогон тестов и CI

**ID и зависимости.** 16-test-runner, зависит от 16-test-debt (правится параллельно, в прогонах ниже его изменений нет).

**Симптом и гипотеза.** `add_test` в проекте нет, CI падает и не запускает ни одного теста. По журналу CI причина падения: `No url found for submodule path 'third_party/JUCE' in .gitmodules`.

**Что меняем.**
- `.gitmodules`: адреса JUCE и NeuralAmpModelerCore. Закреплённые коммиты не менялись.
- `cmake/Tests.cmake`, `cmake/RunTest.cmake`: регистрация в CTest, цель `buzzrig_tests`.
- `CMakeLists.txt`: `enable_testing()` и `include(cmake/Tests.cmake)` в конце. `include(CTest)` не нужен: он добавляет только цели CDash.
- `.gitignore`: исключение `!cmake/*.cmake`, иначе правило `*.cmake` не пускает новые файлы в Git.
- `.github/workflows/ci.yml`: сборка `buzzrig_tests buzzrig_render BuzzRig PolyShift`, затем `ctest` (на Linux под `xvfb-run`), добавлены пакеты.
- `AGENTS.md`: раздел «Полный прогон тестов» и фраза про `.gitmodules`.
- Не меняли: `tests/*.cpp`, `src/`, `third_party/`, `cmake/satellites/`.

**Решения.**
- Регистрируются 40 тестов (39 `buzzrig_*_test` и `dsp_benchmark`) и 2 варианта с DI. Исполняемый файл не `*_test` и не из `BUZZRIG_NON_TESTS` останавливает конфигурацию.
- Каждый тест получает пустой `test-work/<имя>`, свои `HOME`, `CFFIXED_USER_HOME`, `TMPDIR`. На macOS `TMPDIR` не влияет на временный каталог JUCE, его переносит `CFFIXED_USER_HOME`.
- Тайм-ауты: 120 с по умолчанию; doubler 600, multivoicer 400, transpose parity 400 (с DI 600). Измерения на базе 91cba53, 4 теста параллельно: 109, 55, 47 с; остальные не дольше 22 с.
- `RESOURCE_LOCK` и `RUN_SERIAL` не заданы: при `-j 6` нужды в них не выявлено.
- Шесть тестов с `CoreFoundation` вне macOS не собираются и не регистрируются: `amp_cab_choice`, `chug_satellite`, `gate_ui`, `integration_ui`, `pedal_ui`, `routing`.

**Критерий успеха.** Одна команда запускает все тесты и даёт ненулевой код при падении; свежий клон собирается; падают только два известных теста из 16-test-debt.

**Среда.** Ревизия bbc850f (во время работы добавился 3dda090, только `TASKS.md`), macOS arm64, CMake 4.5.1, Ninja, Release.

## Результаты (офлайн)

| Проверка | Результат |
|---|---|
| `ctest -j 6`, прогон 1 | 40 PASS, 2 FAIL из 42, rc 8, 162 с |
| прогон 2 | то же, 111 с |
| Свежий клон: `submodule update --init --recursive`, сборка, `ctest -j 6` | сборка rc 0; 38 PASS, 2 FAIL, 2 Skipped (`*_di`, нет DI), 122 с |
| Подмодули в клоне | JUCE `51a8a6d7`, NAM `98e68362`, AudioDSPTools `0827c6c2`, eigen `bc3b3987` и `6d829e76` |
| Зависший тест (тайм-аут 3 с, отдельный пробный проект) | Timeout, дочерний процесс снят |
| SIGSEGV в тесте (там же) | Failed, в выводе `Segmentation fault` |

Падения: `buzzrig_chug_shell_test` (2 проверки) и `buzzrig_doubler_layout_test` (D6).

```sh
cmake -S . -B <каталог> -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build <каталог> --target buzzrig_tests buzzrig_render BuzzRig PolyShift
ctest --test-dir <каталог> -j 6 --output-on-failure
```

**НЕ ПРОВЕРЕНО.**
- Linux: сборка, тесты под `xvfb-run`, полнота списка пакетов.
- CI на GitHub (macOS и Linux): ветка не публиковалась.
- Хост и слух: не требуются, звук не менялся.

**Остаточный риск.** Под CTest проверка R1 в `buzzrig_amp_cab_choice_test` («настоящий файл настроек не тронут») смотрит в подменённый домашний каталог. Настоящий файл защищён самой подменой, но R1 проверяет его только при ручном запуске.
