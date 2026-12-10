# Разбор оригинального APK Pocket Heroes

Факты, добытые из APK 2026-12-07. Только факты, без решений: решения — в `GLOSSARY.md` и `docs/adr/`.

## Файл

| Поле | Значение |
|---|---|
| Файл | `Pocket-Heroes-v2-0-5.apk`, 27 762 136 байт |
| SHA-256 | `4c3b88d1cdc27f1ab21b4ab0febaf47968673218afce4c7304ab5cd9e50f1f17` |
| Пакет | `com.droidhang.ph` |
| Версия | 2.0.5 (versionCode 32) |
| Разработчик | DroidHang |
| Сборка | сентябрь 2015 |
| minSdk / targetSdk | 11 / 22 |
| Подпись | только v1 (JAR) |
| Главная activity | `com.droidhang.ph.GameActivity` (наследует `org.cocos2dx.lib.Cocos2dxActivity`) |

## Движок и нативный код

- cocos2d-x; вся игровая логика в `lib/armeabi/libgame.so` (7,3 МБ).
- Ещё `libbspatch.so` (бинарные патчи, механизм обновлений) и `libgetuiext.so` (пуши Getui).
- **Нативный код есть только для `armeabi` (32-битный ARM).** Вариантов `arm64-v8a`, `x86` нет.
- Конфиги в `assets/public/config/` (включая строки и цены) **зашифрованы**; открыт только `assets/version.xml`.

## Почему не устанавливается

Android 14 отказывается ставить приложения с targetSdk < 23, а Android 15, 16 и 17 — с targetSdk < 24 (`INSTALL_FAILED_DEPRECATED_SDK_VERSION`, на экране просто «Приложение не установлено»). У игры targetSdk 22; сборка ставит 24.

## Платежи

- Google Play Billing v3 через AIDL (`IabHelper`), этот API Google давно отключила.
- Нативный код вызывает `com.droidhang.pay.DHGooglePaymentUtil.purchase(sku, payload)` →
  `DHGooglePaymentManager.purchase(...)` → покупка в UI-потоке (`buyItemInMainThread`).
- Об успешной оплате нативный код узнаёт через `DHGooglePaymentUtil.nPaidOk(...)` (native).
- Есть запасное окно `alertBillingNotSupport()`: системный `AlertDialog` с кнопками «OK» и «Learn more».
- Для `genPostJsonString` и `getIMEI` нужен сервер проверки платежей и IMEI.

## Окна

- `com.droidhang.uicontrol.DHMessageBox.showMessageBox(...)`, вызывается из нативного кода, использует
  `com.wwcd.util.DialogHelper` → системный `AlertDialog`; по закрытию сообщает в нативный код `onMessageBoxClose()`.
- Стилизованные игровые окна рисует нативный движок cocos2d-x; раскладка окон в коде (`UIResource::POPUP_BG` и др.), файлов разметки нет.
- Детали окон: пергамент `UI/popup_bg.png` (410×278) и красная лента заголовка `UI/popup_bg_title.png` в
  `release/plist/popupBase.plist`; кнопки `UI/ui_button_blue.png` (147×62) в `public0.plist`, `UI/ui_button_red*.png` в `ui0.plist`.
  Цвет пергамента `#AD875F`, тёмная кайма `#381B10`.
- Движок держит экран в режиме погружения: `Cocos2dxActivity.setImmersiveSticky()` ставит `0x1706` на API 19+.
  Тема активности `Theme.NoTitleBar.Fullscreen`, ориентация `landscape`. `setZOrderOnTop` нигде не вызывается,
  поэтому обычные View в окне активности рисуются поверх GL-поверхности.

## Шифрование ресурсов

