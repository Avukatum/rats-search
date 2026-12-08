#ifndef RATS_NET_CRAWLER_H
#define RATS_NET_CRAWLER_H

#include "domain/torrent.h"
#include "common/crawler_limits.h"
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
    void setWalkInterval(int intervalMs);
    void setMetadataLimits(int timeoutSecs, int concurrency);
    void setBep33Enabled(bool enabled) { bep33Enabled_ = enabled; }
    void setAnnounceEnabled(bool enabled);
    void setGetPeersEnabled(bool enabled);
    void setBep51Enabled(bool enabled);
    using KnownHashFilter = std::function<bool(const QString& infoHash)>;
    void setKnownHashFilter(KnownHashFilter filter);

signals:
    void statusChanged(const QString& status);
    void discovered(const rats::domain::Torrent& torrent);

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

    static const char* sourceName(Source source);
    librats::Bittorrent* bittorrent() const;
    void syncDiscoveryCallbacks();
    void setSourceEnabled(Source source, bool enabled);
    void clearQueue(Source source);
    void onDiscovery(Source source, const std::array<uint8_t, 20>& infoHash,
                     const std::string& ip, uint16_t port);
    void fetchMetadata(const MetadataRequest& request);
    void onMetadataReceived(const rats::domain::Torrent& torrent);

    static constexpr int DEFAULT_WALK_INTERVAL_MS = 100;
    static constexpr int DEFAULT_IGNORE_INTERVAL_MS = 1000;
    static constexpr int METADATA_QUEUE_INTERVAL_MS = 100;
    static constexpr size_t MAX_SAMPLE_QUEUE = 128;
    static constexpr size_t MAX_GET_PEERS_QUEUE = 128;
    static constexpr size_t MAX_ANNOUNCE_QUEUE = 512;
    static constexpr size_t MAX_RECENT_HASHES = 10000;

    P2PTransport* transport_;
    bool running_ = false;
    int discoveredCount_ = 0;
    int activeFetches_ = 0;
    QTimer* walkTimer_;
    QTimer* ignoreTimer_;
    QTimer* metadataQueueTimer_;
    int walkIntervalMs_ = DEFAULT_WALK_INTERVAL_MS;
    int metadataTimeoutSecs_ = common::kDefaultMetadataTimeoutSecs;
    int metadataConcurrency_ = common::kDefaultMetadataConcurrency;
    int nextSmallSource_ = 0;
    bool bep33Enabled_ = false;
    std::array<bool, SourceCount> enabled_{{true, false, false}};
    std::array<std::deque<MetadataRequest>, SourceCount> queues_;
    std::array<Stats, SourceCount> stats_;
    // Includes both queued and in-flight requests; never evict in-flight hashes.
    std::set<QString> pendingHashes_;
    std::set<QString> recentHashes_;
    std::deque<QString> recentOrder_;
    std::map<QString, std::chrono::steady_clock::time_point> retryAfter_;
    // Bounded observation epoch, including duplicates/known hashes before admission.
    std::map<QString, unsigned> observed_;
    quint64 observationEpoch_ = 0;
    QElapsedTimer statsTimer_;
    KnownHashFilter knownHashFilter_;
};
} // namespace rats::net
#endif // RATS_NET_CRAWLER_H
