# Повышение героя в движке

Факты о **Повышении** из `libgame.so` (2026-12-10), собранные для **Отката повышения**. Только факты и выводы из кода; решения — в `docs/plan.md`.

Инструменты: дизассемблер (`objdump`) и декомпилятор angr (`tools/decompile.py`). Номера героев, ключи сохранений и ответы движка проверены на Linux тестовой программой (`translator/test/run_host.sh` с `PHX_PROBE_PRICES=1`, `PHX_PROBE_KEYS=1`).

## Герои и команды

- Герой — это **индекс героя** 1–30 из списка `heroname` в `public/config/string/*.xml`. У каждого базового героя два варианта повышения: 1 Эрик → 3 Эрик (Паладин) и 5 Эрик (Берсерк); 2 Балдар → 4 и 6; и так далее шагом 6 (Воин, Жрица, Разведчик, Волшебник, Охотник).
- Команда — слот 0–9. Какой герой в ней сейчас, хранит `HeroTeamInfo {int heroIndex; int state}` (`UserDataManager::getHeroTeamInfo/setHeroTeamInfo`). На новой игре: команды 0–9 = герои 1, 7, 19, 13, 25, 2, 8, 20, 14, 26. Порядок команд не совпадает с порядком `hero.xml`.
- `GameDataManager::getTransferHeroIndex(hero, ветка 0/1)` даёт индекс повышенного героя или −1, если героя повысить нельзя (он уже повышен). `GameDataManager::getPrecursorHeroIndex(hero)` — обратное: базовый герой повышенного.

## Сохранение

- Всё лежит в `dhPrefs` (зашифрованные числа) под ключами `dhwg<индекс героя><ключ типа>[<номер>]`. `dhwg` — это `UserDataManager::HERO_PREFIX_KEY`, а ключ типа — бессмысленные 8 букв из `UserDataManager::getKey(UserDataType)` (у типа 41 это `lqakcbjz`).
- Данные хранятся **по индексу героя**, а не по команде. Поэтому после повышения записи старого героя остаются в сохранении нетронутыми, с состоянием на момент повышения.
- Типы `getHeroInfo/setHeroInfo(type, hero)`:
  - 37 — опыт;
  - 38 — уровень;
  - 39 — флаг подсказки про новое умение (читается после изучения таланта);
  - 40 — открытая страница талантов.
- Тип 41 — изученные таланты: число-маска на каждую страницу (`dhwg<герой>lqakcbjz<страница>`), бит на талант.
- Типы 43, 44, 45, 46, 49 — состояния умений (`getHeroSkillState`): какие умения изучены и в каких слотах стоят. Изучение таланта-умения ставит его в свободный слот 44/46.
- Снаряжение (`getHeroGearInfo/setHeroGearInfo(hero, часть 0–7)`, часть 0 — оружие) тоже хранится по индексу героя. `GearInfo` — четыре int: индекс предмета (< 0 — пусто) и три числа улучшения.

## Таланты

- Таланты покупаются **за кристаллы**: `UITalentLayer::unlockTalent` вызывает `DecreaseCrystal(цена)`, а при нехватке — `popBankHint`. Отдельных «очков талантов» в игре нет.
- Бонусы к характеристикам не записываются в сохранение отдельно: их считают по маскам изученных талантов. Сброс битов убирает и бонусы.
- Кнопка **Повышения** (свиток «Новый», строка `button_transfer`) — `UITalentLayer::showTransButton(слот, страница)`. Она видна только на последней странице героя, которого можно повысить (`getTransferHeroIndex(hero, 0) != −1`), и пульсирует, когда страница изучена. У повышенного героя кнопка скрыта.
- У повышенного героя сначала идут страницы базового героя, потом его собственные («таланты сдвигаются вправо»).

## Как проходит Повышение

