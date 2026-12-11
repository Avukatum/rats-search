#pragma once
#include <algorithm>

namespace rats::net {

// A fresh instance is created for each logical hash cycle. Negative means
// unknown; a measured zero is a valid observation.
struct SwarmCycleCounts {
    int seeders = -1, leechers = -1, completed = -1;
    void merge(int s, int l, int c) {
        seeders = std::max(seeders, s);
        leechers = std::max(leechers, l);
        completed = std::max(completed, c);
    }
    bool known() const { return seeders >= 0 || leechers >= 0 || completed >= 0; }
};

} // namespace rats::net
