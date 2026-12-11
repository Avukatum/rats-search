#include "net/scrape_queue.h"
#include "net/swarm_cycle_counts.h"

#include <QTimeZone>
#include <QtTest/QtTest>

using rats::net::ScrapePriority;
using rats::net::ScrapeQueue;
using Outcome = ScrapeQueue::Outcome;

class TestScrapeQueue : public QObject {
    Q_OBJECT

private:
    static ScrapeQueue::Limits limits()
    {
        ScrapeQueue::Limits l;
        l.maxConcurrent = 2;
        l.interactiveSlots = 1;
        l.maxQueued = 3;
        l.cooldownSecs = 3600;
        l.retrySecs = 60;
        return l;
    }

    static QString hash(int n) { return QString::number(n).rightJustified(40, '0'); }

    const QDateTime t0 = QDateTime(QDate(2026, 1, 1), QTime(12, 0), QTimeZone::UTC);

    // Fill every background slot with hashes 1..maxConcurrent.
    void fillBackground(ScrapeQueue& q)
    {
        for (int i = 1; i <= limits().maxConcurrent; ++i)
            QCOMPARE(q.submit(hash(i), ScrapePriority::Background, t0), Outcome::Started);
    }

private slots:
    void backgroundQueuesPastTheCap()
    {
        ScrapeQueue q(limits());
        fillBackground(q);
        QCOMPARE(q.submit(hash(3), ScrapePriority::Background, t0), Outcome::Queued);
        QCOMPARE(q.running(), 2);
        QCOMPARE(q.queued(), 1);

        QCOMPARE(q.finish(hash(1), true, t0), QStringList { hash(3) });
        QCOMPARE(q.running(), 2);
        QCOMPARE(q.queued(), 0);
    }

    // The click case: every regular slot is busy with crawler work, and the
    // user's request still starts immediately.
    void interactiveUsesReservedSlot()
    {
        ScrapeQueue q(limits());
        fillBackground(q);
        QCOMPARE(q.submit(hash(9), ScrapePriority::Interactive, t0), Outcome::Started);
        QCOMPARE(q.running(), 3);
        // The reserved slot is never handed to background work.
        QCOMPARE(q.submit(hash(10), ScrapePriority::Background, t0), Outcome::Queued);
        QVERIFY(q.finish(hash(9), true, t0).isEmpty());
    }

    void interactiveGoesBeforeBackground()
    {
        ScrapeQueue q(limits());
        fillBackground(q);
        QCOMPARE(q.submit(hash(3), ScrapePriority::Background, t0), Outcome::Queued);
        QCOMPARE(q.submit(hash(9), ScrapePriority::Interactive, t0), Outcome::Started);
        QCOMPARE(q.submit(hash(8), ScrapePriority::Interactive, t0), Outcome::Queued);

        QCOMPARE(q.finish(hash(1), true, t0), QStringList { hash(8) });
    }

    void interactivePromotesQueuedBackground()
    {
        ScrapeQueue q(limits());
        fillBackground(q);
        QCOMPARE(q.submit(hash(3), ScrapePriority::Background, t0), Outcome::Queued);
        QCOMPARE(q.submit(hash(3), ScrapePriority::Interactive, t0), Outcome::Started);
        QCOMPARE(q.queued(), 0); // moved out of the background queue, not duplicated
    }

