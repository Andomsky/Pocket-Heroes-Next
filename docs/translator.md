# Транслятор: как он устроен и как с ним работать

**Транслятор** — `libphx.so` (arm64). Он запускает нетронутый 32-битный движок игры `libgame.so` (в APK лежит как `lib/arm64-v8a/libgame_arm32.so`) на JIT dynarmic. Почему так — `docs/adr/0001-…`, `docs/adr/0002-…`. Здесь — устройство и приёмы. Справочник по самому движку — `docs/research/engine-reference.md`, стенд для проверки — `docs/testing.md`.

## Файлы

| Файл | Что делает |
|---|---|
| `translator/src/android_main.cpp` | `JNI_OnLoad` libphx: читает `libgame_arm32.so` рядом с собой, `memory_init`, `cpu_init`, `jni_init`, `load_library` (база 0x40000000), `install_hooks`, таблица раскрутки, конструкторы, `JNI_OnLoad` игры, `register_natives`. Пишет «последние слова» в `/data/data/<пакет>/files/translator-last.txt`. |
| `memory.{h,cpp}` | Гостевая память: всё 32-битное пространство — одна резервация 4 ГиБ, гостевой адрес = смещение от `g_base`. |
| `cpu.{h,cpp}` | Ядро dynarmic, вызовы хост ↔ гость, разбор аргументов (`Call`), обработка SVC. |
| `loader.{h,cpp}` | Загрузка ELF: сегменты, релокации, импорты, `symbol(name)`, `describe_guest(addr)` («libgame+0x… (символ+0x…)»). |
| `imports.{h,cpp}` | Таблица хост-реализаций импортов и заглушки «`svc #n; bx lr`» в нижней памяти. |
| `hle/*.cpp` | Хост-реализации libc, libm, pthread, stdio, wchar, posix, GLES (`hle/format.h` — printf-форматирование для гостя). |
| `jni.cpp`, `jni_bridge.h`, `natives.cpp` | JNI в обе стороны: гостевой `JNIEnv`/`JavaVM` и трамплины для `Java_*` игры. |
| `hooks.{h,cpp}` | Перехваты кода игры (замена `bl` или начала функции на `svc`). |
| `rollback.cpp` | **Откат повышения** целиком: 21 перехват, данные, тексты (`docs/research/hero-promotion.md`). |
| `team_screen.cpp` | Экран команды: 2 перехвата, герой, перетащенный в отряд, и стрелка над слотом встают на место на широком экране (`docs/research/engine-reference.md`, «Координаты отряда»). |
| `engine_actions.{h,cpp}` | Действия, которых нет в Java игры: `add_goblin_coins` (для `next.pocketheroes.Engine.addGoblinCoins`, промокод `GetToken`). |
| `log.{h,cpp}` | Журнал транслятора: logcat (тег `PocketHeroesNext`) на Android, stderr на Linux; `fatal()`. |
| `translator/deps.sh` | Зависимости в `.cache/deps`: dynarmic (azahar-emu, коммит `a46601580d…`) с подмодулями, заголовки Boost 1.83. |
| `translator/CMakeLists.txt` | Цель `phx` (OBJECT) → `libphx.so` под NDK; `phx_host` — стенд для Linux (`docs/testing.md`). |

## Гостевая память (`memory.h`)

| Область | Адреса |
|---|---|
| заглушки импортов, данные рантайма (`lowalloc`) | 0x00010000–0x01000000 |
| образ `libgame.so` | 0x40000000–0x48000000 |
| куча гостя (`galloc`, mmap, стеки потоков) | 0x50000000–0xF0000000 |
| страница kuser helpers (атомики armeabi) | 0xFFFF0000 |

- `gaddr` — 32-битный гостевой адрес. `g2h(a)` / `gp<T>(a)` — хост-указатель, `h2g(p)` — обратно.
- `r32/w32` — чтение и запись слова, `gstr(a)` — C-строка гостя.
- `galloc/gcalloc/gfree/gstrdup` — куча гостя (выравнивание 8); память, выделенная так, игра может освобождать своим `free`.
- Адреса в документах «@0x2c4c80» — смещения в файле `libgame.so` без бита Thumb. В памяти к ним прибавляется 0x40000000; `GuestLibrary::symbol()` даёт уже готовый адрес с битом Thumb.

