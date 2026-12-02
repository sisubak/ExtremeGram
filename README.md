# ExtremeGram

[![Build ExtremeGram](https://github.com/sisubak/ExtremeGram/actions/workflows/extremegram-build.yml/badge.svg)](https://github.com/sisubak/ExtremeGram/actions/workflows/extremegram-build.yml)

Модифицированный форк [Yurigram](https://github.com/Revincx/Yurigram) (а тот — из 64Gram / tdesktop) под это всё дело. Всё локально, никаких своих серверов, ничего не уходит с твоей машины кроме того, что и так уходит в телегу. Исходники — GPLv3 с OpenSSL-исключением ([LICENSE](LICENSE)).

## Функционал

1. Анти аюграмм
2. Анти спам онлайном
3. Анти таймер
4. Бот команды по типу: `!stats` / `!whois` и т.д.
5. Кастомизация цвета никнейма (градиентом двух цветов)
6. Автоматическое применение маркдауна ебанного
7. Изменение тэга юзера в чате на его никнейм
8. Скрытие групп/каналов/людей (визуально)
9. Спам онлайном с определенным интервалом
10. Плавные анимки интерфейса
11. Редизайн
12. Спизженный функционал AutisticGram'а с последующим функционалом:
   1. Игнор лист
   2. Анти пинг
   3. Режим призрака (только на прочтение)
   4. Показ удаленных сообщений
   5. Показ исходных сообщений после делита
   6. Исправление раскладки
   7. Сердечко по двойному клику
   8. Какое-то скрытие сообщений которое ч вообще не ебу как работает
13. Значок ExtremeGram рядом с никнеймом после запуска форка
14. Сам функционал форка на котором базирован ExtremeGram
15. Скриншот выделенных сообщений

By @utf8xx

## Дизайн

1. Показ таймера над сообщениями типов тех, которые отписали в группу и у них ограничение в виде таймера
2. Показ значков наказанных типочков у которых мут и т.д. с сроком когда их авто размутит
3. Более улучшенное контекстное меню позволяющая ставить собственные сроки и причину к муту типа
4. Улучшенная анимка печатанья
5. Сам дизайн форка на котором базирован ExtremeGram

By @utf8xx

## Сборки

- **Linux x86_64** — AppImage собирается в CI, артефакт и релиз `build-<run_id>` с `.sha256`.
- **Windows x64** — `.zip` с exe собирается в CI, релиз `build-<run_id>` с `.sha256`.
- CI запускается по push в `feature/extremegram-redesign`, по pull request в `main` и вручную через `workflow_dispatch`.
- Каждый артефакт проверяется по SHA-256 и снабжается GitHub attestation происхождения: `gh attestation verify ExtremeGram-x86_64.AppImage --repo sisubak/ExtremeGram`. Сертификата подписи у бинарников нет.
- Билд из исходников: [docs/building-linux.md](docs/building-linux.md), [docs/building-win.md](docs/building-win.md), нужны `TDESKTOP_API_ID` / `TDESKTOP_API_HASH` ([docs/api_credentials.md](docs/api_credentials.md)).

По багам / идеям писать в чат ниже. Об уязвимостях — приватно по [SECURITY.md](SECURITY.md).

---

GPLv3 с OpenSSL-исключением. Telegram — торговая марка Telegram Messenger Inc., этот проект с ним никак не связан.

By @utf8xx
