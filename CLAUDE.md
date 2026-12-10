# Pocket Heroes Next

Патч заброшенной игры Pocket Heroes 2.0.5 (`com.droidhang.ph`) для современных Android: главный телефон — Honor 200 Pro (Android 17, только 64-битный код), по возможности Android 9+. Оригинальный 32-битный движок `libgame.so` работает внутри **Транслятора** (`libphx.so`, dynarmic). Для владельца и его друзей, без публичного распространения.

## Правила

- Никогда не коммитить оригинальный APK (`original/`), ключ подписи (`keys/`) и ресурсы игры: репозиторий публичный.
- Документация и общение с владельцем — на русском; термины — из `GLOSSARY.md`.
- Проверенный факт или решение сразу записывать в документы (просьба владельца), чтобы после сжатия контекста не переделывать.
- Минимальный патч: без читов и правок баланса. Решения о поведении игры принимает владелец (`docs/plan.md`, «Решения»).

## Где что

| Документ | О чём |
|---|---|
| `docs/plan.md` | цель, решения владельца, этапы, журнал сборок APK №…, открытые вопросы |
| `GLOSSARY.md` | термины проекта |
| `docs/translator.md` | устройство транслятора, перехваты, как вызывать функции игры, сборка и проверка APK |
| `docs/testing.md` | стенд на Linux: запуск, команды, координаты, ловушки, рецепты |
| `docs/research/engine-reference.md` | справочник по движку: ABI, синглтоны, сохранение, снаряжение, шрифты, инструменты разбора |
| `docs/research/hero-promotion.md` | Повышение и Откат повышения: факты, план, итог проверки |
| `docs/research/apk-analysis.md` | разбор APK: платежи, окна, шифрование ресурсов, SDK, карта Java-точек |
| `docs/adr/` | архитектурные решения |

## Команды

- Сборка: `tools/build.sh` (Тестовая сборка) или `tools/build.sh --final` → `build/PocketHeroes-*.apk`. Распаковка оригинала — в `build/work/decoded`.
- Стенд: `PHX_JVM_OPTS="…" APK=$PWD/original/Pocket-Heroes-v2.0.5.apk TIMEOUT=300 translator/test/run_host.sh` (`docs/testing.md`). Два запуска одновременно нельзя.
- Разбор движка: `nm -D -C`, `llvm-objdump -d --triple=thumbv7-linux-androideabi`, `tools/research/annot.py`, `tools/decompile.py`, `tools/research/decrypt.py`.
