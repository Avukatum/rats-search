#include "net/crawler.h"
#include "common/logging.h"

#include "net/librats_convert.h"
#include "net/p2p_transport.h"

// librats' EventBus exposes a method named emit(), which collides with Qt's
// `emit` keyword macro. Neutralise the macro across all librats includes, then
// restore it so the crawler's own `emit signal` statements keep working.
#pragma push_macro("emit")
#pragma push_macro("slots")
#pragma push_macro("signals")
#undef emit
#undef slots
#undef signals
#ifdef RATS_SEARCH_FEATURES
#include "librats/bittorrent/torrent_info.h"
#include "librats/core/address.h"
#include "librats/dht/dht.h"
#include "librats/subsystems/bittorrent.h"
#endif
#pragma pop_macro("signals")
#pragma pop_macro("slots")
#pragma pop_macro("emit")

#include <QDebug>
#include <QVector>
#include <QStringList>
#include <iterator>

namespace rats::net {

Crawler::Crawler(P2PTransport* transport, QObject* parent)
    : QObject(parent), transport_(transport)
{
    walkTimer_ = new QTimer(this);
    ignoreTimer_ = new QTimer(this);
    metadataQueueTimer_ = new QTimer(this);
    connect(walkTimer_, &QTimer::timeout, this, &Crawler::onSpiderWalk);
    connect(ignoreTimer_, &QTimer::timeout, this, &Crawler::onIgnoreToggle);
    connect(metadataQueueTimer_, &QTimer::timeout, this, &Crawler::processMetadataQueue);
}

Crawler::~Crawler() { stop(); reportMetadataResults(); }

const char* Crawler::sourceName(Source source)
{
    switch (source) {
    case Announce: return "announce";
    case GetPeers: return "get_peers";
    case Sample: return "BEP51";
    default: return "unknown";
    }
}

librats::Bittorrent* Crawler::bittorrent() const
{
    return transport_ ? transport_->bittorrent() : nullptr;
}

void Crawler::syncDiscoveryCallbacks()
{
#ifdef RATS_SEARCH_FEATURES
    auto* bt = bittorrent();
    if (!bt) return;
    auto callback = [this](Source source) -> librats::SpiderAnnounceCallback {
        if (!running_ || !enabled_[source]) return {};
        return [this, source, runEpoch = runEpoch_](const librats::InfoHash& hash, const librats::Address& endpoint) {
            const std::array<uint8_t, 20> infoHash = hash;
            const auto ip = endpoint.ip.to_string();
            const auto port = endpoint.port;
            QMetaObject::invokeMethod(this, [this, source, infoHash, ip, port, runEpoch] {
                if (running_ && runEpoch == runEpoch_) onDiscovery(source, infoHash, ip, port);
            }, Qt::QueuedConnection);
        };
    };
    bt->set_spider_announce_callback(callback(Announce));
    bt->set_spider_get_peers_callback(callback(GetPeers));
    bt->set_spider_sample_callback(callback(Sample));
#endif
}

bool Crawler::start()
{
    if (running_) return true;
    if (!transport_ || !transport_->isRunning() || !bittorrent() || !transport_->isDhtRunning()) {
        qWarning() << "Crawler: transport or DHT unavailable";
        return false;
    }
    if (!enabled_[Announce] && !enabled_[GetPeers] && !enabled_[Sample]) return false;
    if (appliedSpiderPoolSize_ != spiderPoolSize_) applySpiderPoolCapacity();
    running_ = true;
    ++runEpoch_;
    indexRateClock_.start();
    indexRate_.start();
    if (!metadataReportClock_.isValid()) metadataReportClock_.start();
    loadTimer_.start();
    lastLoadNs_ = 0;
    beginMode();
#ifdef RATS_SEARCH_FEATURES
    auto* bt = bittorrent();
    bt->set_spider_ignore(false);
    syncDiscoveryCallbacks();
    bt->set_spider_mode(true);
#endif
    statsTimer_.start();
    walkTimer_->start(walkIntervalMs_);
    ignoreTimer_->start(DEFAULT_IGNORE_INTERVAL_MS);
    metadataQueueTimer_->start(METADATA_QUEUE_INTERVAL_MS);
    emit statusChanged("Active");
    qInfo() << "DHT crawler started successfully; announce" << enabled_[Announce]
            << "get_peers" << enabled_[GetPeers] << "BEP51" << enabled_[Sample]
            << "metadataGetPeersTimeoutSecs" << metadataGetPeersTimeoutSecs_
            << "metadataAnnounceSampleTimeoutSecs" << metadataAnnounceSampleTimeoutSecs_ << "metadataConcurrency" << metadataConcurrency_;
    return true;
}

void Crawler::clearQueue(Source source)
{
    accountLoad();
    for (const auto& request : queues_[source]) pendingHashes_.erase(request.infoHash);
    stats_[source].discarded += queues_[source].size();
    diagnostics_[source][QueueCleared] += queues_[source].size();
    queues_[source].clear();
}

void Crawler::stop()
{
    if (!running_) return;
    accountLoad();
    running_ = false;
    indexRate_.stop();
    indexRateClock_.invalidate();
    walkTimer_->stop();
    ignoreTimer_->stop();
    metadataQueueTimer_->stop();
#ifdef RATS_SEARCH_FEATURES
    if (auto* bt = bittorrent()) {
        bt->set_spider_mode(false);
        bt->set_spider_ignore(false);
        syncDiscoveryCallbacks();
    }
#endif
    for (int i = 0; i < SourceCount; ++i) clearQueue(static_cast<Source>(i));
    reportDiagnostics(); // partial final window; in-flight completions keep their existing result logs
    modeOpen_ = false;
    // In-flight operations complete normally; the transport drains them at shutdown.
    emit statusChanged("Stopped");
    qInfo() << "DHT crawler stopped. Total discovered:" << discoveredCount_;
}

bool Crawler::isRunning() const { return running_; }

std::optional<common::IndexRateWindow::Sample> Crawler::recentIndexRate()
{
    if (!running_) return std::nullopt;
    return indexRate_.sample(indexRateClock_.elapsed());
}

void Crawler::setWalkInterval(int intervalMs)
{
    walkIntervalMs_ = intervalMs;
    if (running_) walkTimer_->setInterval(intervalMs);
}

void Crawler::setMetadataLimits(int timeoutSecs, int concurrency)
{
    setDiscoveryMode(timeoutSecs, concurrency, metadataQueueSize_,
        enabled_[Announce], enabled_[GetPeers], enabled_[Sample]);
}

void Crawler::setDiscoveryMode(int timeoutSecs, int concurrency, int queueSize,
                               bool announce, bool getPeers, bool sample)
{
    setDiscoveryMode(timeoutSecs, concurrency, queueSize, announce, getPeers, sample, spiderPoolSize_);
}

void Crawler::applySpiderPoolCapacity()
{
#ifdef RATS_SEARCH_FEATURES
    if (transport_ && transport_->setSpiderPoolCapacity(spiderPoolSize_)) {
        appliedSpiderPoolSize_ = spiderPoolSize_;
    } else {
        appliedSpiderPoolSize_ = 0; // not acknowledged by all live DHT families
        qWarning() << "Crawler spider pool capacity not applied:" << spiderPoolSize_;
    }
#endif
}

void Crawler::setDiscoveryMode(int timeoutSecs, int concurrency, int queueSize,
                               bool announce, bool getPeers, bool sample, int poolSize)
{
    setDiscoveryMode(timeoutSecs, timeoutSecs, concurrency, queueSize, announce, getPeers, sample, poolSize);
}

void Crawler::setDiscoveryMode(int getPeersTimeoutSecs, int announceSampleTimeoutSecs, int concurrency, int queueSize,
                               bool announce, bool getPeers, bool sample, int poolSize)
{
    getPeersTimeoutSecs = qBound(common::kMinMetadataTimeoutSecs, getPeersTimeoutSecs, common::kMaxMetadataTimeoutSecs);
    announceSampleTimeoutSecs = qBound(common::kMinMetadataTimeoutSecs, announceSampleTimeoutSecs, common::kMaxMetadataTimeoutSecs);
    concurrency = qBound(common::kMinMetadataConcurrency, concurrency, common::kMaxMetadataConcurrency);
    queueSize = qBound(common::kMinMetadataQueueSize, queueSize, common::kMaxMetadataQueueSize);
    poolSize = qBound(common::kMinSpiderPoolSize, poolSize, common::kMaxSpiderPoolSize);
    const std::array<bool, SourceCount> next{{announce, getPeers, sample}};
    const bool poolNeedsApply = transport_ && transport_->isDhtRunning() &&
        appliedSpiderPoolSize_ != poolSize;
    if (metadataGetPeersTimeoutSecs_ == getPeersTimeoutSecs && metadataAnnounceSampleTimeoutSecs_ == announceSampleTimeoutSecs &&
        metadataConcurrency_ == concurrency &&
        metadataQueueSize_ == queueSize && enabled_ == next &&
        spiderPoolSize_ == poolSize && !poolNeedsApply) return;
    accountLoad();
    if (modeOpen_) reportDiagnostics(true);
    metadataGetPeersTimeoutSecs_ = getPeersTimeoutSecs;
    metadataAnnounceSampleTimeoutSecs_ = announceSampleTimeoutSecs;
    metadataConcurrency_ = concurrency;
    metadataQueueSize_ = queueSize;
    spiderPoolSize_ = poolSize;
    if (poolNeedsApply) applySpiderPoolCapacity();
    const auto previous = enabled_;
    enabled_ = next;
    if (running_) beginMode();
    for (int i = 0; i < SourceCount; ++i)
        if (previous[i] && !enabled_[i]) clearQueue(static_cast<Source>(i));
    if (running_ && previous != enabled_) syncDiscoveryCallbacks();
    // Existing jobs keep their deadlines. Shrinking a queue drains naturally;
    // admission refuses new work until it is below the new capacity.
    qInfo() << "Crawler metadata limits:" << "getPeersTimeoutSecs" << metadataGetPeersTimeoutSecs_
            << "announceSampleTimeoutSecs" << metadataAnnounceSampleTimeoutSecs_
            << "concurrency" << metadataConcurrency_ << "active" << activeFetches_
            << "queueSize" << metadataQueueSize_ << "spiderPoolConfigured" << spiderPoolSize_
            << "spiderPoolApplied" << appliedSpiderPoolSize_;
}

void Crawler::beginMode()
{
    ++modeEpoch_;
    modeOpen_ = true;
    modeBaseline_ = diagnostics_;
    modeLoad_ = load_;
    modeUnique_.reset();
    modeCarryOk_.fill(0);
    modeCarryFailed_.fill(0);
    qInfo() << "Crawler mode begin epoch=" << modeEpoch_
            << "getPeersTimeoutSecs=" << metadataGetPeersTimeoutSecs_
            << "announceSampleTimeoutSecs=" << metadataAnnounceSampleTimeoutSecs_ << "concurrency=" << metadataConcurrency_
            << "queueSize=" << metadataQueueSize_ << "samplePause=" << common::samplePauseThreshold(metadataQueueSize_)
            << "spiderPoolConfigured=" << spiderPoolSize_ << "spiderPoolApplied=" << appliedSpiderPoolSize_
            << "announce=" << enabled_[Announce] << "get_peers=" << enabled_[GetPeers]
            << "BEP51=" << enabled_[Sample]
            << "carryActive=" << activeFetches_
            << "carryWaitingAnnounce=" << queues_[Announce].size()
            << "carryWaitingGetPeers=" << queues_[GetPeers].size()
            << "carryWaitingBEP51=" << queues_[Sample].size();
}

void Crawler::setKnownHashFilter(KnownHashFilter filter) { knownHashFilter_ = std::move(filter); }

void Crawler::setSourceEnabled(Source source, bool enabled)
{
    auto next = enabled_;
    next[source] = enabled;
    setDiscoveryMode(metadataGetPeersTimeoutSecs_, metadataAnnounceSampleTimeoutSecs_, metadataConcurrency_, metadataQueueSize_,
        next[Announce], next[GetPeers], next[Sample], spiderPoolSize_);
}

void Crawler::setAnnounceEnabled(bool enabled) { setSourceEnabled(Announce, enabled); }
void Crawler::setGetPeersEnabled(bool enabled) { setSourceEnabled(GetPeers, enabled); }
void Crawler::setBep51Enabled(bool enabled) { setSourceEnabled(Sample, enabled); }

void Crawler::onSpiderWalk()
{
#ifdef RATS_SEARCH_FEATURES
    if (!running_) return;
    if (auto* bt = bittorrent()) {
        bt->spider_walk(enabled_[Sample] && queues_[Sample].size() < size_t(common::samplePauseThreshold(metadataQueueSize_)),
                        enabled_[Announce] || enabled_[GetPeers]);
    }
#endif
}

size_t Crawler::queueLimit(Source) const
{
    return size_t(metadataQueueSize_);
}

void Crawler::observeUnique(const QString& hash, Source source, int group)
{
    minuteUnique_.record(hash, source, group);
    hourUnique_.record(hash, source, group);
    sessionUnique_.record(hash, source, group);
    if (modeOpen_) modeUnique_.record(hash, source, group);
}

void Crawler::accountLoad()
{
    if (!running_ || !loadTimer_.isValid()) return;
    const qint64 now = loadTimer_.nsecsElapsed();
    const quint64 elapsed = quint64(qMax(qint64(0), now - lastLoadNs_));
    lastLoadNs_ = now;
    std::array<int, 3> active{}, waiting{}, limits{};
    for (int i = 0; i < SourceCount; ++i) {
        active[i] = stats_[i].active;
        waiting[i] = int(queues_[i].size());
        limits[i] = int(queueLimit(static_cast<Source>(i)));
    }
    load_.add(elapsed, activeFetches_, metadataConcurrency_, active, waiting, limits,
              enabled_[Sample] && queues_[Sample].size() >= size_t(common::samplePauseThreshold(metadataQueueSize_)));
}

void Crawler::reportMetadataResults()
{
    if (!metadataReportClock_.isValid()) return;
    const auto span = metadataReportClock_.restart();
    static const char* reasons[] = {"ok","timeout","shutdown","notRunning","invalidHash",
                                    "alreadyActive","cancelled","verification","activeEnded","other"};
    for (const auto& entry : metadataResults_) {
        const auto& [source, timeoutMs, bucket, reason] = entry.first;
        const auto& s = entry.second;
        qInfo().noquote() << "Crawler metadata aggregate" << "spanMs=" << span
            << "epochAtReport=" << modeEpoch_ << "source=" << sourceName(static_cast<Source>(source))
            << "timeoutMs=" << timeoutMs << "attemptBucket=" << bucket+1 << "reason=" << reasons[reason]
            << "count=" << s.count << "waitSumMs=" << s.waitMs << "fetchSumMs=" << s.fetchMs
            << "fetchMaxMs=" << s.maxFetchMs << "le1s=" << s.latency[0] << "le5s=" << s.latency[1]
            << "le10s=" << s.latency[2] << "le20s=" << s.latency[3]
            << "le60s=" << s.latency[4] << "gt60s=" << s.latency[5];
    }
    metadataResults_.clear();
}

void Crawler::reportDiagnostics(bool modeOnly)
{
    reportMetadataResults();
    accountLoad();
    static constexpr const char* names[] = {
        "received", "queued", "started", "ok", "failed", "indexed", "indexExisting", "indexFiltered", "indexError",
        "invalidEndpoint", "alreadyIndexed", "recentSuccess", "alreadyQueued", "alreadyActive", "cooldown",
        "queueFull", "fullRecent", "fullPending", "fullCooldown", "fullCandidate", "fullSampleKnown", "fullSampleNotFound",
        "dequeueKnown", "queueCleared", "upgradedOut", "noTransport"
    };
    static_assert(sizeof(names) / sizeof(names[0]) == DiagnosticCount, "diagnostic names must match");
    const auto report = [&](const char* scope, const Counters& baseline,
                            const common::CrawlerUniqueWindow& unique, const common::CrawlerLoad& before) {
        const auto ms = [](quint64 ns) { return ns / 1000000; };
        const QString scopeLabel = QLatin1String(scope) == QLatin1String("mode")
            ? QStringLiteral("mode epoch=%1").arg(modeEpoch_) : QString::fromLatin1(scope);
        const quint64 span = load_.elapsed - before.elapsed;
        for (int i = 0; i <= SourceCount; ++i) {
            const char* name = i == SourceCount ? "all" : sourceName(static_cast<Source>(i));
            QStringList fields;
            for (int j = 0; j < DiagnosticCount; ++j) {
                quint64 n = 0;
                for (int k = 0; k < SourceCount; ++k)
                    if (i == SourceCount || i == k) n += diagnostics_[k][j] - baseline[k][j];
                fields << QString::fromLatin1(names[j]) + "=" + QString::number(n);
            }
            qInfo().noquote() << "Crawler admission" << scopeLabel << name << "spanMs=" << ms(span)
                << fields.join(QLatin1Char(' ')) << "unique=" << unique.count(0, i)
                << "uniqueQueued=" << unique.count(1, i) << "uniqueFullCandidate=" << unique.count(2, i)
                << "uniqueCapped=" << unique.capped();
            if (i < SourceCount) {
                qInfo().noquote() << "Crawler queue load" << scopeLabel << name << "spanMs=" << ms(span)
                    << "busySlotMs=" << ms(load_.sourceBusy[i] - before.sourceBusy[i])
                    << "waitingItemMs=" << ms(load_.waitingArea[i] - before.waitingArea[i])
                    << "nonemptyMs=" << ms(load_.nonempty[i] - before.nonempty[i])
                    << "queueFullMs=" << ms(load_.queueFull[i] - before.queueFull[i])
                    << "queueLimit=" << queueLimit(static_cast<Source>(i));
            }
        }
        const quint64 busy = load_.busy - before.busy, capacity = load_.capacity - before.capacity;
        qInfo().noquote() << "Crawler slot load" << scopeLabel << "spanMs=" << ms(span)
            << "busySlotMs=" << ms(busy) << "capacitySlotMs=" << ms(capacity)
            << "avgActive=" << (span ? double(busy) / double(span) : 0.0)
            << "utilizationPct=" << (capacity ? 100.0 * double(busy) / double(capacity) : 0.0)
            << "fullMs=" << ms(load_.full - before.full) << "idleMs=" << ms(load_.idle - before.idle)
            << "overLimitMs=" << ms(load_.over - before.over)
            << "bep51PausedMs=" << ms(load_.bep51Paused - before.bep51Paused)
            << "currentLimit=" << metadataConcurrency_ << "currentGetPeersTimeoutSecs=" << metadataGetPeersTimeoutSecs_
             << "currentAnnounceSampleTimeoutSecs=" << metadataAnnounceSampleTimeoutSecs_;
    };
    if (modeOpen_) {
        qInfo() << "Crawler mode report epoch=" << modeEpoch_ << "final=" << (modeOnly || !running_);
        report("mode", modeBaseline_, modeUnique_, modeLoad_);
        for (int i = 0; i < SourceCount; ++i)
            qInfo() << "Crawler mode carry epoch=" << modeEpoch_ << sourceName(static_cast<Source>(i))
                    << "ok=" << modeCarryOk_[i] << "failed=" << modeCarryFailed_[i];
    }
    if (modeOnly) return;
    retryHistory_.prune(std::chrono::steady_clock::now());
    qInfo() << "Crawler retry history" << "size=" << retryHistory_.size()
            << "expired=" << retryHistory_.expired() << "evicted=" << retryHistory_.evicted()
            << "active=" << activeFetches_ << "pending=" << pendingHashes_.size()
            << "policy=2/5/15/90min";
    for (int i = 0; i < SourceCount; ++i) {
        for (unsigned j = 0; j < retryStats_[i].size(); ++j) {
            const auto& r = retryStats_[i][j];
            qInfo() << "Crawler retry stats" << sourceName(static_cast<Source>(i))
                    << "attempt=" << j+1 << "started=" << r.started << "ok=" << r.ok
                    << "failed=" << r.failed << "cancelled=" << r.cancelled
                    << "fetchMs=" << r.fetchMs << "failedMs=" << r.failedMs;
        }
    }
    report("minute", minuteBaseline_, minuteUnique_, minuteLoad_);
    report("hour", hourBaseline_, hourUnique_, hourLoad_);
    report("session", Counters{}, sessionUnique_, common::CrawlerLoad{});
    minuteBaseline_ = diagnostics_;
    minuteLoad_ = load_;
    minuteUnique_.reset();
    overflowSamples_.fill(0);
    if (load_.elapsed - hourLoad_.elapsed >= quint64(3600) * 1000000000) {
        hourBaseline_ = diagnostics_;
        hourLoad_ = load_;
        hourUnique_.reset();
    }
}

void Crawler::recordIndexResult(int source, bool success, bool alreadyExists, bool filtered)
{
    if (source < 0 || source >= SourceCount) return;
    if (running_) indexRate_.record(indexRateClock_.elapsed(), source, success, alreadyExists, filtered);
    count(static_cast<Source>(source), success ? (alreadyExists ? IndexExisting : Indexed)
                                               : (filtered ? IndexFiltered : IndexError));
}

void Crawler::onIgnoreToggle()
{
    if (running_) indexRate_.prune(indexRateClock_.elapsed());
    if (running_ && statsTimer_.isValid() && statsTimer_.elapsed() >= 60000) {
        statsTimer_.restart();
        reportDiagnostics();
        for (int i = 0; i < SourceCount; ++i) {
            const auto& s = stats_[i];
            qInfo() << "Crawler stats:" << sourceName(static_cast<Source>(i))
                    << "received" << s.received << "queued" << s.queued
                    << "skipped" << s.skipped << "dequeueSkipped" << s.dequeueSkipped
                    << "discarded" << s.discarded << "waiting" << queues_[i].size()
                    << "active" << s.active << "started" << s.started
                    << "ok" << s.ok << "failed" << s.failed;
        }
        std::array<quint64, 8> masks{};
        for (const auto& entry : observed_) ++masks[entry.second];
        qInfo() << "Crawler discovery epoch" << observationEpoch_ << "unique" << observed_.size()
                << "announceOnly" << masks[1] << "getPeersOnly" << masks[2]
                << "announceGetPeers" << masks[3] << "sampleOnly" << masks[4]
                << "announceSample" << masks[5] << "getPeersSample" << masks[6]
                << "all" << masks[7];
#ifdef RATS_SEARCH_FEATURES
        if (auto* bt = bittorrent())
            qInfo() << "Crawler DHT:" << "routing" << transport_->dhtNodeCount()
                    << "spiderPool" << bt->spider_pool_size()
                     << "spiderPoolConfigured" << spiderPoolSize_ << "spiderPoolApplied" << appliedSpiderPoolSize_
                    << "visitedEpoch" << bt->spider_visited_count();
#endif
    }
#ifdef RATS_SEARCH_FEATURES
    if (auto* bt = bittorrent(); bt && bt->is_spider_mode()) {
        const bool passive = enabled_[Announce] || enabled_[GetPeers];
        bt->set_spider_ignore(passive && !bt->is_spider_ignoring());
    }
#endif
}

void Crawler::processMetadataQueue()
{
    if (!running_) return;
    while (activeFetches_ < metadataConcurrency_) {
        std::array<bool, SourceCount> waiting{};
        std::array<int, SourceCount> active{};
        for (int i = 0; i < SourceCount; ++i) {
            waiting[i] = enabled_[i] && !queues_[i].empty();
            active[i] = stats_[i].active;
        }
        const int chosen = common::chooseMetadataSource(metadataConcurrency_, waiting, active, nextSmallSource_);
        if (chosen < 0) break;
        accountLoad();
        auto request = std::move(queues_[chosen].front());
        queues_[chosen].pop_front();
        if (knownHashFilter_ && knownHashFilter_(request.infoHash)) {
            pendingHashes_.erase(request.infoHash);
            ++stats_[chosen].dequeueSkipped;
            count(static_cast<Source>(chosen), DequeueKnown);
            continue;
        }
        nextSmallSource_ = (chosen + 1) % SourceCount;
        fetchMetadata(request);
    }
}

void Crawler::onDiscovery(Source source, const std::array<uint8_t, 20>& infoHash,
                          const std::string& ip, uint16_t port)
{
    if (!running_ || !enabled_[source]) return;
    if (source != GetPeers && port == 0) { count(source, InvalidEndpoint); return; }
    QString hashHex;
    for (uint8_t byte : infoHash) hashHex += QString("%1").arg(byte, 2, 16, QChar('0'));
    auto& s = stats_[source];
    ++s.received;
    count(source, Received);
    observeUnique(hashHex, source, 0);
    if (observed_.size() >= MAX_RECENT_HASHES && !observed_.count(hashHex)) {
        observed_.clear();
        ++observationEpoch_;
    }
    observed_[hashHex] |= 1u << source;

    const size_t limit = queueLimit(source);
    // Keep v13 admission order. For full queues, separately diagnose the
    // in-memory reasons and sample DB membership; never re-admit a rejected hash.
    if (queues_[source].size() >= limit) {
        ++s.skipped;
        count(source, QueueFull);
        if (recentHashes_.count(hashHex)) count(source, FullRecent);
        else if (pendingHashes_.count(hashHex)) count(source, FullPending);
        else if (retryHistory_.blocked(hashHex, std::chrono::steady_clock::now()))
            count(source, FullCooldown);
        else {
            count(source, FullCandidate);
            observeUnique(hashHex, source, 2);
            // Systematic event sample, max 32 extra exists() queries/source/report.
            // Not a random sample or exact count of missing unique DB entries.
            if (knownHashFilter_ && diagnostics_[source][FullCandidate] % 64 == 1
                && overflowSamples_[source] < 32) {
                ++overflowSamples_[source];
                count(source, knownHashFilter_(hashHex) ? FullSampleKnown : FullSampleNotFound);
            }
        }
        return;
    }
    if (recentHashes_.count(hashHex)) { ++s.skipped; count(source, RecentSuccess); return; }
    const auto now = std::chrono::steady_clock::now();
    if (retryHistory_.blocked(hashHex, now)) { ++s.skipped; count(source, Cooldown); return; }

    // An announce with a real peer can upgrade a waiting indirect request.
    // In-flight requests must not be duplicated.
    if (pendingHashes_.count(hashHex)) {
        bool upgraded = false;
        if (source == Announce) {
            for (const auto other : {GetPeers, Sample}) {
                auto& q = queues_[other];
                for (auto it = q.begin(); it != q.end(); ++it) {
                    if (it->infoHash != hashHex) continue;
                    accountLoad();
                    q.erase(it);
                    ++stats_[other].discarded;
                    count(other, UpgradedOut);
                    upgraded = true;
                    break;
                }
                if (upgraded) break;
            }
        }
        if (!upgraded) {
            ++s.skipped;
            count(source, activeHashes_.count(hashHex) ? AlreadyActive : AlreadyQueued);
            return;
        }
    } else {
        if (knownHashFilter_ && knownHashFilter_(hashHex)) { ++s.skipped; count(source, AlreadyIndexed); return; }
        pendingHashes_.insert(hashHex);
    }
    MetadataRequest request;
    request.infoHash = hashHex;
    request.source = source;
    if (source != GetPeers) {
        request.ip = QString::fromStdString(ip);
        request.port = port;
    }
    request.queuedAt = now;
    accountLoad();
    queues_[source].push_back(std::move(request));
    ++s.queued;
    count(source, Queued);
    observeUnique(hashHex, source, 1);
}

void Crawler::fetchMetadata(const MetadataRequest& request)
{
#ifdef RATS_SEARCH_FEATURES
    auto* bt = bittorrent();
    if (!bt) { pendingHashes_.erase(request.infoHash); count(request.source, NoTransport); return; }
    const Source source = request.source;
    static_assert(Announce == 0 && GetPeers == 1 && Sample == 2, "metadata source order");
    const int timeoutMs = common::metadataTimeoutForSource(source, metadataGetPeersTimeoutSecs_, metadataAnnounceSampleTimeoutSecs_) * 1000;
    accountLoad();
    ++activeFetches_;
    ++stats_[source].active;
    ++stats_[source].started;
    count(source, Started);
    activeHashes_.insert(request.infoHash);
    const auto startedAt = std::chrono::steady_clock::now();
    const quint64 startedEpoch = modeEpoch_;
    const quint64 runEpoch = runEpoch_;
    const auto waitMs = std::chrono::duration_cast<std::chrono::milliseconds>(startedAt - request.queuedAt).count();
    const auto hash = request.infoHash;
    const unsigned attempt = retryHistory_.failures(hash, startedAt) + 1;
    const unsigned retryBucket = attempt >= 6 ? 5 : attempt - 1;
    ++retryStats_[source][retryBucket].started;
    const QString peerIp = source == Announce ? request.ip : QString{};
    const uint16_t peerPort = source == Announce ? request.port : 0;
    if (bep33Enabled_) transport_->prepareDhtCounts(hash);

    auto onResult = [this, hash, peerIp, peerPort, source, startedAt, waitMs, startedEpoch, timeoutMs, attempt, retryBucket, runEpoch](
        const librats::bittorrent::TorrentInfo& info, bool success, const std::string& error) {
        const bool ok = success && info.is_valid();
        const auto fetchMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startedAt).count();
        const bool cancelled = !ok && (error == "shutting down" || error == "bittorrent not running" || error == "invalid info hash");
        const int reason = ok ? 0 : error == "metadata timeout" ? 1 :
            error == "shutting down" ? 2 : error == "bittorrent not running" ? 3 :
            error == "invalid info hash" ? 4 : error == "torrent already active" ? 5 :
            error == "metadata cancelled" ? 6 : error == "metadata verification retry limit" ? 7 :
            error == "active torrent ended without metadata" ? 8 : 9;
        if (common::metadataDetailEnabled()) {
            qInfo() << "Crawler metadata result" << sourceName(source) << hash
                    << (ok ? "ok" : "failed") << "waitMs" << static_cast<qint64>(waitMs)
                    << "fetchMs" << static_cast<qint64>(fetchMs) << "timeoutMs" << timeoutMs
                    << "attempt" << attempt << "startedEpoch" << startedEpoch;
            if (!ok) qInfo() << "Failed to get metadata for" << hash << ":" << QString::fromStdString(error);
        } else if (reason == 9) {
            qWarning() << "Crawler unexpected metadata failure:" << QString::fromStdString(error);
        }
        const domain::Torrent torrent = ok ? toDomainTorrent(hash, info, peerIp, int(peerPort)) : domain::Torrent{};
        QMetaObject::invokeMethod(this, [this, source, hash, ok, torrent, startedEpoch, retryBucket, fetchMs, cancelled, reason, timeoutMs, waitMs, runEpoch] {
            if (!metadataReportClock_.isValid()) metadataReportClock_.start();
            auto& aggregate = metadataResults_[{source, timeoutMs, retryBucket, reason}];
            ++aggregate.count;
            aggregate.waitMs += static_cast<quint64>(waitMs);
            aggregate.fetchMs += static_cast<quint64>(fetchMs);
            aggregate.maxFetchMs = qMax(aggregate.maxFetchMs, static_cast<quint64>(fetchMs));
            ++aggregate.latency[fetchMs <= 1000 ? 0 : fetchMs <= 5000 ? 1 :
                fetchMs <= 10000 ? 2 : fetchMs <= 20000 ? 3 : fetchMs <= 60000 ? 4 : 5];
            auto& retry = retryStats_[source][retryBucket];
            retry.fetchMs += static_cast<quint64>(fetchMs);
            if (ok) ++retry.ok;
            else if (cancelled) ++retry.cancelled;
            else { ++retry.failed; retry.failedMs += static_cast<quint64>(fetchMs); }
            accountLoad();
            if (modeOpen_ && startedEpoch != modeEpoch_) {
                ++(ok ? modeCarryOk_[source] : modeCarryFailed_[source]);
                if (common::metadataDetailEnabled()) qInfo() << "Crawler mode crossing" << sourceName(source) << hash
                        << "startedEpoch=" << startedEpoch << "completedEpoch=" << modeEpoch_
                        << "ok=" << ok;
            }
            --activeFetches_;
            --stats_[source].active;
            activeHashes_.erase(hash);
            pendingHashes_.erase(hash);
            const bool currentRun = running_ && runEpoch == runEpoch_;
            if (ok) {
                ++stats_[source].ok;
                count(source, Ok);
                if (!currentRun) return;
                retryHistory_.success(hash);
                if (recentHashes_.insert(hash).second) recentOrder_.push_back(hash);
                if (recentOrder_.size() > MAX_RECENT_HASHES) {
                    recentHashes_.erase(recentOrder_.front());
                    recentOrder_.pop_front();
                }
                onMetadataReceived(torrent, source);
            } else {
                ++stats_[source].failed;
                count(source, Failed);
                if (currentRun && !cancelled) retryHistory_.fail(hash, std::chrono::steady_clock::now());
            }
        }, Qt::QueuedConnection);
    };

    if (source == Announce) {
        bt->get_torrent_metadata_from_peer(hash.toStdString(), request.ip.toStdString(),
                                         request.port, onResult, timeoutMs);
    } else if (source == Sample) {
        bt->get_torrent_metadata_from_dht_node(hash.toStdString(),
            librats::Address(request.ip.toStdString(), request.port), onResult, timeoutMs);
    } else {
        bt->get_torrent_metadata(hash.toStdString(), onResult, timeoutMs);
    }
#else
    pendingHashes_.erase(request.infoHash);
    count(request.source, NoTransport);
    qWarning() << "BitTorrent features not enabled";
#endif
}

void Crawler::onMetadataReceived(const rats::domain::Torrent& torrent, Source source)
{
    ++discoveredCount_;
    if (common::metadataDetailEnabled()) qInfo() << "Discovered torrent metadata:" << torrent.name << "(" << torrent.hash << ")";
    emit discovered(torrent, static_cast<int>(source));
}
} // namespace rats::net
