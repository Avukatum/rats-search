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

namespace {
// v11 experiment: shorten only crawler metadata requests, not librats defaults.
constexpr int CRAWLER_METADATA_TIMEOUT_MS = 30000;
}

Crawler::Crawler(P2PTransport* transport, QObject* parent)
    : QObject(parent)
    , transport_(transport)
    , running_(false)
    , discoveredCount_(0)
    , activeFetches_(0)
    , walkIntervalMs_(DEFAULT_WALK_INTERVAL_MS)
{
    walkTimer_ = new QTimer(this);
    ignoreTimer_ = new QTimer(this);
    metadataQueueTimer_ = new QTimer(this);

    connect(walkTimer_, &QTimer::timeout, this, &Crawler::onSpiderWalk);
    connect(ignoreTimer_, &QTimer::timeout, this, &Crawler::onIgnoreToggle);
    connect(metadataQueueTimer_, &QTimer::timeout, this, &Crawler::processMetadataQueue);
}

Crawler::~Crawler()
{
    stop();
}

librats::Bittorrent* Crawler::bittorrent() const
{
    if (!transport_) {
        return nullptr;
    }
    return transport_->bittorrent();
}

bool Crawler::start()
{
    if (running_) {
        return true;
    }

    if (!transport_) {
        qWarning() << "Crawler: P2P transport not available";
        return false;
    }

    if (!transport_->isRunning()) {
        qWarning() << "Crawler: P2P transport is not running - start it first";
        return false;
    }

    librats::Bittorrent* bt = bittorrent();
    if (!bt) {
        qWarning() << "Crawler: BitTorrent subsystem not available from transport";
        return false;
    }

    if (!transport_->isDhtRunning()) {
        qWarning() << "Crawler: DHT is not running";
        return false;
    }

    qInfo() << "Starting DHT crawler...";

    try {
#ifdef RATS_SEARCH_FEATURES
        // Enable spider mode with an announce callback. The core delivers the
        // info-hash already decoded and the peer as a structured Address, so no
        // string parsing is needed. The callback fires on a librats worker
        // thread, so marshal it onto the Qt thread before touching our state.
        bt->set_spider_mode(true);

        bt->set_spider_announce_callback([this](const librats::InfoHash& info_hash, const librats::Address& peer) {
            std::array<uint8_t, 20> infoHash = info_hash;
            std::string ip = peer.ip.to_string();
            uint16_t port = peer.port;

            QMetaObject::invokeMethod(
                this, [this, infoHash, ip, port]() { onAnnounce(infoHash, ip, port); }, Qt::QueuedConnection);
        });

        qInfo() << "Spider mode enabled with announce callback";
#endif

        running_ = true;
        statsTimer_.start();

        walkTimer_->start(walkIntervalMs_);
        ignoreTimer_->start(DEFAULT_IGNORE_INTERVAL_MS);
        metadataQueueTimer_->start(METADATA_QUEUE_INTERVAL_MS);

        emit statusChanged("Active");

        qInfo() << "DHT crawler started successfully";
        qInfo() << "DHT nodes:" << transport_->dhtNodeCount();
        return true;
    } catch (const std::exception& e) {
        qWarning() << "Crawler: failed to start:" << e.what();
        return false;
    }
}

void Crawler::stop()
{
    if (!running_) {
        return;
    }

    qInfo() << "Stopping DHT crawler...";

    walkTimer_->stop();
    ignoreTimer_->stop();
    metadataQueueTimer_->stop();

#ifdef RATS_SEARCH_FEATURES
    librats::Bittorrent* bt = bittorrent();
    if (bt) {
        bt->set_spider_mode(false);
    }
    // In-flight callbacks still own their counters.
    sampleQueue_ = {};
    queuedSamples_.clear();
#endif

    // Note: we never stop the BitTorrent subsystem here - the transport owns it.

    running_ = false;

    emit statusChanged("Stopped");

    qInfo() << "DHT crawler stopped. Total discovered:" << discoveredCount_.load();
}

bool Crawler::isRunning() const
{
    return running_;
}

void Crawler::setWalkInterval(int intervalMs)
{
    walkIntervalMs_ = intervalMs;
    if (running_ && walkTimer_) {
        walkTimer_->setInterval(intervalMs);
    }
}

void Crawler::setKnownHashFilter(KnownHashFilter filter)
{
    knownHashFilter_ = std::move(filter);
}

void Crawler::setBep51Enabled(bool enabled)
{
    bep51Enabled_ = enabled;
    if (!enabled) {
        sampleQueue_ = {};
        queuedSamples_.clear();
    }
}

void Crawler::onSpiderWalk()
{
    if (!running_) {
        return;
    }

#ifdef RATS_SEARCH_FEATURES
    // Trigger a spider walk to expand the DHT routing table.
    librats::Bittorrent* bt = bittorrent();
    if (bt) {
        bt->spider_walk(bep51Enabled_ && sampleQueue_.size() < MAX_SAMPLE_QUEUE / 2);
    }
#endif
}

