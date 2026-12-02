# Безопасность

## Поддерживаемые версии

Обновления безопасности выходят только для текущей ветки `feature/extremegram-redesign` и сборок из раздела Releases. Старые сборки не поддерживаются.

## Как сообщить об уязвимости

Не открывай публичный issue. Используй приватные сообщения GitHub: вкладка **Security** → **Report a vulnerability**. Приложи версию сборки, commit, шаги воспроизведения и, если есть, минимальный пример.

## Проверка сборок

Каждый релиз содержит файл SHA-256 и GitHub attestation происхождения. Проверка:

```sh
sha256sum -c ExtremeGram-x86_64.AppImage.sha256
gh attestation verify ExtremeGram-x86_64.AppImage --repo sisubak/ExtremeGram
```

Сертификата подписи у бинарников нет: целостность подтверждается контрольной суммой и attestation.
