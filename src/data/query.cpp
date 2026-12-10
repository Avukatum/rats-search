#include "data/query.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaType>
#include <QRegularExpression>
#include <utility>

namespace rats::data::sql {

QString escape(const QString& value)
{
    QString result = value;
    result.replace('\\', QLatin1String("\\\\"));
    result.replace('\'', QLatin1String("\\'"));
    result.replace('"', QLatin1String("\\\""));
    result.replace('\n', QLatin1String("\\n"));
    result.replace('\r', QLatin1String("\\r"));
    result.replace('\t', QLatin1String("\\t"));
    result.replace(QChar('\0'), QLatin1String("\\0"));
    return result;
}

QString quote(const QString& value)
{
    return QLatin1Char('\'') + escape(value) + QLatin1Char('\'');
}

static QString jsonToCompactString(const QVariant& value)
{
    if (value.typeId() == QMetaType::QJsonObject)
        return QString::fromUtf8(QJsonDocument(value.toJsonObject()).toJson(QJsonDocument::Compact));
    if (value.typeId() == QMetaType::QJsonArray)
        return QString::fromUtf8(QJsonDocument(value.toJsonArray()).toJson(QJsonDocument::Compact));
    if (value.typeId() == QMetaType::QVariantMap)
        return QString::fromUtf8(
            QJsonDocument(QJsonObject::fromVariantMap(value.toMap())).toJson(QJsonDocument::Compact));
    return QString();
}

QString formatValue(const QVariant& value)
{
    if (value.isNull() || !value.isValid())
        return QStringLiteral("''"); // Manticore has no NULL

    switch (value.typeId()) {
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::Long:
    case QMetaType::ULong:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Double:
    case QMetaType::Float:
        return value.toString();
    case QMetaType::QJsonObject:
    case QMetaType::QJsonArray:
    case QMetaType::QVariantMap:
        return quote(jsonToCompactString(value));
    default:
        return quote(value.toString());
    }
}

QString escapeMatch(const QString& userQuery)
{
    // Manticore extended full-text operators. '*' is intentionally excluded so
    // prefix/wildcard search keeps working. Backslash is escaped first so we do
    // not double-escape the escapes we add.
    static const QString specials = QStringLiteral("\\!\"$()-/<@^|~");
    QString result;
    result.reserve(userQuery.size() + 8);
    for (QChar c : userQuery) {
        if (specials.contains(c))
            result += QLatin1Char('\\');
        result += c;
    }
    return result;
}


namespace {

bool isRussian(QChar c)
{
    const ushort u = c.toLower().unicode();
    return (u >= 0x0430 && u <= 0x044f) || u == 0x0451;
}

void appendUnique(QStringList& list, const QString& value)
{
    if (!value.trimmed().isEmpty() && !list.contains(value, Qt::CaseInsensitive))
        list.append(value);
}

QString foldYo(QString text)
{
    text.replace(QChar(0x0451), QChar(0x0435));
    text.replace(QChar(0x0401), QChar(0x0415));
    return text;
}

// At most two additional spellings. Favor the folded form, then single
// substitutions from right to left; never enumerate combinations.
QStringList cyrillicVariants(const QString& text, int limit)
{
    QStringList variants{ text };
    const QString folded = foldYo(text);
    appendUnique(variants, folded);
    for (qsizetype i = folded.size(); i > 0 && variants.size() < limit; --i) {
        const QChar c = folded.at(i - 1);
        if (c.toLower().unicode() != 0x0435) continue;
        QString alternative = folded;
        alternative[i - 1] = QChar(c.isUpper() ? 0x0401 : 0x0451);
        appendUnique(variants, alternative);
    }
    return variants;
}

QString transliterate(const QString& text, int profile)
{
    // а..я; ё is outside this range. Three whole-query profiles, not
    // independent combinations of ambiguous letters.
    static const char* const base[] = {
        "a","b","v","g","d","e","zh","z","i","y","k","l","m","n","o","p",
        "r","s","t","u","f","kh","ts","ch","sh","shch","","y","","e","yu","ya"
    };
    QString out;
    bool russianRun = false;
    bool emitted = false;
    for (QChar c : text) {
        if (!isRussian(c)) {
            if (russianRun && !emitted) return {};
            russianRun = emitted = false;
            out += c;
            continue;
        }
        russianRun = true;
        const ushort u = c.toLower().unicode();
        const char* latin = u == 0x0451 ? (profile == 0 ? "yo" : profile == 1 ? "e" : "jo") : base[u - 0x0430];
        if (profile != 0) {
            switch (u) {
            case 0x0439: if (profile == 2) latin = "j"; break;
            case 0x0445: latin = "h"; break;
            case 0x0446: latin = "c"; break;
            case 0x0449: latin = "sch"; break;
            case 0x044e: if (profile == 2) latin = "ju"; break;
            case 0x044f: if (profile == 2) latin = "ja"; break;
            default: break;
            }
        }
        if (*latin) emitted = true;
        out += QString::fromLatin1(latin);
    }
    if (russianRun && !emitted) return {};
    return out;
}

// Keep the original three profiles for the wire-compatible P2P expansion.
// Locally, alternatives may combine across letters of the same word.
constexpr qsizetype kLatinVariantsPerWord = 32;
constexpr qsizetype kLatinVariantsPerQuery = 128;
constexpr qsizetype kLatinMatchBudget = 8192;

QStringList latinLetters(QChar c, bool includeI)
{
    if (!isRussian(c)) return {QString(c)};
    switch (c.toLower().unicode()) {
    case 0x0451: return {"yo", "e", "jo"};
    case 0x0436: return {"zh", "j"};
    case 0x0439: return {"y", "j", "i"};
    case 0x0445: return {"kh", "h"};
    case 0x0446: return {"ts", "c"};
    case 0x0449: return {"shch", "sch"};
    case 0x044b: return includeI ? QStringList{"y", "yi", "i"} : QStringList{"y", "yi"};
    case 0x044e: return {"yu", "ju", "iu"};
    case 0x044f: return {"ya", "ja", "ia"};
    default: return {transliterate(QString(c), 0)};
    }
}

QStringList latinWordVariants(const QString& word, bool extended = true)
{
    // Do not turn a run made solely of hard/soft signs into a wildcard or
    // silently drop a whole search term. The legacy branch rejects such runs.
    if (transliterate(word, 0).isEmpty()) return {};
    QStringList result;
    for (int p = 0; p < 3; ++p) appendUnique(result, transliterate(word, p));
    // Preserve all v19 alternatives first; use remaining capacity for new ones.
    for (bool includeI : {false, true}) {
    if (includeI && (!extended || !word.contains(QChar(0x044b), Qt::CaseInsensitive))) break;
    QStringList partial{QString()};
    for (QChar c : word) {
        const auto letters = latinLetters(c, includeI);
        QStringList next;
        for (const auto& prefix : partial) {
            for (const auto& letter : letters) {
                const auto variant = prefix + letter;
                if (!next.contains(variant, Qt::CaseInsensitive)) next.append(variant);
                if (next.size() >= kLatinVariantsPerWord) break;
            }
            if (next.size() >= kLatinVariantsPerWord) break;
        }
        partial = std::move(next);
    }
    for (const auto& variant : partial) {
        if (result.size() >= kLatinVariantsPerWord) break;
        appendUnique(result, variant);
    }
    if (result.size() >= kLatinVariantsPerWord) break;
    }
    return result;
}

QString groupedLatin(const QString& query, bool extended = true)
{
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}_*]+"));
    QString result;
    qsizetype end = 0, alternatives = 0;
    auto it = word.globalMatch(query);
    while (it.hasNext()) {
        const auto match = it.next();
        result += escapeMatch(query.mid(end, match.capturedStart() - end));
        const auto token = match.captured();
        bool russian = false;
        for (QChar c : token) if (isRussian(c)) { russian = true; break; }
        if (!russian) {
            result += escapeMatch(token);
        } else {
            const auto variants = latinWordVariants(token, extended);
            if (variants.isEmpty()) return {};
            alternatives += variants.size();
            if (alternatives > kLatinVariantsPerQuery) return {};
            QStringList escaped;
            for (const auto& variant : variants) escaped.append(escapeMatch(variant));
            result += escaped.size() == 1 ? escaped.first()
                : QStringLiteral("(") + escaped.join(QStringLiteral(" | ")) + QStringLiteral(")");
        }
        if (result.size() > kLatinMatchBudget) return {};
        end = match.capturedEnd();
    }
    result += escapeMatch(query.mid(end));
    return result.size() <= kLatinMatchBudget ? result : QString();
}

