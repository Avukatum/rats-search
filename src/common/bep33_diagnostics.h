#pragma once
#include <QtGlobal>

namespace rats::common {
// Observation counts, not counts of unique torrents or peers.
struct Bep33DiagnosticTotals {
    quint64 requested=0, returned=0, noFuture=0, futureError=0,
        disabledDiscarded=0, shutdownDiscarded=0, withResponse=0, responsesTotal=0;
    struct Counts {
        quint64 zero=0, positive=0, unknown=0;
        void observe(int n) { if (n < 0) ++unknown; else if (n == 0) ++zero; else ++positive; }
    };
    Counts seeders, leechers;
    void observe(quint64 responses, int seeds, int leech) {
        ++returned;
        if (responses) ++withResponse;
        responsesTotal += responses;
        seeders.observe(seeds);
        leechers.observe(leech);
    }
};
}
