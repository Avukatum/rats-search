#include "app/config_store.h"
#include "app/translation_manager.h"

#include "common/logging.h"
#include "common/crawler_limits.h"
#include "common/naming_regex.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonValue>
#include <QStandardPaths>

namespace rats {
namespace app {

namespace {

constexpr int kMinP2pConnections = 10;
constexpr int kMaxP2pConnections = 1000;

// The keys with a valid range. Applied on every write and again after a load,
// so an out-of-range value can never reach the services.
QVariant clampToRange(const QString& key, const QVariant& value)
{
    if (key == QLatin1String("uiFontScale")) {
        return qBound(ConfigStore::kMinUiFontScale, value.toInt(), ConfigStore::kMaxUiFontScale);
    }
    if (key == QLatin1String("p2pConnections")) {
        return qBound(kMinP2pConnections, value.toInt(), kMaxP2pConnections);
    }
    if (key == QLatin1String("logMaxSizeMb")) {
        return qBound(common::kMinLogMaxSizeMb, value.toInt(), common::kMaxLogMaxSizeMb);
    }
    if (key == QLatin1String("spider.metadataGetPeersTimeoutSecs") ||
        key == QLatin1String("spider.metadataAnnounceSampleTimeoutSecs")) {
        bool ok = false;
        const int seconds = value.toInt(&ok);
        return ok ? qBound(common::kMinMetadataTimeoutSecs, seconds, common::kMaxMetadataTimeoutSecs)
                  : (key == QLatin1String("spider.metadataGetPeersTimeoutSecs")
                         ? common::kDefaultGetPeersTimeoutSecs : common::kDefaultMetadataTimeoutSecs);
    }
    if (key == QLatin1String("spider.metadataConcurrency")) {
        bool ok = false;
        const int concurrency = value.toInt(&ok);
        return ok ? qBound(common::kMinMetadataConcurrency, concurrency, common::kMaxMetadataConcurrency)
                  : common::kDefaultMetadataConcurrency;
    }
    if (key == QLatin1String("spider.metadataQueueSize")) {
        bool ok = false;
        const int size = value.toInt(&ok);
        return ok ? qBound(common::kMinMetadataQueueSize, size, common::kMaxMetadataQueueSize)
                  : common::kDefaultMetadataQueueSize;
    }
    if (key == QLatin1String("spider.poolSize")) {
        bool ok = false;
        const int size = value.toInt(&ok);
        return ok ? qBound(common::kMinSpiderPoolSize, size, common::kMaxSpiderPoolSize)
                  : common::kDefaultSpiderPoolSize;
    }
    return value;
}

} // namespace

ConfigStore::ConfigStore(const QString& configPath, QObject* parent) : QObject(parent), configPath_(configPath)
{
    setDefaults();

    if (configPath_.isEmpty()) {
        QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(dataDir);
        configPath_ = dataDir + "/rats.json";
    }
}

ConfigStore::~ConfigStore()
{
    if (dirty_) {
        save();
    }
}

void ConfigStore::setDefaults()
{
    config_ = QJsonObject { // Network
        { "httpPort", 8095 }, { "p2pPort", 4444 }, { "dhtPort", 6881 },

        // P2P
        { "ratsP2pEnabled", true }, { "p2pConnections", 10 }, { "p2pReplication", true }, { "p2pReplicationServer", true },
        { "databaseSharing", true }, { "databaseSnapshotMaxAgeHours", 6 }, { "databaseSnapshotMaxDriftPercent", 10 },

        // Private local index backup, independent of P2P snapshots.
        { "backupEnabled", true }, { "backupIntervalHours", 8 }, { "backupRetention", 3 },
        { "backupDirectory", "" }, { "backupRequested", false },

        // Indexer
        { "indexer", true }, { "announceDiscoveryEnabled", true }, { "getPeersDiscoveryEnabled", false }, { "bep33Enabled", true }, { "bep51Enabled", false }, { "trackers", false }, { "trackerInfo", true }, { "peerFeed", true }, { "peerAnnouncements", true }, { "restApi", false }, { "upnp", true }, { "holePunch", true },
        { "relay", true }, { "relayServe", false },

        // Spider
        { "spider", QJsonObject { { "walkInterval", 100 },
            { "metadataGetPeersTimeoutSecs", common::kDefaultGetPeersTimeoutSecs },
            { "metadataAnnounceSampleTimeoutSecs", common::kDefaultMetadataTimeoutSecs },
            { "metadataConcurrency", common::kDefaultMetadataConcurrency },
            { "metadataQueueSize", common::kDefaultMetadataQueueSize },
            { "poolSize", common::kDefaultSpiderPoolSize } } },

        // Filters
        { "filters",
            QJsonObject { { "maxFiles", 0 }, { "namingRegExp", "" }, { "namingRegExpNegative", false },
                { "adultFilter", false }, { "sizeMin", 0 }, { "sizeMax", 0 }, { "contentType", "" } } },

        // Downloads
        { "downloadPath", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) },

        // UI
        { "language", TranslationManager::systemLanguage() }, { "darkMode", false }, { "uiFontFamily", "" }, { "uiFontScale", kDefaultUiFontScale },
        { "safeSearch", false }, { "searchTransliteration", true }, { "searchHistory", true }, { "trayOnClose", false }, { "trayOnMinimize", true },
        { "startMinimized", false }, { "confirmExit", true }, { "checkUpdatesOnStartup", false },

        // Legal
        { "agreementAccepted", false },

        // Logging
        { "logMaxSizeMb", common::kDefaultLogMaxSizeMb }
    };
}

bool ConfigStore::load()
{
    QFile file(configPath_);
    if (!file.exists()) {
        qInfo() << "Config file not found, using defaults:" << configPath_;
        return true;
    }

    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Failed to open config file:" << configPath_;
        return false;
    }

