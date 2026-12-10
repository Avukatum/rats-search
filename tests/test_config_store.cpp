#include "app/config_store.h"
#include "app/translation_manager.h"
#include "common/naming_regex.h"
#include "common/crawler_limits.h"
#include "common/crawler_diagnostics.h"
#include <QFile>
#include <QJsonDocument>

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using rats::app::ConfigStore;

// ConfigStore is the only write path for settings, and Application::applyConfig()
// hangs off configChanged(). These tests pin that contract: every successful
// write notifies, whichever entry point produced it (typed setter from the
// settings dialog, or fromJson from the `config.set` API method).
class TestConfigStore : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void typedSetter_emitsConfigChanged();
    void typedSetter_nestedKey_emitsConfigChanged();
    void unchangedValue_doesNotEmit();
    void fromJson_emitsOneBatchedSignal();
    void p2pConnections_isClamped();
    void replicationImpliesReplicationServer();
    void disablingReplicationServer_disablesReplication();
    void languageAndDarkMode_haveDedicatedSignals();
    void uiFont_defaultsAndClamping();
    void saveThenLoad_roundTrips();
    void bep33_defaultsAndRoundTrips();
    void forkDefaultsAndExplicitSettings();
    void transliterationRoundTrip();
    void independentImportAndInfoSettings();
    void bep51AndRatsOverlayRoundTrip();
    void independentDiscoveryRoundTrip();
    void metadataLimitsRoundTrip();
    void metadataQueueSizeRoundTrip();
    void spiderPoolSizeRoundTrip();
    void replicationDiagnostics();
    void metadataSourceScheduling();
    void crawlerUniqueWindows();
    void crawlerLoadIntegral();
    void migrateOnlyLegacyNameRegex();
    void backupScheduleRoundTrip();

private:
    QTemporaryDir* dir_ = nullptr;
    ConfigStore* config_ = nullptr;
    QString path_ = {};
};

void TestConfigStore::init()
{
    dir_ = new QTemporaryDir();
    QVERIFY(dir_->isValid());
    path_ = dir_->path() + "/rats.json";
    config_ = new ConfigStore(path_);
}

void TestConfigStore::cleanup()
{
    delete config_;
    config_ = nullptr;
    delete dir_;
    dir_ = nullptr;
}

void TestConfigStore::typedSetter_emitsConfigChanged()
{
    QSignalSpy spy(config_, &ConfigStore::configChanged);
    config_->setIndexerEnabled(false);

    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toStringList(), QStringList { "indexer" });
    QVERIFY(!config_->indexerEnabled());
}

void TestConfigStore::typedSetter_nestedKey_emitsConfigChanged()
{
    QSignalSpy spy(config_, &ConfigStore::configChanged);
    config_->setFiltersAdultFilter(true);

    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toStringList(), QStringList { "filters.adultFilter" });
    QVERIFY(config_->filtersAdultFilter());
}

void TestConfigStore::unchangedValue_doesNotEmit()
{
    config_->setSpiderWalkInterval(250);

    QSignalSpy spy(config_, &ConfigStore::configChanged);
    config_->setSpiderWalkInterval(250); // same value
    QCOMPARE(spy.count(), 0);
}

void TestConfigStore::fromJson_emitsOneBatchedSignal()
{
    QSignalSpy spy(config_, &ConfigStore::configChanged);
    const QStringList changed = config_->fromJson(QJsonObject { { "trackers", true }, { "restApi", true } });

    QCOMPARE(spy.count(), 1); // batched, not one per key
    QCOMPARE(changed.size(), 2);
    QVERIFY(config_->trackersEnabled());
    QVERIFY(config_->restApiEnabled());
}

void TestConfigStore::p2pConnections_isClamped()
{
    config_->setP2pConnections(5);
    QCOMPARE(config_->p2pConnections(), 10);

    config_->setP2pConnections(50000);
    QCOMPARE(config_->p2pConnections(), 1000);

    // A second out-of-range write dedupes against the already-clamped value.
    QSignalSpy spy(config_, &ConfigStore::configChanged);
    config_->setP2pConnections(50001);
    QCOMPARE(spy.count(), 0);
}

