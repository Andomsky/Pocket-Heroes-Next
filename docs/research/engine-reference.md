# Справочник по движку игры (`libgame.so` 2.0.5)

Общие факты о движке, проверенные в коде и на стенде (`docs/testing.md`). Всё про **Повышение** и **Откат повышения** — в `hero-promotion.md`, про APK, платежи и SDK — в `apk-analysis.md`. Адреса «@0x…» — смещения в `libgame.so` без бита Thumb.

## Инструменты разбора

- Символы: `nm -D --defined-only -C build/work/decoded/lib/arm64-v8a/libgame_arm32.so | grep …`. Без `-C` — искажённые имена, которые нужны для `symbol()` и перехватов.
- Дизассемблер: `llvm-objdump -d --triple=thumbv7-linux-androideabi --start-address=0x… --stop-address=0x… <lib> | c++filt`. Почти весь код — Thumb (16/32-битные команды).
- `tools/research/annot.py LIB DIS SYMBOL…` — дизассемблер с подписанными литералами (C-строки и указатели через GOT). `DIS` готовится один раз той же командой `llvm-objdump` на весь файл.
- `tools/decompile.py` — примерный C через angr (`python3 -m venv ENV && ENV/bin/pip install angr`). angr иногда теряет ветки: важное сверять с дизассемблером.
- Обманчивые имена в выводе objdump: часть функций без экспортного символа подписана ближайшим символом. По контексту вызовов:
  - `std::__convert_to_v<long double>(…)+0x…` — функции `std::string` (конструктор из `char*`, `append`, освобождение);
  - `umeng::JniHelper::stdmap2jhashmap(…)+0x…` — форматирование строки по шаблону (так строятся ключи сохранения);
  - `std::bad_alloc::~bad_alloc()+0x1118` (@0x581750) — `_Rb_tree_increment` (следующий узел `std::map`);
  - `__gnu_uldivmod_helper+0x30` — атомарное уменьшение счётчика (освобождение `std::string`).
- Таблицы в данных (например, имена шрифтов): адрес из литерала `ldr rX, [pc, #…]` + `add rX, pc` (pc = адрес `add` + 4) — это адрес слота GOT; в слоте лежит адрес таблицы. Читать из файла по сегментам `PT_LOAD` (у REL-релокаций ARM слагаемое лежит в самом слове). Готовый пример — функция `rd()` в `tools/research/annot.py`.
- Ресурсы: `tools/research/decrypt.py OUTDIR FILE…` (картинки и XML), `tools/research/frames.py OUTDIR SHEET.plist[:кадр,…]` (кадры из атласов TexturePacker). Шрифты `.fnt` и `.plist` не зашифрованы.
- Строки игры — `assets/public/config/string/{us,de,ru,sk,zh}.xml` (зашифрованы), элементы `<i key="…">текст</i>`; в коде — `getValue("ключ")` (возвращает `std::string`), `getValueByIndex(список, индекс)`. В оригинальном `sk.xml` строка 2065 не проходит строгий разбор XML; игре это не мешает.

## Двоичный интерфейс

- ARM EABI soft-float: аргументы в r0–r3, дальше на стеке; `float`/`double` — в целых регистрах.
- Возврат объекта по значению: адрес результата в r0, `this` в r1 (у методов), дальше аргументы.
- `std::string` (libstdc++ COW): объект = указатель на символы, `[длина, ёмкость, счётчик]` по −12/−8/−4; счётчик 0 — один владелец. Пустая строка указывает на общий `_S_empty_rep` (+12).
- `std::function<void()>`: 16 байт — функтор `+0..7`, менеджер `+8`, вызыватель `+12`; операции менеджера 0 type_info, 1 указатель на функтор, 2 копия, 3 уничтожение.
- `std::vector<T>`: `{begin, end, end_of_storage}`.
- `std::map`: заголовок `+4` в объекте (корень `+8`, самый левый `+0xc`, самый правый `+0x10`, размер `+0x14`). Узел: `+4` родитель, `+8` левый, `+0xc` правый, значение с `+0x10`.
- Смещения vtable узлов cocos2d (по вызовам в игре): `0x90` setVisible, `0xcc` addChild(child, z), `0x118` getTag, `0x1ac` setString (метки), `0x1ec` setEnabled (пункты меню).

## Синглтоны и поля

- `UserDataManager::getInstance()` (udm):
  - `+0` — флаг «идёт выбор повышения» (`handleHeroTransferBegin`/`End`), `+4`, `+8` — варианты повышения;
  - `+0xc` — язык (`getLanguageType`): 0 en, 1 cn (в этой версии не используется, при запуске меняется на 5), 2 ru, 3 sk, 4 de, 5 zh;
  - `+0x10` — кэш бонусов талантов: `std::vector<HeroTalentInfo>`, 30 записей по 28 байт (7 значений, первое — float), запись героя `(hero − 1) · 28`. `init` добавляет 30 нулевых записей (`emplace_back`) и считает бонусы героев команд 0–9 по маскам (подробно — `hero-promotion.md`).