    QByteArray data = file.readAll();
    file.close();

    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError) {
        qWarning() << "Failed to parse config:" << error.errorString();
        return false;
    }

    // Merge loaded config with defaults
    QJsonObject loaded = doc.object();
    // Migrate before merging defaults, so explicit new values always win.
    QJsonObject spider = loaded.value("spider").toObject();
    if (spider.contains("metadataTimeoutSecs")) {
        const auto old = spider.take("metadataTimeoutSecs");
        if (!spider.contains("metadataGetPeersTimeoutSecs")) spider["metadataGetPeersTimeoutSecs"] = old;
        if (!spider.contains("metadataAnnounceSampleTimeoutSecs")) spider["metadataAnnounceSampleTimeoutSecs"] = old;
        loaded["spider"] = spider;
        dirty_ = true;
    }
    for (auto it = loaded.begin(); it != loaded.end(); ++it) {
        if (it.value().isObject() && config_.value(it.key()).isObject()) {
            // Merge nested objects
            QJsonObject base = config_.value(it.key()).toObject();
            QJsonObject overlay = it.value().toObject();
            for (auto oit = overlay.begin(); oit != overlay.end(); ++oit) {
                base[oit.key()] = oit.value();
            }
            config_[it.key()] = base;
        } else {
            config_[it.key()] = it.value();
        }
    }

    validateAndClamp();
    if (filtersNamingRegExp() == common::legacyRussianEnglishRegex()) {
        QJsonObject filters = config_["filters"].toObject();
        filters["namingRegExp"] = common::russianEnglishRegex();
        config_["filters"] = filters;
        dirty_ = true;
        qInfo() << "Migrated broken Russian + English name filter";
        // Persist the migration; if writing fails, keep the repaired in-memory value.
        save();
    }
    qInfo() << "Config loaded from" << configPath_;
    return true;
}

bool ConfigStore::save()
{
    QFile file(configPath_);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "Failed to save config to" << configPath_;
        return false;
    }

    QJsonDocument doc(config_);
    file.write(doc.toJson(QJsonDocument::Indented));
    file.close();

    dirty_ = false;
    qInfo() << "Config saved to" << configPath_;
    return true;
}

