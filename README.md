# ExtremeGram

Модифицированный клиент Telegram Desktop на базе Yurigram / 64Gram: локальные улучшения интерфейса, автоматизация чатов и настройки, которых нет в официальном клиенте.

Актуальные исходники и весь функционал форка находятся в ветке [feature/extremegram-redesign](https://github.com/sisubak/ExtremeGram/tree/feature/extremegram-redesign), обновлённой до Telegram Desktop 7.5.1. Готовые сборки публикуются в [Releases](https://github.com/sisubak/ExtremeGram/releases): AppImage для Linux x86_64 и zip для Windows x64. Каждый файл сопровождается SHA-256 и GitHub attestation происхождения.

## Возможности

- Анти-аюграмм: серия правок перед удалением своего сообщения.
- Анти-спам онлайном с настраиваемым интервалом.
- Анти-таймер и улучшенное управление мутами.
- Команды в чате: `!help`, `!stats`, `!whois`, `!account` и другие.
- Градиент ника и профиля, кастомные бейджи, анимации интерфейса.
- Показ удалённых сообщений и исходного текста после редактирования.
- Режим призрака, анти-пинг, игнор-лист.
- Исправление раскладки, реакции и контекстные действия.
- Отдельный раздел настроек ExtremeGram.

## Сборка

Сборка выполняется в GitHub Actions workflow `Build ExtremeGram`. Нужны repository secrets `TDESKTOP_API_ID` и `TDESKTOP_API_HASH`; инструкция по их получению — [docs/api_credentials.md](docs/api_credentials.md). Локальная сборка описана в [docs/building-linux.md](docs/building-linux.md) и [docs/building-win.md](docs/building-win.md).

Проверка скачанного артефакта:

```sh
sha256sum -c ExtremeGram-x86_64.AppImage.sha256
gh attestation verify ExtremeGram-x86_64.AppImage --repo sisubak/ExtremeGram
```

Бинарники не подписаны сертификатом; целостность подтверждается контрольной суммой и attestation GitHub.

## Лицензия

GPLv3 с исключением для OpenSSL. Upstream copyright и файлы лицензии сохранены в репозитории. Telegram — торговая марка Telegram Messenger Inc.; проект с ней не связан.