- Картинки (`*.png`, 831 из 837) и XML (`config/*.xml`, `config/string/*.xml`) зашифрованы одной схемой: байты 0–7 — XOR с `HEAD = 1c a3 4b 12 77 84 aa 3b`, каждый байт со смещения 8 — XOR с `KEY[offset % 11]`, `KEY = 7c ee ef f2 a0 3b 2b cc 2b b2 23`. Ключ найден по участку картинки, залитому `0xFF`; `HEAD` — по известным началам файлов (уточнено 2026-12-10).
- Поэтому у всех зашифрованных PNG первые 8 байт одинаковы (`95 f3 05 55 7a 8e b0 31` — это зашифрованная подпись PNG), у XML — `20 9c 33 7f 1b a4 dc 5e` (`<?xml ve`), у `string/us.xml` — `f3 18 f4 2e 48 fc c7 57` (BOM и `<?xml`). Прежняя запись «подставить `<?xml ve`» была неточной: у файла с BOM она даёт битый XML.
- Расшифровка: `tools/research/decrypt.py OUTDIR FILE…`; проверено на всех 837 PNG и на строках всех 5 языков.
- Не зашифрованы: `.plist` (TexturePacker, формат 2), `.fnt` (BMFont, текст), 136 XML с открытым `<?xml ve…` и 4 файла, сжатых zlib (4 байта длины + `78 9c`).

## Языки и шрифты

- Строки: `assets/public/config/string/{us,ru,de,sk,zh}.xml` (шифр выше). В `zh.xml` у строк есть пометки,
  каким шрифтом они рисуются; по ним: заголовки окон и кнопка подтверждения — `cartoonist_28`,
  текст окон — `angrybirds_new_30`, часть системных сообщений (`network_unavailable`, `official_version_ok`) — системный шрифт.
- Кнопка подтверждения игры (`popup_confirm`): en/sk/de «OK», ru «Принять», zh «確認».
- Растровые шрифты в `assets/public/font/`: префикс языка `ru_`, `sk_`, `de_` (только `cartoonist`), `zh_`;
  английский и немецкий текст — без префикса (`angrybirds_*` содержит ä, ö, ü).
  - `cartoonist_*` — цвет «запечён» (золото с тёмной обводкой); у `ru_cartoonist` начертание Impact.
  - `angrybirds_*` — белые, игра красит при выводе.
  - `cartoonist_28` (en) без дефиса.
  - Китайские `zh_angrybirds_{26,30,30_new,30_story}` — одно начертание (DFPOP2-W9, размер 26) с разными наборами
    иероглифов (485–1080); `zh_cartoonist_*` — другое (DFHaiBaoW12), 227 иероглифов. Иероглифов «抱歉» и «真»
    нет ни в одном `angrybirds`, поэтому китайские тексты окна отказа собраны из слов самой игры
    («對不起» из сюжета, «充值» из сообщений о покупках).

## Сторонние SDK

| Назначение | SDK |
|---|---|
| Реклама (баннеры, межстраничная) | AdMob, AppLovin, InMobi |
| Видеореклама с наградой | Vungle, AppLovin, InMobi (`com.droidhang.game.ad.VideoAdManager`, дневной лимит `VideoLimitManager`, награда → `GameActivity.watchComplete(int)`) |
| Стены предложений (валюта за задания) | Tapjoy, SponsorPay (Fyber) |
| Соцсети и онлайн | Google Play Games (вход, достижения, рейтинги), Facebook SDK |
| Аналитика и трекинг | Umeng analytics, ThreatMetrix, Facebook AppEvents, реферальный приёмник DroidHang |
| Обновления | Umeng update, `assets/version.xml` (проверка версии), `libbspatch.so` |
| Пуши | Getui |
| Кросс-промо | `com.droidhang.crosspromotion`, `com.droidhang.featured` |

Разрешения: INTERNET, WRITE_EXTERNAL_STORAGE, ACCESS_WIFI_STATE, ACCESS_NETWORK_STATE, READ_PHONE_STATE, BILLING.

## Целевой телефон

