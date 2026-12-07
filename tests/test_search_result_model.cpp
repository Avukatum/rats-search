#include "ui/searchresultmodel.h"
#include <QSignalSpy>
#include <QtTest>

using rats::domain::SearchHit;

class TestSearchResultModel : public QObject {
    Q_OBJECT
private slots:
    void countsAndProvenance();
    void localFileMatchReplacesRemoteStats();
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

QTEST_GUILESS_MAIN(TestSearchResultModel)
#include "test_search_result_model.moc"
