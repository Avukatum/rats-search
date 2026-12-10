/**
 * @file test_query.cpp
 * @brief Unit tests for the rats::data SQL escaping and SelectQuery builder.
 *        Replaces the old test_sphinxql.cpp. Covers the escaping that must NOT
 *        double single quotes (Manticore driver quirk) and the ORDER BY
 *        identifier guard that closes the old injection hole.
 */

#include <QJsonArray>
#include <QJsonObject>
#include <QtTest/QtTest>

#include "data/query.h"

using namespace rats::data;

class TestQuery : public QObject {
    Q_OBJECT

private slots:
    // escape()
    void testEscape_simple();
    void testEscape_singleQuote();
    void testEscape_doubleQuote();
    void testEscape_backslash();
    void testEscape_newlineTabCr();
    void testEscape_complex();
    void testEscape_empty();

    // quote()
    void testQuote_simple();
    void testQuote_singleQuote_notDoubled();
    void testQuote_cyrillicWithQuote();

    // formatValue()
    void testFormatValue_int();
    void testFormatValue_longlong();
    void testFormatValue_double();
    void testFormatValue_string();
    void testFormatValue_stringWithQuotes();
    void testFormatValue_null();
    void testFormatValue_jsonObject();
    void testFormatValue_jsonArray();

    // escapeMatch()
    void testEscapeMatch_plain();
    void testEscapeMatch_operators();
    void testEscapeMatch_keepsWildcard();
    void testRussianExpansion();
    void testMixedLatinExpansion();
    void testYToI();

    // substitute()
    void testSubstitute_noParams();
    void testSubstitute_singleString();
    void testSubstitute_intAndString();
    void testSubstitute_quotedJson_notDoubled();
    void testSubstitute_cyrillicJson();

    // isIdentifier()
    void testIsIdentifier();

    // SelectQuery
    void testSelect_all();
    void testSelect_columns();
    void testSelect_whereEq();
    void testSelect_whereInIds();
    void testSelect_whereInIds_empty();
    void testSelect_whereRaw();
    void testSelect_orderByLimit();
    void testSelect_matchAgainst();

    // SelectQuery injection guard
    void testSelect_orderBy_rejectsInjection();
    void testSelect_orderBy_rejectsSpaces();
    void testSelect_orderBy_acceptsIdentifier();
};

// ============================================================================
// escape()
// ============================================================================

void TestQuery::testEscape_simple()
{
    QCOMPARE(sql::escape("hello world"), QString("hello world"));
}

void TestQuery::testEscape_singleQuote()
{
    QCOMPARE(sql::escape("it's a test"), QString("it\\'s a test"));
}

void TestQuery::testEscape_doubleQuote()
{
    QCOMPARE(sql::escape("say \"hello\""), QString("say \\\"hello\\\""));
}

void TestQuery::testEscape_backslash()
{
    QCOMPARE(sql::escape("path\\to\\file"), QString("path\\\\to\\\\file"));
}

void TestQuery::testEscape_newlineTabCr()
{
    QCOMPARE(sql::escape("a\nb"), QString("a\\nb"));
    QCOMPARE(sql::escape("a\tb"), QString("a\\tb"));
    QCOMPARE(sql::escape("a\rb"), QString("a\\rb"));
}

void TestQuery::testEscape_complex()
{
    const QString input = "It's a \"complex\" test\nwith\\special\tchars";
    const QString expected = "It\\'s a \\\"complex\\\" test\\nwith\\\\special\\tchars";
    QCOMPARE(sql::escape(input), expected);
}

void TestQuery::testEscape_empty()
{
    QVERIFY(sql::escape("").isEmpty());
}

// ============================================================================
// quote()
// ============================================================================

void TestQuery::testQuote_simple()
{
    QCOMPARE(sql::quote("hello"), QString("'hello'"));
}

void TestQuery::testQuote_singleQuote_notDoubled()
{
    const QString result = sql::quote("it's test");
    QCOMPARE(result, QString("'it\\'s test'"));
    QVERIFY(!result.contains("''")); // must NOT double quotes
    QVERIFY(result.contains("\\'"));
}

void TestQuery::testQuote_cyrillicWithQuote()
{
    // Regression: Cyrillic filenames with quotes caused parse errors when the
    // driver doubled quotes instead of backslash-escaping.
    const QString result = sql::quote(QString::fromUtf8("Обучение в 1С' -- 2012.pdf"));
    QCOMPARE(result, QString::fromUtf8("'Обучение в 1С\\' -- 2012.pdf'"));
}

