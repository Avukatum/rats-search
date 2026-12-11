#ifndef RATS_NET_CRAWLER_H
#define RATS_NET_CRAWLER_H

#include "domain/torrent.h"
#include "common/crawler_limits.h"
#include "common/crawler_diagnostics.h"
#include "common/retry_history.h"
#include "common/index_rate_window.h"
#include <tuple>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QElapsedTimer>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>

namespace librats { class Bittorrent; }
namespace rats::net {
class P2PTransport;

// All queue state lives on the Qt thread. The three discovery sources share
// one bounded admission/deduplication path and one BEP 9 concurrency budget.
class Crawler : public QObject {
    Q_OBJECT
public:
    explicit Crawler(P2PTransport* transport, QObject* parent = nullptr);
    ~Crawler() override;
    bool start();
    void stop();
    bool isRunning() const;
    std::optional<common::IndexRateWindow::Sample> recentIndexRate();
    void setWalkInterval(int intervalMs);
    void setMetadataLimits(int timeoutSecs, int concurrency);
    void setDiscoveryMode(int timeoutSecs, int concurrency, int queueSize,
                          bool announce, bool getPeers, bool sample);
    void setDiscoveryMode(int timeoutSecs, int concurrency, int queueSize,
                          bool announce, bool getPeers, bool sample, int poolSize);
    void setDiscoveryMode(int getPeersTimeoutSecs, int announceSampleTimeoutSecs, int concurrency, int queueSize,
                          bool announce, bool getPeers, bool sample, int poolSize);
    // Also called once after transport startup, even if indexing is disabled.
    void applySpiderPoolCapacity();
    void setBep33Enabled(bool enabled) { bep33Enabled_ = enabled; }
    void setAnnounceEnabled(bool enabled);
    void setGetPeersEnabled(bool enabled);
    void setBep51Enabled(bool enabled);
    using KnownHashFilter = std::function<bool(const QString& infoHash)>;
    void setKnownHashFilter(KnownHashFilter filter);
    void recordIndexResult(int source, bool success, bool alreadyExists, bool filtered);

signals:
    void statusChanged(const QString& status);
    void discovered(const rats::domain::Torrent& torrent, int source);

private slots:
    void onSpiderWalk();
    void onIgnoreToggle();
    void processMetadataQueue();

private:
    enum Source { Announce = 0, GetPeers = 1, Sample = 2, SourceCount = 3 };
    struct MetadataRequest {
        QString infoHash;
        QString ip; // peer for Announce; DHT node for Sample; empty for GetPeers
        uint16_t port = 0;
        Source source = Announce;
        std::chrono::steady_clock::time_point queuedAt;
    };
    struct Stats {
        quint64 received = 0, queued = 0, skipped = 0, dequeueSkipped = 0;
        quint64 started = 0, ok = 0, failed = 0, discarded = 0;
        int active = 0;
    };
    enum Diagnostic {
        Received, Queued, Started, Ok, Failed, Indexed, IndexExisting, IndexFiltered, IndexError,
        InvalidEndpoint, AlreadyIndexed, RecentSuccess, AlreadyQueued, AlreadyActive, Cooldown,
        QueueFull, FullRecent, FullPending, FullCooldown, FullCandidate, FullSampleKnown, FullSampleNotFound,
        DequeueKnown, QueueCleared, UpgradedOut, NoTransport, DiagnosticCount
    };
    using Counters = std::array<std::array<quint64, DiagnosticCount>, SourceCount>;
    void observeUnique(const QString& hash, Source source, int group);
    void accountLoad();
    void reportDiagnostics(bool modeOnly = false);
    void beginMode();
    size_t queueLimit(Source source) const;
    void count(Source source, Diagnostic reason) { ++diagnostics_[source][reason]; }

