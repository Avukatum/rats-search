#ifndef RATS_NET_SWARM_SCRAPER_H
#define RATS_NET_SWARM_SCRAPER_H

#include "net/scrape_queue.h"
#include "net/swarm_cycle_counts.h"
#include <QElapsedTimer>
#include "common/bep33_diagnostics.h"
#include "net/tracker_cooldown.h"
#include "net/p2p_transport.h"

#include <QHash>

#include <QObject>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <array>
#include <memory>
#include <QMutex>
#include <QTimer>

namespace rats::net {

inline constexpr int kPublicTrackerCount = 8;
struct TrackerObservation {
    bool valid = false;
    int seeders = -1, leechers = -1;
};
using TrackerObservations = std::array<TrackerObservation, kPublicTrackerCount>;

// Announces to UDP/HTTP BitTorrent trackers to read a torrent's swarm counts
// (seeders / leechers / completed). Not to be confused with TrackerSiteScraper,
// which scrapes tracker *websites* for poster/description metadata.
//
// Pure transport-side helper: it only talks to trackers and emits results — it
// never touches the database. A higher-level service listens for scraped() and
// persists the values.
//
// The blocking announces run on a private thread pool; which hashes run, wait or
// are skipped is decided by a ScrapeQueue (concurrency cap, interactive priority,
// bounded backlog, per-hash cooldown). Lives on one thread: call it from there.
class SwarmScraper : public QObject {
    Q_OBJECT

public:
    explicit SwarmScraper(QObject* parent = nullptr);
    ~SwarmScraper() override;

    void setDhtTransport(P2PTransport* transport) { dhtTransport_ = transport; }
    void setTrackerChecksEnabled(bool enabled);
    void setBep33Enabled(bool enabled);

    // Request a scrape of the built-in tracker list for a torrent. `infoHash`
    // must be a 40-char hex string. Non-blocking: on success scraped() is emitted
    // later on this object's thread. Returns whether a scrape is now running or
    // queued for the hash — false when it was answered recently (cooldown), is
    // invalid, or the scraper is stopping.
    bool requestScrape(const QString& infoHash, ScrapePriority priority = ScrapePriority::Background, bool force = false);

    // Stop scraping: reject any further requests, drop the queue, and wait for
    // in-flight announces to drain so no thread-pool task outlives this object
    // (its completion callback dereferences `this`). Idempotent; safe to call
    // from the destructor. Must be called on this object's thread.
    void stop();

    static constexpr int kTimeoutMs = 15000; // 15 s per announce
    static constexpr int kCooldownSecs = 300; // 5 min after an answered scrape
    static constexpr int kRetrySecs = 60; // after a scrape no tracker answered
    static constexpr int kMaxConcurrent = 8; // concurrent background scrapes
    static constexpr int kInteractiveSlots = 2; // extra slots for interactive ones
    static constexpr int kMaxQueued = 500; // background backlog, oldest dropped

signals:
    void started(const QString& infoHash);
    // Early result from either source; values are the maximum known within
    // this cycle only. finished() follows once every accepted source is done.
    void scraped(const QString& infoHash, int seeders, int leechers, int completed);
    // Emitted after the result (including failures) for interactive/batch progress.
    void finished(const QString& infoHash, bool found);

private:
    enum Source { Dht = 0, Trackers = 1 };
    enum class Stage { None, Queued, Running, Done, Evicted };
    struct Work {
        Stage stage = Stage::None;
        qint64 submittedAt = 0, startedAt = 0;
        bool pending() const { return stage == Stage::Queued || stage == Stage::Running; }
    };
    struct Cycle {
        quint64 id = 0;
        std::array<Work, 2> work;
        SwarmCycleCounts counts;
        bool started = false, compared = false, dhtResponded = false;
        int dhtSeeders = -1, dhtLeechers = -1;
        std::shared_ptr<const TrackerObservations> observations;
    };
    struct SourceStats {
        quint64 submitted = 0, accepted = 0, started = 0, finished = 0,
            answered = 0, evicted = 0, shutdownQueued = 0, shutdownRunning = 0,
            waitMs = 0, maxWaitMs = 0, durationMs = 0, maxDurationMs = 0;
    };
    QHash<QString, Cycle> cycles_;
    quint64 nextCycleId_ = 0;
    QElapsedTimer clock_;
    std::array<SourceStats, 2> sourceStats_{};
    ScrapeQueue& queue(Source source) { return source == Dht ? dhtQueue_ : trackerQueue_; }
    void startSource(const QString& hash, Source source);
    void finishSource(const QString& hash, quint64 id, Source source,
                      int seeders = -1, int leechers = -1, int completed = -1);
    void finishCycleIfIdle(const QString& hash);
    void evict(const QString& hash, Source source);
    void compareSources(Cycle& cycle);
    void reportSourceStats(const char* phase);
    void startTrackerScrape(const QString& hash, quint64 id);
    void onTrackerFinished(const QString& hash, quint64 id, bool success,
                           int seeders, int leechers, int completed,
                           std::shared_ptr<const TrackerObservations> observations);
    void pollDht(const QString& hash, quint64 id);
    void reportTrackerStats(const char* phase);
    struct TrackerStats {
        quint64 attempted = 0, valid = 0, nonzero = 0, zero = 0, unknown = 0,
            cancelled = 0, noResponse = 0, connectFailed = 0, otherError = 0, latencyMs = 0,
            comparedOthers = 0, uniqueHigher = 0, comparedBep33 = 0, higherBep33 = 0;
        std::array<quint64,12> failureKinds{};
    };
    std::array<TrackerCooldown, kPublicTrackerCount> trackerCooldown_{};
    QMutex trackerStatsMutex_;
    std::array<TrackerStats, kPublicTrackerCount> trackerStats_{};
    QTimer* trackerStatsTimer_ = nullptr;
    QTimer* bep33StatsTimer_ = nullptr;
    common::Bep33DiagnosticTotals bep33Stats_;
    void reportBep33Stats(const char* phase);

    static constexpr int kInfoHashHexLength = 40; // 20-byte hash as hex
    static constexpr int kMaxPoolThreads = 16; // announce worker threads

    void startDhtScrape(const QString& infoHash, quint64 id);
    // The DHT library owns the deadline/cancellation of an explicit lookup.
    // Only the DHT queue owns the DHT slot.
    struct PendingDht {
        std::shared_future<P2PTransport::DhtCounts> future;
    };
    P2PTransport* dhtTransport_ = nullptr; // application owns it; stopped after this scraper
    std::atomic<bool> trackerChecksEnabled_ { true };
    bool bep33Enabled_ = false;
    QHash<QString, PendingDht> dhtPending_;

    ScrapeQueue dhtQueue_;
    ScrapeQueue trackerQueue_;

    // Dedicated pool for the blocking tracker announces so shutdown can drain it
    // deterministically (the global pool is shared and not ours to wait on).
    QThreadPool threadPool_;

    // Set true by stop(): gates new requests and makes in-flight announce loops
    // bail early instead of hammering every remaining tracker while shutting down.
    std::atomic<bool> stopping_ { false };
};

} // namespace rats::net

#endif // RATS_NET_SWARM_SCRAPER_H