void TestConfigStore::replicationImpliesReplicationServer()
{
    config_->setP2pReplicationServer(false);
    QVERIFY(!config_->p2pReplicationServer());

    config_->setP2pReplication(true);
    QVERIFY(config_->p2pReplication());
    QVERIFY(config_->p2pReplicationServer()); // pulled along
}

void TestConfigStore::disablingReplicationServer_disablesReplication()
{
    config_->setP2pReplication(true);
    config_->setP2pReplicationServer(false);

    QVERIFY(!config_->p2pReplicationServer());
    QVERIFY(!config_->p2pReplication());
}

void TestConfigStore::languageAndDarkMode_haveDedicatedSignals()
{
    config_->setLanguage("ru");
    QSignalSpy languageSpy(config_, &ConfigStore::languageChanged);
    QSignalSpy darkModeSpy(config_, &ConfigStore::darkModeChanged);

    QCOMPARE(config_->language(), QStringLiteral("ru"));
    config_->setLanguage("en");
    config_->setDarkMode(true);

    QCOMPARE(languageSpy.count(), 1);
    QCOMPARE(languageSpy.at(0).at(0).toString(), QStringLiteral("en"));
    QCOMPARE(darkModeSpy.count(), 1);
    QCOMPARE(darkModeSpy.at(0).at(0).toBool(), true);
}

void TestConfigStore::uiFont_defaultsAndClamping()
{
    QCOMPARE(config_->uiFontFamily(), QString());
    QCOMPARE(config_->uiFontScale(), ConfigStore::kDefaultUiFontScale);

    QSignalSpy spy(config_, &ConfigStore::configChanged);
    config_->setUiFontFamily(QStringLiteral("  Noto Sans  "));
    QCOMPARE(config_->uiFontFamily(), QStringLiteral("Noto Sans"));
    QCOMPARE(spy.at(0).at(0).toStringList(), QStringList { "uiFontFamily" });

    config_->setUiFontScale(1000);
    QCOMPARE(config_->uiFontScale(), ConfigStore::kMaxUiFontScale);
    config_->setUiFontScale(1);
    QCOMPARE(config_->uiFontScale(), ConfigStore::kMinUiFontScale);

    // `config.set` goes through the same clamp.
    config_->fromJson(QJsonObject { { "uiFontScale", 5000 } });
    QCOMPARE(config_->uiFontScale(), ConfigStore::kMaxUiFontScale);

    // So does a hand-edited file.
    QFile file(path_);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(R"({ "uiFontScale": 3 })");
    file.close();
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.uiFontScale(), ConfigStore::kMinUiFontScale);
}

void TestConfigStore::saveThenLoad_roundTrips()
{
    config_->setFiltersSizeMin(1024);
    config_->setDownloadPath("/tmp/rats-downloads");
    QVERIFY(config_->save());

    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.filtersSizeMin(), 1024LL);
    QCOMPARE(reloaded.downloadPath(), QStringLiteral("/tmp/rats-downloads"));
}

void TestConfigStore::bep33_defaultsAndRoundTrips()
{
    QVERIFY(config_->bep33Enabled());
    QVERIFY(!config_->trackersEnabled());
    config_->setTrackersEnabled(true);
    QSignalSpy spy(config_, &ConfigStore::configChanged);
    config_->setBep33Enabled(false);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toStringList(), QStringList { "bep33Enabled" });
    QVERIFY(config_->trackersEnabled());
    QVERIFY(config_->save());
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QVERIFY(!reloaded.bep33Enabled());
    QVERIFY(reloaded.trackersEnabled());
}

void TestConfigStore::forkDefaultsAndExplicitSettings()
{
    QCOMPARE(config_->language(), rats::app::TranslationManager::systemLanguage());
    QVERIFY(!config_->checkUpdatesOnStartup());
    config_->setLanguage("en");
    config_->setCheckUpdatesOnStartup(true);
    QVERIFY(config_->save());
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.language(), QStringLiteral("en"));
    QVERIFY(reloaded.checkUpdatesOnStartup());
}

void TestConfigStore::transliterationRoundTrip()
{
    QVERIFY(config_->searchTransliterationEnabled());
    config_->setSearchTransliterationEnabled(false);
    QVERIFY(config_->save());
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QVERIFY(!reloaded.searchTransliterationEnabled());
    reloaded.setSearchTransliterationEnabled(true);
    QVERIFY(reloaded.searchTransliterationEnabled());
}