    static const char* sourceName(Source source);
    librats::Bittorrent* bittorrent() const;
    void syncDiscoveryCallbacks();
    void setSourceEnabled(Source source, bool enabled);
    void clearQueue(Source source);
    void onDiscovery(Source source, const std::array<uint8_t, 20>& infoHash,
                     const std::string& ip, uint16_t port);
    void fetchMetadata(const MetadataRequest& request);
    void onMetadataReceived(const rats::domain::Torrent& torrent, Source source);

    static constexpr int DEFAULT_WALK_INTERVAL_MS = 100;
    static constexpr int DEFAULT_IGNORE_INTERVAL_MS = 1000;
    static constexpr int METADATA_QUEUE_INTERVAL_MS = 100;
    static constexpr size_t MAX_RECENT_HASHES = 10000;

    P2PTransport* transport_;
    bool running_ = false;
    quint64 runEpoch_ = 0;
    int discoveredCount_ = 0;
    int activeFetches_ = 0;
    QTimer* walkTimer_;
    QTimer* ignoreTimer_;
    QTimer* metadataQueueTimer_;
    int walkIntervalMs_ = DEFAULT_WALK_INTERVAL_MS;
    int metadataGetPeersTimeoutSecs_ = common::kDefaultGetPeersTimeoutSecs;
    int metadataAnnounceSampleTimeoutSecs_ = common::kDefaultMetadataTimeoutSecs;
    int metadataConcurrency_ = common::kDefaultMetadataConcurrency;
    int metadataQueueSize_ = common::kDefaultMetadataQueueSize;
    int spiderPoolSize_ = common::kDefaultSpiderPoolSize;
    int appliedSpiderPoolSize_ = 0;
    int nextSmallSource_ = 0;
    bool bep33Enabled_ = false;
    std::array<bool, SourceCount> enabled_{{true, false, false}};
    std::array<std::deque<MetadataRequest>, SourceCount> queues_;
    std::array<Stats, SourceCount> stats_;
    Counters diagnostics_{}, minuteBaseline_{}, hourBaseline_{};
    common::CrawlerUniqueWindow minuteUnique_{20000}, hourUnique_{150000}, sessionUnique_{250000};
    common::CrawlerLoad load_{}, minuteLoad_{}, hourLoad_{}, modeLoad_{};
    Counters modeBaseline_{};
    common::CrawlerUniqueWindow modeUnique_{250000};
    quint64 modeEpoch_ = 0;
    bool modeOpen_ = false;
    std::array<quint64, SourceCount> modeCarryOk_{}, modeCarryFailed_{};
    QElapsedTimer loadTimer_;
    qint64 lastLoadNs_ = 0;
    std::array<unsigned, SourceCount> overflowSamples_{};
    std::set<QString> activeHashes_;
    // Includes both queued and in-flight requests; never evict in-flight hashes.
    std::set<QString> pendingHashes_;
    std::set<QString> recentHashes_;
    std::deque<QString> recentOrder_;
    common::RetryHistory<QString> retryHistory_;
    struct RetryStats { quint64 started = 0, ok = 0, failed = 0, cancelled = 0, fetchMs = 0, failedMs = 0; };
    std::array<std::array<RetryStats, 6>, SourceCount> retryStats_{};
    // Bounded observation epoch, including duplicates/known hashes before admission.
    std::map<QString, unsigned> observed_;
    quint64 observationEpoch_ = 0;
    QElapsedTimer statsTimer_;
    QElapsedTimer indexRateClock_;
    common::IndexRateWindow indexRate_;
    struct MetadataResultStats {
        quint64 count=0, waitMs=0, fetchMs=0, maxFetchMs=0;
        std::array<quint64,6> latency{};
    };
    // Source, original deadline, attempt bucket, outcome. Fixed finite key space.
    std::map<std::tuple<int,int,unsigned,int>, MetadataResultStats> metadataResults_;
    QElapsedTimer metadataReportClock_;
    void reportMetadataResults();
    KnownHashFilter knownHashFilter_;
};
} // namespace rats::net
#endif // RATS_NET_CRAWLER_H