- `GameDataManager::getInstance()` (gdm): `+0x120` — для каждого героя (`(hero − 1) · 4`) указатель на вектор страниц талантов по 24 байта (страница — `std::map` талантов).
- `ResourceManager::getInstance()`: шрифты (`createDHBMFont`, `getFontFullPath`), атласы (`loadPlist`, `reloadUI`, `preloadUI`), строки (`loadStrings`/`unloadStrings`), скелеты героев (`retainHeroJson`/`releaseHeroJson(профессия)`; профессия — `getHeroVocationIndexByIndex`). `preloadUI` грузит скелеты героев запаса и закрытых (место −1 и −2 в `HeroTeamInfo`); пока поднят флаг `+0x19`, `retainHeroJson` только записывает файлы в список, а грузит их потом экран загрузки. Анимацию героя (`createWithKey`) можно создать, только пока его скелет загружен.

## Сохранение (`dhPrefs`)

- Ключи героев: `dhwg<герой><ключ типа>[<номер>]`, где `dhwg` = `UserDataManager::HERO_PREFIX_KEY`, ключ типа = `getKey(UserDataType)` (8 бессмысленных букв), снаряжение — `HERO_GEAR_KEY`.
- Числа: `dhPrefs::getEncryptInt(const std::string&, int по умолчанию)` / `setEncryptInt` — статические (без `this`); `getInt`/`setInt` — без шифрования (например, язык).
- Известные `UserDataType`:

| Тип | Что |
|---|---|
| 8 | язык (ключ, `setInt`) |
| 9 | ключ флагов (`getFlagKey`) |
| 12–18 | обучение: 12 арсенал, 13 таланты, 14 заклинания, 15 команда, 18 достижения; `setTutorialState(тип, 7)` = пройдено |
| 20 | кристаллы (`getGlobalInfo(20)`) |
| 0x15 | гоблинские монеты |
| 37, 38 | опыт и уровень героя; новый герой — уровень 0 (игра показывает 1) |
| 39 | подсказка про новое умение |
| 40 | открытая страница талантов |
| 41 | маски изученных талантов (на каждую страницу) |
| 43–46, 49 | состояния и слоты умений |
| 69 | флаг (`getFlag`): учитывать таланты типов 6–8 в бонусах |

- Данные героев хранятся по индексу героя, не по команде. Команда: `HeroTeamInfo {int hero; int state}`; состояние −2 — команда закрыта.

## Герои и опыт

- Индексы 1–30 (`heroname` в строках). Базовый герой h повышается в h+2 или h+4 (1 → 3/5, 2 → 4/6, дальше шагом 6). `getTransferHeroIndex(h, ветка)` (−1 — нельзя), `getPrecursorHeroIndex(h)`.
- Новая игра: команды 0–9 = герои 1, 7, 19, 13, 25, 2, 8, 20, 14, 26.
- `getHeroLevelCap(l)` = `int(20.0f · 1.125f^l)`, при `l ≤ 0` — 20; сумма для уровней 0–15 = 888 (900 опыта поднимают новичка до 16/12).
- `increaseHeroExp(h, n)` записывает опыт только при переходе на новый уровень (ошибка игры: прибавка меньше остатка до уровня теряется).

## Снаряжение и сумка

- `GearInfo` (24 байта): `[0]` предмет (< 0 — пусто), `[4]` уровень улучшения, `[8]` тип эффекта, `[0xc]` уровень эффекта, `[0x10]` качество (`GearQualityType`), `[0x14]` — ?. Названия полей — по функциям `CompareGearBy*`.
- В сохранении: `[0]<<20 | [4]<<15 | ([8]+1)<<8 | ([0xc]+1)<<4 | [0x10]<<1 | [0x14]`; пусто = −1.
- `getHeroGearInfo(out, udm, hero, часть 0–7)` (0 — оружие): для закрытого героя — стартовое снаряжение (`getHeroFirstGear`); при −1 — `{−2, 0, −2, 0, 0, 0}`.
- `getHeroFirstWeapon(out, gdm, hero)`: стартовое оружие с качеством профессии (герой 1 — `{1, 0, −1, 0, 0, 0}`, герой 3 — `{5, 0, −1, 0, 1, 0}`).
- Сумка: `isBagFull()`, `addGearInfoToBag(const GearInfo&)` (при полной сумке молча ничего не делает), `getGearInfoFromBag(std::vector<GearInfo>&)` — содержимое; `getBagCount()` — не число вещей (на новой игре 20).

## Деньги

