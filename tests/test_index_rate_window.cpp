#include <QtTest/QtTest>
#include "common/index_rate_window.h"
using rats::common::IndexRateWindow;
class TestIndexRate : public QObject {
    Q_OBJECT
private slots:
    void warmupAndPartialWindow() {
        IndexRateWindow w;
        QVERIFY(!w.sample(0));
        w.start();
        w.record(0,0,true,false,false);
        w.record(1,1,true,false,false);
        w.record(9999,2,true,false,false);
        QVERIFY(!w.sample(9999));
        auto s = w.sample(10000).value();
        QCOMPARE(s.count, qint64(3));
        QCOMPARE(s.durationMs, qint64(10000));
        QCOMPARE(s.hourly(), qint64(1080));
        s = w.sample(12345).value();
        QCOMPARE(s.durationMs, qint64(12345));
        QCOMPARE(s.hourly(), qint64(875)); // 10800000 / 12345 = 874.85...
        s = w.sample(59999).value();
        QCOMPARE(s.count, qint64(3));
        QCOMPARE(s.durationMs, qint64(59999));
        QCOMPARE(s.hourly(), qint64(180));
    }
    void fullWindowBoundaries() {
        IndexRateWindow w;
        w.start();
        w.record(0,0,true,false,false);
        w.record(1,1,true,false,false);
        w.record(59999,2,true,false,false);
        w.record(60000,0,true,false,false);
        auto s = w.sample(60000).value();
        QCOMPARE(s.count, qint64(3));
        QCOMPARE(s.durationMs, qint64(60000));
        QCOMPARE(s.hourly(), qint64(180));
        QCOMPARE(w.sample(60001)->count, qint64(2));
        QCOMPARE(w.sample(119999)->hourly(), qint64(60));
        QCOMPARE(w.sample(120000)->hourly(), qint64(0));
        QCOMPARE(w.sample(180000)->durationMs, qint64(60000));
    }
    void exclusionsAndRestart() {
        IndexRateWindow w;
        w.start();
        w.record(5000,0,false,false,false);
        w.record(5000,0,true,true,false);
        w.record(5000,0,false,false,true);
        w.record(5000,0,true,false,true);
        w.record(5000,-1,true,false,false);
        w.record(5000,3,true,false,false);
        w.record(5000,2,true,false,false);
        QCOMPARE(w.sample(10000)->count, qint64(1));
        QCOMPARE(w.sample(10000)->hourly(), qint64(360));
        QCOMPARE(w.sample(60000)->hourly(), qint64(60));
        w.stop();
        w.record(61000,0,true,false,false);
        QVERIFY(!w.sample(61000));
        w.start();
        QVERIFY(!w.sample(9999));
        QCOMPARE(w.sample(10000)->hourly(), qint64(0));
    }
};
QTEST_APPLESS_MAIN(TestIndexRate)
#include "test_index_rate_window.moc"