void TestConfigStore::independentImportAndInfoSettings()
{
    QVERIFY(config_->trackerInfoEnabled());
    QVERIFY(config_->peerFeedEnabled());
    QVERIFY(config_->peerAnnouncementsEnabled());
    config_->setTrackerInfoEnabled(false);
    config_->setPeerFeedEnabled(false);
    config_->setPeerAnnouncementsEnabled(false);
    config_->setTrackersEnabled(true);
    QVERIFY(config_->save());
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QVERIFY(reloaded.trackersEnabled());
    QVERIFY(reloaded.bep33Enabled());
    QVERIFY(!reloaded.trackerInfoEnabled());
    QVERIFY(!reloaded.peerFeedEnabled());
    QVERIFY(!reloaded.peerAnnouncementsEnabled());
}

void TestConfigStore::bep51AndRatsOverlayRoundTrip()
{
    QVERIFY(!config_->bep51Enabled());
    QVERIFY(config_->ratsP2pEnabled());
    config_->setBep51Enabled(true);
    config_->setRatsP2pEnabled(false);
    QVERIFY(config_->indexerEnabled());
    QVERIFY(config_->bep33Enabled());
    QVERIFY(config_->save());
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QVERIFY(reloaded.bep51Enabled());
    QVERIFY(!reloaded.ratsP2pEnabled());
    QVERIFY(reloaded.indexerEnabled());
    QVERIFY(reloaded.bep33Enabled());
}

void TestConfigStore::independentDiscoveryRoundTrip()
{
    QVERIFY(config_->announceDiscoveryEnabled());
    QVERIFY(!config_->getPeersDiscoveryEnabled());
    config_->setAnnounceDiscoveryEnabled(false);
    config_->setGetPeersDiscoveryEnabled(true);
    config_->setBep51Enabled(true);
    config_->setIndexerEnabled(false);
    QVERIFY(config_->bep33Enabled());
    QVERIFY(config_->save());
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QVERIFY(!reloaded.announceDiscoveryEnabled());
    QVERIFY(reloaded.getPeersDiscoveryEnabled());
    QVERIFY(reloaded.bep51Enabled());
    QVERIFY(!reloaded.indexerEnabled());
    QVERIFY(reloaded.bep33Enabled());
}

void TestConfigStore::migrateOnlyLegacyNameRegex()
{
    for (const auto& pattern : {rats::common::legacyRussianEnglishRegex(), QStringLiteral("custom.*")}) {
        QFile file(path_);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QJsonDocument(QJsonObject{{"filters", QJsonObject{{"namingRegExp", pattern}, {"namingRegExpNegative", true}}}}).toJson());
        file.close();
        ConfigStore reloaded(path_);
        QVERIFY(reloaded.load());
        const auto expected = pattern == rats::common::legacyRussianEnglishRegex()
            ? rats::common::russianEnglishRegex() : pattern;
        QCOMPARE(reloaded.filtersNamingRegExp(), expected);
        QVERIFY(reloaded.filtersNamingRegExpNegative());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(file.readAll()).object().value("filters").toObject().value("namingRegExp").toString(), expected);
    }
}