    void inFlightAndQueuedRequestsAreNotDuplicated()
    {
        ScrapeQueue q(limits());
        fillBackground(q);
        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0), Outcome::Running);
        QCOMPARE(q.submit(hash(3), ScrapePriority::Background, t0), Outcome::Queued);
        QCOMPARE(q.submit(hash(3), ScrapePriority::Background, t0), Outcome::Queued);
        QCOMPARE(q.queued(), 1);
    }

    void backgroundBacklogDropsOldest()
    {
        ScrapeQueue q(limits());
        fillBackground(q);
        for (int i = 3; i <= 6; ++i)
            QCOMPARE(q.submit(hash(i), ScrapePriority::Background, t0), Outcome::Queued);
        QCOMPARE(q.queued(), limits().maxQueued);

        // hash(3) fell off the front; the newest survive in order.
        QCOMPARE(q.finish(hash(1), true, t0), QStringList { hash(4) });
        QCOMPARE(q.finish(hash(2), true, t0), QStringList { hash(5) });
    }

    // A queued request is not a result: the quiet period starts at finish().
    void cooldownStartsWhenScrapeFinishes()
    {
        ScrapeQueue q(limits());
        QCOMPARE(q.submit(hash(1), ScrapePriority::Background, t0), Outcome::Started);
        q.finish(hash(1), true, t0);

        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0.addSecs(3599)), Outcome::CoolingDown);
        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0.addSecs(3600)), Outcome::Started);
    }

    void failedScrapeRetriesSooner()
    {
        ScrapeQueue q(limits());
        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0), Outcome::Started);
        q.finish(hash(1), false, t0);

        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0.addSecs(59)), Outcome::CoolingDown);
        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0.addSecs(60)), Outcome::Started);
    }

    void forceRefreshStillRespectsRetryInterval()
    {
        ScrapeQueue q(limits());
        QCOMPARE(q.submit(hash(1), ScrapePriority::Background, t0), Outcome::Started);
        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0, true), Outcome::Running);
        q.finish(hash(1), true, t0);
        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0.addSecs(59), true), Outcome::CoolingDown);
        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0.addSecs(60)), Outcome::CoolingDown);
        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0.addSecs(60), true), Outcome::Started);
        q.finish(hash(1), false, t0.addSecs(60));
        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0.addSecs(119), true), Outcome::CoolingDown);
        QCOMPARE(q.submit(hash(1), ScrapePriority::Interactive, t0.addSecs(120), true), Outcome::Started);
    }

    void independentSourcesAndEviction()
    {
        ScrapeQueue dht({8, 2, 500, 300, 60});
        ScrapeQueue trackers({8, 2, 500, 300, 60});
        for (int i = 1; i <= 8; ++i) {
            QCOMPARE(dht.submit(hash(i), ScrapePriority::Background, t0), Outcome::Started);
            QCOMPARE(trackers.submit(hash(i), ScrapePriority::Background, t0), Outcome::Started);
        }
        QStringList evicted;
        for (int i = 9; i <= 509; ++i)
            QCOMPARE(trackers.submit(hash(i), ScrapePriority::Background, t0, false, &evicted), Outcome::Queued);
        QCOMPARE(evicted, QStringList{hash(9)});
        QCOMPARE(trackers.queued(), 500);
        QCOMPARE(dht.queued(), 0);
        QCOMPARE(dht.finish(hash(1), true, t0), QStringList{});
        QCOMPARE(dht.submit(hash(509), ScrapePriority::Background, t0), Outcome::Started);
        QCOMPARE(trackers.running(), 8);
        QCOMPARE(trackers.submit(hash(509), ScrapePriority::Interactive, t0), Outcome::Started);
        QCOMPARE(trackers.submit(hash(510), ScrapePriority::Interactive, t0), Outcome::Started);
        QCOMPARE(trackers.running(), 10);
        QCOMPARE(trackers.submit(hash(511), ScrapePriority::Interactive, t0), Outcome::Queued);
        QCOMPARE(trackers.finish(hash(510), false, t0), QStringList{hash(511)});
    }

    void countsMergeWithinOneCycleOnly()
    {
        rats::net::SwarmCycleCounts dhtFirst, trackerFirst, fresh;
        QVERIFY(!fresh.known());
        dhtFirst.merge(0, 12, -1);
        QVERIFY(dhtFirst.known());
        QCOMPARE(dhtFirst.seeders, 0);
        dhtFirst.merge(8, -1, -1);
        trackerFirst.merge(8, -1, -1);
        trackerFirst.merge(0, 12, -1);
        QCOMPARE(dhtFirst.seeders, trackerFirst.seeders);
        QCOMPARE(dhtFirst.leechers, trackerFirst.leechers);
        QCOMPARE(dhtFirst.completed, -1);
        fresh.merge(1, 0, -1);
        QCOMPARE(fresh.seeders, 1);
        QCOMPARE(fresh.leechers, 0);
    }

    void clearDropsQueueButKeepsRunning()
    {
        ScrapeQueue q(limits());
        fillBackground(q);
        QCOMPARE(q.submit(hash(3), ScrapePriority::Background, t0), Outcome::Queued);
        q.clear();
        QCOMPARE(q.queued(), 0);
        QCOMPARE(q.running(), 2);
        QVERIFY(q.finish(hash(1), true, t0).isEmpty());
        QCOMPARE(q.running(), 1);
    }
};

QTEST_GUILESS_MAIN(TestScrapeQueue)
#include "test_scrape_queue.moc"
