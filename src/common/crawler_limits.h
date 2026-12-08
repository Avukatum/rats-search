#ifndef RATS_COMMON_CRAWLER_LIMITS_H
#define RATS_COMMON_CRAWLER_LIMITS_H

#include <array>
#include <limits>

namespace rats::common {

inline constexpr int kDefaultMetadataTimeoutSecs = 20; // announce_peer and BEP51
inline constexpr int kDefaultGetPeersTimeoutSecs = 10;
// Source order: announce, incoming get_peers, BEP51.
inline constexpr int metadataTimeoutForSource(int source, int getPeersSecs, int announceSampleSecs)
{
    return source == 1 ? getPeersSecs : announceSampleSecs;
}
inline constexpr int kMinMetadataTimeoutSecs = 5;
inline constexpr int kMaxMetadataTimeoutSecs = 120;
inline constexpr int kDefaultMetadataConcurrency = 10;
inline constexpr int kMinMetadataConcurrency = 1;
inline constexpr int kMaxMetadataConcurrency = 200;
inline constexpr int kDefaultMetadataQueueSize = 256;
inline constexpr int kMinMetadataQueueSize = 16;
inline constexpr int kMaxMetadataQueueSize = 10000;
inline constexpr int kDefaultSpiderPoolSize = 2000;
inline constexpr int kMinSpiderPoolSize = 500;
inline constexpr int kMaxSpiderPoolSize = 10000;
inline constexpr int samplePauseThreshold(int queueSize) { return queueSize / 2; }

// Source order: announce, incoming get_peers, BEP51. Targets are relative
// weights, not reservations. At ten slots this preserves the original
// 5/2/3 and 7/3 targets and the original tie order.
inline int chooseMetadataSource(int limit, const std::array<bool, 3>& waiting,
                                const std::array<int, 3>& active, int nextSmall)
{
    const bool a = waiting[0], g = waiting[1], b = waiting[2];
    const int count = int(a) + int(g) + int(b);
    if (!count) return -1;
    // With fewer slots than waiting sources, rotate so a minority source
    // cannot be permanently excluded by rounding or priority.
    if (limit < count) {
        for (int step = 0; step < 3; ++step) {
            const int i = (nextSmall + step) % 3;
            if (waiting[i]) return i;
        }
    }
    std::array<int, 3> weight{};
    if (count == 1) weight = {{a ? 10 : 0, g ? 10 : 0, b ? 10 : 0}};
    else if (count == 3) weight = {{5, 2, 3}};
    else if (a && g) weight = {{7, 3, 0}};
    else if (a && b) weight = {{7, 0, 3}};
    else weight = {{0, 7, 3}};

    int chosen = -1;
    int best = std::numeric_limits<int>::min();
    for (int i = 0; i < 3; ++i) {
        if (!waiting[i]) continue;
        // Exact fractional deficit in tenths of a slot; no rounding loss.
        const int deficit = weight[i] * limit - active[i] * 10;
        if (deficit > best) {
            chosen = i;
            best = deficit;
        }
    }
    return chosen;
}

} // namespace rats::common
#endif