// ============================================================================
// formatValue()
// ============================================================================

void TestQuery::testFormatValue_int()
{
    QCOMPARE(sql::formatValue(QVariant(42)), QString("42"));
}

void TestQuery::testFormatValue_longlong()
{
    QCOMPARE(sql::formatValue(QVariant(static_cast<qint64>(9876543210LL))), QString("9876543210"));
}

void TestQuery::testFormatValue_double()
{
    QCOMPARE(sql::formatValue(QVariant(3.14)), QString("3.14"));
}

void TestQuery::testFormatValue_string()
{
    QCOMPARE(sql::formatValue(QVariant(QString("hello"))), QString("'hello'"));
}

void TestQuery::testFormatValue_stringWithQuotes()
{
    QCOMPARE(sql::formatValue(QVariant(QString("it's a 'test'"))), QString("'it\\'s a \\'test\\''"));
}

void TestQuery::testFormatValue_null()
{
    // Manticore has no NULL; null/invalid becomes ''
    QCOMPARE(sql::formatValue(QVariant()), QString("''"));
}

void TestQuery::testFormatValue_jsonObject()
{
    QJsonObject obj;
    obj["name"] = "test's value";
    obj["size"] = 42;
    const QString result = sql::formatValue(QVariant(obj));
    QVERIFY(result.startsWith("'"));
    QVERIFY(result.endsWith("'"));
    QVERIFY(!result.contains("''")); // backslash-escaped, never doubled
}

void TestQuery::testFormatValue_jsonArray()
{
    QJsonArray arr;
    arr.append("a");
    arr.append(2);
    const QString result = sql::formatValue(QVariant(arr));
    QVERIFY(result.startsWith("'"));
    QVERIFY(result.endsWith("'"));
    QVERIFY(result.contains("\"a\"") || result.contains("a"));
}

// ============================================================================
// escapeMatch()
// ============================================================================

void TestQuery::testEscapeMatch_plain()
{
    QCOMPARE(sql::escapeMatch("ubuntu linux"), QString("ubuntu linux"));
}

void TestQuery::testEscapeMatch_operators()
{
    // Extended-query operators must be backslash-escaped.
    const QString result = sql::escapeMatch("(foo | bar) @field");
    QVERIFY(result.contains("\\("));
    QVERIFY(result.contains("\\)"));
    QVERIFY(result.contains("\\|"));
    QVERIFY(result.contains("\\@"));
}

void TestQuery::testEscapeMatch_keepsWildcard()
{
    // '*' is intentionally left intact so prefix search keeps working.
    QCOMPARE(sql::escapeMatch("ubu*"), QString("ubu*"));
}

// ============================================================================
// substitute()
// ============================================================================

void TestQuery::testSubstitute_noParams()
{
    QCOMPARE(sql::substitute("SELECT * FROM test", {}), QString("SELECT * FROM test"));
}

void TestQuery::testSubstitute_singleString()
{
    QVariantList params;
    params << QVariant(QString("hello"));
    QCOMPARE(sql::substitute("SELECT * FROM test WHERE name = ?", params),
        QString("SELECT * FROM test WHERE name = 'hello'"));
}

void TestQuery::testSubstitute_intAndString()
{
    QVariantList params;
    params << QVariant(QString("some data")) << QVariant(123);
    QCOMPARE(sql::substitute("INSERT INTO feed (data, id) VALUES (?, ?)", params),
        QString("INSERT INTO feed (data, id) VALUES ('some data', 123)"));
}