void TestConfigStore::metadataLimitsRoundTrip()
{
    QCOMPARE(config_->spiderMetadataGetPeersTimeoutSecs(), 10);
    QCOMPARE(config_->spiderMetadataAnnounceSampleTimeoutSecs(), 20);
    QCOMPARE(config_->spiderMetadataTimeoutSecs(), 20);
    QCOMPARE(config_->spiderMetadataConcurrency(), 10);
    QSignalSpy spy(config_, &ConfigStore::configChanged);
    config_->setSpiderMetadataTimeoutSecs(30);
    config_->setSpiderMetadataConcurrency(15);
    QCOMPARE(spy.count(), 2);
    QCOMPARE(spy.at(0).at(0).toStringList().size(), 2);
    QVERIFY(spy.at(0).at(0).toStringList().contains("spider.metadataGetPeersTimeoutSecs"));
    QVERIFY(spy.at(0).at(0).toStringList().contains("spider.metadataAnnounceSampleTimeoutSecs"));
    QCOMPARE(spy.at(1).at(0).toStringList(), QStringList{"spider.metadataConcurrency"});
    QVERIFY(config_->save());
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.spiderMetadataTimeoutSecs(), 30);
    QCOMPARE(reloaded.spiderMetadataGetPeersTimeoutSecs(), 30);
    QCOMPARE(reloaded.spiderMetadataConcurrency(), 15);
    config_->fromJson(QJsonObject{{"spider.metadataTimeoutSecs", 1}, {"spider.metadataConcurrency", 100}});
    QCOMPARE(config_->spiderMetadataTimeoutSecs(), 5);
    QCOMPARE(config_->spiderMetadataConcurrency(), 100);
    config_->setSpiderMetadataConcurrency(201);
    QCOMPARE(config_->spiderMetadataConcurrency(), 200);
    QVERIFY(config_->save());
    ConfigStore maxReloaded(path_);
    QVERIFY(maxReloaded.load());
    QCOMPARE(maxReloaded.spiderMetadataConcurrency(), 200);
    config_->setSpiderMetadataTimeoutSecs(999);
    config_->setSpiderMetadataConcurrency(0);
    QCOMPARE(config_->spiderMetadataTimeoutSecs(), 120);
    QCOMPARE(config_->spiderMetadataConcurrency(), 1);
    QFile file(path_);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(R"({"spider":{"walkInterval":150}})");
    file.close();
    ConfigStore legacy(path_);
    QVERIFY(legacy.load());
    QCOMPARE(legacy.spiderWalkInterval(), 150);
    QCOMPARE(legacy.spiderMetadataTimeoutSecs(), 20);
    QCOMPARE(legacy.spiderMetadataGetPeersTimeoutSecs(), 10);
    QCOMPARE(legacy.spiderMetadataConcurrency(), 10);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(R"({"spider":{"metadataTimeoutSecs":300,"metadataConcurrency":0}})");
    file.close();
    ConfigStore invalid(path_);
    QVERIFY(invalid.load());
    QCOMPARE(invalid.spiderMetadataTimeoutSecs(), 120);
    QCOMPARE(invalid.spiderMetadataGetPeersTimeoutSecs(), 120);
    QCOMPARE(invalid.spiderMetadataConcurrency(), 1);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(R"({"spider":{"metadataTimeoutSecs":15,"metadataGetPeersTimeoutSecs":7}})");
    file.close();
    ConfigStore mixed(path_);
    QVERIFY(mixed.load());
    QCOMPARE(mixed.spiderMetadataGetPeersTimeoutSecs(), 7);
    QCOMPARE(mixed.spiderMetadataAnnounceSampleTimeoutSecs(), 15);
    QSignalSpy splitSpy(&mixed, &ConfigStore::configChanged);
    mixed.fromJson(QJsonObject{{"spider.metadataGetPeersTimeoutSecs", 2}, {"spider.metadataAnnounceSampleTimeoutSecs", 200}});
    QCOMPARE(splitSpy.count(), 1);
    QCOMPARE(mixed.spiderMetadataGetPeersTimeoutSecs(), 5);
    QCOMPARE(mixed.spiderMetadataAnnounceSampleTimeoutSecs(), 120);
    mixed.fromJson(QJsonObject{{"spider", QJsonObject{{"metadataTimeoutSecs", 18}, {"metadataGetPeersTimeoutSecs", 9}}}});
    QCOMPARE(mixed.spiderMetadataGetPeersTimeoutSecs(), 9);
    QCOMPARE(mixed.spiderMetadataAnnounceSampleTimeoutSecs(), 18);
    QCOMPARE(mixed.spiderMetadataConcurrency(), 10);
    QVERIFY(mixed.save());
    ConfigStore splitReload(path_);
    QVERIFY(splitReload.load());
    QCOMPARE(splitReload.spiderMetadataGetPeersTimeoutSecs(), 9);
    QCOMPARE(splitReload.spiderMetadataAnnounceSampleTimeoutSecs(), 18);
    // Changing source flags is not a request to change either deadline.
    splitReload.fromJson(QJsonObject{{"getPeersDiscoveryEnabled", false}, {"bep51Enabled", true}});
    QVERIFY(!splitReload.getPeersDiscoveryEnabled());
    QVERIFY(splitReload.bep51Enabled());
    QCOMPARE(splitReload.spiderMetadataGetPeersTimeoutSecs(), 9);
    QCOMPARE(splitReload.spiderMetadataAnnounceSampleTimeoutSecs(), 18);
    QCOMPARE(rats::common::metadataTimeoutForSource(0, 9, 18), 18);
    QCOMPARE(rats::common::metadataTimeoutForSource(1, 9, 18), 9);
    QCOMPARE(rats::common::metadataTimeoutForSource(2, 9, 18), 18);
}

