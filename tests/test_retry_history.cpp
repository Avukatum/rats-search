#include <QtTest/QtTest>
#include "common/retry_history.h"

using namespace std::chrono_literals;
using History = rats::common::RetryHistory<int>;

class TestRetryHistory : public QObject {
    Q_OBJECT
private slots:
    void delays() {
        History h;
        auto t = History::TimePoint{};
        for (auto d : {2min, 5min, 15min, 90min, 90min}) {
            QVERIFY(!h.blocked(1,t));
            const auto n = h.failures(1,t);
            h.fail(1,t);
            QCOMPARE(h.failures(1,t), n+1);
            QVERIFY(h.blocked(1,t+d-1ms));
            QVERIFY(!h.blocked(1,t+d));
            t += d;
        }
        h.success(1);
        QCOMPARE(h.failures(1,t), 0u);
        QVERIFY(!h.blocked(1,t));
    }
    void bounds() {
        History h(2, 24h);
        auto t = History::TimePoint{};
        h.fail(1,t);
        h.fail(2,t+1min);
        h.fail(1,t+2min);
        h.fail(3,t+3min);
        QCOMPARE(h.size(), std::size_t(2));
        QCOMPARE(h.evicted(), std::uint64_t(1));
        QCOMPARE(h.failures(2,t+3min), 0u);
        QCOMPARE(h.failures(1,t+3min), 2u);
        h.prune(t+25h);
        QCOMPARE(h.size(), std::size_t(0));
        QCOMPARE(h.expired(), std::uint64_t(2));
    }
};
QTEST_MAIN(TestRetryHistory)
#include "test_retry_history.moc"
