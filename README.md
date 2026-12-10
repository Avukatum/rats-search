<p align="center">
  <img src="resources/images/icon.png" alt="KRats Search" width="160">
</p>

# KRats Search

Независимый форк [Rats Search](https://github.com/librats/rats-search) — децентрализованный поиск BitTorrent с локальной DHT-индексацией и встроенным торрент-клиентом. Благодарность [DEgITx](https://github.com/DEgITx) и всем разработчикам оригинального проекта. [MIT](LICENSE).

[Русский](#русский) · [English](#english) · [Сборки / Builds](https://github.com/Avukatum/rats-search/actions/workflows/build.yml) · [Releases](https://github.com/Avukatum/rats-search/releases)

## Русский

### Возможности
- BEP33 — оценка сидов и личеров через DHT независимо от публичных трекеров. Это оценка уникальных IP среди ответивших узлов, не точное число участников всей раздачи. Нет периодической перепроверки всей базы.
- BEP42 — улучшенное голосование за внешний IP и стабильность Node ID.
- Три независимых источника DHT: announce_peer, входящий get_peers, экспериментальный BEP51; настраиваемые параллельность, очереди, пул и два дедлайна метаданных. BEP9 получает проверенные метаданные.
- Режим DHT-only без Rats P2P после перезапуска, независимые настройки статистики, описаний и импорта.
- Поиск по названию/файлам, ограниченная транслитерация, точный v1 infohash/magnet (локальная БД прежде сети), избранное, Топ, Активность, лента и встроенные загрузки.
- Обновление статистики загруженных строк и карточки, различие неизвестности и измеренного нуля, фильтры названий. Ручной импорт/экспорт базы.

### Установка и статус
Текущая контрольная точка v21.1 (техническая строка 2.3.7.21.1). [Windows CI](https://github.com/Avukatum/rats-search/actions/runs/48463819589) успешно собрала KRatsSearch.zip; распаковать папку KRatsSearch и запустить KRSearch.exe. Не удалять существующий каталог данных %APPDATA%/Rats Search при обновлении. Ubuntu предусмотрена, но эта сборка Linux пропущена; долгосрочная стабильность сети и БД не подтверждена. Системный язык интерфейса при отсутствии сохранённого выбора, иначе английский fallback. Настройки по умолчанию и ограничения — [NETWORK](docs/NETWORK.md), [DESIGN](docs/DESIGN.md), [KNOWN_ISSUES](docs/KNOWN_ISSUES.md).

## English

KRats Search is an independent fork of Rats Search: a decentralized BitTorrent search engine with local DHT indexing and an integrated client. Thanks to the upstream contributors. It adds BEP33 swarm estimates (not exact counts), improved BEP42 voting, independent announce_peer/get_peers/BEP51 discovery, configurable metadata deadlines and concurrency, DHT-only mode, live statistics, transliterated and exact v1 hash/magnet search. Existing data directories remain compatible; do not delete user data when upgrading.

Current checkpoint: v21.1 (technical version 2.3.7.21.1), Windows portable ZIP (KRatsSearch/KRSearch.exe). Windows CI passed; Linux was skipped on this revision and long-term runtime stability is not established. Technical documentation of this fork is in Russian; upstream English documentation is retained.

## Документация / Documentation

- [DEVELOPMENT.md](DEVELOPMENT.md) — current development entry point / актуальное состояние.
- [CHANGELOG.KRATS.md](CHANGELOG.KRATS.md) — fork history; [CHANGELOG.md](CHANGELOG.md) — upstream history.
- [CONTRIBUTING.md](CONTRIBUTING.md) — build and development rules.
- [ROADMAP.md](ROADMAP.md) — plans; [KNOWN_ISSUES](docs/KNOWN_ISSUES.md) — open issues.
- Upstream [API](docs/API.md), [Manual](docs/MANUAL.md), [Server](docs/SERVER.md), [Tests](tests/README.md), [Agreement](AGREEMENT.md).

Working branches: [rats-search/bep33-v16-dev](https://github.com/Avukatum/rats-search/tree/bep33-v16-dev), [librats/bep33-rats-search-v16-dev](https://github.com/Avukatum/librats/tree/bep33-rats-search-v16-dev).