1. `UITalentLayer::onTransfer` открывает `UITransLayer::create(hero, страница не изучена)`. Если не изучена, экран только показывает варианты, а «Детально» выводит подсказку «нельзя повысить, пока не изучены все таланты».
2. В `UITransLayer` «Детально» (`onInfo`) открывает `UIConvertLayer::create(выбранный герой)`: описание, цена 40 кристаллов (`heroTransCost` в `price.xml`) и кнопка «Повысить». После оплаты `UITransLayer::onConfirm` проигрывает анимацию (`playAnimTransfer`), в её конце вызывается `UserDataManager::handleHeroTransfer(старый, новый)`.
3. `handleHeroTransfer(a1 старый, a2 новый)` по порядку:
   - `startTransferVerify(a1, a2)` — запись «повышение идёт»; при следующем запуске `checkTransferVerify` доводит прерванное повышение; в конце `endTransferVerify`;
   - флаги автоумений a1 переносятся на a2 (`isHeroAuto/resetHeroAuto`, `isUnlockHeroAuto/unlockHeroAuto`);
   - в команде, где стоял a1, ставит a2;
   - снаряжение: части 1–7, если они у a1 есть, копируются a2. Оружие a1 уходит в сумку (`addGearInfoToBag`, заполненность сумки не проверяется), а a2 получает стартовое оружие своей профессии (`getHeroFirstWeapon`) с улучшениями старого, если они выше;
   - маски талантов страниц a1 копируются в a2;
   - тип 40 у a2 = тип 40 у a1 + 1, то есть открывается следующая страница;
   - типы 43, 45, 44, 46 и 49 копируются (умения), типы 37 и 38 тоже (опыт, уровень), затем `increaseHeroExp(a2, 900)` — бонус 900 опыта;
   - 28-байтная запись героя в памяти `UserDataManager` (`+0x10`, по одной на индекс героя) копируется с a1 на a2;
   - выбранные герои в `UserDataManager` (+4, +8) меняются с a1 на a2;
   - `unlockHeroTalent(a2, страница 2, 0, 2, true)` — бесплатно открывается первый талант новой страницы;
   - `ConquerManager::handleHeroTransfer(a1, a2)` и событие статистики.

## Что это значит для Отката повышения

- Сделать откат обратным вызовом `handleHeroTransfer(новый, базовый)` нельзя. Он перенёс бы базовому герою умения повышенного, добавил бы ещё 900 опыта и открыл бы базовому герою «страницу 2», которой у него нет.
- Набросок отката повышенного a2 к базовому a1 = `getPrecursorHeroIndex(a2)`:
  - снять 100 кристаллов (`DecreaseCrystal`);
  - вернуть a1 в команду вместо a2;
  - перенести опыт и уровень (37, 38) и запись в памяти (+0x10) с a2 на a1;
  - снаряжение 1–7 перенести с a2 на a1, у a2 очистить. Оружие a2 положить в сумку, a1 дать стартовое оружие с улучшениями (зеркально повышению);
  - маски талантов a2 обнулить, чтобы при новом повышении таланты не вернулись бесплатно;
  - умения (43–46, 49) и маски талантов a1 оставить как были до повышения: базовые таланты у a1 изучены полностью, поэтому свиток «Новый» сразу снова доступен;
  - флаги автоумений и `ConquerManager` вернуть зеркально.
- Свиток и экран отката — родные классы игры (`UITalentLayer`, `UITransLayer`, `UIConvertLayer`), а герой на экране — скелетная анимация. Статичных картинок героев в полный рост в игре нет, поэтому окно на Java тут не подходит. Нужны перехваты функций движка в **Трансляторе**.

## Второй проход: факты для отката (2026-12-10)

Адреса — в `libgame.so` 2.0.5 (Thumb-код, без бита Thumb). Регистры указаны в точке вызова.

### Данные

