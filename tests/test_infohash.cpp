/**
 * @file test_infohash.cpp
 * @brief Unit tests for rats::infohash validation/normalisation helpers.
 *        Replaces the old test_utils.cpp (which tested hash length on the
 *        now-deleted TorrentInfo struct).
 */

#include <QtTest/QtTest>

#include "common/infohash.h"

class TestInfohash : public QObject {
    Q_OBJECT

private slots:
    void testIsValid_valid();
    void testIsValid_validUppercase();
    void testIsValid_empty();
    void testIsValid_tooShort();
    void testIsValid_tooLong();
    void testIsValid_nonHex();
    void testIsValid_nonHexBoundary();
    void testIsValid_nonAsciiDigits();
    void testNormalize_lowercases();
    void testNormalize_trims();
    void testLengthConstant();
    void testExactSearch();
};

void TestInfohash::testIsValid_valid()
{
    QVERIFY(rats::infohash::isValid("a94a8fe5ccb19ba61c4c0873d391e987982fbbd3"));
}

void TestInfohash::testIsValid_validUppercase()
{
    QVERIFY(rats::infohash::isValid("A94A8FE5CCB19BA61C4C0873D391E987982FBBD3"));
}

void TestInfohash::testIsValid_empty()
{
    QVERIFY(!rats::infohash::isValid(""));
}

void TestInfohash::testIsValid_tooShort()
{
    QVERIFY(!rats::infohash::isValid("abc123"));
    QVERIFY(!rats::infohash::isValid("a94a8fe5ccb19ba61c4c0873d391e987982fbbd")); // 39
}

void TestInfohash::testIsValid_tooLong()
{
    QVERIFY(!rats::infohash::isValid("a94a8fe5ccb19ba61c4c0873d391e987982fbbd3a")); // 41
}

void TestInfohash::testIsValid_nonHex()
{
    // 40 chars but with a non-hex letter 'g'/'z'
    QVERIFY(!rats::infohash::isValid("z94a8fe5ccb19ba61c4c0873d391e987982fbbdg"));
}

void TestInfohash::testIsValid_nonHexBoundary()
{
    // 'g' is just past 'f' — must be rejected
    QString h(40, 'g');
    QVERIFY(!rats::infohash::isValid(h));
    // all 'f' is valid hex
    QVERIFY(rats::infohash::isValid(QString(40, 'f')));
    // all digits is valid hex
    QVERIFY(rats::infohash::isValid(QString(40, '0')));
}

void TestInfohash::testIsValid_nonAsciiDigits()
{
    // QChar::isDigit() is true for every Unicode decimal digit, so validation
    // used to accept these — and data::rowIdFromHash() then derived 0 from them,
    // which Manticore reads as "assign me an id". Hex is ASCII only.
    QVERIFY(!rats::infohash::isValid(QString(40, QChar(0x0660)))); // Arabic-Indic zero
    QVERIFY(!rats::infohash::isValid(QString(39, QLatin1Char('a')) + QChar(0x0669)));
    QVERIFY(!rats::infohash::isValid(QString(40, QChar(0x0966)))); // Devanagari zero
}

void TestInfohash::testNormalize_lowercases()
{
    QCOMPARE(rats::infohash::normalize("A94A8FE5CCB19BA61C4C0873D391E987982FBBD3"),
        QString("a94a8fe5ccb19ba61c4c0873d391e987982fbbd3"));
}

void TestInfohash::testNormalize_trims()
{
    QCOMPARE(rats::infohash::normalize("  ABCDEF  "), QString("abcdef"));
}

void TestInfohash::testLengthConstant()
{
    QCOMPARE(rats::infohash::kLength, 40);
}

void TestInfohash::testExactSearch()
{
    using rats::infohash::parseSearch;
    const QString hex="0123456789abcdef0123456789abcdef01234567";
    const QString b32="AERUKZ4JVPG66AJDIVTYTK6N54ASGRLH";
    QCOMPARE(parseSearch("  "+hex.toUpper()+"  "),hex);
    QCOMPARE(parseSearch(b32),hex);
    QCOMPARE(parseSearch(b32.toLower()),hex);
    QCOMPARE(parseSearch("magnet:?xt=urn:btih:"+b32+"&dn=ignored&tr=udp%3A%2F%2Fexample.org"),hex);
    QCOMPARE(parseSearch("magnet:?xt=urn%3Abtih%3A"+hex+"&xt=urn:btmh:1220deadbeef"),hex);
    QCOMPARE(parseSearch("magnet:?xt=urn:btih:"+hex+"&xt=urn:btih:"+b32),hex);
    QVERIFY(parseSearch("prefix "+hex+" suffix").isEmpty());
    QVERIFY(parseSearch(hex+"a").isEmpty());
    QVERIFY(parseSearch("magnet:?dn="+hex).isEmpty());
    QVERIFY(parseSearch("magnet:?xt=urn:btmh:1220deadbeef").isEmpty());
    QVERIFY(parseSearch("magnet:?xt=urn:btih:"+hex+"&xt=urn:btih:"+QString(40,'f')).isEmpty());
    QVERIFY(parseSearch("magnet:?xt=urn:btih:"+hex+"&xt=urn:btih:bad").isEmpty());
    QVERIFY(parseSearch("magnet:?xt=urn:btih:"+hex+"&dn=%zz").isEmpty());
    QVERIFY(parseSearch(QString(32,'1')).isEmpty());
}

QTEST_MAIN(TestInfohash)
#include "test_infohash.moc"
