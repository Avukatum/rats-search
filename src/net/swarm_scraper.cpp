#include "net/swarm_scraper.h"
#include "common/logging.h"

#include <QDebug>
#include <QMutex>
#include <QStringList>
#include <QTimer>

#include <algorithm>
#include <chrono>

#include <atomic>
#include <functional>
#include <memory>

// librats' BitTorrent headers use `emit`/`slots`/`signals` as ordinary
// identifiers, which collide with Qt's keyword macros — neutralise them across
// the includes.
#pragma push_macro("emit")
#pragma push_macro("slots")
#pragma push_macro("signals")
#undef emit
#undef slots
#undef signals
#include "librats/bittorrent/tracker.h"
#include "librats/bittorrent/types.h"
#pragma pop_macro("signals")
#pragma pop_macro("slots")
#pragma pop_macro("emit")

namespace rats::net {

namespace {
namespace bt = librats::bittorrent;

// Port announced to trackers. We never accept connections here, so any valid
// BitTorrent port works — trackers only echo it back in their swarm accounting.
constexpr int kAnnouncePort = 6881;

// A small set of well-known public trackers, used when a caller supplies none.
// The librats core no longer bundles a default list, so we keep one here.
const QStringList kDefaultTrackers = {
    QStringLiteral("udp://tracker.opentrackr.org:1337/announce"),
    QStringLiteral("udp://open.tracker.cl:1337/announce"),
    QStringLiteral("udp://tracker.openbittorrent.com:6969/announce"),
    QStringLiteral("udp://exodus.desync.com:6969/announce"),
    QStringLiteral("udp://tracker.torrent.eu.org:451/announce"),
    QStringLiteral("udp://open.demonii.com:1337/announce"),
    QStringLiteral("udp://explodie.org:6969/announce"),
    QStringLiteral("udp://tracker.evergarden.uk:1914/announce"),
};

// Outcome of a single tracker announce.
struct AnnounceResult {
    int seeders = 0;
    int leechers = 0;
    int completed = -1;
    bool success = false;
    QString error;
    bt::TrackerFailure failure = bt::TrackerFailure::Unknown;
};

// Shared state for one hash's parallel tracker announces. Each tracker runs as
// its own pool task; they merge into `best` under `mutex` and the task that
// drops `remaining` to zero reports the aggregate back on the object thread.
struct ScrapeState {
    QMutex mutex;
    AnnounceResult best;
    std::shared_ptr<TrackerObservations> observations = std::make_shared<TrackerObservations>();
    std::atomic<int> remaining { 0 };
};

// Announce to a single tracker to read the torrent's seeder/leecher counts. An
// announce with numwant=0 doubles as a scrape: the tracker still reports the
// swarm counts (BEP 3 complete/incomplete, BEP 15 seeders/leechers).
AnnounceResult announceOne(
    const std::string& url, const std::string& hashHex, int timeoutMs, const std::function<bool()>& cancelled)
{
    AnnounceResult result;

    auto infoHash = bt::info_hash_from_hex(hashHex);
    if (!infoHash) {
        result.error = QStringLiteral("Invalid hash");
        return result;
    }

    bt::TrackerRequest req;
    req.info_hash = *infoHash;
    req.peer_id = bt::generate_peer_id();
    req.port = kAnnouncePort;
    req.event = bt::TrackerEvent::None;
    req.left = 0;
    req.numwant = 0; // counts only, no peer list

    bt::TrackerResponse resp = bt::announce_to_tracker(url, req, timeoutMs, cancelled);
    if (resp.success) {
        result.success = true;
        result.seeders = static_cast<int>(resp.complete);
        result.leechers = static_cast<int>(resp.incomplete);
        result.completed = -1; // not reported by an announce
    } else {
        result.error = QString::fromStdString(resp.failure_reason);
        result.failure = resp.failure;
    }
    return result;
}
} // namespace

// ============================================================================
// Constructor / Destructor
// ============================================================================

SwarmScraper::SwarmScraper(QObject* parent)
    : QObject(parent), queue_({ kMaxConcurrent, kInteractiveSlots, kMaxQueued, kCooldownSecs, kRetrySecs })
{
    // Sized to run a hash's trackers concurrently (plus some cross-hash overlap).
    // The tasks are blocking UDP announces (I/O-bound, not CPU-bound), so a cap
    // above the core count is fine; it just bounds how many sockets wait at once.
    threadPool_.setMaxThreadCount(kMaxPoolThreads);
    Q_ASSERT(kDefaultTrackers.size() == kPublicTrackerCount);
    trackerStatsTimer_ = new QTimer(this);
    trackerStatsTimer_->setInterval(5 * 60 * 1000);
    connect(trackerStatsTimer_, &QTimer::timeout, this, [this] { reportTrackerStats("periodic"); });
    if (trackerChecksEnabled_) trackerStatsTimer_->start();
    bep33StatsTimer_ = new QTimer(this);
    connect(bep33StatsTimer_, &QTimer::timeout, this, [this] { reportBep33Stats("periodic"); });
    bep33StatsTimer_->start(60000);
}

SwarmScraper::~SwarmScraper()
{
    stop();
}

void SwarmScraper::setTrackerChecksEnabled(bool enabled)
{
    if (stopping_.load() || trackerChecksEnabled_ == enabled) return;
    if (!enabled) reportTrackerStats("disabled");
    trackerChecksEnabled_ = enabled;
    if (enabled) {
        reportTrackerStats("enabled");
        trackerStatsTimer_->start();
    } else trackerStatsTimer_->stop();
}

void SwarmScraper::setBep33Enabled(bool enabled)
{
    if (bep33Enabled_ == enabled) return;
    bep33Enabled_ = enabled;
    reportBep33Stats(enabled ? "enabled" : "disabled");
}

void SwarmScraper::reportBep33Stats(const char* phase)
{
    const auto& s = bep33Stats_;
    if (!s.requested && !s.noFuture) return;
    qInfo().noquote() << "BEP33 totals phase=" << phase << "scope=process"
        << "requested=" << s.requested << "returned=" << s.returned
        << "withResponse=" << s.withResponse << "responsesTotal=" << s.responsesTotal
        << "noFuture=" << s.noFuture << "futureError=" << s.futureError
        << "disabledDiscarded=" << s.disabledDiscarded << "shutdownDiscarded=" << s.shutdownDiscarded
        << "pending=" << dhtPending_.size()
        << "seedZero=" << s.seeders.zero << "seedPositive=" << s.seeders.positive << "seedUnknown=" << s.seeders.unknown
        << "leechZero=" << s.leechers.zero << "leechPositive=" << s.leechers.positive << "leechUnknown=" << s.leechers.unknown;
}

void SwarmScraper::reportTrackerStats(const char* phase)
{
    std::array<TrackerStats, kPublicTrackerCount> snapshot;
    std::array<TrackerCooldown, kPublicTrackerCount> cooldown;
    {
        QMutexLocker lock(&trackerStatsMutex_);
        snapshot = trackerStats_;
        cooldown = trackerCooldown_;
    }
    for (int i = 0; i < kDefaultTrackers.size(); ++i) {
        const auto& s = snapshot[i];
        const auto& cd = cooldown[i];
        if (!s.attempted && !cd.skipped) continue;
        const auto remainingMs = std::chrono::duration_cast<std::chrono::milliseconds>(cd.until-TrackerCooldown::Clock::now()).count();
        const auto completed = s.valid + s.noResponse + s.connectFailed + s.otherError;
        const auto percent = [](quint64 n, quint64 d) {
            return d ? QString::number(100.0 * double(n) / double(d), 'f', 2) : QStringLiteral("unknown");
        };
        qInfo().noquote() << "Public tracker stats phase=" << phase << "scope=process method=announce"
            << kDefaultTrackers.at(i) << "attemptedChecks=" << s.attempted
            << "finishedNonCancelled=" << completed << "valid=" << s.valid << "nonzero=" << s.nonzero
            << "zero=" << s.zero << "unknownCounts=" << s.unknown << "noResponse=" << s.noResponse
            << "connectFailed=" << s.connectFailed << "otherError=" << s.otherError
            << "cancelled=" << s.cancelled << "inFlight=" << (s.attempted-completed-s.cancelled)
            << "latencySumMs=" << s.latencyMs << "validPct=" << percent(s.valid, completed)
            << "nonzeroPctOfValid=" << percent(s.nonzero, s.valid)
            << "coveragePct=" << percent(s.nonzero, completed) << "completedKnown=0"
            << "comparedOthers=" << s.comparedOthers << "uniqueHigher=" << s.uniqueHigher
            << "comparedBep33=" << s.comparedBep33 << "higherBep33=" << s.higherBep33
            << "cooldownSkipped=" << cd.skipped << "cooldownStage=" << cd.stage
            << "cooldownRemainingMs=" << (remainingMs>0?remainingMs:0)
            << "cooldownEnter2m=" << cd.entered[0] << "cooldownEnter5m=" << cd.entered[1]
            << "cooldownEnter15m=" << cd.entered[2] << "cooldownEnter90m=" << cd.entered[3]
            << "probeAttempts=" << cd.probeAttempts << "probeSuccess=" << cd.probeSuccess
            << "probeFailure=" << cd.probeFailure << "probeCancelled=" << cd.probeCancelled
            << "configDisabled=" << cd.configDisabled
            << "failureUnknown=" << s.failureKinds[0] << "failureCancelled=" << s.failureKinds[1]
            << "failureConfiguration=" << s.failureKinds[2] << "failureLocalSocket=" << s.failureKinds[3]
            << "dnsFailure=" << s.failureKinds[4] << "sendFailure=" << s.failureKinds[5]
            << "receiveFailure=" << s.failureKinds[6] << "connectNoDatagram=" << s.failureKinds[7]
            << "announceNoDatagram=" << s.failureKinds[8] << "connectProtocol=" << s.failureKinds[9]
            << "announceProtocol=" << s.failureKinds[10] << "trackerRefused=" << s.failureKinds[11];
    }
}

void SwarmScraper::stop()
{
    if (stopping_.exchange(true)) return;
    trackerStatsTimer_->stop();
    bep33StatsTimer_->stop();
    queue_.clear();
    bep33Stats_.shutdownDiscarded += static_cast<quint64>(dhtPending_.size());
    dhtPending_.clear();
    // Drop tasks that have not started yet, then wait for the running announces to
    // finish. In-flight tasks check stopping_ before each announce, so they bail
    // after at most the announce already in progress rather than walking every
    // remaining tracker. Waiting here guarantees no pool task outlives `this`.
    threadPool_.clear();
    threadPool_.waitForDone();
    reportTrackerStats("final");
    reportBep33Stats("final");
}

// ============================================================================
// Public Methods
// ============================================================================

bool SwarmScraper::requestScrape(const QString& infoHash, ScrapePriority priority, bool force)
{
    if (stopping_.load()) {
        return false; // shutting down — accept no new work
    }

    if (infoHash.length() != kInfoHashHexLength) {
        qWarning() << "SwarmScraper: ignoring invalid info-hash" << infoHash;
        return false;
    }

    if (!trackerChecksEnabled_ && !bep33Enabled_)
        return false;

    switch (queue_.submit(infoHash, priority, QDateTime::currentDateTimeUtc(), force)) {
    case ScrapeQueue::Outcome::Started:
        startScrape(infoHash);
        return true;
    case ScrapeQueue::Outcome::Queued:
    case ScrapeQueue::Outcome::Running:
        return true;
    case ScrapeQueue::Outcome::CoolingDown:
        return false;
    }
    return false;
}

// ============================================================================
// Private Methods
// ============================================================================

void SwarmScraper::startDhtScrape(const QString& infoHash)
{
    if (!bep33Enabled_ || !dhtTransport_ || dhtPending_.contains(infoHash))
        return;
    auto future = dhtTransport_->requestDhtCounts(infoHash);
    if (future.valid()) {
        dhtPending_.insert(infoHash, PendingDht { std::move(future) });
        ++bep33Stats_.requested;
        if (common::metadataDetailEnabled()) qInfo() << "BEP33: statistics requested" << infoHash;
    } else ++bep33Stats_.noFuture;
}

void SwarmScraper::startScrape(const QString& infoHash)
{
    emit started(infoHash);
    // All indexed hashes and interactive requests share the original queue.
    // The DHT client reuses metadata samples / active traversals when possible.
    startDhtScrape(infoHash);
    if (!trackerChecksEnabled_) {
        // DHT-only mode: no tracker sockets; finish asynchronously on the Qt thread.
        QTimer::singleShot(0, this, [this, infoHash] {
            onScrapeFinished(infoHash, false, -1, -1, -1);
        });
        return;
    }
    const std::string hashStd = infoHash.toStdString();
    const int timeout = kTimeoutMs;

    // A hash's trackers announce in parallel (each its own pool task) rather than
    // walking them one-by-one: different trackers see different swarm slices, and
    // parallelising caps a hash's latency at ~one announce round instead of
    // trackers × timeout. They merge into a shared best-result; the last one to
    // finish reports back on this object's thread and frees the hash's slot.
    auto state = std::make_shared<ScrapeState>();
    state->remaining.store(static_cast<int>(kDefaultTrackers.size()));

    for (int tracker = 0; tracker < kDefaultTrackers.size(); ++tracker) {
        const std::string url = kDefaultTrackers.at(tracker).toStdString();
        threadPool_.start([this, infoHash, state, url, hashStd, timeout, tracker]() {
            // Skip the (blocking) announce entirely once shutdown starts, so a
            // stop() drains the pool promptly instead of firing every tracker.
            // The cancel predicate also aborts an announce already in progress
            // within ~one poll slice, so waitForDone() in stop() returns fast.
            TrackerCooldown::Ticket ticket;
            if (!stopping_.load() && trackerChecksEnabled_.load()) {
                QMutexLocker lock(&trackerStatsMutex_);
                ticket = trackerCooldown_[tracker].admit(TrackerCooldown::Clock::now());
                if (ticket.allowed) ++trackerStats_[tracker].attempted;
            }
            if (ticket.allowed) {
                const auto startedAt = std::chrono::steady_clock::now();
                AnnounceResult one = announceOne(url, hashStd, timeout, [this] { return stopping_.load() || !trackerChecksEnabled_.load(); });
                {
                    QMutexLocker lock(&trackerStatsMutex_);
                    auto& s = trackerStats_[tracker];
                    using O = TrackerCooldown::Outcome;
                    using F = bt::TrackerFailure;
                    const bool cancelled = one.failure==F::Cancelled || one.error==QStringLiteral("cancelled");
                    const bool neutral = cancelled || one.failure==F::LocalSocket || one.error==QStringLiteral("Invalid hash");
                    if (!one.success) ++s.failureKinds[static_cast<std::size_t>(one.failure)];
                    trackerCooldown_[tracker].complete(ticket, one.success ? O::Valid :
                        one.failure==F::Configuration ? O::Configuration : neutral ? O::Neutral : O::Failure,
                        TrackerCooldown::Clock::now());
                    s.latencyMs += static_cast<quint64>(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now()-startedAt).count());
                    if (one.success) {
                        ++s.valid;
                        if (one.seeders > 0 || one.leechers > 0) ++s.nonzero;
                        else if (one.seeders == 0 && one.leechers == 0) ++s.zero;
                        else ++s.unknown;
                    } else if (cancelled) ++s.cancelled;
                    else if (one.error == QStringLiteral("no response")) ++s.noResponse;
                    else if (one.error == QStringLiteral("connect failed")) ++s.connectFailed;
                    else ++s.otherError;
                }
                if (one.success) {
                    (*state->observations)[tracker] = {true, one.seeders, one.leechers};
                    QMutexLocker locker(&state->mutex);
                    state->best.success = true;
                    state->best.seeders = std::max(state->best.seeders, one.seeders);
                    state->best.leechers = std::max(state->best.leechers, one.leechers);
                    state->best.completed = std::max(state->best.completed, one.completed);
                }
            }

            // Last tracker for this hash done → aggregate and report back.
            if (state->remaining.fetch_sub(1, std::memory_order_acq_rel) != 1) {
                return;
            }

            // The acq_rel countdown publishes each worker's distinct observation.
            // Compare only valid, comparable counters; one hash contributes at
            // most once per tracker, ties do not earn a unique maximum.
            {
                QMutexLocker lock(&trackerStatsMutex_);
                const auto& observations = *state->observations;
                for (int i=0; i<kPublicTrackerCount; ++i) {
                    const auto& one = observations[i];
                    if (!one.valid) continue;
                    int otherSeeds = -1, otherLeeches = -1;
                    for (int j=0; j<kPublicTrackerCount; ++j) {
                        if (i == j || !observations[j].valid) continue;
                        otherSeeds = std::max(otherSeeds, observations[j].seeders);
                        otherLeeches = std::max(otherLeeches, observations[j].leechers);
                    }
                    const bool comparable = (one.seeders >= 0 && otherSeeds >= 0)
                                         || (one.leechers >= 0 && otherLeeches >= 0);
                    if (comparable) {
                        ++trackerStats_[i].comparedOthers;
                        if ((otherSeeds >= 0 && one.seeders > otherSeeds)
                            || (otherLeeches >= 0 && one.leechers > otherLeeches))
                            ++trackerStats_[i].uniqueHigher;
                    }
                }
            }
            AnnounceResult best;
            {
                QMutexLocker locker(&state->mutex);
                best = state->best;
            }
            QMetaObject::invokeMethod(
                this,
                [this, infoHash, best, observations = state->observations]() {
                    onScrapeFinished(infoHash, best.success, best.seeders, best.leechers, best.completed, observations);
                },
                Qt::QueuedConnection);
        });
    }
}