- Honor 200 Pro: Snapdragon 8s Gen 3 (Cortex-X4 + Cortex-A720 + Cortex-A520).
- Все три типа ядер строго 64-битные, без AArch32: 32-битный код процессор не выполняет
  ([AnandTech](https://anandtech.com/show/18871), [TechSpot](https://www.techspot.com/news/98892-arm-unveils-new-64-bit-only-mobile-cpu.html)).
- Программного слоя для 32-битных приложений в MagicOS нет. Проверено 2026-12-07 на Android 17:
  - AIDA64 → CPU → Supported ABIs: только `arm64-v8a`;
  - тестовый APK (targetSdk 22 → 23, новая v1-подпись, остальные файлы без изменений) → «Приложение не установлено».
- Вывод: `libgame.so` на этом телефоне не может работать ни в каком виде без эмуляции или трансляции 32-битного ARM-кода.
- Для сравнения: Xiaomi встроила в серию Xiaomi 14 собственный транслятор 32→64 «Tango», но это решение конкретного производителя, а не функция Android
  ([Android Authority](https://androidauthority.com/xiaomi-14-series-32-bit-app-support-3380733)).

## Карта Java-точек для патча

Нативный движок обращается к Java-классам: `GameActivity`, `BEUtil`, `AdMgr`, `DHGooglePaymentUtil`, `DHMessageBox`, `DHEditBox`,
`CrossPromotionUtil`, `com/hz/game/be/sns` (Facebook), `AndroidUtil`, `IOUtil`, `ToastUtil`, Umeng (`MobclickAgent`, `UMGameAgent`, `UmengUpdateAgent`).

| Что | Где | Факт |
|---|---|---|
| Старт | `GameActivity.onCreate` | `BEUtil.init`, `FeaturedGameUtil.init`, `MobclickAgent.updateOnlineConfig`, `DHFacebook.setActivity/printKeyHash`, `TapjoyConnect.requestTapjoyConnect`, `DHGames.init`, `CrossPromotionUtil.init`, `DHGooglePaymentManager.init`, `AdMgr.init/enable` |
| Жизненный цикл | `GameActivity.onResume/onPause` | `VideoAdManager.onResume/onPause`, Tapjoy (`getTapPoints`, `appResume/appPause`), `SponsorPay.start` |
| Вход в Google | `BaseGameActivity.onStart` → `GameHelper.onStart` | при `mConnectOnStart` подключается к Google Play Games сам |
| Видео за награду | `BEUtil.isVideoAdAvailable()I`, `BEUtil.playVideoAd()V`, награда — `BEUtil.completedVideo()` → `nCompletedVideo` | доступность = `VideoLimitManager.shouldDisplay` && готовность Vungle/AppLovin |
| Лимит видео | `VideoLimitManager` | лимит (`video_limit`, `video_limit_map`) и «сегодня» (`ct`) приходили **с сервера** `games.droidhang.com/gameutils/index.php` (`DHGames$1`); без сервера `todayTimeStamp == 0` → видео недоступно |
| Задания за награду | `BEUtil.openOfferWall()` (Tapjoy); `BEUtil.openDHOfferWall()` уже пустой в оригинале | |
| Покупки | `DHGooglePaymentUtil.purchase` → `DHGooglePaymentManager.purchase` | проверка на `payment.droidhang.com:8101` |
| Язык | `BEUtil.changeLanguage(I)` → `nSelectLanguage`; `BEUtil.selectLanguage(I)` — системный диалог выбора языка | |
| Резервная копия | `BEUtil.backupRecords()I` → `AndroidUtil.copyRecordToSdCard`, папка `<SD>/com.hz.game.be/` | ради неё нужно разрешение «Файлы» |
| IMEI | `AndroidUtil.getIMEI/getIMSI`, `DHGooglePaymentManager.getIMEI`, кросс-промо, Umeng, Tapjoy, InMobi, ThreatMetrix | |
| Самообновление | `AndroidUtil.popNewVersionDlgForHttp*`, `AndroidUtil.downloadApp`, Umeng update (+`libbspatch.so`) | |
| Facebook | `DHFacebook.openSession(I)I`, `getMyInfo`, `getFriendsInfo`, `sendRequest`, `share`, `receiveRequest(s)`, `deleteRequest(s)` | результат — нативные колбэки `nOn*Succeed/Fail` |
| Кросс-промо | `CrossPromotionUtil.displayDialog()I`, `displayFullScreen()I`, `isDisplaying()I`, `dismiss()` | |

Сетевые адреса в Java-коде (все HTTP без шифрования, кроме Play и Facebook):
`games.droidhang.com/gameutils/index.php`, `games.droidhang.com/featuredgame/*`, `payment.droidhang.com:8101/google_play/{check,finish}`.