void TestConfigStore::metadataQueueSizeRoundTrip()
{
    QCOMPARE(config_->spiderMetadataQueueSize(), 256);
    QSignalSpy spy(config_, &ConfigStore::configChanged);
    config_->setSpiderMetadataQueueSize(512);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toStringList(), QStringList{"spider.metadataQueueSize"});
    QVERIFY(config_->save());
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.spiderMetadataQueueSize(), 512);
    config_->setSpiderMetadataQueueSize(0);
    QCOMPARE(config_->spiderMetadataQueueSize(), 16);
    config_->fromJson(QJsonObject{{"spider.metadataQueueSize", 10001}});
    QCOMPARE(config_->spiderMetadataQueueSize(), 10000);
    QFile file(path_);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(R"({"spider":{"walkInterval":150}})");
    file.close();
    ConfigStore legacy(path_);
    QVERIFY(legacy.load());
    QCOMPARE(legacy.spiderMetadataQueueSize(), 256);
    QCOMPARE(legacy.spiderWalkInterval(), 150);
    QCOMPARE(rats::common::samplePauseThreshold(256), 128);
    QCOMPARE(rats::common::samplePauseThreshold(129), 64);
}

void TestConfigStore::spiderPoolSizeRoundTrip()
{
    QCOMPARE(config_->spiderPoolSize(), 2000);
    QSignalSpy spy(config_, &ConfigStore::configChanged);
    config_->setSpiderPoolSize(5000);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toStringList(), QStringList{"spider.poolSize"});
    QVERIFY(config_->save());
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.spiderPoolSize(), 5000);
    config_->setSpiderPoolSize(0);
    QCOMPARE(config_->spiderPoolSize(), 500);
    config_->fromJson(QJsonObject{{"spider.poolSize", 10001}});
    QCOMPARE(config_->spiderPoolSize(), 10000);
    QFile file(path_);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(R"({"spider":{"walkInterval":150}})");
    file.close();
    ConfigStore legacy(path_);
    QVERIFY(legacy.load());
    QCOMPARE(legacy.spiderPoolSize(), 2000);
    QCOMPARE(legacy.spiderWalkInterval(), 150);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(R"({"spider":{"poolSize":12345}})");
    file.close();
    ConfigStore invalid(path_);
    QVERIFY(invalid.load());
    QCOMPARE(invalid.spiderPoolSize(), 10000);
}

void TestConfigStore::replicationDiagnostics()
{
    using D = rats::common::ReplicationDiagnostics;
    D d(2);
    d.record("A", D::Indexed);
    d.record("a", D::Existing);
    d.record("B", D::Filtered);
    d.record("C", D::Error);
    d.record("", D::Invalid);
    QCOMPARE(d.received, quint64(5));
    QCOMPARE(d.unique(), qsizetype(2));
    QVERIFY(d.capped);
    for (int i = 0; i < D::OutcomeCount; ++i) QCOMPARE(d.outcomes[i], quint64(1));
    d.reset();
    QCOMPARE(d.received, quint64(0));
    QCOMPARE(d.unique(), qsizetype(0));
    QVERIFY(!d.capped);
}