- `GearInfo` — 24 байта: `[0]` индекс предмета (< 0 — пусто), `[4]`, `[8]`, `[0xc]`, `[0x10]` уровень улучшения, `[0x14]`. `getHeroFirstWeapon` заполняет `{−1, 0, −1, 0, 0, 0}` и ставит индекс оружия. При повышении, если у старого оружия `[0x10]` больше, новому копируются `[8]`, `[0xc]`, `[0x10]`.
- В сохранении часть снаряжения — одно число (`getIntFromGearInfo`: `[0]<<20 | [4]<<15 | [0x10]<<1 | [0x14] | ([8]+1)<<8 | ([0xc]+1)<<4`). Пустой слот хранится как −1. `getHeroGearInfo` при −1 возвращает `{−2, 0, −2, 0, 0, 0}`, то есть «пусто».
- `isHeroUnlock(h)`: герой открыт, если он стоит в команде (и состояние команды не −2) или если он базовый герой того, кто стоит в команде. Для закрытого героя `getHeroGearInfo` выдаёт `getHeroFirstGear`.
- Повышение копирует части 1–7 старого героя новому, только непустые, и **не очищает** их у старого. Значит, после отката у повышенного героя надо очистить все части, иначе при новом повышении пустые части базового героя оставят новому старое снаряжение (дубликаты).
- `increaseHeroExp(h, n)`: `exp = info37 + n`, `lvl = info38`; если `exp ≥ cap(lvl)`, то в цикле `lvl++`, `exp −= cap`, и только тогда пишет 37. Тип 38 пишет всегда. Поэтому +900 при повышении теряются, если их не хватает на новый уровень (ошибка игры).
- `getHeroLevelCap(l)` = `int(20.0f · 1.125f^l)` (возведение в степень на float), при `l ≤ 0` — 20. Для точности вызывать саму функцию игры.
- `UserDataManager +0xc` — язык (`getLanguageType`): 0 en, 1 cn (при запуске меняется на 5), 2 ru, 3 sk, 4 de, 5 zh.

### Кэш бонусов талантов (`UserDataManager +0x10`)

- Вектор из 30 записей по 28 байт (7 int), по одной на индекс героя (`(hero − 1) · 28`). `init` обнуляет все записи и считает бонусы **только для героев в командах 0–9**: для каждой страницы `j` читает маску (тип 41) и для каждого таланта страницы с установленным битом вызывает `unlockHeroTalent(udm, hero, j, k1, k2, false)`.
- Условие в `init`: если `getFlag(69) == 0`, таланты с типом `talent->[0xc]` от 6 до 8 пропускаются (`(unsigned)(type − 6) ≤ 2`).
- Страница — 24 байта: `std::map` с заголовком на `+4` (корень `+8`, самый левый `+0xc`, правый `+0x10`), число узлов `+0x14`. Узел: `+4` родитель, `+8` левый, `+0xc` правый, `+0x10` ключ k1, `+0x14` ключ k2, `+0x18` указатель на талант (`[0]` байт — номер бита, обрезается до 31; `[0xc]` — тип).
- `handleHeroTransfer` копирует запись старого героя новому и вызывает `unlockHeroTalent(new, 2, 0, 2, true)`. Других вызовов `unlockHeroTalent` нет (только `UITalentLayer::unlockTalent`).
- Для отката: запись базового героя в текущем сеансе может быть нулевой (после перезапуска он не в команде), поэтому её надо пересчитать по маскам так же, как `init`.

### Окна

- `UIPopup::createUnlockSpellSlot(price, std::function*)` @0x2c4c80 строит окно: `create(size, true)`, vcall `0x220`, `0x22c` заголовок, `0x230` описание, `0x238` цена (`addPrice(false, …)` = тип награды 1 = кристаллы), `0x23c` кнопка подтверждения, `0x240` отмена. Заголовок — `getValue("popupTitle_unlock")` @0x2c4ca2, описание — `getValue("popupDescribe_unlockSpell")` @0x2c4cc0.
- `UIPopup::addConfirmButton(std::function, const std::string&)` @0x2c1368: подпись — `CreateLabelForButton` (шрифт типа 1); при пустой строке берёт `getValue("popup_confirm")` @0x2c1534. Функцию кладёт в окно (`popup +0x120`).
- Типы `UserBonusInfo` (`ClaimUserBonus`): 0 монеты, 1 кристаллы, 2 гоблинские монеты, 4 снаряжение, 5 карты, 6 жизни.
- `UIPopup::createTransferWeapon(hero, fn)` @0x2c541c: заголовок `popupTitle_congratulation`, описание `popupDescribe_transferNewweapon` @0x2c545c, значок умения `CreateSpellIcon(hero, getHeroTransferFirstSkillIndex(hero) @0x2c5538, true)` @0x2c554a и значок оружия `CreateGearIcon(getHeroGearInfo(hero, 0))` @0x2c5562. `getHeroTransferFirstSkillIndex` ищет талант на странице 2; у базового героя её нет, и функция читает чужую память. Вызывать это окно для базового героя без перехватов нельзя.

### Экран талантов `UITalentLayer`