QString groupedCyrillic(const QString& query)
{
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}_*]+"));
    QString result;
    qsizetype end = 0;
    auto it = word.globalMatch(query);
    while (it.hasNext()) {
        const auto match = it.next();
        result += escapeMatch(query.mid(end, match.capturedStart() - end));
        const QStringList variants = cyrillicVariants(match.captured(), 4);
        QStringList escaped;
        for (const QString& variant : variants) escaped.append(escapeMatch(variant));
        result += escaped.size() == 1 ? escaped.first()
                                      : QStringLiteral("(") + escaped.join(QStringLiteral(" | ")) + QStringLiteral(")");
        end = match.capturedEnd();
    }
    result += escapeMatch(query.mid(end));
    return result;
}

} // namespace

SearchExpansion expandSearch(const QString& query, bool enabled)
{
    SearchExpansion result;
    result.peerQueries.append(query);
    // Bound generated expression length, leave hash/magnet and non-Russian
    // searches exactly on the legacy path.
    if (!enabled || query.size() > 512 || query.trimmed().startsWith(QStringLiteral("magnet:"), Qt::CaseInsensitive))
        return result;
    bool russian = false;
    for (QChar c : query) if (isRussian(c)) { russian = true; break; }
    if (!russian) return result;

    result.peerQueries = cyrillicVariants(query, 3);
    const QString original = escapeMatch(query);
    QStringList branches{ groupedCyrillic(query) };
    for (int profile = 0; profile < 3; ++profile) {
        const QString latin = transliterate(query, profile);
        if (latin.isEmpty()) continue;
        appendUnique(result.peerQueries, latin);
        appendUnique(branches, escapeMatch(latin));
    }
    // In a Cyrillic phrase an underscore between words can mean a space.
    // Preserve the original and the three legacy peer queries; expand the
    // normalized spelling only in the local MATCH expression.
    QString localQuery = query;
    static const QRegularExpression cyrillicSeparator(QStringLiteral("(?<=[А-Яа-яЁё])_+(?=[А-Яа-яЁё])"));
    localQuery.replace(cyrillicSeparator, QStringLiteral(" "));
    if (localQuery != query) appendUnique(branches, groupedCyrillic(localQuery));
    auto combinedLatin = groupedLatin(localQuery);
    // Keep the existing whole-query branches, including punctuation semantics;
    // if the budget is exceeded, only the legacy expansion is used.
    qsizetype existingLength = 0;
    for (const auto& branch : branches) existingLength += branch.size() + 5;
    if (combinedLatin.isEmpty() || existingLength + combinedLatin.size() + 5 > kLatinMatchBudget)
        combinedLatin = groupedLatin(localQuery, false);
    if (!combinedLatin.isEmpty() && existingLength + combinedLatin.size() + 5 <= kLatinMatchBudget)
        appendUnique(branches, combinedLatin);
    // Two-word titles may have an underscore indexed as part of a single token.
    // Add literal joined alternatives, not wildcards or a schema change.
    static const QRegularExpression twoWords(QStringLiteral("^([А-Яа-яЁё]+)\\s+([А-Яа-яЁё]+)$"));
    const auto joined = twoWords.match(localQuery.trimmed());
    if (joined.hasMatch() && !combinedLatin.isEmpty()) {
        const auto first = latinWordVariants(joined.captured(1));
        const auto second = latinWordVariants(joined.captured(2));
        qsizetype budget = kLatinVariantsPerQuery - first.size() - second.size();
        qsizetype length = existingLength + combinedLatin.size() + 5;
        QStringList alternatives;
        for (const auto& a : first) {
            for (const auto& b : second) {
                if (budget <= 0 || alternatives.size() >= kLatinVariantsPerWord) break;
                const auto term = escapeMatch(a + QLatin1Char('_') + b);
                if (length + term.size() + 5 > kLatinMatchBudget) break;
                appendUnique(alternatives, term); --budget; length += term.size() + 5;
            }
        }
        if (!alternatives.isEmpty()) appendUnique(branches, alternatives.join(QStringLiteral(" | ")));
    }
    if (branches.size() > 1 || branches.first() != original) {
        for (QString& branch : branches)
            branch = QStringLiteral("(") + branch + QStringLiteral(")");
        result.matchExpression = branches.join(QStringLiteral(" | "));
    }
    return result;
}

