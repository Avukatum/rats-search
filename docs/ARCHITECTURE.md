# Архитектура KRats Search

Актуально для исходников 6120bf4 и gitlink b53f635. Оригинальная архитектура Qt сохранена. См. [сеть](NETWORK.md), [БД](DATABASE.md), [интерфейс](DESIGN.md), [API оригинала](API.md).

## Компоненты и границы
- src/app: Application связывает сервисы, управляет конфигурацией и жизненным циклом. ConfigStore сохраняет rats.json; сохранённые значения не переписываются без явно предусмотренной миграции.
- src/ui: MainWindow, виджеты Search/Top/Feed/Activity/Favorites/Downloads, SearchResultModel, TorrentDetailsPanel; обновления по infohash, а не переинициализация списка.
- src/domain: Torrent, классификация содержимого, сериализация; infohash — идентичность раздачи, row ID не заменяет проверку полного hash.
- src/net: Crawler, TorrentEngine, P2PTransport, ScrapeQueue/SwarmScraper, TrackerSiteScraper. Crawler управляет источниками и временными заданиями; TorrentEngine связывает приложение с librats.
- src/services: IndexingService, SearchService, TrackerService, ReplicationService, FeedService, DownloadService, DatabaseImporter/Exporter/Sync, MigrationService, FavoritesStore (в src/app). Не заводить параллельный индексатор.
- src/data: Database, Manticore, TorrentRepository, FeedRepository, query, row_id; SQL-ошибки отличаются от пустых результатов.
- src/peer/peer_api.cpp: обмен с Rats peers; src/rest/api_router.cpp: общая поверхность REST/WebSocket.
- src/librats: git submodule. Node объединяет BitTorrent/DHT и Rats overlay; нельзя остановить весь Node для выключения overlay на ходу. [Сетевые механизмы библиотеки](https://github.com/Avukatum/librats/blob/301d6bfacf1017e0f8bb8823a09715a74c555b1a/docs/KRATS_NETWORK.md).

## Потоки данных
1. DHT → callbacks announce/get_peers/BEP51 → Crawler admission/dedup/queue → TorrentEngine → проверенные BEP9 metadata → IndexingService/FilterPolicy → TorrentRepository → Manticore.
2. Успешная собственная индексация → сигнал для статистики → TrackerService → SwarmScraper (BEP33 и/или публичные UDP) → обновление известных значений и UI. Импорт PeerApi не равен собственной DHT индексации.
3. Поиск: локальный MATCH/варианты транслитерации и отдельный распределённый запрос. Точный hash/magnet — отдельный маршрут search.exact, локальная проверка до сетевой. Совпадающие hash объединять, локальную запись считать приоритетной.
4. Ручной импорт/репликация/лента имеют свои потоки; не смешивать метрики с Crawler. Загрузки содержимого отдельны от metadata-only.
5. Завершение: остановить работу писателей, миграций/синхронизации до searchd; не уничтожать чужие процессы или файлы БД.

Ссылки на реализацию: [Application](../src/app/application.cpp), [Crawler](../src/net/crawler.cpp), [TorrentEngine](../src/net/torrent_engine.cpp), [ApiRouter](../src/rest/api_router.cpp), [IndexingService](../src/services/indexing_service.cpp). История переходов и коммиты — [архив](archive/DEVELOPMENT-v21.1-original.md) и [журнал](../CHANGELOG.KRATS.md).

В v21.2 скорость индексации — локальный RAM-учёт результата Crawler, не новый поток данных, а диагностика — отдельный INFO detail gate/агрегаты на существующих границах. [NETWORK](NETWORK.md), [TESTING](TESTING.md).
