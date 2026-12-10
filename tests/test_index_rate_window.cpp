#include <QtTest/QtTest>
#include "common/index_rate_window.h"
using rats::common::IndexRateWindow;
class TestIndexRate : public QObject {
    Q_OBJECT
private slots:
    void boundaries() {
        IndexRateWindow w;
        QVERIFY(!w.count(0));
        w.start();
        w.record(0,0,true,false,false);
        w.record(1,1,true,false,false);
        w.record(9999,2,true,false,false);
        QVERIFY(!w.count(9999));
        QCOMPARE(w.count(10000).value(), qint64(2));
        QCOMPARE(IndexRateWindow::hourly(w.count(10000).value()), qint64(720));
        QCOMPARE(w.count(10001).value(), qint64(1));
        QCOMPARE(w.count(19999).value(), qint64(0));
    }
    void exclusionsAndRestart() {
        IndexRateWindow w;
        w.start();
        w.record(5000,0,false,false,false);
        w.record(5000,0,true,true,false);
        w.record(5000,0,false,false,true);
        w.record(5000,-1,true,false,false);
        w.record(5000,3,true,false,false);
        w.record(5000,2,true,false,false);
        QCOMPARE(w.count(10000).value(), qint64(1));
        w.stop();
        w.record(11000,0,true,false,false);
        QVERIFY(!w.count(11000));
        w.start();
        QVERIFY(!w.count(9999));
        QCOMPARE(w.count(10000).value(), qint64(0));
    }
};
QTEST_APPLESS_MAIN(TestIndexRate)
#include "test_index_rate_window.moc"
