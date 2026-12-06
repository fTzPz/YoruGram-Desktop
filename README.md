# AriGram Desktop

Независимый клиент на базе Telegram Desktop 7.4.6 для Windows. Upstream закреплён в `upstream.lock`. [Патч](patches/arigram.patch) содержит изменения AriGram. Сохранены GPLv3 и исключение для OpenSSL из документации upstream.

## Сборка

Используйте Visual Studio 2026 или Visual Studio Build Tools с MSVC 14.44, Windows SDK 10.0.26100.0, Python 3 и Git. Настройте **x64 Native Tools Command Prompt**. Подготовьте зависимости рядом с деревом исходников по инструкции в `upstream/docs/building-win.md`.

```bash
bash checkout-upstream.sh upstream --submodules
```

Задайте собственные `ARIGRAM_TELEGRAM_API_ID` и `ARIGRAM_TELEGRAM_API_HASH` для зарегистрированного приложения. Из корня дерева `upstream` выполните:

```bat
call Telegram\build\prepare\win.bat silent
cd Telegram
call configure.bat x64 -D TDESKTOP_API_ID=%ARIGRAM_TELEGRAM_API_ID% -D TDESKTOP_API_HASH=%ARIGRAM_TELEGRAM_API_HASH%
cd ..
cmake --build out --config Release --target Telegram
```

Имя выходного файла `AriGram.exe`. Клиент хранит обычный профиль в `%APPDATA%\AriGram`. Portable-профиль включается созданием папки `AriGramForcePortable` рядом с EXE до первого запуска. Канал обновлений Telegram Desktop выключен. Для выпуска понадобится отдельный канал подписанных обновлений.

В повседневных настройках доступны фиолетовая тема AriGram и переход к системным настройкам Windows VPN. Клиент унаследовал MTProto, SOCKS5 и HTTP-прокси от Telegram Desktop.

GitHub Actions проверяет патч на pull request. Для ручной сборки EXE и установщика задайте `ARIGRAM_TELEGRAM_API_ID` и `ARIGRAM_TELEGRAM_API_HASH` в окружении репозитория `native-build`. Сборка рассчитана на MSVC 14.44 в Windows-раннере. Запускайте её только с доверенной ветки.

В CI `SKIP_DUMPSYMS=1` отключает сборку отдельной утилиты выгрузки символов Breakpad. После сборки устанавливается AriGram в изолированном Windows-раннере, проверяется совпадение EXE по SHA-256 и выполняется запуск с пустым профилем. При успешной проверке создаётся portable-архив.

На стандартном Windows-раннере Release компилируется с одним параллельным процессом MSBuild и одним процессом на вызов MSVC. Это ограничивает потребление памяти при работе с предкомпилированными заголовками.

Шаблон установщика `AriGram.iss` рассчитан на Inno Setup 6 и x64 EXE из `upstream/out/Release/`. Сборка установщика выполняется командой `ISCC.exe AriGram.iss` после проверки релизной сборки и нанесения подписи на EXE. Подпись установщика выполняется отдельно перед распространением.

## Кабинет AriGram

При конфигурировании передайте `-D ARIGRAM_SERVICE_ORIGIN=https://test.example.com` с адресом своего стенда. Используйте адрес без пути, завершающего слеша или порта. Пункт «Аккаунт и инструменты AriGram» находится в настройках и открывает кабинет в системном браузере.

Скрипт подготовки исходников применяет [патч кабинета](patches/account-tools.patch) после основного патча AriGram.

В GitHub Actions адрес кабинета передаётся через переменную среды `ARIGRAM_SERVICE_ORIGIN` в окружении `native-build`. Запуск сборки кандидата доступен вручную или при загрузке коммита с отметкой `[native-build]` в рабочую ветку. Перед запуском компилятора Actions проверяет наличие параметров зарегистрированного приложения Telegram.
