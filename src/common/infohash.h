#ifndef RATS_COMMON_INFOHASH_H
#define RATS_COMMON_INFOHASH_H

#include <QString>
#include <QByteArray>
#include <QUrl>
#include <QUrlQuery>

namespace rats {

// A BitTorrent v1 info-hash is a 40-character hex SHA-1 digest. This is the one
// place that validates and normalises it; never hand-roll `hash.length() !=
// 40`.
namespace infohash {

inline constexpr int kLength = 40;

inline bool isValid(const QString& hash)
{
    if (hash.length() != kLength)
        return false;
    for (QChar c : hash) {
        // ASCII hex only. QChar::isDigit() is true for every Unicode decimal
        // digit — Arabic-Indic ٠١٢, Devanagari ०१२, and so on — so it used to
        // accept 40 characters that no hex parser can read. data::rowIdFromHash()
        // then derived 0 from them, which Manticore reads as "assign me an id":
        // a row nothing could ever address by hash again.
        const char16_t u = c.unicode();
        const bool isHex = (u >= u'0' && u <= u'9') || (u >= u'a' && u <= u'f') || (u >= u'A' && u <= u'F');
        if (!isHex)
            return false;
    }
    return true;
}

// Normalised form used everywhere internally: lower-case hex.
inline QString normalize(const QString& hash)
{
    return hash.trimmed().toLower();
}

// Strict input parser for search only; download/export parsers keep their existing contract.
inline bool isMagnetInput(const QString& input)
{
    return input.trimmed().startsWith(QStringLiteral("magnet:"), Qt::CaseInsensitive);
}
inline QString decodeSearchToken(const QString& token)
{
    if (isValid(token)) return token.toLower();
    if (token.size()!=32) return {};
    QByteArray bytes;
    unsigned bits=0, value=0;
    for (QChar ch : token) {
        auto c=ch.unicode();
        if (c>='a' && c<='z') c-=('a'-'A');
        unsigned digit;
        if (c>='A' && c<='Z') digit=c-'A';
        else if (c>='2' && c<='7') digit=c-'2'+26;
        else return {};
        value=(value<<5)|digit; bits+=5;
        if (bits>=8) { bits-=8; bytes.append(static_cast<char>((value>>bits)&255)); value&=(1u<<bits)-1; }
    }
    return bytes.size()==20 && !bits ? QString::fromLatin1(bytes.toHex()) : QString();
}
inline QString parseSearch(const QString& input)
{
    const auto text=input.trimmed();
    if (!isMagnetInput(text)) return decodeSearchToken(text);
    if (!text.startsWith(QStringLiteral("magnet:?"),Qt::CaseInsensitive)) return {};
    const auto url=QUrl::fromEncoded(text.toUtf8(),QUrl::StrictMode);
    if (!url.isValid() || url.hasFragment() || !url.hasQuery()) return {};
    QString found;
    for (const auto& pair:QUrlQuery(url).queryItems(QUrl::FullyDecoded)) {
        if (pair.first.compare(QStringLiteral("xt"),Qt::CaseInsensitive)!=0 ||
            !pair.second.startsWith(QStringLiteral("urn:btih:"),Qt::CaseInsensitive)) continue;
        const auto h=decodeSearchToken(pair.second.mid(9));
        if (h.isEmpty() || (!found.isEmpty() && found!=h)) return {};
        found=h;
    }
    return found;
}

} // namespace infohash
} // namespace rats

#endif // RATS_COMMON_INFOHASH_H
