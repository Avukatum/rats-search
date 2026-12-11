#include "net/scrape_queue.h"

namespace rats::net {

ScrapeQueue::ScrapeQueue(const Limits& limits) : limits_(limits) { }

ScrapeQueue::Outcome ScrapeQueue::submit(const QString& hash, ScrapePriority priority, const QDateTime& now, bool force, QStringList* evicted)
{
    if (running_.contains(hash))
        return Outcome::Running;

    const bool interactive = priority == ScrapePriority::Interactive;
    if (interactive_.contains(hash) || (!interactive && background_.contains(hash)))
        return Outcome::Queued;

    if (isQuiet(hash, now, force && interactive))
        return Outcome::CoolingDown;

    // Promotion: the background entry, if any, is superseded by this request.
    if (interactive)
        background_.removeOne(hash);

    if (hasFreeSlot(priority)) {
        running_.insert(hash);
        return Outcome::Started;
    }

    if (interactive) {
        interactive_.append(hash);
    } else {
        background_.append(hash);
        while (background_.size() > limits_.maxQueued) {
            const auto dropped = background_.takeFirst();
            if (evicted) evicted->append(dropped);
        }
    }
    return Outcome::Queued;
}

QStringList ScrapeQueue::finish(const QString& hash, bool succeeded, const QDateTime& now)
{
    if (running_.remove(hash)) {
        quietUntil_.insert(hash, now.addSecs(succeeded ? limits_.cooldownSecs : limits_.retrySecs));
        manualQuietUntil_.insert(hash, now.addSecs(limits_.retrySecs));
    }
    pruneQuietPeriods(now);

    QStringList started;
    while (!interactive_.isEmpty() && hasFreeSlot(ScrapePriority::Interactive)) {
        started.append(interactive_.takeFirst());
        running_.insert(started.last());
    }
    while (!background_.isEmpty() && hasFreeSlot(ScrapePriority::Background)) {
        started.append(background_.takeFirst());
        running_.insert(started.last());
    }
    return started;
}

void ScrapeQueue::clear()
{
    interactive_.clear();
    background_.clear();
}

bool ScrapeQueue::hasFreeSlot(ScrapePriority priority) const
{
    int capacity = limits_.maxConcurrent;
    if (priority == ScrapePriority::Interactive)
        capacity += limits_.interactiveSlots;
    return running_.size() < capacity;
}

bool ScrapeQueue::isQuiet(const QString& hash, const QDateTime& now, bool force) const
{
    const auto& periods = force ? manualQuietUntil_ : quietUntil_;
    const auto it = periods.constFind(hash);
    return it != periods.constEnd() && now < it.value();
}

void ScrapeQueue::pruneQuietPeriods(const QDateTime& now)
{
    if (nextPrune_.isValid() && now < nextPrune_)
        return;
    nextPrune_ = now.addSecs(kPruneIntervalSecs);

    auto prune = [&now](auto& periods) {
        for (auto it = periods.begin(); it != periods.end();) {
            if (now >= it.value()) it = periods.erase(it);
            else ++it;
        }
    };
    prune(quietUntil_);
    prune(manualQuietUntil_);
}

} // namespace rats::net