void SwarmScraper::onScrapeFinished(const QString& infoHash, bool success, int seeders, int leechers, int completed,
                                  std::shared_ptr<const TrackerObservations> observations)
{
    if (stopping_.load())
        return;

    // All merging happens on the Qt thread. Poll the shared future without
    // blocking the GUI. librats resolves subscribers on completion or deadline,
    // and destruction of the DHT client breaks any outstanding promises.
    // Disabling the feature must not keep the tracker result waiting for DHT.
    if (!bep33Enabled_ && dhtPending_.remove(infoHash)) ++bep33Stats_.disabledDiscarded;
    auto it = dhtPending_.find(infoHash);
    if (it != dhtPending_.end()) {
        if (it->future.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
            try {
                const auto counts = it->future.get();
                bep33Stats_.observe(static_cast<quint64>(counts.responses), counts.seeders, counts.leechers);
                if (common::metadataDetailEnabled())
                    qInfo() << "BEP33:" << infoHash << "responses" << counts.responses
                            << "seeders" << counts.seeders << "leechers" << counts.leechers;
                if (observations && bep33Enabled_ && counts.responses > 0) {
                    QMutexLocker lock(&trackerStatsMutex_);
                    for (int i=0; i<kPublicTrackerCount; ++i) {
                        const auto& one = (*observations)[i];
                        if (!one.valid) continue;
                        const bool comparable = (counts.seeders >= 0 && one.seeders >= 0)
                                             || (counts.leechers >= 0 && one.leechers >= 0);
                        if (!comparable) continue;
                        ++trackerStats_[i].comparedBep33;
                        if ((counts.seeders >= 0 && one.seeders > counts.seeders)
                            || (counts.leechers >= 0 && one.leechers > counts.leechers))
                            ++trackerStats_[i].higherBep33;
                    }
                }
                if (bep33Enabled_ && (counts.seeders >= 0 || counts.leechers >= 0)) {
                    if (!success) {
                        seeders = leechers = completed = -1;
                    }
                    seeders = std::max(seeders, counts.seeders);
                    leechers = std::max(leechers, counts.leechers);
                    success = true;
                }
            } catch (const std::future_error&) {
                ++bep33Stats_.futureError;
                if (common::metadataDetailEnabled()) qInfo() << "BEP33: lookup ended without result" << infoHash;
            }
        } else {
            QTimer::singleShot(200, this, [this, infoHash, success, seeders, leechers, completed, observations] {
                onScrapeFinished(infoHash, success, seeders, leechers, completed, observations);
            });
            return;
        }
        dhtPending_.erase(it);
    }

    const QStringList next = queue_.finish(infoHash, success);

    if (success) {
        emit scraped(infoHash, seeders, leechers, completed);
    }
    emit finished(infoHash, success && (seeders >= 0 || leechers >= 0 || completed >= 0));

    if (!stopping_.load()) {
        for (const QString& hash : next) {
            startScrape(hash);
        }
    }
}

} // namespace rats::net