void ConfigStore::validateAndClamp()
{
    config_["p2pConnections"]
        = QJsonValue::fromVariant(clampToRange("p2pConnections", config_["p2pConnections"].toInt()));
    config_["logMaxSizeMb"] = QJsonValue::fromVariant(
        clampToRange("logMaxSizeMb", config_["logMaxSizeMb"].toInt(common::kDefaultLogMaxSizeMb)));
    config_["uiFontScale"]
        = QJsonValue::fromVariant(clampToRange("uiFontScale", config_["uiFontScale"].toInt(kDefaultUiFontScale)));

    // Repair missing/invalid nested crawler settings without replacing other keys.
    writeJsonValue("spider.metadataGetPeersTimeoutSecs", QJsonValue::fromVariant(clampToRange(
        "spider.metadataGetPeersTimeoutSecs", readJsonValue("spider.metadataGetPeersTimeoutSecs").toVariant())));
    writeJsonValue("spider.metadataAnnounceSampleTimeoutSecs", QJsonValue::fromVariant(clampToRange(
        "spider.metadataAnnounceSampleTimeoutSecs", readJsonValue("spider.metadataAnnounceSampleTimeoutSecs").toVariant())));
    writeJsonValue("spider.metadataConcurrency", QJsonValue::fromVariant(clampToRange(
        "spider.metadataConcurrency", readJsonValue("spider.metadataConcurrency").toInt(common::kDefaultMetadataConcurrency))));
    writeJsonValue("spider.metadataQueueSize", QJsonValue::fromVariant(clampToRange(
        "spider.metadataQueueSize", readJsonValue("spider.metadataQueueSize").toInt(common::kDefaultMetadataQueueSize))));
    writeJsonValue("spider.poolSize", QJsonValue::fromVariant(clampToRange(
        "spider.poolSize", readJsonValue("spider.poolSize").toInt(common::kDefaultSpiderPoolSize))));

    // Replication needs the replication server. The typed setters keep this
    // invariant on writes; this repairs a config file edited by hand.
    if (config_["p2pReplication"].toBool() && !config_["p2pReplicationServer"].toBool()) {
        config_["p2pReplicationServer"] = true;
    }
}

// ============================================================================
// Nested-aware JSON accessors
// ============================================================================

QJsonValue ConfigStore::readJsonValue(const QString& key) const
{
    int dot = key.indexOf('.');
    if (dot < 0) {
        return config_.value(key);
    }
    QString group = key.left(dot);
    QString sub = key.mid(dot + 1);
    return config_.value(group).toObject().value(sub);
}

void ConfigStore::writeJsonValue(const QString& key, const QJsonValue& jsonValue)
{
    int dot = key.indexOf('.');
    if (dot < 0) {
        config_[key] = jsonValue;
        return;
    }
    QString group = key.left(dot);
    QString sub = key.mid(dot + 1);
    QJsonObject obj = config_.value(group).toObject();
    obj[sub] = jsonValue;
    config_[group] = obj;
}

// ============================================================================
// Network Settings
// ============================================================================

int ConfigStore::httpPort() const
{
    return config_["httpPort"].toInt(8095);
}
void ConfigStore::setHttpPort(int port)
{
    setValue("httpPort", port);
}

int ConfigStore::p2pPort() const
{
    return config_["p2pPort"].toInt(4444);
}
void ConfigStore::setP2pPort(int port)
{
    setValue("p2pPort", port);
}

int ConfigStore::dhtPort() const
{
    return config_["dhtPort"].toInt(6881);
}
void ConfigStore::setDhtPort(int port)
{
    setValue("dhtPort", port);
}

// ============================================================================
// P2P Settings
// ============================================================================

int ConfigStore::p2pConnections() const
{
    return config_["p2pConnections"].toInt(10);
}
void ConfigStore::setP2pConnections(int connections)
{
    setValue("p2pConnections", connections);
}

bool ConfigStore::ratsP2pEnabled() const
{
    return config_["ratsP2pEnabled"].toBool(true);
}
void ConfigStore::setRatsP2pEnabled(bool enabled)
{
    setValue("ratsP2pEnabled", enabled);
}