- Поля: `+0x118 + слот·4` — анимация героя (`getTag` через vcall `0x118` = индекс героя), `+0x14c` свиток, `+0x150` спрайт-линия к свитку, `+0xe28` слот, `+0xe2c` страница, `+0xe44` байт «после повышения» (второй аргумент `create`; `init` тогда открывает новую страницу с анимацией).
- `init`: `getValue("button_transfer")` @0x3184c0, `CreateLabelForCircleButton` @0x3184d4 (r4 = this); подпись добавляется к свитку и не запоминается. Создаётся до первого `showTalentTree` @0x318574, значит до первого `showTransButton`.
- `showTransButton(слот, страница)` @0x3155e8: r4 = this, герой в r6. `getTransferHeroIndex(hero, 0)` @0x315646: при −1 свиток скрыт. Иначе свиток виден; на последней странице он нажимается, а если страница изучена (`isTalentPageLocked` @0x31588a ложно) — пульсирует (`PlayAnimScaleForever` @0x3156d4) и линия рисуется «открытой».
- `onTransfer` @0x3158d8: страница не изучена → `UITransLayer::create(слот, true)` @0x315902, изучена → `create(слот, false)` @0x31593e; r4 = this. Затем `UIManager::replaceScene`.

### Экран повышения `UITransLayer`

- `showTransHeros(слот)` @0x31f58c: r5 = this. `getSelectedHeros(udm, vec)` @0x31f5be → `hero = vec[слот]`. Варианты `getTransferHeroIndex(hero, 0/1)` @0x31f5d2/@0x31f5e0. `handleHeroTransferBegin(hero)` @0x31f61a. Анимации `[вариант 0, hero, вариант 1]` в `+0x138/+0x13c/+0x140`.
- `handleHeroTransferBegin(h)`: если `udm[0]` уже 1 — ничего. Иначе `udm[0] = 1`, `udm[4]`, `udm[8]` = варианты 0 и 1, и `retainHeroJson(vocation)` для каждого. `handleHeroTransferEnd` (вызов в `~UITransLayer` @0x31f140, this в r6): `udm[0] = 0` и `releaseHeroJson` для `udm[4]` и `udm[8]`. Повышение подменяет в `udm[4/8]` нового героя старым: в итоге у нового героя +1 ссылка, у старого −1. Откат должен дать зеркально: базовому +1, повышенному −1.
- `hideOutShowIn` @0x31f8dc: `showTransHeros`, затенение боковых анимаций, `selected = 1`, `showHeroInfo(false)` @0x31f910, `state = 1`.
- `showHeroInfo(anim)` @0x31f838: прячет «Детально» (`+0x158`), если `state != 1` или выбран средний герой; пишет имя (`getValueByIndex(0, hero)`) в `+0x150` и описание (`getValueByIndex(2, hero)`) в `+0x154` через vcall `0x1ac` (setString). `setInfoVisible(bool)` @0x31fa40 показывает/прячет `+0x150/+0x154/+0x158` (vcall `0x90`).
- `ccTouchEnded` @0x31fd38: работает при `state == 1`; выбор героя — `HeroBigContainsPoint` @0x31fd94 и @0x31fda8 (третий @0x31fdb4 вызывается, только если первые вернули истину).
- `onInfo` @0x31ee90: при `state == 1` и не заблокировано → `UIConvertLayer::create(tag)` @0x31eec0, затем `addChild(окно, 10000)` vcall `0xcc` (r4 = this). Если заблокировано — `popupTransferHint`.
- `onConfirm` @0x320288: `UpdateCrystalLabel([this+0x124] + 0xf8)`, `state = 2`, выключает кнопки `+0x158` и `+0x114` (vcall `0x1ec`, setEnabled), `playAnimTransfer(selected)`, затухание `+0x144`.
- `UIConvertLayer::onConvert` @0x2ed280: `DecreaseCrystal(getGamePrice("heroTransCost"), 0x16)`; при неудаче — `popBankHint`. Затем `checkTransferVerify`, `handleHeroTransfer(precursor(hero), hero)`.
- `popWeapon` @0x3202f0: `createTransferWeapon(tag(anims[selected]), bind(popWeaponYes))`, `addChild(…, 10000)`. `popWeaponYes` @0x31ee58: `replaceScene(UITalentLayer::create(slot, true))` @0x31ee62.
- Заголовок экрана: `getValue("transfer_title")` @0x320a54 → `CreateLabelForTitle` @0x320a64 (шрифт типа 0).

