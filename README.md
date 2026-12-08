<p align="center">
  <img src="https://raw.githubusercontent.com/DEgITx/rats-search/master/resources/rat-logo.png" alt="Rats Search logo" width="160">
</p>

<h1 align="center">Rats Search — BEP 33 Mod</h1>
<p align="center"><b>DHT indexing · Swarm statistics · Flexible P2P controls</b></p>
<p align="center">
  <a href="#русский">Русский</a> · <a href="#english">English</a> ·
  <a href="https://github.com/Avukatum/rats-search/releases">Releases</a> ·
  <a href="https://github.com/Avukatum/rats-search/tree/bep33">Source (bep33)</a>
</p>

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://github.com/Avukatum/rats-search/blob/bep33/LICENSE)
[![BEP 33](https://img.shields.io/badge/DHT-BEP%2033-blue)](https://www.bittorrent.org/beps/bep_0033.html)
[![Builds](https://img.shields.io/badge/GitHub-Actions-2088FF)](https://github.com/Avukatum/rats-search/actions/workflows/build.yml)

## Русский

**Rats Search — BEP 33 Mod** — независимый форк [оригинального Rats Search](https://github.com/librats/rats-search), децентрализованной поисковой системы BitTorrent со встроенным торрент-клиентом и автоматической индексацией DHT.

Благодарность [DEgITx](https://github.com/DEgITx) и всем разработчикам оригинального проекта за их работу.

### Что изменилось

- **[BEP 33](https://www.bittorrent.org/beps/bep_0033.html)** — оценка числа сидов и личеров непосредственно через DHT, без обязательного обращения к публичным трекерам. Статистика запрашивается при индексировании собственным DHT-пауком и при открытии карточки раздачи. Результаты DHT переиспользуются; автоматическая массовая перепроверка базы не запускается.
- **[BEP 51](https://www.bittorrent.org/beps/bep_0051.html)** — экспериментальный активный сбор хешей (выключен по умолчанию); в v10 перераспределены слоты получения метаданных и добавлена INFO-диагностика.
- **DHT-индексатор (v12)** — независимые источники announce_peer, входящий get_peers и BEP 51; динамическое распределение 10 слотов, прямой запрос пиров к узлу BEP 51, ограничение повторов повреждённых метаданных. Неизвестные значения статистики отображаются как «—», измеренные нули — как 0. Исправлена сортировка, унифицированы контекстные меню.
- **Тайм-аут индексатора (v11)** — экспериментально сокращён с 60 до 30 секунд для обоих путей получения метаданных; количество параллельных операций не изменено.
- **Режим без Rats P2P** — отключение распределённого поиска и обмена с Rats-клиентами без отключения BitTorrent DHT (после перезапуска).
- **[BEP 42](https://www.bittorrent.org/beps/bep_0042.html)** — улучшено определение внешнего IP-адреса для уменьшения необоснованных смен DHT Node ID.
- **Интерфейс** — обновление статистики в поиске, Топе, Ленте, Активности, Избранном и карточке раздачи без переключения вкладок. Кнопка **«Обновить данные (mod)»** в Поиске, Топе, Ленте и Избранном вручную проверяет только загруженные раздачи по включённым источникам, с прогрессом и остановкой. В v11 кнопка закреплена в общем ряду после Избранного и неактивна вне подходящих вкладок, когда обновление не выполняется.
- **Фильтры названий** — исправлены строгие русско-английский и английский шаблоны, мигрирует точная копия старого ошибочного пресета; проверка regex до сохранения, некорректный активный фильтр больше не отключается молча.
- **P2P и стабильность** — независимое управление автоматическим импортом, исключение фоновой перепроверки записей, полученных от пиров через PeerApi, исправление обнаруженного дефекта PEX, вызывавшего аварийное завершение приложения.

> BEP 33 даёт оценку количества уникальных IP-адресов по ответам доступных DHT-узлов, а не точное число участников всей раздачи.

### Новые настройки

| Раздел | Настройка | По умолчанию |
| --- | --- | --- |
| DHT-индексатор | Включить DHT-индексатор | Вкл. |
| DHT-индексатор | Пассивное обнаружение (announce_peer) | Вкл. |
| DHT-индексатор | Пассивное обнаружение (get_peers) | Выкл. (экспериментально) |
| DHT-индексатор | Активное обнаружение (BEP 51) | Выкл. |
| DHT-индексатор | Получать статистику BEP 33 | Вкл. |
| Сеть / P2P | Подключаться к P2P-сети Rats Search (mod), перезапуск | Вкл. |
| Индексатор | Получать описания и обложки (mod) | Вкл. |
| Сеть / P2P | Получать ленту от пиров (mod) | Вкл. |
| Сеть / P2P | Импортировать входящие анонсы раздач (mod) | Вкл. |

Получение описаний и обложек уже было в оригинале; нововведение — отдельный переключатель, независимый от проверки статистики публичных UDP-трекеров. Последняя отключена по умолчанию. **Язык интерфейса по умолчанию — русский**, его можно изменить в настройках. Автоматическая проверка обновлений при запуске отключена. Ранее сохранённые настройки сохраняются, кроме автоматической миграции точной копии ошибочного встроенного regex.

### Скачать и узнать больше

[Релизы форка](https://github.com/Avukatum/rats-search/releases) · [Сборки Windows и Linux](https://github.com/Avukatum/rats-search/actions/workflows/build.yml) · [История разработки](https://github.com/Avukatum/rats-search/blob/bep33/DEVELOPMENT.md)

Форк находится в активной разработке. Исходный код модификации расположен в ветке [`bep33`](https://github.com/Avukatum/rats-search/tree/bep33).

---

## English

**Rats Search — BEP 33 Mod** is an independent fork of the [original Rats Search](https://github.com/librats/rats-search), a decentralized BitTorrent search engine with a built-in torrent client and automatic DHT indexing.

Thanks to [DEgITx](https://github.com/DEgITx) and all upstream contributors for their work.

### What's new

- **[BEP 33](https://www.bittorrent.org/beps/bep_0033.html)** — estimates seeders and leechers directly through DHT without relying on public trackers. Statistics are requested during local DHT indexing and when opening torrent details. DHT results are reused; the entire database is not periodically rechecked.
- **[BEP 51](https://www.bittorrent.org/beps/bep_0051.html)** — experimental active hash discovery (off by default); v10 rebalances metadata slots and adds INFO diagnostics.
- **DHT indexer (v12)** — independent announce_peer, incoming get_peers and BEP 51 discovery sources; dynamic sharing of ten slots, direct peer lookup at the sampling node and bounded corrupt metadata retries. Unknown swarm counts display as a dash, measured zeros as zero. Search sorting and shared context menus improved.
- **Indexer timeout (v11)** — experimental reduction from 60 to 30 seconds for both metadata-fetch paths; concurrency is unchanged.
- **DHT-only mode** — disable Rats peer exchange and distributed search while retaining BitTorrent DHT (requires restart).
- **[BEP 42](https://www.bittorrent.org/beps/bep_0042.html)** — improved external IP detection to reduce unnecessary DHT node ID changes.
- **Interface** — live statistics updates in Search, Top, Feed, Activity, Favorites and torrent details without switching tabs. **Refresh data (mod)** in Search, Top, Feed and Favorites checks loaded torrents only, using enabled sources, with progress and stop controls. In v11 the action stays after Favorites in the common navigation row and is disabled on unsupported tabs while idle.
- **Name filters** — corrected strict Russian/English and English presets, exact legacy preset migration, regex validation before saving, and no silent bypass of invalid active filters.
- **P2P and stability** — independent automatic import controls, no background rechecks for records imported through PeerApi, and a fix for a PEX memory-safety defect associated with application crashes.

> BEP 33 estimates unique IP addresses represented in responding DHT nodes, not an exact count of the entire swarm.

### New settings

| Section | Setting | Default |
| --- | --- | --- |
| DHT indexer | Enable DHT indexer | On |
| DHT indexer | Passive discovery (announce_peer) | On |
| DHT indexer | Passive discovery (get_peers) | Off (experimental) |
| DHT indexer | Active discovery (BEP 51) | Off |
| DHT indexer | Enable BEP 33 statistics | On |
| Network / P2P | Connect to Rats Search P2P network (mod), restart required | On |
| Indexer | Enable descriptions and covers | On |
| Network / P2P | Receive peer feed | On |
| Network / P2P | Import incoming torrent announcements | On |

Descriptions and covers were already supported upstream; the new feature is a separate toggle independent of public UDP tracker statistics, which are disabled by default. **Russian is the default interface language**, but it can be changed in Settings. Startup update checks are disabled by default. Existing saved settings are preserved except for migration of an exact copy of the broken built-in regex.

### Download and learn more

[Fork releases](https://github.com/Avukatum/rats-search/releases) · [Windows and Linux builds](https://github.com/Avukatum/rats-search/actions/workflows/build.yml) · [Development history (Russian)](https://github.com/Avukatum/rats-search/blob/bep33/DEVELOPMENT.md)

The fork is under active development. Modified source code is maintained in the [`bep33`](https://github.com/Avukatum/rats-search/tree/bep33) branch.

---

## Documentation / Документация

[Usage (EN)](https://github.com/Avukatum/rats-search/blob/bep33/docs/USAGE.md) · [Руководство (RU)](https://github.com/Avukatum/rats-search/blob/bep33/docs/USAGE.RU.md) · [API](https://github.com/Avukatum/rats-search/blob/bep33/docs/API.md) · [Original README / build instructions](https://github.com/librats/rats-search#readme)

Modified networking library / Модифицированная библиотека: [librats — bep33-rats-search](https://github.com/Avukatum/librats/tree/bep33-rats-search).

License / Лицензия: [MIT](https://github.com/Avukatum/rats-search/blob/bep33/LICENSE). Support the original author / Поддержать автора оригинала: [GitHub Sponsors](https://github.com/sponsors/DEgITx).
