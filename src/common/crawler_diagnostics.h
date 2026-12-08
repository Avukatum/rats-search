#ifndef RATS_COMMON_CRAWLER_DIAGNOSTICS_H
#define RATS_COMMON_CRAWLER_DIAGNOSTICS_H

#include <QHash>
#include <QSet>
#include <QString>
#include <QtGlobal>
#include <array>

namespace rats::common {

// Exact distinct counts until the bounded hash table saturates; after that
// they are lower bounds. No eviction or probabilistic claim of uniqueness.
// Groups: observed, admitted, queue-full candidates without in-memory barriers.
// Source 3 is the union, NOT the sum of the three per-source counts.
class CrawlerUniqueWindow {
public:
    explicit CrawlerUniqueWindow(int cap) : cap_(cap) {}
    void record(const QString& hash, int source, int group)
    {
        auto it = masks_.find(hash);
        if (it == masks_.end()) {
            if (masks_.size() >= cap_) { capped_ = true; return; }
            it = masks_.insert(hash, 0u);
        }
        const unsigned bit = 1u << (group * 3 + source);
        const unsigned groupMask = 7u << (group * 3);
        if (it.value() & bit) return;
        if (!(it.value() & groupMask)) ++counts_[group][3];
        ++counts_[group][source];
        it.value() |= bit;
    }
    quint64 count(int group, int source) const { return counts_[group][source]; }
    bool capped() const { return capped_; }
    void reset() { masks_.clear(); counts_ = {}; capped_ = false; }
private:
    int cap_;
    bool capped_ = false;
    QHash<QString, unsigned> masks_;
    std::array<std::array<quint64, 4>, 3> counts_{};
};

// Random-torrent replication only. Distinct counts remain bounded.
struct ReplicationDiagnostics {
    enum Outcome { Invalid, Existing, Filtered, Error, Indexed, OutcomeCount };
    explicit ReplicationDiagnostics(int cap) : cap_(cap) {}
    void record(const QString& hash, Outcome outcome)
    {
        ++received;
        ++outcomes[outcome];
        if (outcome == Invalid) return;
        const QString key = hash.toLower();
        if (hashes_.contains(key)) return;
        if (hashes_.size() >= cap_) { capped = true; return; }
        hashes_.insert(key);
    }
    qsizetype unique() const { return hashes_.size(); }
    void reset() { received = 0; outcomes = {}; hashes_.clear(); capped = false; }
    quint64 received = 0;
    std::array<quint64, OutcomeCount> outcomes{};
    bool capped = false;
private:
    int cap_;
    QSet<QString> hashes_;
};

// Integral of a piecewise constant scheduler state, in nanoseconds.
struct CrawlerLoad {
    quint64 elapsed = 0, busy = 0, capacity = 0, full = 0, idle = 0, over = 0;
    quint64 bep51Paused = 0;
    std::array<quint64, 3> sourceBusy{}, waitingArea{}, nonempty{}, queueFull{};
    void add(quint64 ns, int active, int limit, const std::array<int, 3>& sourceActive,
             const std::array<int, 3>& waiting, const std::array<int, 3>& queueLimits, bool samplePaused)
    {
        elapsed += ns;
        busy += ns * quint64(active);
        capacity += ns * quint64(limit);
        if (active >= limit) full += ns;
        if (!active) idle += ns;
        if (active > limit) over += ns;
        if (samplePaused) bep51Paused += ns;
        for (int i = 0; i < 3; ++i) {
            sourceBusy[i] += ns * quint64(sourceActive[i]);
            waitingArea[i] += ns * quint64(waiting[i]);
            if (waiting[i]) nonempty[i] += ns;
            if (waiting[i] >= queueLimits[i]) queueFull[i] += ns;
        }
    }
};

} // namespace rats::common
#endif