void TestConfigStore::metadataSourceScheduling()
{
    using rats::common::chooseMetadataSource;
    const auto fill = [](int limit, std::array<bool, 3> waiting) {
        std::array<int, 3> active{};
        int next = 0;
        for (int n = 0; n < limit; ++n) {
            const int chosen = rats::common::chooseMetadataSource(limit, waiting, active, next);
            if (chosen < 0) break;
            ++active[chosen];
            next = (chosen + 1) % 3;
        }
        return active;
    };
    QVERIFY((fill(10, {{true, true, true}}) == std::array<int, 3>{{5, 2, 3}}));
    QVERIFY((fill(10, {{true, false, true}}) == std::array<int, 3>{{7, 0, 3}}));
    QVERIFY((fill(10, {{true, true, false}}) == std::array<int, 3>{{7, 3, 0}}));
    QVERIFY((fill(15, {{true, true, true}}) == std::array<int, 3>{{8, 3, 4}}));
    QVERIFY((fill(30, {{false, true, true}}) == std::array<int, 3>{{0, 21, 9}}));
    QVERIFY((fill(50, {{false, false, true}}) == std::array<int, 3>{{0, 0, 50}}));
    QVERIFY((fill(200, {{true, true, true}}) == std::array<int, 3>{{100, 40, 60}}));
    QCOMPARE(chooseMetadataSource(10, {{false, false, false}}, {{0, 0, 0}}, 0), -1);
    QCOMPARE(chooseMetadataSource(1, {{true, true, true}}, {{0, 0, 0}}, 1), 1);
    QCOMPARE(chooseMetadataSource(1, {{true, true, true}}, {{0, 0, 0}}, 2), 2);
    // Disabled/empty queues never receive a new job, even while old jobs drain.
    QCOMPARE(chooseMetadataSource(15, {{false, true, false}}, {{10, 0, 0}}, 0), 1);
}

void TestConfigStore::crawlerUniqueWindows()
{
    rats::common::CrawlerUniqueWindow w(2);
    w.record("a", 0, 0);
    w.record("a", 0, 0);
    w.record("a", 1, 0);
    w.record("a", 1, 2);
    w.record("b", 2, 0);
    QCOMPARE(w.count(0, 0), quint64(1));
    QCOMPARE(w.count(0, 1), quint64(1));
    QCOMPARE(w.count(0, 3), quint64(2));
    QCOMPARE(w.count(2, 3), quint64(1));
    QVERIFY(!w.capped());
    w.record("c", 2, 0);
    QVERIFY(w.capped());
    QCOMPARE(w.count(0, 3), quint64(2));
    w.record("a", 2, 1);
    QCOMPARE(w.count(1, 3), quint64(1));
    w.reset();
    QVERIFY(!w.capped());
    QCOMPARE(w.count(0, 3), quint64(0));
}

void TestConfigStore::crawlerLoadIntegral()
{
    rats::common::CrawlerLoad l;
    l.add(100, 10, 10, {{5, 2, 3}}, {{512, 0, 64}}, {{512, 128, 128}}, true);
    l.add(200, 3, 5, {{1, 0, 2}}, {{0, 0, 0}}, {{512, 128, 128}}, false);
    QCOMPARE(l.elapsed, quint64(300));
    QCOMPARE(l.busy, quint64(1600));
    QCOMPARE(l.capacity, quint64(2000));
    QCOMPARE(l.full, quint64(100));
    QCOMPARE(l.queueFull[0], quint64(100));
    QCOMPARE(l.waitingArea[0], quint64(51200));
    QCOMPARE(l.bep51Paused, quint64(100));
    QCOMPARE(l.sourceBusy[2], quint64(700));
    l.add(10, 7, 5, {{3, 2, 2}}, {{0, 0, 0}}, {{512, 128, 128}}, false);
    QCOMPARE(l.over, quint64(10));
}

void TestConfigStore::backupScheduleRoundTrip()
{
    QVERIFY(config_->backupEnabled());
    QCOMPARE(config_->backupIntervalHours(),8);
    QCOMPARE(config_->backupRetention(),3);
    for (int h : {0,8,36,168,336}) {
        config_->setValue("backupIntervalHours",h);
        QCOMPARE(config_->backupIntervalHours(),h);
    }
    config_->setBackupRequested(true);
    config_->setValue("backupRetention",0);
    config_->setValue("backupEnabled",false);
    QVERIFY(config_->save());
    ConfigStore reloaded(path_);
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.backupIntervalHours(),336);
    QCOMPARE(reloaded.backupRetention(),0);
    QVERIFY(!reloaded.backupEnabled());
    QVERIFY(reloaded.backupRequested());
}

QTEST_MAIN(TestConfigStore)
#include "test_config_store.moc"
