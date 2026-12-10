# KRats Search — актуальное состояние разработки

Контрольная точка: 10 декабря 2026 г., v21.1. Этот файл — краткий вход в документацию, не журнал разработки. Главный источник — GitHub; старые чаты и архив не являются действующим ТЗ.

## Репозитории и версии
| | Актуальные сведения |
|---|---|
| Приложение | [Avukatum/rats-search](https://github.com/Avukatum/rats-search/tree/bep33-v16-dev), ветка bep33-v16-dev |
| Библиотека | [Avukatum/librats](https://github.com/Avukatum/librats/tree/bep33-rats-search-v16-dev), ветка bep33-rats-search-v16-dev |
| Проверенная ревизия приложения | 6120bf4f8afb37978d3370cf7e8db7c461c697d5 |
| Gitlink src/librats | b53f6356790d222c0cef497d65e3eb1d8c2fb497 |
| Документальная ревизия librats | 64319c6a80f6a6e90ff61f644070333affeaab12 (только Markdown, gitlink намеренно оставлен прежним) |
| Номер | v21.1, строка 2.3.7.21.1; короткая нумерация только в следующей сборке |
| Windows пакет | KRatsSearch.zip → KRatsSearch/KRSearch.exe и krsearchd.exe |
HEAD проверять при начале работы; документационные коммиты не означают новую программную сборку. Не подменять SHA испытанного бинарника текущим HEAD. Не продвигать другие ветки без разрешения.

## Состояние сборок и проверок
[Windows CI run 48463819589](https://github.com/Avukatum/rats-search/actions/runs/48463819589) на 6120bf4: configure, build, tests, package и ZIP upload успешно. Linux x64 и release skipped. Артефакт KRatsSearch.zip (82164175 bytes); первоначальная v21.1 CI 48462090690 была 21/23, исправлены тесты, повтор успешен. Не подтверждены Ubuntu на этой ревизии, полная GUI/натурная приёмка и устранение сетевой деградации. Документальные коммиты не требуют изменения версии.
## Действующая политика
- Сохранять оригинальную архитектуру; не менять сетевые алгоритмы без отдельного согласования. Windows x64, совместимость Ubuntu, PowerShell 5.1. Linux CI выключен по умолчанию, macOS исключена.
- BEP33 — оценка уникальных IP; неизвестность не ноль, нет массовой автоматической перепроверки всей базы. Три независимых источника DHT; настройки и алгоритмы в NETWORK и librats. Дефолты 10/20 с, 10 слотов, queue 256, pool 2000; тестовый профиль 8/10/50 не дефолт.
- В v21.1 сохранены BEP10 omit p metadata-only, inbound diagnostics, SQL failure handling, binlog preservation, resume/footer/flush, остановка миграций, underscore search. Отменены авто backup, новые health probes/защита/диалоги и расширенный UI точного поиска. Не возвращать их без нового решения.
- Не удалять данные, повреждённые фрагменты, журналы и binlog без явного согласия; не публиковать дампы, токены и персональные журналы. Не считать гипотезу фактом и не заявлять непроведённые тесты.

## Текущая задача и приоритеты
[CURRENT_TASK.md](docs/CURRENT_TASK.md) — согласованный состав следующей сборки v22: короткая нумерация и показатель скорости собственной DHT-индексации рядом со статусом Spider. Реализация и проверки ещё не начаты; текущую v21.1 не пересобирать. Реорганизация документации и фиксация ТЗ проведены без изменений кода/gitlink.
[KNOWN_ISSUES](docs/KNOWN_ISSUES.md): NET-001 рост входящего TCP/деградация домашней сети (NAT/conntrack гипотеза), DB-001 исчезновение disk chunks, безопасная приёмка. Не повторять 50-slot нагрузку на прежнем роутере. После согласования щадящий тест 15–20 слотов, контроль gateway, прекращение при деградации. [ROADMAP](ROADMAP.md) — дальнейшие предложения, не утверждённый состав версии.

## Навигация
| Задача | Документ |
|---|---|
| Компоненты, границы, потоки данных | [ARCHITECTURE](docs/ARCHITECTURE.md) |
| Индексатор, очереди, источники, статистика, Rats P2P | [NETWORK](docs/NETWORK.md) |
| DHT/BEP33/42/51/9/10, PEX, TCP/uTP, inbound | [librats KRATS_NETWORK](https://github.com/Avukatum/librats/blob/64319c6a80f6a6e90ff61f644070333affeaab12/docs/KRATS_NETWORK.md) |
| Manticore, ошибки, импорт/экспорт, восстановление | [DATABASE](docs/DATABASE.md) |
| Интерфейс, локализация, поиск | [DESIGN](docs/DESIGN.md) |
| CI, методика, PowerShell, метрики | [CONTRIBUTING](CONTRIBUTING.md), [TESTING](docs/TESTING.md) |
| Нерешённые дефекты | [KNOWN_ISSUES](docs/KNOWN_ISSUES.md) |
| Текущее ТЗ / планы | [CURRENT_TASK](docs/CURRENT_TASK.md), [ROADMAP](ROADMAP.md) |
| История версий | [CHANGELOG.KRATS](CHANGELOG.KRATS.md), [librats changelog](https://github.com/Avukatum/librats/blob/64319c6a80f6a6e90ff61f644070333affeaab12/docs/KRATS_CHANGELOG.md) |
| Результаты экспериментов | [experiments](docs/experiments/README.md) |
| Причины решений и отмены | [ADR](docs/decisions/README.md) |
| Полная история и карта переноса | [archive](docs/archive/README.md) |
| Документы upstream | [CHANGELOG](CHANGELOG.md), [API](docs/API.md), [MANUAL](docs/MANUAL.md), [SERVER](docs/SERVER.md), [tests](tests/README.md) |

## Передача в следующий чат
1. Прочитать этот файл из актуальной рабочей ветки GitHub, сверить HEAD обоих репозиториев и gitlink.
2. Прочитать CURRENT_TASK (если относится к задаче), необходимые тематические документы/ADR; архив только для истории, не целиком по умолчанию.
3. Сверить актуальный код, требования и результаты проверок; при несоответствии явно указать, не угадывать.
4. Выполнить только согласованное задание, проверить доступными средствами, зафиксировать реальные проверки и ограничения.
5. Обновить DEVELOPMENT и CHANGELOG.KRATS при завершении этапа, тематические файлы при изменении механизма, текущую задачу/планы/отчёты по назначению. См. CONTRIBUTING.

Шаблон: «Продолжаем разработку KRats Search. Прочитай актуальный DEVELOPMENT.md через подключённый GitHub, проверь HEAD и gitlink, изучи текущую задачу и необходимые документы по ссылкам. Перед изменением сверяй исходники. Не изменяй несогласованные алгоритмы. После этапа обнови документацию. Задача чата: …».