bool ConfigStore::p2pReplication() const
{
    return config_["p2pReplication"].toBool(true);
}
void ConfigStore::setP2pReplication(bool enabled)
{
    if (enabled) {
        setP2pReplicationServer(true); // replication requires the server
    }
    setValue("p2pReplication", enabled);
}

bool ConfigStore::p2pReplicationServer() const
{
    return config_["p2pReplicationServer"].toBool(true);
}
void ConfigStore::setP2pReplicationServer(bool enabled)
{
    if (!enabled) {
        setValue("p2pReplication", false); // no server => no replication
    }
    setValue("p2pReplicationServer", enabled);
}

bool ConfigStore::databaseSharing() const
{
    return config_["databaseSharing"].toBool(true);
}
void ConfigStore::setDatabaseSharing(bool enabled)
{
    setValue("databaseSharing", enabled);
}

int ConfigStore::databaseSnapshotMaxAgeHours() const
{
    // Clamped rather than trusted: a zero would rebuild the snapshot on every
    // single request, which is the behaviour the snapshot exists to remove.
    return qBound(1, config_["databaseSnapshotMaxAgeHours"].toInt(6), 24 * 30);
}
void ConfigStore::setDatabaseSnapshotMaxAgeHours(int hours)
{
    setValue("databaseSnapshotMaxAgeHours", hours);
}

int ConfigStore::databaseSnapshotMaxDriftPercent() const
{
    return qBound(1, config_["databaseSnapshotMaxDriftPercent"].toInt(10), 100);
}
void ConfigStore::setDatabaseSnapshotMaxDriftPercent(int percent)
{
    setValue("databaseSnapshotMaxDriftPercent", percent);
}

bool ConfigStore::backupEnabled() const { return config_["backupEnabled"].toBool(true); }
int ConfigStore::backupIntervalHours() const
{
    const int h = config_["backupIntervalHours"].toInt(8);
    return h == 0 || h == 8 || h == 36 || h == 168 || h == 336 ? h : 8;
}
int ConfigStore::backupRetention() const
{
    const int n = config_["backupRetention"].toInt(3);
    return n == 0 || n == 3 || n == 5 || n == 10 ? n : 3;
}
QString ConfigStore::backupDirectory() const { return config_["backupDirectory"].toString(); }
bool ConfigStore::backupRequested() const { return config_["backupRequested"].toBool(false); }
void ConfigStore::setBackupRequested(bool requested) { setValue("backupRequested", requested); }

// ============================================================================
// Indexer Settings
// ============================================================================

bool ConfigStore::indexerEnabled() const
{
    return config_["indexer"].toBool(true);
}
void ConfigStore::setIndexerEnabled(bool enabled)
{
    setValue("indexer", enabled);
}

bool ConfigStore::announceDiscoveryEnabled() const
{
    return config_["announceDiscoveryEnabled"].toBool(true);
}
void ConfigStore::setAnnounceDiscoveryEnabled(bool enabled)
{
    setValue("announceDiscoveryEnabled", enabled);
}
bool ConfigStore::getPeersDiscoveryEnabled() const
{
    return config_["getPeersDiscoveryEnabled"].toBool(false);
}
void ConfigStore::setGetPeersDiscoveryEnabled(bool enabled)
{
    setValue("getPeersDiscoveryEnabled", enabled);
}
bool ConfigStore::bep51Enabled() const
{
    return config_["bep51Enabled"].toBool(false);
}
void ConfigStore::setBep51Enabled(bool enabled)
{
    setValue("bep51Enabled", enabled);
}

bool ConfigStore::bep33Enabled() const
{
    return config_["bep33Enabled"].toBool(true);
}
void ConfigStore::setBep33Enabled(bool enabled)
{
    setValue("bep33Enabled", enabled);
}

bool ConfigStore::trackersEnabled() const
{
    return config_["trackers"].toBool(false);
}
void ConfigStore::setTrackersEnabled(bool enabled)
{
    setValue("trackers", enabled);
}