QString substitute(const QString& sql, const QVariantList& params)
{
    if (params.isEmpty())
        return sql;

    QString result;
    result.reserve(sql.size() + params.size() * 32);
    int paramIndex = 0;
    for (QChar c : sql) {
        if (c == QLatin1Char('?') && paramIndex < params.size())
            result += formatValue(params[paramIndex++]);
        else
            result += c;
    }
    return result;
}

bool isIdentifier(const QString& identifier)
{
    if (identifier.isEmpty())
        return false;
    const QChar first = identifier.at(0);
    if (!first.isLetter() && first != QLatin1Char('_'))
        return false;
    for (QChar c : identifier) {
        if (!c.isLetterOrNumber() && c != QLatin1Char('_'))
            return false;
    }
    return true;
}

} // namespace rats::data::sql

namespace rats::data {

SelectQuery::SelectQuery(QString table) : table_(std::move(table)) { }

SelectQuery& SelectQuery::columns(const QString& expr)
{
    columns_ = expr;
    return *this;
}

SelectQuery& SelectQuery::matchAgainst(const QString& userQuery)
{
    conditions_ << QStringLiteral("MATCH(%1)").arg(sql::quote(sql::escapeMatch(userQuery)));
    return *this;
}

SelectQuery& SelectQuery::whereEq(const QString& column, const QVariant& value)
{
    conditions_ << QStringLiteral("%1 = %2").arg(column, sql::formatValue(value));
    return *this;
}

SelectQuery& SelectQuery::whereInIds(const QString& column, const QVector<qint64>& values)
{
    if (values.isEmpty()) {
        conditions_ << QStringLiteral("1 = 0"); // empty IN matches nothing
        return *this;
    }
    QStringList rendered;
    rendered.reserve(values.size());
    for (qint64 v : values)
        rendered << QString::number(v);
    conditions_ << QStringLiteral("%1 IN (%2)").arg(column, rendered.join(QLatin1String(", ")));
    return *this;
}

SelectQuery& SelectQuery::whereRaw(const QString& condition)
{
    if (!condition.isEmpty())
        conditions_ << condition;
    return *this;
}

SelectQuery& SelectQuery::orderBy(const QString& column, bool descending)
{
    // Defence in depth: silently ignore a column that is not a bare identifier,
    // so a caller mistake can never turn into SQL injection.
    if (sql::isIdentifier(column))
        orderClause_
            = QStringLiteral(" ORDER BY %1 %2").arg(column, descending ? QLatin1String("DESC") : QLatin1String("ASC"));
    return *this;
}

SelectQuery& SelectQuery::limit(int offset, int count)
{
    limitClause_ = QStringLiteral(" LIMIT %1,%2").arg(offset).arg(count);
    return *this;
}

QString SelectQuery::build() const
{
    QString sql = QStringLiteral("SELECT %1 FROM %2").arg(columns_, table_);
    if (!conditions_.isEmpty())
        sql += QStringLiteral(" WHERE ") + conditions_.join(QLatin1String(" AND "));
    sql += orderClause_;
    sql += limitClause_;
    return sql;
}

} // namespace rats::data