void Crawler::onIgnoreToggle()
{
    // Compact cumulative session counters: no DEBUG log required for throughput tests.
    if (running_ && statsTimer_.isValid() && statsTimer_.elapsed() >= 60000) {
        statsTimer_.restart();
        std::lock_guard<std::mutex> lock(queueMutex_);
        qInfo() << "Crawler stats:" << "BEP51 received" << sampleReceived_
                << "queued" << sampleQueued_ << "skipped" << sampleSkipped_
                << "dequeueSkipped" << sampleDequeuedSkipped_
                << "waiting" << sampleQueue_.size() << "active" << activeSampleFetches_.load()
                << "started" << sampleStarted_ << "ok" << sampleOk_.load() << "failed" << sampleFailed_.load()
                << "| announce waiting" << metadataQueue_.size()
                << "started" << announceStarted_ << "ok" << announceOk_.load() << "failed" << announceFailed_.load();
    }
#ifdef RATS_SEARCH_FEATURES
    // Rate limiting: toggle spider ignore mode to throttle incoming DHT requests.
    librats::Bittorrent* bt = bittorrent();
    if (bt && bt->is_spider_mode()) {
        bool currentIgnore = bt->is_spider_ignoring();
        bt->set_spider_ignore(!currentIgnore);
    }
#endif
}

void Crawler::processMetadataQueue()
{
    if (!running_) {
        return;
    }

    while (activeFetches_.load() < MAX_CONCURRENT_METADATA_FETCHES) {
        MetadataRequest request;
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            const int activeSamples = activeSampleFetches_.load();
            // Reserve three slots for sampling when both queues have work.
            // A fourth may run when the announce queue is empty.
            if (bep51Enabled_ && !sampleQueue_.empty() &&
                activeSamples < MAX_CONCURRENT_SAMPLE_FETCHES &&
                (activeSamples < RESERVED_SAMPLE_FETCHES || metadataQueue_.empty())) {
                request = sampleQueue_.front();
                sampleQueue_.pop();
                queuedSamples_.erase(request.infoHash);
                std::lock_guard<std::mutex> hashes(recentHashesMutex_);
                if (recentHashes_.count(request.infoHash) ||
                    (knownHashFilter_ && knownHashFilter_(request.infoHash))) {
                    ++sampleDequeuedSkipped_;
                    continue;
                }
                recentHashes_.insert(request.infoHash);
                if (recentHashes_.size() > MAX_RECENT_HASHES)
                    recentHashes_.erase(recentHashes_.begin(), std::next(recentHashes_.begin(), recentHashes_.size() / 2));
            } else if (!metadataQueue_.empty()) {
                request = metadataQueue_.front();
                metadataQueue_.pop();
            } else {
                break;
            }
        }

        fetchMetadata(request);
    }
}

void Crawler::onAnnounce(const std::array<uint8_t, 20>& infoHash, const std::string& ip, uint16_t port)
{
    if (!running_) return;
    // Convert info-hash to a lower-case hex string.
    QString hashHex;
    for (uint8_t byte : infoHash) {
        hashHex += QString("%1").arg(byte, 2, 16, QChar('0'));
    }

    // Sampled hashes have no endpoint. Keep a bounded, lower-priority queue.
    if (port == 0) {
        ++sampleReceived_;
        if (!bep51Enabled_ || sampleQueue_.size() >= MAX_SAMPLE_QUEUE || queuedSamples_.count(hashHex)) {
            ++sampleSkipped_;
            return;
        }
        {
            std::lock_guard<std::mutex> lock(recentHashesMutex_);
            if (recentHashes_.count(hashHex)) { ++sampleSkipped_; return; }
        }
        if (knownHashFilter_ && knownHashFilter_(hashHex)) { ++sampleSkipped_; return; }
        MetadataRequest request;
        request.infoHash = hashHex;
        request.sampled = true;
        request.queuedAt = std::chrono::steady_clock::now();
        ++sampleQueued_;
        sampleQueue_.push(request);
        queuedSamples_.insert(hashHex);
        qDebug() << "BEP51: queued sample" << hashHex.left(16);
        return;
    }

    // De-duplicate: only announce and queue an info-hash the first time we see
    // it.
    {
        std::lock_guard<std::mutex> lock(recentHashesMutex_);
        if (recentHashes_.count(hashHex) > 0) {
            qDebug() << "Already seen hash:" << hashHex << "- ignoring";
            return;
        }

        recentHashes_.insert(hashHex);

        // Bound the dedup set: drop the oldest half once it grows too large.
        if (recentHashes_.size() > MAX_RECENT_HASHES) {
            auto it = recentHashes_.begin();
            std::advance(it, recentHashes_.size() / 2);
            recentHashes_.erase(recentHashes_.begin(), it);
        }
    }

    // Skip torrents we already have: fetching BEP 9 metadata for them would burn
    // a fetch slot and bandwidth only for the insert path to discard the result
    // as a duplicate. The caller injects the "already indexed?" lookup, which
    // keeps the crawler DB-free.
    if (knownHashFilter_ && knownHashFilter_(hashHex)) {
        qDebug() << "Already indexed:" << hashHex << "- skipping metadata fetch";
        return;
    }

    qDebug() << "Discovered torrent:" << hashHex << "from peer" << QString::fromStdString(ip) << ":" << port;

    // Queue a metadata fetch, remembering the announcing peer for the fast path.
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        MetadataRequest request;
        request.infoHash = hashHex;
        request.peerIp = QString::fromStdString(ip);
        request.peerPort = port;
        request.queuedAt = std::chrono::steady_clock::now();
        metadataQueue_.push(request);
    }
}