## План реализации отката (2026-12-10)

Код — `translator/src/rollback.cpp`, перехваты из `translator/src/hooks.h` (замена `bl` на `svc`). Функции-обработчики для `std::function` игры — заглушки импорта транслятора (`Registrar` + `import_function`), отдельный механизм не нужен. Режим отката: `{слот, повышенный a2, базовый a1, экран}`; включается в `onTransfer`, экран запоминается в первом `showTransHeros`, выключается в `~UITransLayer` этого экрана.

| Где | Что делает перехват |
|---|---|
| `UITalentLayer::init` @0x3184d4 `CreateLabelForCircleButton` | вызвать оригинал, запомнить подпись свитка для этого экрана |
| `showTransButton` @0x315646 `getTransferHeroIndex` | у повышенного героя (`precursor > 0`) вернуть не −1, чтобы свиток был; подпись «Откат» (иначе родная `button_transfer`) |
| `showTransButton` @0x3156d4 `PlayAnimScaleForever` | у повышенного героя не пульсировать |
| `onTransfer` @0x315902 и @0x31593e `UITransLayer::create` | у повышенного героя включить режим и вызвать `create(слот, false)` |
| `UITransLayer::init` @0x320a54 `getValue("transfer_title")` | «Откатить» |
| `UITransLayer::init` @0x320a64 `CreateLabelForTitle` | только zh: `CreateLabelForButton`, потому что в шрифте заголовка нет нужных иероглифов |
| `showTransHeros` @0x31f5be `getSelectedHeros` | после оригинала `vec[слот] = a1`: посередине базовый герой, варианты и `handleHeroTransferBegin` — родные для a1 |
| `hideOutShowIn` @0x31f910 `showHeroInfo` | после оригинала скрыть боковые анимации, `setInfoVisible(true)` |
| `ccTouchEnded` @0x31fd94, @0x31fda8 `HeroBigContainsPoint` | вернуть 0 |
| `onInfo` @0x31eec0 `UIConvertLayer::create` | вернуть окно `createUnlockSpellSlot(100, fn)`; на время его постройки подменены `getValue` @0x2c4ca2 (заголовок «Откат»), @0x2c4cc0 (вопрос), @0x2c1534 («Понизить») |
| `createTransferWeapon` @0x2c545c, @0x2c5538, @0x2c554a | текст про оружие; вместо значка умения — значок убранного в сумку оружия |
| `popWeaponYes` @0x31ee62 `UITalentLayer::create` | `create(слот, false)` |
| `~UITransLayer` @0x31f140 `handleHeroTransferEnd` | после оригинала выключить режим |

По «Понизить» (`fn`): сумка полна → `UIPopup::popupBagFull(экран)`; `DecreaseCrystal(100, 0x16)` не прошёл → `popBankHint(экран, false, 100)`; иначе откат данных, `UpdateCrystalLabel`, `state = 4`, выключить «Детально», `retainHeroJson(a1)` и `releaseHeroJson(a2)`, `popWeapon(экран)`.

Откат данных a2 → a1:
1. Команда: в слоте с a2 поставить a1, состояние не менять.
2. Части 1–7: a1 = часть a2 (или пусто), у a2 — пусто (−1).
3. Оружие: оружие a2 → `addGearInfoToBag`; a1 = `getHeroFirstWeapon(a1)` с улучшениями a2, если они выше; у a2 — пусто.
4. Маски талантов a2 (тип 41, все его страницы) = 0. Маски, умения (43–46, 49) и страница (40) a1 не трогать.
5. Опыт: 37/38 взять у a2. Если бонус при повышении был зачислен (`exp(a1) + 900 ≥ cap(lvl(a1))` по сохранённым данным a1), отнять 900 с понижением уровня по `getHeroLevelCap`.
6. Кэш бонусов: запись a1 обнулить и пересчитать по маскам, как `init`; запись a2 обнулить.
7. Автоумения: `isHeroAuto(a1) != isHeroAuto(a2)` → `resetHeroAuto(a1)`; `isHeroAuto(a2)` → `resetHeroAuto(a2)`; `isUnlockHeroAuto(a2)` → `unlockHeroAuto(a1)`.
8. `ConquerManager::handleHeroTransfer(a2, a1)`.
