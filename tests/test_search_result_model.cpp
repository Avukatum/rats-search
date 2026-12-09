#include "ui/searchresultmodel.h"
#include "app/favorites_store.h"
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QtTest>

using rats::domain::SearchHit;

class TestSearchResultModel : public QObject {
    Q_OBJECT
private slots:
    void countsAndProvenance();
    void localFileMatchReplacesRemoteStats();
    void sortsAllColumnsAndLiveCounts();
    void measuredZeroIsNotUnknown();
    void mergesTransliterationDuplicates();
    void activeRefreshFollowsHash();
    void favoriteRoleUpdates();
};

static SearchHit remoteHit()
{
    SearchHit hit;
    hit.torrent.hash = QString(40, QLatin1Char('a'));
    hit.torrent.name = QStringLiteral("test");
    hit.torrent.seeders = 100;
    hit.torrent.leechers = 8;
    hit.torrent.completed = 30;
    hit.remote = true;
    hit.sourcePeerId = QStringLiteral("peer123456");
    return hit;
}

void TestSearchResultModel::countsAndProvenance()
{
    SearchResultModel model;
    const auto hit = remoteHit();
    model.addResult(hit);
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    model.updateCounts(hit.torrent.hash, 12, -1, -1);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(model.getTorrent(0).seeders, 12);
    QCOMPARE(model.getTorrent(0).leechers, 8);
    QCOMPARE(model.getTorrent(0).completed, 30);
    QVERIFY(model.data(model.index(0, 0), SearchResultModel::RemoteRole).toBool());
    QVERIFY(model.data(model.index(0, 0), Qt::ToolTipRole).toString().contains(QStringLiteral("peer1234")));
    // A later peer's old search reply must not replace the fresh counts.
    model.addResult(hit);
    QCOMPARE(model.getTorrent(0).seeders, 12);
    model.updateCounts(hit.torrent.hash, 0, 0, -1);
    QCOMPARE(model.getTorrent(0).seeders, 0);
    QCOMPARE(model.getTorrent(0).leechers, 0);
    // No remote tint or tooltip after successful local indexing.
    auto stored = model.getTorrent(0);
    model.setLocalTorrent(stored);
    QVERIFY(!model.getHit(0).remote);
    QVERIFY(model.getHit(0).sourcePeerId.isEmpty());
    QVERIFY(!model.data(model.index(0, 0), Qt::ToolTipRole).toString().contains(QStringLiteral("peer1234")));
    model.addResult(hit);
    QVERIFY(!model.getHit(0).remote);
    QCOMPARE(model.getTorrent(0).seeders, 0);
}

void TestSearchResultModel::localFileMatchReplacesRemoteStats()
{
    SearchResultModel model;
    auto hit = remoteHit();
    model.addResult(hit);
    hit.remote = false;
    hit.torrent.seeders = 20;
    hit.fromFileMatch = true;
    hit.matchingPaths.append(QStringLiteral("folder/file.txt"));
    model.addFileResult(hit);
    QCOMPARE(model.getTorrent(0).seeders, 20);
    QVERIFY(!model.getHit(0).remote);
    QCOMPARE(model.getHit(0).matchingPaths, hit.matchingPaths);
}

void TestSearchResultModel::sortsAllColumnsAndLiveCounts()
{
    SearchResultModel model;
    auto a = remoteHit(), b = remoteHit();
    a.torrent.name = "Alpha"; b.torrent.name = "Zulu";
    b.torrent.hash = QString(40, QLatin1Char('b'));
    a.torrent.size = 10; b.torrent.size = 20;
    a.torrent.seeders = 1; b.torrent.seeders = 2;
    a.torrent.leechers = 1; b.torrent.leechers = 2;
    a.torrent.added = QDateTime::fromSecsSinceEpoch(100);
    b.torrent.added = QDateTime::fromSecsSinceEpoch(200);
    for (int column = 0; column < SearchResultModel::ColumnCount; ++column) {
        model.sort(column, Qt::AscendingOrder);
        model.setResults({b, a});
        QCOMPARE(model.getTorrent(0).hash, a.torrent.hash);
        model.sort(column, Qt::DescendingOrder);
        QCOMPARE(model.getTorrent(0).hash, b.torrent.hash);
    }
    model.sort(SearchResultModel::SeedersColumn, Qt::DescendingOrder);
    model.updateCounts(a.torrent.hash, 3, -1, -1);
    QCOMPARE(model.getTorrent(0).hash, a.torrent.hash);
}

