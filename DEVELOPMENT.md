# KRats Search — актуальное состояние разработки

Контрольная точка: 11 декабря 2026 г., Windows-сборка v21.3 подтверждена; натурный тест завершён с повторной деградацией сети. Этот файл — краткий вход в документацию, не журнал разработки. Главный источник — GitHub; старые чаты и архив не являются действующим ТЗ.

## Репозитории и версии
| | Актуальные сведения |
|---|---|
| Приложение | [Avukatum/rats-search](https://github.com/Avukatum/rats-search/tree/bep33-v16-dev), ветка bep33-v16-dev |
| Библиотека | [Avukatum/librats](https://github.com/Avukatum/librats/tree/bep33-rats-search-v16-dev), ветка bep33-rats-search-v16-dev |
| Последняя проверенная Windows CI ревизия (v21.3) | aee1a7817e5aa491012d6907949ac23d96172227 |
| Последняя документированная длительная натурная проверка (v21.3) | aee1a7817e5aa491012d6907949ac23d96172227 |
| Ревизия исходников v21.3 (до документационного коммита) | b3c450ec6c94939e3c791cbdd6a8adbea65379d6 |
| Gitlink src/librats | 301d6bfacf1017e0f8bb8823a09715a74c555b1a |
| HEAD librats (документальный коммит, код и gitlink не менялись) | b0130d8c5b773fca573c8f99fa8c9f8c9d3f8503 |
| Номер | v21.3, внешняя строка 21.3; Windows CI подтверждён |
| Windows пакет | KRatsSearch.zip → KRatsSearch/KRSearch.exe и krsearchd.exe |
HEAD проверять при начале работы; документационные коммиты не означают новую программную сборку. Не подменять SHA испытанного бинарника текущим HEAD. Не продвигать другие ветки без разрешения.

## Состояние сборок и проверок
v21.3: изменено только окно индикатора скорости (60 с вместо 10 с, прогрев 10 с, UI 1 с, до заполнения расчёт по фактическому времени), номер версии и связанные tooltip/переводы/тесты/smoke. Изолированная локальная C++17-проверка точного blob f32e96d69b8cc7aaa84270974699159c3f6bae6c (QtGlobal заменён только псевдонимом qint64) прошла: прогрев, неполное окно и округление, границы 60 с, исключения, пустое окно, stop/start. Это не Qt/CTest и не проверка GUI. [Windows CI 48567296728](https://github.com/Avukatum/rats-search/actions/runs/48567296728), SHA aee1a7817e5aa491012d6907949ac23d96172227, success: configure/build/CTest, PowerShell syntax, version smoke, package/upload; Linux/release skipped. KRatsSearch.zip: 82209038 bytes, Actions artifact digest SHA256 6fc83309a8c5a5ccc597e8457066bd7072350be4c3adf49410f4d985e2cb1d2e. [CURRENT_TASK](docs/CURRENT_TASK.md).

v21.2: [Windows CI 48559736306](https://github.com/Avukatum/rats-search/actions/runs/48559736306), SHA 8e516718d0a252c8f496422e6d1a47526b50c9ad, success: configure/build/CTest, PowerShell syntax, version smoke, package/upload; Linux/release skipped. KRatsSearch.zip: 82208837 bytes, Actions artifact digest SHA256 e141da48b3496c6d41f35e2fabc62f53222c41110c7366accdd895cc6e6a71f6. GUI/PS1 functional, натурная оценка LOG-001 отдельно не подтверждены.

[Windows CI run 48463819589](https://github.com/Avukatum/rats-search/actions/runs/48463819589) на 6120bf4: configure, build, tests, package и ZIP upload успешно. Linux x64 и release skipped. Артефакт KRatsSearch.zip (82164175 bytes); первоначальная v21.1 CI 48462090690 была 21/23, исправлены тесты, повтор успешен. Натурный тест v21.1: [отчёт](docs/experiments/v21.1.md), 7.9 ч, 40 слотов, 8/10 → 6/10, 20923 indexed (2648.91/h), omit p подтверждён счётчиками, входящий TCP 1.66/s, но повторная деградация до gateway в конце. Полная GUI/Ubuntu приёмка и устранение сетевой проблемы не подтверждены. Документальные коммиты не требуют изменения версии.
Натурный тест v21.3: [отчёт](docs/experiments/v21.3.md), 10.74 ч, 30→60→80 слотов, 6/10→7/10, 34096 indexed (~3175/h). Пользователь подтвердил повторную деградацию домашней сети, причина не установлена; LOG-001: один файл ~635.51 MiB при пороге 60 MiB; DIAG-001: compact получен, мониторинг отсутствует. Пользователь исследует роутер; будущая дополнительная диагностика требует согласования.

## Действующая политика
- Сохранять оригинальную архитектуру; не менять сетевые алгоритмы без отдельного согласования. Windows x64, совместимость Ubuntu, PowerShell 5.1. Linux CI выключен по умолчанию, macOS исключена.
- BEP33 — оценка уникальных IP; неизвестность не ноль, нет массовой автоматической перепроверки всей базы. Три независимых источника DHT; настройки и алгоритмы в NETWORK и librats. Дефолты 10/20 с, 10 слотов, queue 256, pool 2000; тестовый профиль 8/10/50 не дефолт.
- В v21.1 сохранены BEP10 omit p metadata-only, inbound diagnostics, SQL failure handling, binlog preservation, resume/footer/flush, остановка миграций, underscore search. Отменены авто backup, новые health probes/защита/диалоги и расширенный UI точного поиска. Не возвращать их без нового решения.
- Не удалять данные, повреждённые фрагменты, журналы и binlog без явного согласия; не публиковать дампы, токены и персональные журналы. Не считать гипотезу фактом и не заявлять непроведённые тесты.

## Текущая задача и приоритеты
**Обязательно в следующей программной сборке: STAT-001 — устранить отставание получения статистики сидов/личеров от индексации.** Пользователь утвердил обязательность 11.12.2026; конкретное решение обсуждается и согласовывается до изменения кода. Не выпускать следующую сборку, игнорируя эту задачу. [CURRENT_TASK](docs/CURRENT_TASK.md), [KNOWN_ISSUES](docs/KNOWN_ISSUES.md).
Следующая программная сборка (номер не назначен): согласовано локальное хранение результатов Start/Stop в diagnostic-results/ внутри каталога приложения вместо Desktop; [CURRENT_TASK](docs/CURRENT_TASK.md#следующая-программная-сборка--локальное-хранение-результатов-диагностики-diag-001), [DIAG-001](docs/KNOWN_ISSUES.md). Решение принято, исходники пока не изменены; v21.3 не расширять задним числом.
v21.3 — сглаживание скорости Spider: решение [ADR-0013](docs/decisions/ADR-0013.md) реализовано в исходниках. Только интервал и необходимая адаптация расчёта/представления; код librats, алгоритмы сети, LOG-001 и PS1 не менялись. [CURRENT_TASK](docs/CURRENT_TASK.md) — спецификация и оставшаяся приёмка.
Приёмка v21.2 LOG-001 остаётся открытой (проверки CI успешны, эффект обычного INFO не измерен; compact экспорт частично проверен). Не считать сглаживание изменением фактической скорости индексации.
[KNOWN_ISSUES](docs/KNOWN_ISSUES.md): NET-001 деградация домашней сети (NAT/conntrack — гипотеза), DB-001 исчезновение disk chunks; не повторять длительную 40–80-slot нагрузку на прежнем роутере. После согласования щадящий тест 15–20 слотов, контроль gateway, прекращение при деградации. LOG-001: реализация первого этапа оптимизации в v21.2, расхождение ротации повторилось; эффект обычного INFO не измерен. [ROADMAP](ROADMAP.md) — дальнейшие предложения, [TESTING](docs/TESTING.md) — скрипты и проверка.

## Навигация
| Задача | Документ |
|---|---|
| Компоненты, границы, потоки данных | [ARCHITECTURE](docs/ARCHITECTURE.md) |
| Индексатор, очереди, источники, статистика, Rats P2P | [NETWORK](docs/NETWORK.md) |
| DHT/BEP33/42/51/9/10, PEX, TCP/uTP, inbound | [librats KRATS_NETWORK](https://github.com/Avukatum/librats/blob/b0130d8c5b773fca573c8f99fa8c9f8c9d3f8503/docs/KRATS_NETWORK.md) |
| Manticore, ошибки, импорт/экспорт, восстановление | [DATABASE](docs/DATABASE.md) |
| Интерфейс, локализация, поиск | [DESIGN](docs/DESIGN.md) |
| CI, методика, PowerShell, метрики | [CONTRIBUTING](CONTRIBUTING.md), [TESTING](docs/TESTING.md) |
| Нерешённые дефекты | [KNOWN_ISSUES](docs/KNOWN_ISSUES.md) |
| Текущее ТЗ / планы | [CURRENT_TASK](docs/CURRENT_TASK.md), [ROADMAP](ROADMAP.md) |
| История версий | [CHANGELOG.KRATS](CHANGELOG.KRATS.md), [librats changelog](https://github.com/Avukatum/librats/blob/b0130d8c5b773fca573c8f99fa8c9f8c9d3f8503/docs/KRATS_CHANGELOG.md) |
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