bool ConfigStore::trackerInfoEnabled() const { return config_["trackerInfo"].toBool(true); }
void ConfigStore::setTrackerInfoEnabled(bool enabled) { setValue("trackerInfo", enabled); }
bool ConfigStore::peerFeedEnabled() const { return config_["peerFeed"].toBool(true); }
void ConfigStore::setPeerFeedEnabled(bool enabled) { setValue("peerFeed", enabled); }
bool ConfigStore::peerAnnouncementsEnabled() const { return config_["peerAnnouncements"].toBool(true); }
void ConfigStore::setPeerAnnouncementsEnabled(bool enabled) { setValue("peerAnnouncements", enabled); }

bool ConfigStore::restApiEnabled() const
{
    return config_["restApi"].toBool(false);
}
void ConfigStore::setRestApiEnabled(bool enabled)
{
    setValue("restApi", enabled);
}

bool ConfigStore::upnpEnabled() const
{
    return config_["upnp"].toBool(true);
}

bool ConfigStore::holePunchEnabled() const
{
    return config_["holePunch"].toBool(true);
}

bool ConfigStore::relayEnabled() const
{
    return config_["relay"].toBool(true);
}

bool ConfigStore::relayServeEnabled() const
{
    return config_["relayServe"].toBool(false);
}

// ============================================================================
// Spider Settings
// ============================================================================

int ConfigStore::spiderWalkInterval() const
{
    return config_["spider"].toObject()["walkInterval"].toInt(100);
}
void ConfigStore::setSpiderWalkInterval(int interval)
{
    setValue("spider.walkInterval", interval);
}

int ConfigStore::spiderMetadataTimeoutSecs() const
{
    return spiderMetadataAnnounceSampleTimeoutSecs(); // legacy accessor
}

void ConfigStore::setSpiderMetadataTimeoutSecs(int seconds)
{
    setValue("spider.metadataTimeoutSecs", seconds);
}

int ConfigStore::spiderMetadataGetPeersTimeoutSecs() const
{
    return clampToRange("spider.metadataGetPeersTimeoutSecs", readJsonValue("spider.metadataGetPeersTimeoutSecs").toVariant()).toInt();
}

int ConfigStore::spiderMetadataAnnounceSampleTimeoutSecs() const
{
    return clampToRange("spider.metadataAnnounceSampleTimeoutSecs", readJsonValue("spider.metadataAnnounceSampleTimeoutSecs").toVariant()).toInt();
}

int ConfigStore::spiderMetadataConcurrency() const
{
    return clampToRange("spider.metadataConcurrency",
        readJsonValue("spider.metadataConcurrency").toInt(common::kDefaultMetadataConcurrency)).toInt();
}

void ConfigStore::setSpiderMetadataConcurrency(int concurrency)
{
    setValue("spider.metadataConcurrency", concurrency);
}

int ConfigStore::spiderMetadataQueueSize() const
{
    return clampToRange("spider.metadataQueueSize",
        readJsonValue("spider.metadataQueueSize").toInt(common::kDefaultMetadataQueueSize)).toInt();
}

void ConfigStore::setSpiderMetadataQueueSize(int size)
{
    setValue("spider.metadataQueueSize", size);
}

int ConfigStore::spiderPoolSize() const
{
    return clampToRange("spider.poolSize",
        readJsonValue("spider.poolSize").toInt(common::kDefaultSpiderPoolSize)).toInt();
}

void ConfigStore::setSpiderPoolSize(int size)
{
    setValue("spider.poolSize", size);
}

// ============================================================================
// Filter Settings
// ============================================================================

int ConfigStore::filtersMaxFiles() const
{
    return config_["filters"].toObject()["maxFiles"].toInt(0);
}
void ConfigStore::setFiltersMaxFiles(int max)
{
    setValue("filters.maxFiles", max);
}

QString ConfigStore::filtersNamingRegExp() const
{
    return config_["filters"].toObject()["namingRegExp"].toString();
}
void ConfigStore::setFiltersNamingRegExp(const QString& regexp)
{
    setValue("filters.namingRegExp", regexp);
}