## Вызовы между хостом и гостем (`cpu.h`)

- Гость → хост: заглушка импорта «`svc #n; bx lr`». `Core::CallSVC` смотрит, где стоит SVC: в образе игры (0x40000000–0x48000000) — это перехват (`run_hook`), иначе — импорт (`dispatch_import`). Особые номера: `kSvcReturn` (0xFFF000, конец вызова хост → гость) и kuser-помощники.
- `Call` читает аргументы по AAPCS soft-float: `u32()`, `u64()` (выравнивание на пару регистров), `f32()`, `f64()`, `str()`, `ptr()`; дальше r0–r3 — со стека. Результат: `ret()`, `ret64()`, `retf()`, `retd()`. Регистры — `c.r[0..15]`.
- Хост → гость: `call_guest(fn, {слова…})`, результат `r0 | r1 << 32`. Вложенность разрешена (гость → хост → гость): у каждого уровня свой `Jit`, потому что Jit нельзя войти повторно.
- `GuestThread` — состояние гостя для каждого хост-потока: стек, TLS, errno.

## Импорты (`imports.h`)

- Каждый файл `hle/*.cpp` регистрирует функции статическим `Registrar{{"имя", обработчик}, …}`. Обработчик — `void(Call&)` или `wrap<&функция>` (типы читаются автоматически; хостовые `long`/`size_t` у гостя 32-битные).
- `import_function("имя")` даёт адрес заглушки. Неизвестное имя получает заглушку, которая при вызове останавливает игру с понятным сообщением. При загрузке список таких — в журнале («no host implementation for …»).
- Этим же способом делаются **хост-функции, которые игра вызывает как свои**: зарегистрировать имя (например `phx.rollback.fn_invoke`) и передать игре `import_function(имя)` как указатель на функцию. Так сделаны менеджер и вызыватель `std::function` в `rollback.cpp`.

## Перехваты (`hooks.h`)

- **Перехват вызова**: 4-байтовый Thumb `bl/blx callee` по смещению в функции заменяется на «`svc #k; nop`». Обработчик получает регистры в точке вызова (аргументы — через `Call`), может сам вызвать оригинал `call_guest(h.callee_addr, …)` и кладёт результат в r0/r1; игра продолжает после вызова.
- **Перехват входа**: первые 4 байта Thumb-функции → «`svc #k; bx lr`»; обработчик заменяет функцию целиком.
- Перехваты ставятся в `install_hooks` после `load_library` и до конструкторов. JIT переводит код только при первом выполнении, поэтому оригинал он не видит.
- Защита: перехват проверяет, что по адресу стоит `bl` на ожидаемого `callee`. Если нет (другая сборка библиотеки), он не ставится и в журнале появляется предупреждение. Стенд печатает «N of M hooks applied»: сейчас 23 (21 откат + 2 экран команды).
- Регистрация: `HookRegistrar{{"_ZN…функция", смещение, "_ZN…callee", обработчик, "зачем"}, …}`.
- Как найти смещение: `llvm-objdump -d --triple=thumbv7-linux-androideabi --start-address=… libgame.so | c++filt`, затем адрес `bl` минус начало функции (без бита Thumb). Подробнее — «Инструменты» в `docs/research/engine-reference.md`.
- `hooked_library()` — библиотека для обработчиков, которым нужны другие функции игры по имени.

## Как писать код, который вызывает игру (по `rollback.cpp`)