- `IncreaseCrystal(n, DataSourcesType, bool)`, `DecreaseCrystal(n, DataSourcesType)` → bool (ложь — не хватает). Источник 0x16 — повышение героя (им же платит откат); стенд начисляет с источником 0x17.
- Нехватка кристаллов: `UIBaseLayer::popBankHint(слой, false, n)` (окно «Not enough gems»). Полная сумка: `UIPopup::popupBagFull(слой)`.
- Гоблинские монеты: `IncreaseGoblinCoin` (`engine_actions.cpp`).

## Интерфейс

- Метки: `CreateLabelForTitle` (шрифт типа 0), `CreateLabelForButton` (тип 1), `CreateLabelForCircleButton`, `CreateLabelForPopupInfo`, … → `ResourceManager::createDHBMFont(DHBMFontType)` → `DHLabelBMFont::create(текст, путь)`.
- Шрифт по языку и типу — таблица `names[язык · 6 + тип]` @0x6f2194 (`getFontFullPath` @0x28b694); полная таблица — в `hero-promotion.md`, раздел «Шрифты игры по языку и типу». Типы: 0 `cartoonist_45` (заголовки), 1 `cartoonist_28` (кнопки), 2 `angrybirds_26`, 3 `angrybirds_30` (текст окон), 4 story, 5 new. У немецкого свои только `cartoonist`.
- `UserDataManager::setLanguageType(язык)` перегружает шрифты и строки и пишет язык в сохранение.
- Смена экрана: `UIBaseLayer::replaceScene(слой)` / `UIManager::replaceScene`. Окна добавляются на экран `addChild(окно, 10000)`.
- Окна ввода текста: `DHEditBox::show(callback, заголовок, лимит, текст)` @0x2d5454 → Java `DHEditBox.showEditBox2(GL, Activity, заголовок, лимит, текст)`, лимит — `InputFilter.LengthFilter` (в `DHEditBox$2`). Подтверждённый текст: `DHEditBox.access$0` → native `onEditBoxClose`. Окно промокода магазина — `UIStoreLayer::onPromo`: заголовок `promo_code_title`, **лимит 8**, текст по умолчанию пустой; без сети вместо окна тост `network_unavailable`. Ответ — `UIStoreLayer::onEditBoxOK`.
- Экран команды `UITeamLayer` (открывает `UIStoryLayer::onTeam`: `new` 0x2c0 байт, конструктор, `init` через vtable +0x18, `autorelease`, `replaceScene`). `HeroTeamInfo` = {герой, место}: место −2 закрыт, −1 в запасе, 0..3 слот отряда. Поля: `+0x118` доска отряда (`HERO_TEAM_BG`, стоит от кнопки «Назад» `UICoordinate::BACK` + 13·scale), `+0x11c..+0x128` анимации отряда по слотам, `+0x200..` места запаса, `+0x230..` анимации запаса, `+0x2a4`/`+0x2a8` то, что тащит палец, `+0x2b0`/`+0x2b4` выбранный слот отряда/запаса, `+0x2b8` состояние обучения (`UserDataType` 15: 1 — «перетащи героя», 7 — пройдено). Перетаскивание: `ccTouchEnded` → `select(место в запасе)` (из запаса в первый свободный слот) или `unselect(слот)`; `findWhichContainsPoint` — что под пальцем.
- Координаты отряда. `showHeros` (вход на экран): x = доска.x + `HERO_OFFSET_F`·scale + слот·`HERO_OFFSET_X`·scale, y = доска.y (`HERO_OFFSET_F` = `HERO_OFFSET_X` = 76). `select` и стрелка над слотом `showPositionArrowInSelected` берут начало от `UIResolution::scalePoint(HERO_TEAM)` = (x·scaleX, y·scaleY), а `getScale()` — общий масштаб. На экране пропорций дизайна точки совпадают, на широком (стенд 1350×612, телефон 20:9) — нет: перетащенный герой и стрелка уезжают вправо-вверх до повторного входа. Исправлено перехватом (`translator/src/team_screen.cpp`).
- Готовые окна `UIPopup`: `createUnlockSpellSlot(цена, std::function*)` (цена в кристаллах, кнопка подтверждения и отмена), `createTransferWeapon`, `popupBagFull`, `addConfirmButton` (при пустой подписи — `popup_confirm`: en, de, sk «OK», ru «Принять», zh «確認»).

## Ошибки оригинальной игры (не исправляем, если владелец не решит иначе)

- +900 опыта за **Повышение** пропадают, если их не хватает на новый уровень (`increaseHeroExp`).
- При **Повышении** с полной сумкой старое оружие теряется (`addGearInfoToBag` молча отказывает, а повышение сумку не проверяет).
- Исправлено по решению владельца (2026-12-10): на широком экране герой, перетащенный в отряд, и стрелка над слотом стояли не на месте (раздел «Интерфейс», «Координаты отряда»).
