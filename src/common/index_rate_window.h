#pragma once
#include <QtGlobal>
#include <deque>
#include <optional>

namespace rats::common {
// All calls use the same monotonic clock, on the owning Qt thread.
class IndexRateWindow {
public:
    static constexpr qint64 windowMs = 60000;
    static constexpr qint64 warmupMs = 10000;
    struct Sample {
        qint64 count;
        qint64 durationMs;
        // Round to the nearest integer; positive values only.
        qint64 hourly() const { return (count * 3600000 + durationMs / 2) / durationMs; }
    };
    void start() { events_.clear(); active_ = true; }
    void stop() { active_ = false; events_.clear(); }
    void prune(qint64 elapsedMs) {
        while (!events_.empty() && events_.front() <= elapsedMs - windowMs)
            events_.pop_front();
    }
    void record(qint64 elapsedMs, int source, bool success, bool alreadyExists, bool filtered) {
        if (!active_ || source < 0 || source >= 3 || !success || alreadyExists || filtered) return;
        prune(elapsedMs);
        events_.push_back(elapsedMs);
    }
    std::optional<Sample> sample(qint64 elapsedMs) {
        if (!active_) return std::nullopt;
        prune(elapsedMs);
        if (elapsedMs < warmupMs) return std::nullopt;
        return Sample{static_cast<qint64>(events_.size()),
                      elapsedMs < windowMs ? elapsedMs : windowMs};
    }
private:
    bool active_ = false;
    std::deque<qint64> events_;
};
}
