#include "net/crawler.h"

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

Crawler::~Crawler() { stop(); }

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
        return [this, source](const librats::InfoHash& hash, const librats::Address& endpoint) {
            const std::array<uint8_t, 20> infoHash = hash;
            const auto ip = endpoint.ip.to_string();
            const auto port = endpoint.port;
            QMetaObject::invokeMethod(this, [this, source, infoHash, ip, port] {
                onDiscovery(source, infoHash, ip, port);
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
    running_ = true;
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
            << "metadataTimeoutSecs" << metadataTimeoutSecs_ << "metadataConcurrency" << metadataConcurrency_;
    return true;
}

void Crawler::clearQueue(Source source)
{
    for (const auto& request : queues_[source]) pendingHashes_.erase(request.infoHash);
    stats_[source].discarded += queues_[source].size();
    queues_[source].clear();
}

void Crawler::stop()
{
    if (!running_) return;
    running_ = false;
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
    // In-flight operations complete normally; the transport drains them at shutdown.
    emit statusChanged("Stopped");
    qInfo() << "DHT crawler stopped. Total discovered:" << discoveredCount_;
}

bool Crawler::isRunning() const { return running_; }

void Crawler::setWalkInterval(int intervalMs)
{
    walkIntervalMs_ = intervalMs;
    if (running_) walkTimer_->setInterval(intervalMs);
}

void Crawler::setMetadataLimits(int timeoutSecs, int concurrency)
{
    timeoutSecs = qBound(common::kMinMetadataTimeoutSecs, timeoutSecs, common::kMaxMetadataTimeoutSecs);
    concurrency = qBound(common::kMinMetadataConcurrency, concurrency, common::kMaxMetadataConcurrency);
    if (metadataTimeoutSecs_ == timeoutSecs && metadataConcurrency_ == concurrency) return;
    metadataTimeoutSecs_ = timeoutSecs;
    metadataConcurrency_ = concurrency;
    // The existing 100 ms queue timer applies the new limit. In-flight
    // operations keep their original deadline and are never cancelled here.
    qInfo() << "Crawler metadata limits:" << "timeoutSecs" << metadataTimeoutSecs_
            << "concurrency" << metadataConcurrency_ << "active" << activeFetches_;
}

void Crawler::setKnownHashFilter(KnownHashFilter filter) { knownHashFilter_ = std::move(filter); }

void Crawler::setSourceEnabled(Source source, bool enabled)
{
    if (enabled_[source] == enabled) return;
    enabled_[source] = enabled;
    if (!enabled) clearQueue(source);
    if (running_) syncDiscoveryCallbacks();
}

void Crawler::setAnnounceEnabled(bool enabled) { setSourceEnabled(Announce, enabled); }
void Crawler::setGetPeersEnabled(bool enabled) { setSourceEnabled(GetPeers, enabled); }
void Crawler::setBep51Enabled(bool enabled) { setSourceEnabled(Sample, enabled); }

void Crawler::onSpiderWalk()
{
#ifdef RATS_SEARCH_FEATURES
    if (!running_) return;
    if (auto* bt = bittorrent()) {
        bt->spider_walk(enabled_[Sample] && queues_[Sample].size() < MAX_SAMPLE_QUEUE / 2,
                        enabled_[Announce] || enabled_[GetPeers]);
    }
#endif
}

void Crawler::onIgnoreToggle()
{
    if (running_ && statsTimer_.isValid() && statsTimer_.elapsed() >= 60000) {
        statsTimer_.restart();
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
        auto request = std::move(queues_[chosen].front());
        queues_[chosen].pop_front();
        if (knownHashFilter_ && knownHashFilter_(request.infoHash)) {
            pendingHashes_.erase(request.infoHash);
            ++stats_[chosen].dequeueSkipped;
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
    if (source != GetPeers && port == 0) return;
    QString hashHex;
    for (uint8_t byte : infoHash) hashHex += QString("%1").arg(byte, 2, 16, QChar('0'));
    auto& s = stats_[source];
    ++s.received;
    if (observed_.size() >= MAX_RECENT_HASHES && !observed_.count(hashHex)) {
        observed_.clear();
        ++observationEpoch_;
    }
    observed_[hashHex] |= 1u << source;

    const size_t limit = source == Announce ? MAX_ANNOUNCE_QUEUE :
                         source == GetPeers ? MAX_GET_PEERS_QUEUE : MAX_SAMPLE_QUEUE;
    if (queues_[source].size() >= limit || recentHashes_.count(hashHex)) { ++s.skipped; return; }
    const auto now = std::chrono::steady_clock::now();
    if (auto it = retryAfter_.find(hashHex); it != retryAfter_.end()) {
        if (now < it->second) { ++s.skipped; return; }
        retryAfter_.erase(it);
    }

    // An announce with a real peer can upgrade a waiting indirect request.
    // In-flight requests must not be duplicated.
    if (pendingHashes_.count(hashHex)) {
        bool upgraded = false;
        if (source == Announce) {
            for (const auto other : {GetPeers, Sample}) {
                auto& q = queues_[other];
                for (auto it = q.begin(); it != q.end(); ++it) {
                    if (it->infoHash != hashHex) continue;
                    q.erase(it);
                    ++stats_[other].discarded;
                    upgraded = true;
                    break;
                }
                if (upgraded) break;
            }
        }
        if (!upgraded) { ++s.skipped; return; }
    } else {
        if (knownHashFilter_ && knownHashFilter_(hashHex)) { ++s.skipped; return; }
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
    queues_[source].push_back(std::move(request));
    ++s.queued;
}

void Crawler::fetchMetadata(const MetadataRequest& request)
{
#ifdef RATS_SEARCH_FEATURES
    auto* bt = bittorrent();
    if (!bt) { pendingHashes_.erase(request.infoHash); return; }
    const Source source = request.source;
    const int timeoutMs = metadataTimeoutSecs_ * 1000;
    ++activeFetches_;
    ++stats_[source].active;
    ++stats_[source].started;
    const auto startedAt = std::chrono::steady_clock::now();
    const auto waitMs = std::chrono::duration_cast<std::chrono::milliseconds>(startedAt - request.queuedAt).count();
    const auto hash = request.infoHash;
    const QString peerIp = source == Announce ? request.ip : QString{};
    const uint16_t peerPort = source == Announce ? request.port : 0;
    if (bep33Enabled_) transport_->prepareDhtCounts(hash);

    auto onResult = [this, hash, peerIp, peerPort, source, startedAt, waitMs](
        const librats::bittorrent::TorrentInfo& info, bool success, const std::string& error) {
        const bool ok = success && info.is_valid();
        const auto fetchMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startedAt).count();
        qInfo() << "Crawler metadata result" << sourceName(source) << hash
                << (ok ? "ok" : "failed") << "waitMs" << static_cast<qint64>(waitMs)
                << "fetchMs" << static_cast<qint64>(fetchMs);
        if (!ok) qInfo() << "Failed to get metadata for" << hash << ":" << QString::fromStdString(error);
        const domain::Torrent torrent = ok ? toDomainTorrent(hash, info, peerIp, int(peerPort)) : domain::Torrent{};
        QMetaObject::invokeMethod(this, [this, source, hash, ok, torrent] {
            --activeFetches_;
            --stats_[source].active;
            pendingHashes_.erase(hash);
            if (ok) {
                ++stats_[source].ok;
                if (recentHashes_.insert(hash).second) recentOrder_.push_back(hash);
                if (recentOrder_.size() > MAX_RECENT_HASHES) {
                    recentHashes_.erase(recentOrder_.front());
                    recentOrder_.pop_front();
                }
                if (running_) onMetadataReceived(torrent);
            } else {
                ++stats_[source].failed;
                const auto now = std::chrono::steady_clock::now();
                if (retryAfter_.size() >= MAX_RECENT_HASHES) {
                    for (auto it = retryAfter_.begin(); it != retryAfter_.end();) {
                        if (it->second <= now) it = retryAfter_.erase(it); else ++it;
                    }
                    if (retryAfter_.size() >= MAX_RECENT_HASHES) retryAfter_.erase(retryAfter_.begin());
                }
                retryAfter_[hash] = now + std::chrono::seconds(120);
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
    qWarning() << "BitTorrent features not enabled";
#endif
}

void Crawler::onMetadataReceived(const rats::domain::Torrent& torrent)
{
    ++discoveredCount_;
    qInfo() << "Discovered torrent metadata:" << torrent.name << "(" << torrent.hash << ")";
    emit discovered(torrent);
}
} // namespace rats::net
