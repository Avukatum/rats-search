#ifndef RATS_COMMON_NAMING_REGEX_H
#define RATS_COMMON_NAMING_REGEX_H

#include <QRegularExpression>
#include <QString>

namespace rats::common {

inline QString legacyRussianEnglishRegex()
{
    return QString::fromUtf8(R"(^[А-Яа-я0-9A-Za-z.!@?#"$%&:;() *\+,\/;\-=[\\\]\^_{|}<>\u0400-\u04FF]+$)");
}
inline QString russianEnglishRegex()
{
    return QString::fromUtf8(R"((?-i)\A[\x20-\x7EА-Яа-яЁё№«»–—…“”‘’]+\z)");
}
inline QString cyrillicEnglishRegex()
{
    return QString::fromUtf8(R"((?-i)\A[\x20-\x7E\x{0400}-\x{04FF}№«»–—…“”‘’]+\z)");
}
inline QString englishRegex()
{
    return QString::fromLatin1(R"((?-i)\A[\x20-\x7E]+\z)");
}
inline QRegularExpression compileNameRegex(const QString& pattern)
{
    return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption);
}
inline QString nameRegexError(const QString& pattern)
{
    if (pattern.isEmpty()) return {};
    const auto re = compileNameRegex(pattern);
    return re.isValid() ? QString() : QStringLiteral("%1 (offset %2)")
        .arg(re.errorString()).arg(re.patternErrorOffset());
}

} // namespace rats::common
#endif