void Crawler::fetchMetadata(const MetadataRequest& request)
{
#ifdef RATS_SEARCH_FEATURES
    librats::Bittorrent* bt = bittorrent();
    if (!bt) {
        return;
    }

    activeFetches_++;
    const bool sampled = request.sampled;
    if (sampled) { ++activeSampleFetches_; ++sampleStarted_; }
    else ++announceStarted_;
    const auto startedAt = std::chrono::steady_clock::now();
    const auto waitMs = std::chrono::duration_cast<std::chrono::milliseconds>(startedAt - request.queuedAt).count();

    const QString infoHash = request.infoHash;
    const QString peerIp = request.peerIp;
    const uint16_t peerPort = request.peerPort;

    // Mark the temporary magnet before it starts. This sends no new queries.
    // librats allows passive scrape requests only with a connected BEP 9 source.
    if (bep33Enabled_)
        transport_->prepareDhtCounts(infoHash);

    // librats manages the temporary torrent, the BEP 9 fetch and the timeout; it
    // invokes this callback exactly once (success or timeout) on a worker thread.
    auto onResult = [this, infoHash, peerIp, peerPort, sampled, startedAt, waitMs](
                        const librats::bittorrent::TorrentInfo& torrentInfo, bool success, const std::string& err) {
        activeFetches_--;
        if (sampled) activeSampleFetches_--;

        const bool ok = success && torrentInfo.is_valid();
        if (sampled) { if (ok) ++sampleOk_; else ++sampleFailed_; }
        else { if (ok) ++announceOk_; else ++announceFailed_; }
        const auto fetchMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startedAt).count();
        qInfo() << "Crawler metadata result" << (sampled ? "BEP51" : "announce")
                << infoHash.left(16) << (ok ? "ok" : "failed")
                << "waitMs" << static_cast<qint64>(waitMs) << "fetchMs" << static_cast<qint64>(fetchMs);
        if (!ok) {
            if (sampled) {
                std::lock_guard<std::mutex> lock(recentHashesMutex_);
                recentHashes_.erase(infoHash);
            }
            qInfo() << "Failed to get metadata for" << infoHash.left(8) << ":" << QString::fromStdString(err);
            return;
        }

        // Build the domain torrent here, on the worker thread, then marshal the
        // finished value onto the Qt thread.
        const domain::Torrent torrent = toDomainTorrent(infoHash, torrentInfo, peerIp, static_cast<int>(peerPort));

        QMetaObject::invokeMethod(this, [this, torrent, sampled]() {
            if (!running_) return;
            if (sampled) qInfo() << "BEP51: metadata received" << torrent.hash.left(16);
            onMetadataReceived(torrent);
        }, Qt::QueuedConnection);
    };

    if (!peerIp.isEmpty() && peerPort > 0) {
        // Fast path: fetch directly from the announcing peer (no DHT search).
        qDebug() << "Fetching metadata for" << infoHash.left(8) << "directly from" << peerIp << ":" << peerPort;
        bt->get_torrent_metadata_from_peer(infoHash.toStdString(), peerIp.toStdString(), peerPort, onResult, CRAWLER_METADATA_TIMEOUT_MS);
    } else {
        // Slow path: let librats find peers via the DHT.
        qDebug() << "Fetching metadata for" << infoHash.left(8) << "via DHT search";
        bt->get_torrent_metadata(infoHash.toStdString(), onResult, CRAWLER_METADATA_TIMEOUT_MS);
    }
#else
    Q_UNUSED(request);
    qWarning() << "BitTorrent features not enabled, cannot fetch metadata";
#endif
}

void Crawler::onMetadataReceived(const rats::domain::Torrent& torrent)
{
    qInfo() << "Discovered torrent metadata:" << torrent.name << "(" << torrent.hash.left(8) << ")";

    discoveredCount_++;
    emit discovered(torrent);
}

} // namespace rats::net
