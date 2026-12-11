#include "services/tracker_service.h"

#include "data/torrent_repository.h"
#include "net/swarm_scraper.h"
#include "net/tracker_site_scraper.h"
#include "common/logging.h"
#include <QDebug>
#include <QTimer>

namespace rats::service {

TrackerService::TrackerService(net::SwarmScraper* swarmScraper, net::TrackerSiteScraper* siteScraper,
    data::TorrentRepository* repository, QObject* parent)
    : QObject(parent), swarmScraper_(swarmScraper), siteScraper_(siteScraper), repository_(repository)
{
    connect(swarmScraper_, &net::SwarmScraper::started, this,
        [this](const QString& hash) { setActivePart(hash, 1, true); });
    connect(siteScraper_, &net::TrackerSiteScraper::started, this,
        [this](const QString& hash) { setActivePart(hash, 2, true); });
    connect(swarmScraper_, &net::SwarmScraper::finished, this,
        [this](const QString& hash, bool) { setActivePart(hash, 1, false); });
    connect(siteScraper_, &net::TrackerSiteScraper::resultFinished, this,
        [this](const QString& hash, bool) { setActivePart(hash, 2, false); });
    connect(swarmScraper_, &net::SwarmScraper::scraped, this, &TrackerService::onCountsScraped);
    connect(siteScraper_, &net::TrackerSiteScraper::scraped, this, &TrackerService::onInfoScraped);
    connect(siteScraper_, &net::TrackerSiteScraper::finished, this, &TrackerService::infoChecked);
    connect(swarmScraper_, &net::SwarmScraper::finished, this, &TrackerService::countsChecked);
    connect(siteScraper_, &net::TrackerSiteScraper::resultFinished, this, &TrackerService::infoResultChecked);
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { reportCountPersistence("periodic"); });
    timer->start(60000);
}

void TrackerService::reportCountPersistence(const char* phase)
{
    qInfo().noquote() << "Swarm persistence totals phase=" << phase << "scope=process attempted="
        << countWrites_ << "saved=" << countWritesOk_;
}

void TrackerService::setActivePart(const QString& hash, unsigned part, bool active)
{
    if (stopping_) return;
    const auto key = hash.toLower();
    const unsigned before = activeParts_.value(key);
    const unsigned after = active ? before | part : before & ~part;
    if (after) activeParts_.insert(key, after);
    else activeParts_.remove(key);
    if (bool(before) != bool(after)) emit refreshStateChanged(key, bool(after));
}

QSet<QString> TrackerService::activeChecks() const
{
    QSet<QString> result;
    for (auto it = activeParts_.cbegin(); it != activeParts_.cend(); ++it) result.insert(it.key());
    return result;
}

void TrackerService::setCountScrapingEnabled(bool enabled)
{
    countEnabled_ = enabled;
    swarmScraper_->setTrackerChecksEnabled(enabled);
}

void TrackerService::setBep33Enabled(bool enabled)
{
    bep33Enabled_ = enabled;
    swarmScraper_->setBep33Enabled(enabled);
}

void TrackerService::setInfoScrapingEnabled(bool enabled)
{
    infoEnabled_ = enabled;
}

void TrackerService::stop()
{
    // Stop forwarding first so a late torrentIndexed / API call issues nothing,
    // then drain the scrapers (blocking announces / in-flight HTTP).
    stopping_ = true;
    reportCountPersistence("final");
    const auto active = activeChecks();
    activeParts_.clear();
    for (const auto& hash : active) emit refreshStateChanged(hash, false);
    countEnabled_ = false;
    bep33Enabled_ = false;
    infoEnabled_ = false;
    swarmScraper_->stop();
    siteScraper_->stop();
}

bool TrackerService::checkCounts(const QString& hash, net::ScrapePriority priority, bool force)
{
    return (countEnabled_ || bep33Enabled_) && swarmScraper_->requestScrape(hash.toLower(), priority, force);
}

bool TrackerService::checkInfo(const QString& hash, net::ScrapePriority priority, bool force)
{
    return infoEnabled_ && siteScraper_->scrape(hash.toLower(), priority, force);
}

void TrackerService::onTorrentIndexed(const domain::Torrent& torrent)
{
    // A remote hit may have been scraped before the local row was created.
    // Carry its fresh result into that row rather than waiting out the cooldown.
    if (const auto* counts = recentCounts(torrent.hash)) {
        ++countWrites_;
        const bool saved = repository_->updateTrackerCounts(torrent.hash, counts->seeders, counts->leechers, counts->completed);
        if (saved) ++countWritesOk_;
        if (common::metadataDetailEnabled()) qInfo() << "Swarm counts persistence" << torrent.hash << "saved=" << saved << "cached=1";
    }
}

void TrackerService::onTorrentIndexedForScrape(const domain::Torrent& torrent)
{
    checkCounts(torrent.hash, net::ScrapePriority::Background);
    checkInfo(torrent.hash, net::ScrapePriority::Background);
}

const TrackerService::RecentCounts* TrackerService::recentCounts(const QString& hash) const
{
    const auto* counts = recentCounts_.object(hash.toLower());
    return counts && std::chrono::steady_clock::now() - counts->sampled < std::chrono::minutes(5)
        ? counts : nullptr;
}

void TrackerService::applyRecentCounts(domain::Torrent& torrent) const
{
    if (const auto* counts = recentCounts(torrent.hash)) {
        torrent.applyKnownCounts(counts->seeders, counts->leechers, counts->completed);
    }
}

void TrackerService::onCountsScraped(const QString& hash, int seeders, int leechers, int completed)
{
    if (seeders < 0 && leechers < 0 && completed < 0)
        return;
    auto* counts = new RecentCounts;
    if (const auto* previous = recentCounts(hash))
        *counts = *previous;
    if (seeders >= 0) counts->seeders = seeders;
    if (leechers >= 0) counts->leechers = leechers;
    if (completed >= 0) counts->completed = completed;
    counts->sampled = std::chrono::steady_clock::now();
    recentCounts_.insert(hash.toLower(), counts);
    ++countWrites_;
    const bool saved = repository_->updateTrackerCounts(hash, seeders, leechers, completed);
    if (saved) ++countWritesOk_;
    if (common::metadataDetailEnabled()) qInfo() << "Swarm counts persistence" << hash << "saved=" << saved << "cached=0";
    emit countsUpdated(hash, seeders, leechers, completed);
}

void TrackerService::onInfoScraped(const QString& hash, const QJsonObject& info)
{
    const QString key = hash.toLower();
    QJsonObject previous;
    if (const auto* cached = recentRemoteInfo_.object(key)) previous = *cached;
    // mergeInfo emits torrentUpdated synchronously. Do not overlay old cached
    // remote info onto the new persisted result while its listeners run.
    recentRemoteInfo_.remove(key);
    if (repository_->mergeInfo(hash, info)) return;
    auto* merged = new QJsonObject(previous);
    for (auto it = info.constBegin(); it != info.constEnd(); ++it)
        (*merged)[it.key()] = it.value();
    const auto snapshot = *merged;
    recentRemoteInfo_.insert(key, merged);
    emit remoteInfoUpdated(hash, snapshot);
}

void TrackerService::applyRecentInfo(domain::Torrent& torrent) const
{
    if (const auto* info = recentRemoteInfo_.object(torrent.hash.toLower()))
        for (auto it = info->constBegin(); it != info->constEnd(); ++it)
            torrent.info[it.key()] = it.value();
}

} // namespace rats::service
