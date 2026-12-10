#include <QtTest/QtTest>
#include "common/bep33_diagnostics.h"
class TestBep33Diagnostics : public QObject {
    Q_OBJECT
private slots:
    void unknownIsNotZero() {
        rats::common::Bep33DiagnosticTotals s;
        s.observe(0,-1,-1);
        s.observe(3,0,4);
        s.observe(2,5,0);
        QCOMPARE(s.returned, quint64(3));
        QCOMPARE(s.withResponse, quint64(2));
        QCOMPARE(s.responsesTotal, quint64(5));
        QCOMPARE(s.seeders.zero, quint64(1));
        QCOMPARE(s.seeders.positive, quint64(1));
        QCOMPARE(s.seeders.unknown, quint64(1));
        QCOMPARE(s.leechers.zero, quint64(1));
        QCOMPARE(s.leechers.positive, quint64(1));
        QCOMPARE(s.leechers.unknown, quint64(1));
    }
};
QTEST_APPLESS_MAIN(TestBep33Diagnostics)
#include "test_bep33_diagnostics.moc"
