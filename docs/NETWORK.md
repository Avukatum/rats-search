# Сетевая политика приложения

Контрольная точка 6120bf4 / b53f635. Реализация протоколов — [librats](https://github.com/Avukatum/librats/blob/64319c6a80f6a6e90ff61f644070333affeaab12/docs/KRATS_NETWORK.md); здесь политика приложения. Не менять согласованные алгоритмы без утверждения.

## Источники и параметры
Три независимых источника: announce_peer (пассивный, default ON), входящий get_peers (пассивный, OFF), BEP51 sample_infohashes (активный, OFF). Главный indexer ON управляет ими, не BEP33 (ON). DHT-only не требует Rats overlay. Настройки: [ConfigStore](../src/app/config_store.cpp), [crawler_limits.h](../src/common/crawler_limits.h).

| Параметр | Default | Диапазон |
|---|---:|---:|
| get_peers timeout | 10 с | 5–120 |
| announce/BEP51 timeout | 20 с | 5–120 |
| metadata concurrency | 10 | 1–200 |
| queue size (каждый источник) | 256 | 16–10000 |
| spider pool | 2000 | 500–10000 |
Новые ключи spider.metadataGetPeersTimeoutSecs и spider.metadataAnnounceSampleTimeoutSecs; старый spider.metadataTimeoutSecs мигрирует в отсутствующие поля, новые значения приоритетны; legacy getter возвращает announce/BEP51. Дедлайн фиксируется при запуске задачи; изменение режима не меняет уже активные дедлайны. Экспериментальный 8/10, 50 слотов — не defaults.

## Диспетчер
Общие дедупликация активных/ожидающих hash и история успехов, отдельные FIFO; исторически пропорции при 10 слотах 7/3 или 5/2/3 (announce/get_peers/BEP51), свободные слоты используются другими очередями. Не считать исторические формулы универсальными без сверки [crawler.cpp](../src/net/crawler.cpp). BEP51 при >= floor(queueSize/2) приостанавливается. Уменьшение ёмкости не удаляет принятые задачи; выключение источника очищает ожидающие, активные завершаются; снижение слотов — drain. Приоритет announce может повысить ожидающее косвенное задание. Источник успешного задания не равен эксклюзивному обнаружению. Входящий get_peers сообщает hash, не адрес BT-пира.
## Повторное получение метаданных
[RetryHistory](../src/common/retry_history.h): RAM 250000 записей, TTL 24 ч, после последовательных неудач 2/5/15/90 мин (потолок). Успех сбрасывает, отмена не считается отказом. Единая история по hash для всех источников. Исторический фиксированный 120 с отменён. [ADR-0006](decisions/ADR-0006.md).
## BEP33 и публичные трекеры
BEP33 — оценка уникальных IP в ответивших узлах, не точное число пиров; неизвестность -1, измеренный 0 сохраняется. Метаданные индексируются без ожидания статистики. Запрос при собственной индексации, открытии карточки и ручном обновлении загруженных строк, не регулярный проход всей БД. Импорт от PeerApi не должен автоматически перепроверять все записи. Не заменять известное значение неизвестным; снижение известного допустимо. Независимые настройки BEP33, UDP statistics (OFF), описания/обложки (ON). SwarmScraper выбирает независимые максимумы известных seeders/leechers по источникам, не сумму и не пару обязательно одного трекера.
В текущем [SwarmScraper](../src/net/swarm_scraper.cpp) восемь URL: udp://tracker.opentrackr.org:1337/announce, udp://open.tracker.cl:1337/announce, udp://tracker.openbittorrent.com:6969/announce, udp://exodus.desync.com:6969/announce, udp://tracker.torrent.eu.org:451/announce, udp://open.demonii.com:1337/announce, udp://explodie.org:6969/announce, udp://tracker.evergarden.uk:1914/announce. Moeking исключён. Старые списки 6/7 заменены. Это список автоматического опроса статистики, не исходные трекеры конкретной раздачи.
[TrackerCooldown](../src/net/tracker_cooldown.h): независимый RAM state каждого URL, после 3 последовательных ошибок, один probe через 2/5/15/90 мин, valid включая ноль сбрасывает; нейтральная отмена/локальная ошибка, постоянная ошибка конфигурации выключает URL до перезапуска, generation защищает от устаревших завершений, пропущенные задачи не копятся. Не путать с RetryHistory. Полноценный scrape/batch и дополнительные каталоги — [планы](../ROADMAP.md).
## Rats P2P
ratsP2pEnabled default true; переключение требует перезапуска. Получение ленты, анонсы, replication client/server — отдельные параметры; отключение репликации не равно отключению сети. DHT/BT сохраняются в DHT-only, управление overlay не должно прерывать загрузки. Live toggle остаётся задачей. [Application](../src/app/application.cpp), [P2PTransport](../src/net/p2p_transport.cpp).
## Точный поиск
search.exact: v1 40 hex, base32, magnet btih; противоречивые xt и неподдерживаемые ссылки отклоняются. Локальный lookup до фильтрации, не искать в сети скрытую локальную запись или при SQL failure. Одна самостоятельная интерактивная задача 60 с, до 32 ожидателей того же hash; наблюдатель не перехватывает/удаляет владельца. Проверенные метаданные через IndexingService, не скачивание содержимого. UI v20 сохранён, расширенный v21 отменён. [api_router.cpp](../src/rest/api_router.cpp).
## Сетевые ограничения и диагностика
Pending TCP, BEP10 p, BEP9/PEX, BEP42/51 — в [документе библиотеки](https://github.com/Avukatum/librats/blob/64319c6a80f6a6e90ff61f644070333affeaab12/docs/KRATS_NETWORK.md). Не добавлять rate limiting, блокировку IP или новые сетевые механизмы без согласования. [Метрики](TESTING.md), [проблемы](KNOWN_ISSUES.md). Исторические спецификации: [v12](archive/DEVELOPMENT-v21.1-original.md#L261-L288), [v15](archive/DEVELOPMENT-v21.1-original.md#L393-L401), [v16](archive/DEVELOPMENT-v21.1-original.md#L573-L584), [v18](archive/DEVELOPMENT-v21.1-original.md#L881-L906), [v20](archive/DEVELOPMENT-v21.1-original.md#L1059-L1076).
