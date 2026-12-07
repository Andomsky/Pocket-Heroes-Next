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

Android 14+ отказывается ставить приложения с targetSdk < 23. У игры targetSdk 22.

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
- Стилизованные игровые окна рисует нативный движок cocos2d-x.

## Языки и шрифты

- Строки: `assets/public/config/string/{us,ru,de,sk,zh}.xml` (зашифрованы).
- Растровые шрифты (`.fnt` + `.png`) в `assets/public/font/`, есть русские (`ru_angrybirds_*`, `ru_cartoonist_*`).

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
