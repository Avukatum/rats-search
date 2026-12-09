#include "net/tracker_cooldown.h"
#include <QtTest>
using C=rats::net::TrackerCooldown;
using O=C::Outcome;
using namespace std::chrono;
class TestTrackerCooldown : public QObject {
    Q_OBJECT
private slots:
    void stagesAndStaleResults() {
        C c, independent;
        auto now=C::Clock::time_point{};
        const auto stale=c.admit(now);
        for(int i=0;i<3;++i) c.complete(c.admit(now),O::Failure,now);
        QCOMPARE(c.stage,1);
        c.complete(stale,O::Valid,now);
        QCOMPARE(c.stage,1);
        QVERIFY(independent.admit(now).allowed);
        for(int minutes : {2,5,15,90,90}) {
            QVERIFY(!c.admit(now+std::chrono::minutes(minutes)-milliseconds(1)).allowed);
            now+=std::chrono::minutes(minutes);
            const auto t=c.admit(now);
            QVERIFY(t.allowed && t.probe);
            QVERIFY(!c.admit(now).allowed);
            c.complete(t,O::Failure,now);
        }
        QCOMPARE(c.stage,4);
        QCOMPARE(c.probeAttempts,std::uint64_t(5));
        now+=minutes(90);
        const auto probe=c.admit(now);
        c.complete(probe,O::Neutral,now);
        QCOMPARE(c.stage,4);
        const auto retry=c.admit(now);
        QVERIFY(retry.allowed && retry.probe);
        c.complete(retry,O::Valid,now);
        QCOMPARE(c.stage,0);
        QCOMPARE(c.failures,0);
        QVERIFY(c.admit(now).allowed);
    }
    void neutralAndConfig() {
        C c;
        auto now=C::Clock::time_point{};
        for(int i=0;i<4;++i)c.complete(c.admit(now),O::Neutral,now);
        QCOMPARE(c.failures,0);
        c.complete(c.admit(now),O::Failure,now);
        c.complete(c.admit(now),O::Valid,now);
        QCOMPARE(c.failures,0);
        c.complete(c.admit(now),O::Configuration,now);
        QVERIFY(c.configDisabled);
        QVERIFY(!c.admit(now+hours(10)).allowed);
    }
};
QTEST_MAIN(TestTrackerCooldown)
#include "test_tracker_cooldown.moc"
