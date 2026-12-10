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

Номер v21.2 (вместо v22) и единица /ч (вместо /мин) уточнены пользователем. Внешняя строка 21.2, сравнение старых 2.3.7.*; собственная DHT-индексация N×360 за 10с, 10с прогрев, 1с обновление, локализация. LOG-001 первый этап: раздельный metadata INFO detail, Crawler, BT и BEP33 aggregates (unknown отдельно от zero), буферизация, скрипты Start/Stop с компактным и подробным экспортом. Приложение: [c42cc4a](https://github.com/Avukatum/rats-search/commit/c42cc4a657af21113b0cab99a12400a185450aba), librats/gitlink [301d6bf](https://github.com/Avukatum/librats/commit/301d6bfacf1017e0f8bb8823a09715a74c555b1a), gitlink отдельным коммитом f7ed6cb. Сетевые алгоритмы, параметры, схема БД не изменены. Локальная изолированная C++17-проверка точного blob IndexRateWindow с qint64 shim прошла, CTest/Windows/Ubuntu/GUI/PS 5.1 не выполнены, ZIP v21.2 не подтверждён; проверка эффекта и ротации остаётся открытой. [Текущее ТЗ](docs/CURRENT_TASK.md), [методика](docs/TESTING.md).