void TestSearchResultModel::measuredZeroIsNotUnknown()
{
    SearchResultModel model;
    auto a = remoteHit(), b = remoteHit();
    b.torrent.hash = QString(40, QLatin1Char('b'));
    a.torrent.seeders = b.torrent.seeders = 0;
    model.setResults({a, b});
    QCOMPARE(model.data(model.index(0, SearchResultModel::SeedersColumn)).toInt(), -1);
    model.updateCounts(b.torrent.hash, 0, -1, -1);
    for (auto order : {Qt::AscendingOrder, Qt::DescendingOrder}) {
        model.sort(SearchResultModel::SeedersColumn, order);
        QCOMPARE(model.getTorrent(0).hash, b.torrent.hash);
        QCOMPARE(model.getTorrent(0).knownSeeders(), 0);
        QCOMPARE(model.getTorrent(1).knownSeeders(), -1);
    }
    model.updateCounts(b.torrent.hash, -1, 0, -1);
    QCOMPARE(model.getTorrent(0).knownSeeders(), 0);
    QCOMPARE(model.getTorrent(0).knownLeechers(), 0);
}

void TestSearchResultModel::mergesTransliterationDuplicates()
{
    SearchResultModel model;
    auto first = remoteHit();
    model.addResult(first);
    auto second = first;
    second.torrent.hash = second.torrent.hash.toUpper();
    model.addResult(second);
    QCOMPARE(model.rowCount(), 1);
    first.fromFileMatch = true;
    first.matchingPaths = { QStringLiteral("folder/<b>file</b>.txt") };
    model.addFileResult(first);
    second.fromFileMatch = true;
    second.matchingPaths = { QStringLiteral("folder/file.<b>txt</b>"), QStringLiteral("folder/other.txt") };
    model.addFileResult(second);
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.getHit(0).matchingPaths.size(), 2);
}

void TestSearchResultModel::activeRefreshFollowsHash()
{
    SearchResultModel model;
    auto hit = remoteHit();
    model.setRefreshing(hit.torrent.hash.toUpper(), true);
    model.addResult(hit);
    QVERIFY(model.data(model.index(0, 0), SearchResultModel::RefreshingRole).toBool());
    QVERIFY(model.data(model.index(0, 0), Qt::ToolTipRole).toString().contains("Refreshing data"));
    model.clearResults();
    model.addResult(hit);
    QVERIFY(model.data(model.index(0, 0), SearchResultModel::RefreshingRole).toBool());
    model.setRefreshing(hit.torrent.hash, false);
    QVERIFY(!model.data(model.index(0, 0), SearchResultModel::RefreshingRole).toBool());
}

void TestSearchResultModel::favoriteRoleUpdates()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    rats::app::FavoritesStore store(dir.path());
    SearchResultModel model;
    model.setFavoritesStore(&store);
    auto hit=remoteHit();
    model.addResult(hit);
    QSignalSpy changed(&model,&QAbstractItemModel::dataChanged);
    QSignalSpy reset(&model,&QAbstractItemModel::modelReset);
    QVERIFY(!model.data(model.index(0,0),SearchResultModel::FavoriteRole).toBool());
    QVERIFY(store.add(hit.torrent));
    QVERIFY(model.data(model.index(0,0),SearchResultModel::FavoriteRole).toBool());
    QCOMPARE(model.data(model.index(0,0)).toString(),hit.torrent.name);
    QVERIFY(store.remove(hit.torrent.hash));
    QVERIFY(!model.data(model.index(0,0),SearchResultModel::FavoriteRole).toBool());
    QCOMPARE(changed.count(),2);
    QCOMPARE(reset.count(),0);
}

QTEST_GUILESS_MAIN(TestSearchResultModel)
#include "test_search_result_model.moc"