bool ConfigStore::filtersNamingRegExpNegative() const
{
    return config_["filters"].toObject()["namingRegExpNegative"].toBool(false);
}
void ConfigStore::setFiltersNamingRegExpNegative(bool negative)
{
    setValue("filters.namingRegExpNegative", negative);
}

bool ConfigStore::filtersAdultFilter() const
{
    return config_["filters"].toObject()["adultFilter"].toBool(false);
}
void ConfigStore::setFiltersAdultFilter(bool enabled)
{
    setValue("filters.adultFilter", enabled);
}

qint64 ConfigStore::filtersSizeMin() const
{
    return config_["filters"].toObject()["sizeMin"].toVariant().toLongLong();
}
void ConfigStore::setFiltersSizeMin(qint64 min)
{
    setValue("filters.sizeMin", QVariant(static_cast<qlonglong>(min)));
}

qint64 ConfigStore::filtersSizeMax() const
{
    return config_["filters"].toObject()["sizeMax"].toVariant().toLongLong();
}
void ConfigStore::setFiltersSizeMax(qint64 max)
{
    setValue("filters.sizeMax", QVariant(static_cast<qlonglong>(max)));
}

QString ConfigStore::filtersContentType() const
{
    return config_["filters"].toObject()["contentType"].toString();
}
void ConfigStore::setFiltersContentType(const QString& type)
{
    setValue("filters.contentType", type);
}

service::FilterSettings ConfigStore::filterSettings() const
{
    service::FilterSettings fs;
    fs.maxFiles = filtersMaxFiles();
    fs.sizeMin = filtersSizeMin();
    fs.sizeMax = filtersSizeMax();
    fs.adultFilter = filtersAdultFilter();
    fs.namingRegExp = filtersNamingRegExp();
    fs.namingRegExpNegative = filtersNamingRegExpNegative();
    fs.contentTypeFilter = filtersContentType();
    return fs;
}

// ============================================================================
// Client Settings
// ============================================================================

