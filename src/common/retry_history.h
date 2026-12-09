#ifndef RATS_COMMON_RETRY_HISTORY_H
#define RATS_COMMON_RETRY_HISTORY_H

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <list>
#include <iterator>
#include <map>
#include <stdexcept>

namespace rats::common {

// Single-owner, bounded RAM cache. Expiry order follows the last actual failure,
// not the order of discoveries. No timers or deferred jobs per hash.
template<class Key> class RetryHistory {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    explicit RetryHistory(std::size_t capacity = 250000,
                          Clock::duration ttl = std::chrono::hours(24))
        : capacity_(capacity), ttl_(ttl) {
        if (!capacity_ || ttl_ < std::chrono::minutes(90))
            throw std::invalid_argument("invalid retry history bounds");
    }
    RetryHistory(const RetryHistory&) = delete;
    RetryHistory& operator=(const RetryHistory&) = delete;

    static constexpr std::chrono::minutes delay(unsigned failures) noexcept {
        return std::chrono::minutes(failures == 0 ? 0 : failures == 1 ? 2 :
                                    failures == 2 ? 5 : failures == 3 ? 15 : 90);
    }
    unsigned failures(const Key& key, TimePoint now) const {
        auto it = entries_.find(key);
        return it == entries_.end() || now - it->second.lastFailure >= ttl_
            ? 0 : it->second.failures;
    }
    bool blocked(const Key& key, TimePoint now) const {
        auto it = entries_.find(key);
        return it != entries_.end() && now - it->second.lastFailure < ttl_ &&
               now - it->second.lastFailure < delay(it->second.failures);
    }
    void prune(TimePoint now) {
        while (!order_.empty()) {
            auto it = entries_.find(order_.front());
            if (now - it->second.lastFailure < ttl_) break;
            erase(it);
            ++expired_;
        }
    }
    void fail(const Key& key, TimePoint now) {
        prune(now);
        auto it = entries_.find(key);
        if (it != entries_.end()) {
            if (it->second.failures < 255) ++it->second.failures;
            it->second.lastFailure = now;
            order_.splice(order_.end(), order_, it->second.order);
            return;
        }
        if (entries_.size() >= capacity_) {
            erase(entries_.find(order_.front()));
            ++evicted_;
        }
        order_.push_back(key);
        entries_.emplace(key, Entry{1, now, std::prev(order_.end())});
    }
    void success(const Key& key) {
        auto it = entries_.find(key);
        if (it != entries_.end()) erase(it);
    }
    std::size_t size() const noexcept { return entries_.size(); }
    std::uint64_t expired() const noexcept { return expired_; }
    std::uint64_t evicted() const noexcept { return evicted_; }
private:
    struct Entry {
        unsigned failures;
        TimePoint lastFailure;
        typename std::list<Key>::iterator order;
    };
    using Map = std::map<Key, Entry>;
    void erase(typename Map::iterator it) {
        order_.erase(it->second.order);
        entries_.erase(it);
    }
    std::size_t capacity_;
    Clock::duration ttl_;
    std::list<Key> order_;
    Map entries_;
    std::uint64_t expired_ = 0, evicted_ = 0;
};
} // namespace rats::common
#endif