- `sym("_ZN…")` — адрес функции; при отсутствии — `fatal`. `call("_ZN…", {аргументы})` — вызов и результат r0.
- **Методы**: первый аргумент — `this`. Виртуальный метод: `vcall(obj, смещение_в_vtable, {…})` = вызов `r32(r32(obj) + смещение)` с `this = obj`. Известные смещения vtable: `0x90` setVisible, `0xcc` addChild(child, z), `0x118` getTag, `0x1ac` setString (метка), `0x1ec` setEnabled (пункт меню).
- **Возврат объекта по значению** (`std::string`, `GearInfo`, `HeroTeamInfo`, `std::vector` и т. п.): адрес результата — в r0, `this` — в r1, дальше аргументы. Например, `getHeroGearInfo(out, udm, hero, part)`, `getHeroTeamInfo(out, udm, slot)`, `getHeroFirstWeapon(out, gdm, hero)`.
- **Временная память гостя**: `Scratch s(байты)` в `rollback.cpp` (освобождается в деструкторе).
- **`std::string` игры** (libstdc++ с COW): объект — указатель на символы; перед ними `[длина, ёмкость, счётчик ссылок]` (−12, −8, −4). Счётчик 0 — один владелец. Освобождение: `__atomic_fetch_sub` счётчика; если старое значение ≤ 0 — освободить. Класс `GuestString` делает такую строку и отпускает только свою ссылку, потому что игра может сохранить копию. На стенде для строк, которые игра может хранить вечно, счётчик ставится 3, чтобы она их никогда не освободила.
- **`std::function<void()>`** игры — 16 байт: функтор (8 байт на месте) `+0`, менеджер `+8`, вызыватель `+12`. Операции менеджера `(dest, src, op)`: 0 — type_info, 1 — указатель на функтор, 2 — копия, 3 — уничтожение. Игра принимает его по указателю на временный объект вызывающего.
- **Тексты для игры**: `cstr()` — гостевая C-строка, сделанная один раз и не освобождаемая (игра читает её, пока строит метку). Таблица `Text {font[5], s[5]}` (en, zh, ru, sk, de) проверяется на глифы `tools/rollback_texts.py` при каждой сборке.
- **Язык игры**: `r32(udm + 0xc)`: 0 en, 2 ru, 3 sk, 4 de, 5 zh (1 — cn, в этой версии не используется).
- Синглтоны: `UserDataManager::getInstance()` (udm), `GameDataManager::getInstance()` (gdm), `ResourceManager::getInstance()`, `ConquerManager::getInstance()`.
- Код, который вызывает игру, должен работать на её GL-потоке (там, где вызываются её `native`-методы).

## Журнал и падения

- `log(Level::Info, …)`: logcat с тегом `PocketHeroesNext`; на стенде — stderr («I/PocketHeroesNext: …»).
- `fatal()` пишет «последние слова» в файл; **Журнал** **Тестовой сборки** читает их при следующем запуске (logcat к тому времени может обновиться). Для сообщения о падении в игре `guest_where` даёт место вызова и адреса возврата на стеке гостя.

## Сборка

- `tools/build.sh` (Тестовая сборка) или `tools/build.sh --final`. Шаги: apktool → `patch_smali.py` → `patch_native.py` → проверки глифов (`refusal_window.py`, `checkout_window.py`, `rollback_texts.py`) → `translator/deps.sh` и CMake с NDK r27d (`.cache/tools/android-ndk`) → компиляция Java (`patch/java`) → apktool build → uber-apk-signer с ключом из `keys/` (не в git).
- Результат: `build/PocketHeroes-test-<MMDD-HHMM>-<коммит>.apk`; номер сборки (BUILD_ID) зашит в `classes2.dex`.
- Проверка готового APK:
  - подпись: `java -jar .cache/tools/uber-apk-signer.jar -y -a <apk>` → «signature verified [v1, v2, v3]», «Subject: CN=Pocket Heroes Next»;
  - тот же ключ, что у прошлой сборки (иначе не встанет поверх): `unzip -p <apk> META-INF/*.RSA | openssl pkcs7 -inform DER -print_certs | openssl x509 -noout -fingerprint -sha256` → `6E:FC:AB:70:…:56:AE`;
  - тексты в `libphx.so`: `grep -a -c "Понизить" lib/arm64-v8a/libphx.so`.
- Нумерация APK для владельца (№2…№8) и что в каждом — журнал «Сделано» в `docs/plan.md`.
