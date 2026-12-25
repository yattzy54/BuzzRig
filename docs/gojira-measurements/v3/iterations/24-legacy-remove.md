# 24-legacy-remove · Убрать поддержку старых проектов (R96)

База: `b84418e` (`main`). Сборка проверок: `build-orch-m3` (Ninja, Release).

## Что сделано

- Убраны все 9 пометок состояния старого звука и их старые ветви в коде:
  `drtFilterLaw`, `odToneLaw`, `odClipLaw`, `cabCleanLaw`, `cabLevelLaw`,
  `ampBuzzLaw`, `ampLeadLaw`, `preEqLaw`, `fxTailLaw`, а также `voiceLaw`
  в `Multivoicer` / `MultivoicerCard` / `MultivoicerSatellite*`.
  - `src/buzzrig/dsp/NamAmpEngine.{h,cpp}`: всегда используются `kVoiceBuzz` (ch 3) и `kVoiceLead` (ch 2).
  - `src/buzzrig/dsp/DualCabIR.{h,cpp}`: всегда используются `CleanLaw::fit` и `LevelLaw::rate` (выше 48 кГц); убраны `setCleanLaw`, `setLevelLaw`, `applyLaws`.
  - `src/buzzrig/dsp/BuzzRigEffects.{h,cpp}`: `OverdrivePedal` всегда работает с `Law::feedback` + Tone bank, `DistortionPedal` всегда с RAT RC 1st-order 4x и `10 Гц / 115 Гц`.
  - `src/buzzrig/dsp/Multivoicer.h`, `src/card/MultivoicerCard.h`, `src/buzzrig/dsp/MultivoicerStage.h`, `src/satellite/MultivoicerSatellite{Processor,Editor}.h`: всегда режим собственных голосов (`ownVoices`), убраны `kVoiceLaw`, `toOwnVoices`, `harmonyNote`.
- Убраны общие выключатели пар `pitchSecOn` и `preFxSecOn` (оставлены раздельные `secPreFxOn`, `secPitchOn`, `secDriveOn`, `secModOn`).
- Убран неиспользуемый параметр `mv_voices` из BuzzRig (`MultivoicerStage::append()` и `BuzzRigProcessor.h`).
- Убраны ссылки на `hasPreEqOwnSwitch()` / `preEqLinked` в `BuzzRigEditor.{h,cpp}` и `src/buzzrig/ui/TipTexts.h`.
- Удалены 3 теста исключительно старых пометок (`buzzrig_od_state_test.cpp`, `buzzrig_cab_clean_law_test.cpp`, `buzzrig_cab_level_law_test.cpp`) и их записи в `CMakeLists.txt` и `cmake/Tests.cmake`.
- Обновлены `docs/gojira-measurements/v3/iterations/22-host/{make_projects.py,check_upgrade.py}` (убраны `_old`, `driveLayout`, `driveSel`, `pitchSecOn`, `preFxSecOn`).
- В 7 исторических `.py` скриптах в `docs/gojira-measurements/v3/iterations/` (`00b-od-drt.py`, `07-drive-chain-compare.py`, `07-drive-chain-delay.py`, `16-sanitizers.py`, `21-hm2-level.py`, `24-sections-compare.py`, `26-crush-five-effects.py`) добавлена пометка `DEPRECATED (24-legacy-remove, R96)`.
- Обновлены тесты в `tests/` под единые текущие законы и раздельные выключатели вкладок.

## Проверки

- Побитное сравнение рендеров (48 кГц, блок 512, `build-orch-m3/buzzrig_render`, синтетический вход):
  - Новый экземпляр (`default.wav`) и все 18 заводских программ (`prog_0.wav` .. `prog_17.wav`): **19/19 SHA-256 совпали побитно** с базой `b84418e`.
- Проверка состояния и аллокаций (`buzzrig_render --state-check --alloc-check --fixture-out`):
  - `state_check_params`: `412` (было `415`: убраны `pitchSecOn`, `preFxSecOn`, `mv_voices`)
  - `state_check_param_mismatch`: `0`
  - `state_check_slot_mismatch`: `0`
  - `state_check_latency_ctor` / `after_setstate` / `after_prepare` / `expected`: `80`
  - `alloc_check_new_calls`: `0`, `alloc_check_blocks_with_alloc`: `0` (из `94` блоков)
  - Корневой элемент состояния: `<BUZZRIG_STATE t3kStateVersion="7">` (пометок `*Law` нет).
- Целевые тесты в `build-orch-m3` (`ctest`):
  - **16/16 PASS**: `buzzrig_smoke_test`, `buzzrig_amp_voices_test`, `buzzrig_buzz_mzero_test`, `buzzrig_drive_chain_test`, `buzzrig_od_tone_test`, `buzzrig_sections_test`, `buzzrig_presets_test`, `buzzrig_reverse_delay_connect_test`, `buzzrig_cab_slots_test`, `buzzrig_multivoicer_test`, `buzzrig_multivoicer_int_test`, `buzzrig_voice_edit_test`, `buzzrig_postfx_test`, `buzzrig_fx_tails_connect_test`, `buzzrig_pre_eq_connect_test`, `buzzrig_stale_sections_test`.

## Не проверено

- Живой REAPER, AU/VST3/Standalone и прослушивание (будет проверено после установки плагинов по завершении серии).
- Полный `ctest` репозитория (выполняется один раз в конце серии задач).
