# База данных: Manticore, импорт/экспорт и восстановление

Контрольная точка 6120bf4. [Архитектура](ARCHITECTURE.md), [проблемы](KNOWN_ISSUES.md). Windows: %APPDATA%/Rats Search, rats.json, database, лог и ротации; отдельный --data-dir сохраняется QSettings. rats_storage.dat/.idx — распределённое хранилище, не удалять для обычного теста. Проверить фактические пути перед операциями.

## Текущая реализация
Manticore RT tables torrents/files и прочие таблицы; конфигурация searchd задаёт RT таблицы (DROP TABLE files не подходит для теста этой конфигурации). [manticore.cpp](../src/data/manticore.cpp), [torrent_repository.cpp](../src/data/torrent_repository.cpp) — схема, lookup/rowID и SQL. Проверять полный hash при совпадении ID. Windows krsearchd.exe, проверка собственного PID/пути/времени создания, HANDLE, штатный --stopwait; отказ от принудительного завершения/сброса binlog при неподтверждённом shutdown. Не убивать по имени.
Сохранены в v21.1: SQL read/write failure не равно miss/успех; batch import сохраняет последний успешный resume offset, частично применённый пакет может остаться, повторный merge восполняет списки файлов. Не обещать транзакционность двух таблиц. Экспорт проверяет ошибки страниц/файлов, footer, flush и удаляет неполный dump; [database_dump.cpp](../src/services/database_dump.cpp), [database_importer.cpp](../src/services/database_importer.cpp), [database_exporter.cpp](../src/services/database_exporter.cpp). При фатальном binlog replay сохранить оригинал; worker миграции завершить до searchd.
## Схема текущей конфигурации
Источник: Manticore::generateConfig в [manticore.cpp](../src/data/manticore.cpp#L822-L918). Пять RT-таблиц, не самостоятельная SQL-managed схема. Не путать `rt_field` (полнотекстовое поле) и `rt_attr` (атрибут).
| Таблица | Поля и атрибуты |
|---|---|
| torrents | nameIndex, ipv4 (stored only); hash/name string; size bigint; files/piecelength/port/contentType/contentCategory/seeders/leechers/completed/good/bad uint; added/trackersChecked timestamp; info JSON |
| files | path (stored field), size (stored only), hash string |
| version | version uint, versionIndex |
| store | storeIndex, data JSON, hash/peerId string |
| feed | feedIndex, data JSON |
torrents: min_prefix_len=3, expand_keywords=1. searchd слушает 127.0.0.1:mysql41 на настроенном порту; seamless_rotate=1, preopen_indexes=1, unlink_old=1, pid_file/searchd.log/binlog_path в dataDirectory, пути RT в databasePath. query_log не включён: исторически разросся до 2.5 ГБ. Не считать эти параметры доказанной причиной исчезновения disk chunks. Проверять hash/rowID и признаки частичных записей при восстановлении, не менять схему без отдельной миграции.
## Что отменено в v21.1
DatabaseBackup, schedule/rotation, manifest, startup/runtime health probes, глобальный запрет SQL-записей, dialogs и вкладка backup удалены. Старые ключи могут остаться, но не используются. Ручной импорт/экспорт сохранён. Нет автоматической остановки индексатора при повреждении. Не возвращать отменённые механизмы без нового решения. [ADR-0011](decisions/ADR-0011.md); полная историческая реализация [v21](archive/DEVELOPMENT-v21.1-original.md#L1137-L1158), [откат](archive/DEVELOPMENT-v21.1-original.md#L1173-L1186).

## Инцидент v20 и безопасное восстановление
10.12.2026 01:41:33 primed 56477 torrents / 3352057 files; 01:43:53 .ram/.meta сохранены, 01:44:03 штатная перезагрузка, 01:46:10 Manticore 17.5.1 d4cc0969e@26020616: отсутствуют torrents.0.spe/files.0.spe, обе NOT SERVING, 0/0. Нет видимых .spe/.spa/.spb/.spi/.spm/.spt, сохранены .ram/.meta. NTFS event 98 исправный том, нет известных событий Defender; причина неизвестна, mmap/rotation/shutdown — гипотезы.
Эксперимент RAM recovery 01:59:01: 7319 torrents / 427361 files, 12.96% от 56477; 49158 не восстановлены. Экспорт KRatsSearch-recovered.ratsdb и импорт в пересозданные таблицы подтверждены пользователем; count после перезапуска тогда ещё не подтверждён. Историческое разрешение работать в исходном каталоге относилось только к конкретному случаю и наличию отдельного бэкапа. Подробный протокол и факты: [исходная запись](archive/DEVELOPMENT-v21.1-original.md#L1085-L1100).
При новом инциденте: прекратить нагрузку, сохранить исходные данные/логи и точную версию; не удалять binlog или chunk references; анализировать независимую копию, проверять таблицы, число записей, целостность/согласованность, framing/footer и возможность экспорта; переносить только проверенные данные в отдельный чистый dataDir. Изменение оригинала только по отдельному разрешению. Не считать размер файлов проверкой целостности.
## Тесты
[tests/README.md](../tests/README.md), test_database_dump, test_database_snapshot, test_database_transfer_resume, test_manticore_queries, test_manticore_maintenance. v21.1 первоначально 21/23; исправленный тест останавливает временный Manticore и проверяет propagation SQL failure/отказ экспорта, отдельно отказ только files при живой torrents не покрыт. Повторный [CI 48463819589](https://github.com/Avukatum/rats-search/actions/runs/48463819589) успешен; натурная проверка не заменена CI.
