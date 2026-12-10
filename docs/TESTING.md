# Тестирование и диагностика

[Тесты Qt](../tests/README.md), [отчёты](experiments/README.md), [проблемы](KNOWN_ISSUES.md), [сетевые счётчики librats](https://github.com/Avukatum/librats/blob/b0130d8c5b773fca573c8f99fa8c9f8c9d3f8503/docs/KRATS_NETWORK.md).

## Приёмка и границы доказательств
Проверка кода ≠ сборка ≠ CTest ≠ GUI ≠ натурная стабильность. Фиксировать версию, SHA приложения/библиотеки, gitlink, run ID, артефакт, ОС, уровень логирования, профиль настроек, DB size, условия сети. Не повторять старый workflow для нового HEAD. Windows CI 48463819589 (6120bf4) успешен: configure/build/tests/ZIP; Linux и release skipped. Первоначальный v21.1 CI 48462090690 21/23, ошибки test_update_service и test_manticore_queries; исправлены тесты, не отключены. Не заявлять отдельный CTest librats или Ubuntu, если не выполнялись.

## Методика
Один фактор за опыт; сравнивать фактическую длительность и сопоставимые прогрев/БД/источники/логирование. Не очищать БД, не менять режимы без отметки времени. При смене режима учитывать carryActive/carryWaiting/crossing и переходные интервалы; отчёт события не равен когорте запуска. INFO предпочтителен, DEBUG временно RATS_DEBUG=1; отсутствие DEBUG-событий не означает ноль. Метаданные OK ≠ indexed (фильтры/ошибки/дубликаты), source ≠ уникальное обнаружение, attempts ≠ уникальные hash, IP HLL — оценка. BEP33 responses >0 делить на завершённые строки, отличать неизвестность и измеренный ноль; трекерные attemptedChecks не уникальные раздачи. Считать rate по фактическому интервалу, не плановой длительности. История режимов v15: [спецификация](archive/DEVELOPMENT-v21.1-original.md#L393-L401); v16 два timeout поля, timeoutMs конкретной операции [спецификация](archive/DEVELOPMENT-v21.1-original.md#L573-L584).
## Скрипты и сбор журналов
Историческая методика v21.1: Windows PowerShell 5.1, старые diagnostics/collect-v18-process.ps1 и diagnostics/export-v18-diagnostics.ps1 сохраняются в пакете, но для v21.2 предпочтительны новые скрипты. [Полная договорённость v21.1](archive/DEVELOPMENT-v21.1-original.md#L1080-L1084).
v21.2: в корне KRatsSearch/ предусмотрены Start-Diagnostics.ps1, Stop-Diagnostics.ps1; helper/monitor в diagnostics/. Запускать Windows PowerShell 5.1 из каталога программы. Код подготовлен, выполнение PS1 на Windows не проверено. CI проверяет синтаксис и наличие файлов в ZIP; это не functional test.
### Новая процедура v21.2

```powershell
.\Start-Diagnostics.ps1
# Обычный режим для A/B: .\Start-Diagnostics.ps1 -Standard
# Штатно закрыть KRats Search (выход, не сворачивание).
.\Stop-Diagnostics.ps1
# Вместо предыдущей команды при необходимости individual events:
# .\Stop-Diagnostics.ps1 -IncludeDetails
```

DataDirectory: явный -DataDirectory одинаковый для обеих команд или сохранённый HKCU:\Software\RatsSearch\RatsSearch dataDirectory, иначе %APPDATA%/Rats Search. Start создаёт Desktop/KRats-v21.2-* (или -OutputDirectory), фиксирует offset, allowlist настроек, список файлов БД, стартует monitor. По умолчанию подробный режим (отдельный marker), -Standard оставляет обычный. Можно начать до запуска программы или в уже запущенной; фактическое переключение в логе, таймер 1с. -IntervalSeconds default 60; gateway определяется по IPv4 default route (эвристика), external 1.1.1.1 можно заменить параметром -ExternalTarget или отключить пустой строкой. CSV включает процессы по именам, не фильтрует PID по dataDir; TCP unknown при невозможности чтения. ICMP timeout не доказательство недоступности интернета.

Stop снимает свой marker, сигнализирует monitor через end.txt, проверяет его завершение, сохраняет after snapshots. Компактный ZIP: отобранные агрегаты, жизненный цикл, WARN/ERROR и CSV/manifest, без одновременной копии полного лога. -IncludeDetails экспортирует вместо компактного все timestamped events периода с continuation lines; только сохранившиеся ротации, не полный архив исходных файлов. Запускать после штатного выхода для финальных счётчиков, live export может быть неполным. Повторный запуск не перезаписывает существующий ZIP. UTC offset должен быть неизменен; при смене скрипт отказывается от автоматического экспорта. Manifest фиксирует возможный gap, ошибки чтения, доступные границы и monitorStatus; отсутствие gap flag не доказывает непрерывность. Исходные логи/БД не удаляются, удаляются только созданные управляющие файлы и успешная staging copy. При непроверенном завершении monitor state сохраняется для retry. При ошибке старта/экспорта смотреть локальный session folder. Review перед отправкой: лог содержит идентификаторы, фильтрация не анонимизация. Сырые журналы/дампы/токены/passkey/IP пиров не публиковать.

### Проверка LOG-001

Измерять bytes/hour и ZIP bytes/hour по сопоставимым профилям, уровни/категории, logMaxSizeMb, фактические границы ротаций, покрытие сессии, время и память сбора. Сравнить агрегаты с подробным режимом; не считать отсутствующую строку нулевым событием. В v21.2 добавлен Log budget applied totalMiB/perFileBytes/archives, сохранён retention=4; root cause расхождения v21.1 не установлен. Буферизация opt-in в librats, приложение flush таймером и при WARN/ERROR/ротации/закрытии, возможен аварийный хвост. [Базовый замер](experiments/v21.1.md#объём-и-состав-диагностики-дополнительный-анализ-архива). Нужны functional PS 5.1 (включая stop/restart, custom dataDir, offset, потерю ротаций, ошибки доступа), Windows CI/GUI, отдельная Ubuntu проверка. Новые Qt tests ещё не запускались. Не выдавать 5–10x за измеренный эффект.

## Метрики и диагностика
Crawler admission/queue load/slot load, mode/session/epoch, Metadata milestones (firstPeer, firstDial, firstTcp, firstHandshake, firstExtended, firstSource, firstPiece, lastStage/maxStage; разные пиры/соединения, TCP отдельно); Retry stats/history; [Indexing] indexed/rejected; BEP33 totals (в обычном INFO) и BEP33 requested/responses (в detail); Public tracker stats; Replication admission (randomTorrents_response только, active replication time); BT state/connections/inbound stats, TCP/uTP, pending, accepted/adopted/capRejected. Снимки TCP rows, private bytes, handles, threads отдельно от скорости новых попыток; закрытый локальный сокет не означает исчезновение NAT state. Полные старые определения [v14–v15](archive/DEVELOPMENT-v21.1-original.md#L373-L401), [v18](archive/DEVELOPMENT-v21.1-original.md#L854-L906), [v19](archive/DEVELOPMENT-v21.1-original.md#L959-L976), [v20](archive/DEVELOPMENT-v21.1-original.md#L1059-L1076). 
## Безопасность сетевых испытаний
После деградации v20/v21.1 не повторять длительную 40/50-slot нагрузку на прежнем роутере. После CI и тестовой БД при согласовании щадящие 15–20 слотов, проводной контроль gateway/external IP, остановка при потерях/устойчивой деградации; измерить восстановление до reboot, если возможно. Не проводить неконтролируемые сетевые нагрузки. Для A/B — одинаковые параметры/длительность и один изменённый фактор. [Повтор v20](experiments/v20.md). 
## Аварии
WER LocalDumps для исторического RatsSearch.exe: DumpType=2, DumpCount=3, %LOCALAPPDATA%/CrashDumps; для текущего KRSearch.exe проверить соответствующее имя и настройки. Сохранить точный EXE/PDB/SHA, локально WinDbg !analyze -v; дамп может содержать чувствительную память. Не угадывать функцию по offset. [v7/v8](archive/DEVELOPMENT-v21.1-original.md#L60-L104).