void TestQuery::testSubstitute_quotedJson_notDoubled()
{
    // The original bug: JSON data with filenames containing single quotes.
    QVariantList params;
    params << QVariant(QString(R"({"path":"file's name.txt","size":100})")) << QVariant(1);
    const QString result = sql::substitute("INSERT INTO feed (data, id) VALUES (?, ?)", params);
    QVERIFY(result.contains("\\'"));
    QVERIFY(!result.contains("''"));
    QCOMPARE(result,
        QString("INSERT INTO feed (data, id) VALUES ('{\\\"path\\\":\\\"file\\'s name.txt\\\",\\\"size\\\":100}', 1)"));
}

void TestQuery::testSubstitute_cyrillicJson()
{
    const QString jsonData
        = QString::fromUtf8(R"({"files":[{"path":"1C/Кашаев -- 'Обучение в 1С' -- 2012.pdf","size":1144147}]})");
    QVariantList params;
    params << QVariant(jsonData) << QVariant(1);
    const QString result = sql::substitute("INSERT INTO feed (data, id) VALUES (?, ?)", params);
    QVERIFY(!result.contains("''"));
    QVERIFY(result.contains("\\'"));
    QVERIFY(result.startsWith("INSERT INTO feed (data, id) VALUES ('"));
    QVERIFY(result.endsWith(", 1)"));
}

// ============================================================================
// isIdentifier()
// ============================================================================

void TestQuery::testIsIdentifier()
{
    QVERIFY(sql::isIdentifier("seeders"));
    QVERIFY(sql::isIdentifier("content_type"));
    QVERIFY(sql::isIdentifier("_x"));
    QVERIFY(sql::isIdentifier("col9"));

    QVERIFY(!sql::isIdentifier(""));
    QVERIFY(!sql::isIdentifier("9col")); // starts with digit
    QVERIFY(!sql::isIdentifier("seeders DESC")); // contains space
    QVERIFY(!sql::isIdentifier("a; DROP")); // injection attempt
    QVERIFY(!sql::isIdentifier("a-b")); // hyphen
}

// ============================================================================
// SelectQuery
// ============================================================================

void TestQuery::testSelect_all()
{
    QCOMPARE(SelectQuery("torrents").build(), QString("SELECT * FROM torrents"));
}

void TestQuery::testSelect_columns()
{
    QCOMPARE(SelectQuery("torrents").columns("id, hash").build(), QString("SELECT id, hash FROM torrents"));
}

void TestQuery::testSelect_whereEq()
{
    QCOMPARE(SelectQuery("torrents").whereEq("hash", QString("abc")).build(),
        QString("SELECT * FROM torrents WHERE hash = 'abc'"));
}

void TestQuery::testSelect_whereInIds()
{
    // Row ids are rendered bare: they are qint64, so there is nothing to quote,
    // and Manticore only reaches its docid index for an unquoted id.
    const QString sql = SelectQuery("torrents").whereInIds("id", { 7, 4310523244133776513LL }).build();
    QCOMPARE(sql, QString("SELECT * FROM torrents WHERE id IN (7, 4310523244133776513)"));
}

void TestQuery::testSelect_whereInIds_empty()
{
    // Empty IN must match nothing, never produce invalid SQL.
    QCOMPARE(SelectQuery("torrents").whereInIds("id", {}).build(), QString("SELECT * FROM torrents WHERE 1 = 0"));
}

void TestQuery::testSelect_whereRaw()
{
    QCOMPARE(
        SelectQuery("torrents").whereRaw("size > 100").build(), QString("SELECT * FROM torrents WHERE size > 100"));
    // Empty raw condition is ignored.
    QCOMPARE(SelectQuery("torrents").whereRaw("").build(), QString("SELECT * FROM torrents"));
}

void TestQuery::testSelect_orderByLimit()
{
    const QString sql = SelectQuery("torrents").whereRaw("seeders > 0").orderBy("seeders", true).limit(20, 10).build();
    QCOMPARE(sql, QString("SELECT * FROM torrents WHERE seeders > 0 ORDER BY seeders DESC LIMIT 20,10"));
}

void TestQuery::testSelect_matchAgainst()
{
    const QString sql = SelectQuery("torrents").matchAgainst("ubuntu").build();
    QCOMPARE(sql, QString("SELECT * FROM torrents WHERE MATCH('ubuntu')"));
}

// ============================================================================
// SelectQuery injection guard — the key regression
// ============================================================================

void TestQuery::testSelect_orderBy_rejectsInjection()
{
    // A non-identifier ORDER BY column must be silently dropped, never spliced.
    const QString sql = SelectQuery("torrents").orderBy("seeders; DROP TABLE torrents", true).build();
    QVERIFY(!sql.contains("DROP"));
    QVERIFY(!sql.contains("ORDER BY"));
    QCOMPARE(sql, QString("SELECT * FROM torrents"));
}

void TestQuery::testSelect_orderBy_rejectsSpaces()
{
    // "seeders DESC" as a single column is not a bare identifier -> dropped.
    const QString sql = SelectQuery("torrents").orderBy("seeders DESC", false).build();
    QVERIFY(!sql.contains("ORDER BY"));
}

void TestQuery::testSelect_orderBy_acceptsIdentifier()
{
    const QString sql = SelectQuery("torrents").orderBy("added", false).build();
    QCOMPARE(sql, QString("SELECT * FROM torrents ORDER BY added ASC"));
}

void TestQuery::testRussianExpansion()
{
    const auto simple = sql::expandSearch(QStringLiteral("Брат"), true);
    QCOMPARE(simple.peerQueries, (QStringList{QStringLiteral("Брат"), QStringLiteral("brat")}));
    const auto yo = sql::expandSearch(QStringLiteral("Чёрный лёд"), true);
    QVERIFY(yo.peerQueries.contains(QStringLiteral("Черный лед")));
    QVERIFY(yo.peerQueries.contains(QStringLiteral("chyornyy lyod")));
    QVERIFY(yo.peerQueries.contains(QStringLiteral("chernyy led")));
    QVERIFY(yo.matchExpression.contains(QStringLiteral(" | ")));
    QVERIFY(yo.peerQueries.size() <= 6);
    const auto mixed = sql::expandSearch(QStringLiteral("Брат 2 1080p*"), true);
    QVERIFY(mixed.peerQueries.contains(QStringLiteral("brat 2 1080p*")));
    const auto literal = sql::expandSearch(QStringLiteral("Брат | @name"), true);
    QVERIFY(literal.matchExpression.contains(QStringLiteral("\\|")));
    QVERIFY(literal.matchExpression.contains(QStringLiteral("\\@")));
    QVERIFY(sql::expandSearch(QStringLiteral("Ubuntu"), true).matchExpression.isEmpty());
    QVERIFY(sql::expandSearch(QStringLiteral("Брат"), false).matchExpression.isEmpty());
    QVERIFY(sql::expandSearch(QStringLiteral("magnet:?dn=Брат"), true).matchExpression.isEmpty());
    QVERIFY(sql::expandSearch(QString(512, QChar(0x0435)), true).peerQueries.size() <= 6);
}

void TestQuery::testMixedLatinExpansion()
{
    const auto box = sql::expandSearch(QStringLiteral("Чёрный ящик"), true);
    QVERIFY(box.matchExpression.contains(QStringLiteral("chernyi")));
    QVERIFY(box.matchExpression.contains(QStringLiteral("yashchik")));
    QVERIFY(box.matchExpression.contains(QStringLiteral("chjornyi")));
    QVERIFY(box.matchExpression.contains(QStringLiteral("iaschik")));
    QVERIFY(box.peerQueries.size() <= 6);
    QVERIFY(sql::expandSearch(QStringLiteral("Юрий"), true).matchExpression.contains(QStringLiteral("yurii")));
    QVERIFY(sql::expandSearch(QStringLiteral("Жизнь"), true).matchExpression.contains(QStringLiteral("jizn")));
    const auto sister = sql::expandSearch(QStringLiteral("Тайны моей сестры"), true);
    QVERIFY(sister.matchExpression.contains(QStringLiteral("taynyi")));
    QVERIFY(sister.matchExpression.contains(QStringLiteral("sestryi")));
    QVERIFY(sister.matchExpression.contains(QStringLiteral("moey")));
    QVERIFY(sister.peerQueries.contains(QStringLiteral("tayny moey sestry")));
    QVERIFY(!sister.peerQueries.contains(QStringLiteral("taynyi moey sestryi")));
    QVERIFY(sister.peerQueries.size() <= 6);
    const auto longWord = sql::expandSearch(QString(512, QChar(0x044f)), true);
    QVERIFY(longWord.peerQueries.size() <= 6);
    QVERIFY(longWord.matchExpression.size() <= 8192);
}

void TestQuery::testYToI()
{
    auto e = sql::expandSearch(QStringLiteral("Ангелы падают"), true);
    QVERIFY(e.matchExpression.contains(QStringLiteral("angeli")));
    QVERIFY(e.matchExpression.contains(QStringLiteral("angely")));
    QVERIFY(e.matchExpression.contains(QStringLiteral("angelyi")));
    QVERIFY(e.matchExpression.contains(QStringLiteral("angeli_padayut")));
    const auto underscore = sql::expandSearch(QStringLiteral("ангелы_падают"), true);
    QVERIFY(underscore.matchExpression.contains(QStringLiteral("angeli_padayut")));
    QVERIFY(underscore.matchExpression.contains(QStringLiteral("angeli")));
    QVERIFY(underscore.matchExpression.contains(QStringLiteral("padayut")));
    QVERIFY(sql::expandSearch(QStringLiteral("тайный город"), true).matchExpression.contains(QStringLiteral("taynyj")));
}

QTEST_MAIN(TestQuery)
#include "test_query.moc"
