# 24-bank · Заводская библиотека 1.0 (34 программы, категории, поиск, избранное)

25.12.2026, ветка `main`, база `1264e97`.

Предлагаемый статус: **partial**. Осталось: BS.1770 LUFS-I / true-peak на нескольких независимых DI и прослушивание переходов в REAPER.

## Что сделано

1. **Расширен банк с 18 до 34 программ** ([BuzzRigProcessor.cpp](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/BuzzRigProcessor.cpp)), индексы MVP `0..17` сохранены побитно без изменений:
   - Добавлены 3 категории в `ProgramGroup` ([BuzzRigProcessor.h](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/BuzzRigProcessor.h)): `Sub` (`SUB / BASS`), `Synth` (`SYNTH`), `Creative` (`CREATIVE`).
   - **Clean** (+2): `18` Studio Clean (Comp + Room), `19` Warm Jazz Clean.
   - **Rhythm** (+2): `20` Tight Modern Blend (Cab C+D, смесь слотов C/D), `21` Mid-Forward Thrash.
   - **Lead** (+1): `22` Singing Octave Lead (Boost).
   - **Breakdown** (+1): `23` Eight-String Sludge (-6 st).
   - **Sub / Bass** (+2): `24` Sub Bass Foundation (SUB), `25` Thall Sub Pulse (Drop -5).
   - **Synth** (+3): `26` Mono Lead Synth (Saw), `27` Bass Acid Synth (Filter), `28` Hybrid Guitar Synth Blend.
   - **Creative** (+3): `29` Glitch Stutter Machine, `30` Lo-Fi Bitcrush Tape, `31` Frozen Cloud Pad.
   - **UserModel** (+2, `userModels = true` по R29): `32` External NAM Clean (Noon), `33` External NAM Lead (Custom IR).
2. **Поиск, фильтрация и сохраняемое избранное (офлайн, без новых параметров APVTS)**:
   - `getProgramGroupName()`, `isProgramUserModel()`.
   - `filterPrograms(query, groupFilter, favoritesOnly)` — поиск по имени и категории, без регистра.
   - `isProgramFavorite()`, `setProgramFavorite()`, `getFavoritePrograms()` — атомарное сохранение в `userSettingsFile_` (JSON, ключ `favoritePrograms`, `kMaxSettingsBytes = 16384`). Повреждённый или отсутствующий файл безопасно игнорируется.
3. **Меню программ в редакторе** ([BuzzRigEditor.cpp](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/BuzzRigEditor.cpp)):
   - Все 9 категорий отображаются в выпадающем списке `presetBox_`, избранные помечаются префиксом `★ `.

## Проверки

### 1. `buzzrig_presets_test` (`build-orch-m3`)

**52/52 PASS** (67,67 с):
- `N1–N3`: первые 9 программ и имена сохранены, всего 34 уникальных программы, все 9 категорий заполнены.
- `P1–P4`: все `1156` (`34 × 34`) переключений дают одинаковые параметры, встроенный усилитель во всех программах кроме `UserModel` (`7, 8, 32, 33`).
- `U0–U3`: пользовательские NAM/IR сохраняются в слотах и звучат только в `UserModel`.
- `B1–B13`: поиск по имени/категории, фильтр категорий, сохранение/удаление/восстановление избранного между экземплярами, `save → load → save` новой программы `26`, устойчивость к битому JSON.
- `S1–S3` (48 кГц/512 и 44,1 кГц/64): без щелчков, пауза ≤ 65,5 мс, хвост ≤ −241 дБFS.
- `T1–T3`, `A1–A3`, `R1–R16`: 0 аллокаций в `processBlock`, RIG A/B и сохранение индекса программы.

### 2. Замер громкости на `DI_A01.wav` (6–10 с, SHA-256 `73c4506cd9b25855`, 48 кГц / 512)

Утилита: `buzzrig_render --program N` (RMS и sample peak по 4-секундному фрагменту, без клиппинга):

| Категория | Индексы | RMS, дБFS | Разброс | Худший пик, дБFS |
|---|---|---:|---:|---:|
| Rhythm | 0, 1, 9, 10, 20, 21 | −31,52 … −29,35 | 2,17 дБ | −12,07 |
| Breakdown | 4, 5, 11, 12, 23 | −31,11 … −29,25 | 1,86 дБ | −10,76 |
| Lead | 3, 6, 13, 14, 22 | −31,09 … −30,08 | 1,01 дБ | −12,93 |
| Clean | 15, 16, 18, 19 | −35,64 … −30,34 | 5,30 дБ | −11,09 |
| Ambient | 2, 17 | −33,01 … −32,41 | 0,60 дБ | −12,83 |
| Sub / Bass | 24, 25 | −31,45 … −31,08 | 0,37 дБ | −14,37 |
| Synth | 26, 27, 28 | −32,72 … −28,41 | 4,31 дБ | −13,29 |
| Creative | 29, 30, 31 | −34,08 … −31,51 | 2,57 дБ | −15,15 |
| UserModel (fallback без NAM/IR) | 7, 8, 32, 33 | −36,74 … −29,30 | 7,44 дБ | −13,52 |

## Что НЕ проверено

- Полноценный BS.1770 LUFS-I и 4× oversampled true peak на нескольких независимых DI.
- Интерактивное поле ввода поиска/кнопка звёздочки в окне редактора (сейчас API и префикс `★ ` в списке).
- Прослушивание переходов и оценка звучания новых программ в REAPER.