QString ConfigStore::downloadPath() const
{
    return config_["downloadPath"].toString(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
}
void ConfigStore::setDownloadPath(const QString& path)
{
    setValue("downloadPath", path);
}

// ============================================================================
// UI Settings
// ============================================================================

QString ConfigStore::language() const
{
    const QString code = config_["language"].toString();
    return code.isEmpty() ? TranslationManager::systemLanguage() : code;
}
void ConfigStore::setLanguage(const QString& lang)
{
    setValue("language", lang);
}

bool ConfigStore::darkMode() const
{
    return config_["darkMode"].toBool(false);
}
void ConfigStore::setDarkMode(bool enabled)
{
    setValue("darkMode", enabled);
}

QString ConfigStore::uiFontFamily() const
{
    return config_["uiFontFamily"].toString();
}
void ConfigStore::setUiFontFamily(const QString& family)
{
    setValue("uiFontFamily", family.trimmed());
}

int ConfigStore::uiFontScale() const
{
    return config_["uiFontScale"].toInt(kDefaultUiFontScale);
}
void ConfigStore::setUiFontScale(int percent)
{
    setValue("uiFontScale", percent);
}

bool ConfigStore::safeSearch() const
{
    return config_["safeSearch"].toBool(false);
}
void ConfigStore::setSafeSearch(bool enabled)
{
    setValue("safeSearch", enabled);
}

bool ConfigStore::searchTransliterationEnabled() const
{
    return config_["searchTransliteration"].toBool(true);
}

void ConfigStore::setSearchTransliterationEnabled(bool enabled)
{
    setValue("searchTransliteration", enabled);
}

bool ConfigStore::searchHistoryEnabled() const
{
    return config_["searchHistory"].toBool(true);
}
void ConfigStore::setSearchHistoryEnabled(bool enabled)
{
    setValue("searchHistory", enabled);
}

bool ConfigStore::trayOnClose() const
{
    return config_["trayOnClose"].toBool(false);
}
void ConfigStore::setTrayOnClose(bool enabled)
{
    setValue("trayOnClose", enabled);
}

bool ConfigStore::confirmExit() const
{
    return config_["confirmExit"].toBool(true);
}
void ConfigStore::setConfirmExit(bool enabled)
{
    setValue("confirmExit", enabled);
}

bool ConfigStore::trayOnMinimize() const
{
    return config_["trayOnMinimize"].toBool(true);
}
void ConfigStore::setTrayOnMinimize(bool enabled)
{
    setValue("trayOnMinimize", enabled);
}

bool ConfigStore::startMinimized() const
{
    return config_["startMinimized"].toBool(false);
}
void ConfigStore::setStartMinimized(bool enabled)
{
    setValue("startMinimized", enabled);
}

bool ConfigStore::checkUpdatesOnStartup() const
{
    return config_["checkUpdatesOnStartup"].toBool(false);
}
void ConfigStore::setCheckUpdatesOnStartup(bool enabled)
{
    setValue("checkUpdatesOnStartup", enabled);
}

bool ConfigStore::agreementAccepted() const
{
    return config_["agreementAccepted"].toBool(false);
}
void ConfigStore::setAgreementAccepted(bool accepted)
{
    if (setValue("agreementAccepted", accepted)) {
        save(); // Immediately persist agreement acceptance
    }
}

// ============================================================================
// Logging
// ============================================================================

int ConfigStore::logMaxSizeMb() const
{
    return config_["logMaxSizeMb"].toInt(common::kDefaultLogMaxSizeMb);
}
void ConfigStore::setLogMaxSizeMb(int megabytes)
{
    setValue("logMaxSizeMb", megabytes);
}

// ============================================================================
// Generic Access
// ============================================================================

QJsonObject ConfigStore::toJson() const
{
    return config_;
}

QStringList ConfigStore::fromJson(const QJsonObject& options)
{
    QStringList changed;

    QJsonObject normalized = options;
    // Accept nested and dotted spider API forms without replacing unrelated keys.
    if (normalized.value("spider").isObject()) {
        const auto nested = normalized.take("spider").toObject();
        for (auto it = nested.begin(); it != nested.end(); ++it) {
            const QString key = QStringLiteral("spider.") + it.key();
            if (!normalized.contains(key)) normalized[key] = it.value();
        }
    }
    if (normalized.contains("spider.metadataTimeoutSecs")) {
        const auto old = normalized.take("spider.metadataTimeoutSecs");
        if (!normalized.contains("spider.metadataGetPeersTimeoutSecs")) normalized["spider.metadataGetPeersTimeoutSecs"] = old;
        if (!normalized.contains("spider.metadataAnnounceSampleTimeoutSecs")) normalized["spider.metadataAnnounceSampleTimeoutSecs"] = old;
    }
    for (auto it = normalized.begin(); it != normalized.end(); ++it) {
        if (writeValue(it.key(), it.value().toVariant())) {
            changed.append(it.key());
        }
    }

    if (!changed.isEmpty()) {
        validateAndClamp();
        emit configChanged(changed);
    }

    return changed;
}

bool ConfigStore::writeValue(const QString& key, const QVariant& value)
{
    // Clamp before comparing, so an out-of-range write dedupes against the
    // already-clamped stored value on every path (typed setter, fromJson).
    const QVariant effective = clampToRange(key, value);

    const QJsonValue newVal = QJsonValue::fromVariant(effective);
    if (readJsonValue(key) == newVal) {
        return false;
    }

    writeJsonValue(key, newVal);
    dirty_ = true;

    if (key == QLatin1String("language")) {
        emit languageChanged(effective.toString());
    } else if (key == QLatin1String("darkMode")) {
        emit darkModeChanged(effective.toBool());
    }
    return true;
}

bool ConfigStore::setValue(const QString& key, const QVariant& value)
{
    if (key == QLatin1String("spider.metadataTimeoutSecs") || (key == QLatin1String("spider") && QJsonValue::fromVariant(value).isObject())) {
        return !fromJson(QJsonObject{{key, QJsonValue::fromVariant(value)}}).isEmpty();
    }
    if (!writeValue(key, value)) {
        return false;
    }
    emit configChanged(QStringList { key });
    return true;
}

} // namespace app
} // namespace rats
