# История изменений KRats Search

Отдельно от автоматически генерируемого upstream [CHANGELOG.md](CHANGELOG.md). Версии — этапы разработки, не гарантия релиза/приёмки. Полные SHA, причины, ограничения и исторические статусы сохранены в ссылках на исходные записи.

| Версия | Изменения | Подробности |
|---|---|---|
| v1–v3 | Первичная интеграция BEP33, независимая настройка, оценка и отображение статистики; исторические SHA 439ef52/e1a1e10/72c499a/43f7faa/689f778. | [7–37](docs/archive/DEVELOPMENT-v21.1-original.md#L7-L37) |
| v4–v5 | Патчи не применены, не считать выпущенными. | [7–17](docs/archive/DEVELOPMENT-v21.1-original.md#L7-L17) |
| v6 | Повторное использование поиска DHT, отделение метаданных от статистики; librats 10f57e8, приложение ea6314b. | [29–37](docs/archive/DEVELOPMENT-v21.1-original.md#L29-L37) |
| v7 | BEP42 voting, обновления UI, дефолты исторического этапа, INFO/DEBUG; обнаружена авария PEX. | [38–94](docs/archive/DEVELOPMENT-v21.1-original.md#L38-L94) |
| v8 | Исправление PEX UAF (librats 29a2413), обновления Top/Feed/Favorites/Activity, настройки P2P импорта и описаний. | [96–106](docs/archive/DEVELOPMENT-v21.1-original.md#L96-L106) |
| v9 | Экспериментальный client BEP51, DHT-only режим. | [107–130](docs/archive/DEVELOPMENT-v21.1-original.md#L107-L130) |
| v10 | Распределение слотов BEP51, фильтры и ручное обновление. | [131–168](docs/archive/DEVELOPMENT-v21.1-original.md#L131-L168) |
| v11 | 30 с, компоновка refresh, испытания. | [169–248](docs/archive/DEVELOPMENT-v21.1-original.md#L169-L248) |
| v12 | Независимые источники DHT, direct get_peers, BEP9, диагностика и неизвестность статистики; librats c53dcba. | [261–288](docs/archive/DEVELOPMENT-v21.1-original.md#L261-L288) |
| v13 | Настраиваемая параллельность/дедлайн, интерфейс. | [359–372](docs/archive/DEVELOPMENT-v21.1-original.md#L359-L372) |
| v14 | Расширенная диагностика без смены политики. | [373–384](docs/archive/DEVELOPMENT-v21.1-original.md#L373-L384) |
| v15 | Настраиваемые очереди, режимы, репликационная диагностика; librats 0998554. | [393–401](docs/archive/DEVELOPMENT-v21.1-original.md#L393-L401) |
| v16 | Раздельные дедлайны 10/20, пул, max 200, portable packaging, UI, CI fixes. | [532–597](docs/archive/DEVELOPMENT-v21.1-original.md#L532-L597) |
| v17 | KRats Search/KRSearch.exe/KRatsSearch.zip, системный язык, поиск/транслитерация, иконки. | [598–683](docs/archive/DEVELOPMENT-v21.1-original.md#L598-L683) |
| v18 | Progressive RetryHistory, BT lifecycle diagnostics, krsearchd, UI и локальная транслитерация; CI C2589 fix. | [881–924](docs/archive/DEVELOPMENT-v21.1-original.md#L881-L924) |
| v19 | Pending TCP lifecycle и cap 200/300, транслитерация Ы, тесты; gitlink 1e1ff8b. | [959–976](docs/archive/DEVELOPMENT-v21.1-original.md#L959-L976) |
| v20 | Inbound diagnostics, 8 трекеров и отдельный cooldown, exact search, избранное, транслитерация; librats 6dd48e6. | [1059–1079](docs/archive/DEVELOPMENT-v21.1-original.md#L1059-L1079) |
| v21 | BEP10 omit p, DB fixes, временно backup/health gating/UI exact search (последние отменены v21.1); librats b53f635. | [1137–1158](docs/archive/DEVELOPMENT-v21.1-original.md#L1137-L1158) |
| v21.1 | Выборочный откат v21, сохранены BEP10, SQL fixes, dump/resume/binlog, migration shutdown, underscore search; версия 2.3.7.21.1. CI первоначально 21/23; исправлены тесты. | [1173–1186](docs/archive/DEVELOPMENT-v21.1-original.md#L1173-L1186) |

## v21.1 — подтверждённая сборка

[Windows CI 48463819589](https://github.com/Avukatum/rats-search/actions/runs/48463819589), 6120bf4f8afb37978d3370cf7e8db7c461c697d5, success (build/tests/package/upload), KRatsSearch.zip 82164175 bytes, artifact SHA256 7ac0cf22200456b3cb88e72e3ef9d571f6065075362be7f76eacfaf6a272ae5f (digest Actions artifact). Linux/release skipped; натурный тест 10.12.2026 (40 слотов, 7.9 ч) подтвердил omit p по счётчикам и 20923 indexed, но повторная сетевая деградация не позволяет подтвердить долгосрочную стабильность. [Отчёт](docs/experiments/v21.1.md). Короткая нумерация утверждена для следующей сборки, не реализована. [Текущее ТЗ](docs/CURRENT_TASK.md).

## Реорганизация документации

2026-12-10: архив исходного DEVELOPMENT, тематические документы, отчёты и ADR; без изменения программной версии и gitlink. [Карта переноса](docs/archive/README.md).

## Документальный этап 10.12.2026 — диагностика v21.1

Дополнен [отчёт v21.1](docs/experiments/v21.1.md) измерением размера и состава журналов; зафиксирован LOG-001 и [план оптимизации журналирования/экспорта](ROADMAP.md#оптимизация-логирования-и-диагностических-архивов) для будущего этапа. Исходники, формат логов, скрипты, версия и gitlink не менялись; оптимизация ещё не реализована.

## v21.2 — исходники подготовлены 10.12.2026

Номер v21.2 (вместо v22) и единица /ч (вместо /мин) уточнены пользователем. Внешняя строка 21.2, сравнение старых 2.3.7.*; собственная DHT-индексация N×360 за 10с, 10с прогрев, 1с обновление, локализация. LOG-001 первый этап: раздельный metadata INFO detail, Crawler, BT и BEP33 aggregates (unknown отдельно от zero), буферизация, скрипты Start/Stop с компактным и подробным экспортом. Приложение: [c42cc4a](https://github.com/Avukatum/rats-search/commit/c42cc4a657af21113b0cab99a12400a185450aba), librats/gitlink [301d6bf](https://github.com/Avukatum/librats/commit/301d6bfacf1017e0f8bb8823a09715a74c555b1a), gitlink отдельным коммитом f7ed6cb. Сетевые алгоритмы, параметры, схема БД не изменены. Локальная изолированная C++17-проверка точного blob IndexRateWindow с qint64 shim прошла, на этапе подготовки CTest/Windows/Ubuntu/GUI/PS 5.1 ещё не были выполнены; проверка эффекта и ротации остаётся открытой. [Текущее ТЗ](docs/CURRENT_TASK.md), [методика](docs/TESTING.md).

### v21.2 — результат Windows CI
[Windows CI 48559736306](https://github.com/Avukatum/rats-search/actions/runs/48559736306), SHA 8e516718d0a252c8f496422e6d1a47526b50c9ad, success: configure/build/CTest, PowerShell syntax, version smoke, package/upload; Linux/release skipped. KRatsSearch.zip: 82208837 bytes, Actions artifact digest SHA256 e141da48b3496c6d41f35e2fabc62f53222c41110c7366accdd895cc6e6a71f6. GUI/PS1 functional, натурная оценка LOG-001 отдельно не подтверждены.

## v21.3 — исходники подготовлены 10.12.2026
Только сглаживание скорости собственной DHT-индексации: окно 60 с вместо 10 с, прежний прогрев 10 с, до заполнения расчёт по реальным миллисекундам, полный шаг 60/ч, UI 1 с. Адаптированы tooltip и семь переводов, тесты, версия 21.3 и CI smoke. События/исключения/сброс не менялись; LOG-001, диагностические PS1, БД, librats и gitlink без изменений. Код [b3c450e](https://github.com/Avukatum/rats-search/commit/b3c450ec6c94939e3c791cbdd6a8adbea65379d6), gitlink 301d6bfacf1017e0f8bb8823a09715a74c555b1a. Изолированная локальная C++17-проверка точного blob f32e96d69b8cc7aaa84270974699159c3f6bae6c (QtGlobal заменён только псевдонимом qint64) прошла: прогрев, неполное окно и округление, границы 60 с, исключения, пустое окно, stop/start. Это не Qt/CTest и не проверка GUI. [Windows CI 48567296728](https://github.com/Avukatum/rats-search/actions/runs/48567296728), SHA aee1a7817e5aa491012d6907949ac23d96172227, success: configure/build/CTest, PowerShell syntax, version smoke, package/upload; Linux/release skipped. KRatsSearch.zip: 82209038 bytes, Actions artifact digest SHA256 6fc83309a8c5a5ccc597e8457066bd7072350be4c3adf49410f4d985e2cb1d2e. [CURRENT_TASK](docs/CURRENT_TASK.md), [ADR-0013](docs/decisions/ADR-0013.md).

## Документальный этап 11.12.2026 — натурное испытание v21.3

[Отчёт](docs/experiments/v21.3.md): 10.74 ч, 34096 indexed, повтор NET-001 (деградация домашней сети по уточнению пользователя), NET-003, расхождение лимита LOG-001, частичный compact экспорт DIAG-001. Уточнён статус Windows CI. Исходники, версия, gitlink и согласованный объём следующей сборки не изменены.

## Документальный этап 11.12.2026 — STAT-001

Пользователь назначил устранение отставания статистики сидов/личеров обязательным для следующей сборки после обсуждения реализации. [CURRENT_TASK](docs/CURRENT_TASK.md), [KNOWN_ISSUES](docs/KNOWN_ISSUES.md), [отчёт v21.3](docs/experiments/v21.3.md). Код, версия, gitlink не менялись.

## v21.4 — работа над промежуточной сборкой (не выпущена)
- Избранное: унифицирован Unicode-символ ⭐ в списках, Activity, карточке, Downloads и контекстном меню; семь переводов, без новых ресурсов. Статическая сверка исходников; GUI и CI не проведены. Последняя подтверждённая сборка v21.3.
- LOG-001: исправление файловой ротации librats 5fbc84769cc9bc183e46547190645bacee01a0a3, gitlink обновлён; повтор через 5 с, физические байты, прекращение сдвига при ошибке. Добавлены тесты, не запускались. Причина конкретного натурного превышения не установлена.
- STAT-001: две независимые очереди 8+2/500, корреляция циклов и ранняя запись counts; диагностика очередей/сохранения, тесты. Без изменений сетевых алгоритмов librats и пула 16. CI/натурная проверка не проведены.
- Pause/Play: 7ed437c427d2a6c4732c0169815ae22c5cfb657c; временный флаг, start/stop, защита late callback, PeerApi gate, кнопка/status и семь переводов. Сетевые алгоритмы без изменений. Functional/GUI не проведены.
- DIAG-001: 3a441cc6c562edc696ddb7af8cfbf6b7a1bfd35a и db74e59c5fe178ec8607bf5e567945906a5c2dca; локальная сессия, auto-launch после подтверждения worker, проверка идентичности и штатный stop GUI/daemon, recovery, manifest и SHA-256 ZIP перед удалением подтверждённых копий. Консервативно отказывается от чужих/непроверенных процессов; полная PS5.1 приёмка открыта.
- Версия 21.4 и Windows smoke, helper regression в db74e59; исходники всех согласованных задач внесены. Standalone C++17 SwarmCycleCounts blob 45426d6f1835983609c5e4ba08105a1fd9469008 PASS. Qt/CTest, Windows Actions, PS5.1, GUI, Ubuntu, натурные проверки не проведены; connector не имеет workflow_dispatch, ZIP не получен. Последняя проверенная Windows сборка v21.3. [TESTING](docs/TESTING.md), [CURRENT_TASK](docs/CURRENT_TASK.md).

## Исправление первого Windows CI v21.4
Первый Windows CI v21.4: [48775134703](https://github.com/Avukatum/rats-search/actions/runs/48775134703), SHA 517530c998a20cc883df8c0624b89634ed6c6b01 — failure на parser PowerShell: незакрытая regex pid_file и дублированный хвост Stop-Diagnostics.ps1. Исправление 49383d46622dd0ee8d4c252637f6d7c5d22e721d восстанавливает regex, удаляет дубликат; статически проверено отсутствие повторного экспорта. Компиляция, CTest, helper tests и ZIP в этом run не выполнялись. Повторный CI новой ревизии требуется; не rerun старого SHA. Версия и gitlink без изменений.

## Runtime DIAG-001 — восстановление прерванной сессии и запуск из Проводника
11.12.2026 пользователь сообщил: после запуска из Проводника Start повторно блокируется state/flag, Stop после Monitor status: exitedWithoutMarker внешне не продвигается. Причина отсутствия marker и фактического зависания не доказана; прежний Stop после сообщения выполняет snapshot и построчное чтение всех доступных логов без индикации. Исправление 39381178fa6fc6f1f70e358952474760ca659687: Start при отсутствии процессов автоматически копирует и проверяет SHA256 stale state/flag в diagnostic-results/interrupted-*, освобождает управляющие файлы, не сканирует и не удаляет исходные журналы или прежнюю папку сессии. Recovery не означает готовый архив старой сессии; предупреждение сохраняется, raw logs могут ротироваться. Stop -RecoverOnly выполняет только это восстановление; обычный Stop показывает этапы, прогресс чтения логов, сжатие, проверку ZIP и очистку; при отсутствии state и наличии flag восстанавливает flag. Блокировка Start/Stop через эксклюзивный файловый handle, существование lock-файла само по себе не блокирует. Монитор запускается с process-local ExecutionPolicy Bypass и stdout/stderr в сессии. Добавлены Start-Diagnostics.cmd и Stop-Diagnostics.cmd для запуска из Проводника с Windows PowerShell 5.1, вывод не закрывается до нажатия клавиши. В workflow включены оба CMD и проверка наличия в ZIP, добавлены synthetic regression tests восстановления state/flag, сохранения raw log и блокировки. Пользователю предложено обновить пять файлов из точного SHA (Start/Stop PS1, diagnostics/diagnostics-common.ps1, оба CMD). **Обязательно включить эти исправленные скрипты и CMD в ближайшую новую программную сборку**, не возвращать прежние копии. Номер следующей версии ещё не согласован; код C++ и gitlink не менялись. Новый CI и functional PS5.1/Explorer/repeat не проведены.

## DIAG-001 — ошибка сохранения состояния в Windows PowerShell 5.1
11.12.2026: пользователь подтвердил, что восстановление stale state/flag сработало, но новый Start остановился сразу после Starting diagnostic monitor: Save-KRSession, [IO.File]::Replace($tmp,$Path,$null), ArgumentException «Путь имеет недопустимую форму» (Windows PowerShell). Исправление 89c2f1a40d58930653abfe971731b89f12db9f37: передаётся реальный уникальный путь резервной копии на том же томе вместо $null, атомарная замена сохраняется, собственная резервная копия управляющего JSON удаляется только после успеха; при ошибке очистки сохраняется с предупреждением. Добавлен тест двух последовательных Save-KRSession с проверкой JSON, идентификаторов и отсутствия временных файлов. **В ближайшую сборку обязательно включить helper из этой ревизии или новее вместе с предыдущими исправлениями DIAG-001.** Пользователю предоставлена команда обновления только diagnostics/diagnostics-common.ps1. Windows PS5.1 runtime тест исправления и новый CI ещё не выполнены.

## DIAG-001 — запуск из Проводника и пустой путь при binding параметров
11.12.2026: пользователь сообщил о новом сбое Start-Diagnostics.cmd: Join-Path в default параметра OutputDirectory получает пустой PSScriptRoot; при запуске PS1 через контекстное меню Проводника окно сразу закрывается. Исправление aad12a7c5400d5f80d0002288d8e5d45bf7dd859: default OutputDirectory вычисляется после param; каталог скрипта определяется в теле через PSScriptRoot с fallback MyInvocation.MyCommand.Path, используется для всех путей. Start/Stop PS1 выводят ошибку до ожидания Enter и сохраняют окно до подтверждения по умолчанию (в том числе при запуске из существующей консоли); -NoPause для автоматизации, CMD передаёт его и выполняет собственную паузу. В CI добавлены вызовы реальных Start/Stop в отдельных процессах Windows PowerShell -File и -Command из другого CWD, с пробелами и без OutputDirectory: проверяется достижение package preflight и штатный Stop без сессии, не полный запуск приложения и не GUI Проводника. Обязательное включение исправления и предыдущего helper File.Replace в ближайшую сборку. Пользователю даны команды обновления пяти файлов. Новый CI и фактический Explorer Start/Stop пока не проверены. Не считать дефект закрытым до функциональной проверки.
