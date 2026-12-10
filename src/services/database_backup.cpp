#include "services/database_backup.h"
#include "services/database_exporter.h"
#include "services/database_dump.h"
#include "data/database.h"
#include "data/torrent_repository.h"
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QUuid>
#include <algorithm>

namespace rats::service {
namespace {
constexpr qint64 kFreeReserve = 256LL * 1024 * 1024;
struct Counts {
    qint64 torrents = 0, files = 0, totalSize = 0, fileRows = 0, fileEntries = 0;
};
struct Generation {
    QString path;
    QDateTime created;
    qint64 torrents = 0, bytes = 0;
};
void fail(QString* error, const QString& reason) { if (error) *error = reason; }
QString identity(const DatabaseBackup::Options& o)
{
    const QFileInfo info(o.dataDirectory);
    QString dir = info.canonicalFilePath();
    if (dir.isEmpty()) dir = info.absoluteFilePath();
#ifdef Q_OS_WIN
    dir = dir.toCaseFolded();
#endif
    return QString::fromLatin1(QCryptographicHash::hash(dir.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
}
QString prefix(const DatabaseBackup::Options& o) { return QStringLiteral("krats-auto-") + identity(o) + QLatin1Char('-'); }
QString manifestPath(const QString& path) { return path + QStringLiteral(".json"); }
QJsonObject manifest(const QString& path)
{
    QFile f(manifestPath(path));
    if (QFileInfo(f.fileName()).isSymLink() || !f.open(QIODevice::ReadOnly) || f.size() > 16384) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}
bool number(const QJsonObject& o, const char* key, qint64& n)
{
    bool ok = false;
    n = o[QLatin1String(key)].toString().toLongLong(&ok);
    return ok && n >= 0;
}
QVector<Generation> generations(const DatabaseBackup::Options& o)
{
    QDir dir(DatabaseBackup::directory(o));
    QVector<Generation> list;
    const auto files = dir.entryInfoList({prefix(o) + QStringLiteral("*.ratsdb")}, QDir::Files | QDir::NoSymLinks);
    const QRegularExpression name(QStringLiteral("^") + QRegularExpression::escape(prefix(o))
        + QStringLiteral("[0-9]{8}-[0-9]{6}-[0-9]{3}-[0-9a-fA-F-]{36}\\.ratsdb$"));
    for (const auto& file : files) {
        if (!name.match(file.fileName()).hasMatch()) continue;
        const auto m = manifest(file.absoluteFilePath());
        qint64 n = 0, size = 0;
        const auto created = QDateTime::fromString(m["createdUtc"].toString(), Qt::ISODateWithMs);
        if (m["kind"].toString() != QStringLiteral("krats-index-backup-v1") || m["database"].toString() != identity(o)
            || m["file"].toString() != file.fileName() || !created.isValid()
            || !number(m,"torrents",n) || !number(m,"bytes",size) || size != file.size()
            || m["sha256"].toString().size() != 64) continue;
        list.append({file.absoluteFilePath(),created,n,size});
    }
    std::sort(list.begin(),list.end(),[](const auto& a,const auto& b){ return a.created > b.created; });
    return list;
}
bool hashFile(const QString& path, QString* digest, QString* error, const CancelToken* cancel = nullptr)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { fail(error,f.errorString()); return false; }
    QCryptographicHash h(QCryptographicHash::Sha256);
    while (!f.atEnd()) {
        if (cancel && cancel->cancelled()) { fail(error,QStringLiteral("Backup cancelled")); return false; }
        const auto bytes = f.read(1024*1024);
        if (bytes.isEmpty()) { fail(error,f.errorString()); return false; }
        h.addData(bytes);
    }
    *digest = QString::fromLatin1(h.result().toHex());
    return true;
}
bool inspectDump(const QString& path, Counts& c, QString* error, const CancelToken* cancel = nullptr,
    const std::function<void(qint64,qint64)>& progress = {})
{
    DumpReader reader;
    if (!reader.open(path,error)) return false;
    QVector<domain::Torrent> batch;
    QString readError;
    while (reader.readBatch(batch,&readError)) {
        if (cancel && cancel->cancelled()) { fail(error,QStringLiteral("Backup cancelled")); return false; }
        for (const auto& t : batch) {
            if (!t.isValid() || t.name.isEmpty() || t.files < 0 || t.size < 0) {
                fail(error,QStringLiteral("Invalid torrent in backup")); return false;
            }
            ++c.torrents;
            c.files += t.files;
            c.totalSize += t.size;
            if (!t.fileList.isEmpty()) ++c.fileRows;
            c.fileEntries += t.fileList.size();
        }
        if (progress) progress(c.torrents,reader.offset());
    }
    if (!readError.isEmpty() || !reader.complete() || reader.offset() != reader.fileSize()
        || reader.footer().torrents != c.torrents || reader.footer().files != c.files
        || reader.footer().totalSize != c.totalSize) {
        fail(error,readError.isEmpty()?QStringLiteral("Incomplete backup or footer totals differ"):readError);
        return false;
    }
    return true;
}
bool same(const Counts& a,const Counts& b)
{
    return a.torrents==b.torrents && a.files==b.files && a.totalSize==b.totalSize
        && a.fileRows==b.fileRows && a.fileEntries==b.fileEntries;
}
bool sourceCounts(data::Database* db,Counts& c)
{
    bool ok = false;
    const auto t = db->query(QStringLiteral("SELECT COUNT(*) AS cnt, SUM(files) AS numfiles, SUM(size) AS totalsize FROM torrents"),{},&ok);
    if (!ok || t.size()!=1) return false;
    c.torrents=t.first().value("cnt").toLongLong();
    c.files=t.first().value("numfiles").toLongLong();
    c.totalSize=t.first().value("totalsize").toLongLong();
    const auto f=db->query(QStringLiteral("SELECT COUNT(*) AS cnt FROM files"),{},&ok);
    if (!ok || f.size()!=1) return false;
    c.fileRows=f.first().value("cnt").toLongLong();
    return c.torrents>=0 && c.files>=0 && c.totalSize>=0 && c.fileRows>=0;
}
}
QString DatabaseBackup::directory(const Options& o)
{
    return o.directory.trimmed().isEmpty() ? QDir(o.dataDirectory).filePath(QStringLiteral("backups")) : o.directory.trimmed();
}
bool DatabaseBackup::due(const QDateTime& last,const QDateTime& now,int hours)
{
    return !last.isValid() || hours==0 || last>now || last.secsTo(now)>=qint64(hours)*3600;
}
QDateTime DatabaseBackup::lastSuccessful(const Options& o)
{
    const auto g=generations(o);
    return g.isEmpty()?QDateTime():g.first().created;
}
bool DatabaseBackup::verify(const QString& path,QString* error)
{
    const auto m=manifest(path);
    Counts expected, actual;
    qint64 bytes=0;
    QString digest;
    if (m["kind"].toString()!=QStringLiteral("krats-index-backup-v1")
        || m["file"].toString()!=QFileInfo(path).fileName()
        || !number(m,"bytes",bytes) || QFileInfo(path).size()!=bytes
        || !number(m,"torrents",expected.torrents) || !number(m,"files",expected.files)
        || !number(m,"totalSize",expected.totalSize) || !number(m,"fileRows",expected.fileRows)
        || !number(m,"fileEntries",expected.fileEntries) || m["sha256"].toString().size()!=64) {
        fail(error,QStringLiteral("Backup manifest missing or invalid")); return false;
    }
    if (!hashFile(path,&digest,error)) return false;
    if (digest!=m["sha256"].toString()) { fail(error,QStringLiteral("Backup SHA-256 mismatch")); return false; }
    if (!inspectDump(path,actual,error)) return false;
    if (!same(actual,expected)) { fail(error,QStringLiteral("Backup manifest totals differ")); return false; }
    return true;
}
DatabaseBackup::Result DatabaseBackup::runAtStartup(data::Database* db,data::TorrentRepository* repository,
    const Options& o,const CancelToken& cancel,const std::function<void()>& started,
    const std::function<void(qint64,qint64)>& progress)
{
    Result r;
    if (!o.enabled && !o.requested) return r;
    const auto now=QDateTime::currentDateTimeUtc();
    const QString target=directory(o);
    if (!o.requested && !due(lastSuccessful(o),now,o.intervalHours)) return r;
    r.attempted=true;
    if (!QDir::isAbsolutePath(target) || !QDir().mkpath(target)) {
        r.error=QStringLiteral("Cannot create backup directory"); return r;
    }
    const QString targetCanonical=QFileInfo(target).canonicalFilePath();
    if (targetCanonical.isEmpty()) { r.error=QStringLiteral("Cannot resolve backup directory"); return r; }
    const QString dbCanonical=QFileInfo(QDir(o.dataDirectory).filePath(QStringLiteral("database"))).canonicalFilePath();
    const QString rel=QDir(dbCanonical).relativeFilePath(targetCanonical);
    if (!dbCanonical.isEmpty() && (rel==QStringLiteral(".") || (!QDir::isAbsolutePath(rel) && rel!=QStringLiteral("..") && !rel.startsWith(QStringLiteral("../"))))) {
        r.error=QStringLiteral("Backup directory must not be inside the active database"); return r;
    }
    QDir dir(targetCanonical);
    QLockFile lock(dir.filePath(prefix(o)+QStringLiteral("backup.lock")));
    if (!lock.tryLock(0)) { r.error=QStringLiteral("Backup directory is locked"); return r; }
    const auto prior=generations(o);
    if (!o.requested && !due(prior.isEmpty()?QDateTime():prior.first().created,now,o.intervalHours)) {
        r.attempted=false; return r;
    }
    QStorageInfo storage(targetCanonical);
    if (!storage.isReady() || storage.bytesAvailable()<kFreeReserve ||
        (!prior.isEmpty() && storage.bytesAvailable()-kFreeReserve<prior.first().bytes)) {
        r.error=QStringLiteral("Insufficient free space for backup"); return r;
    }
    Counts expected;
    if (!db || !repository || !repository->primaryTablesAvailable() || !sourceCounts(db,expected)) {
        r.error=QStringLiteral("Database unavailable for backup"); return r;
    }
    if (started) started();
    const QString basename=prefix(o)+now.toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"))+
        QLatin1Char('-')+QUuid::createUuid().toString(QUuid::WithoutBraces)+QStringLiteral(".ratsdb");
    const QString final=dir.filePath(basename), temp=final+QStringLiteral(".part");
    dump::Header header;
    header.client=o.clientVersion; header.created=now; header.torrents=expected.torrents;
    DatabaseExporter exporter(repository);
    bool lowSpace=false;
    const auto written=exporter.run(temp,header,cancel,[&](qint64 n,qint64 b){
        storage.refresh();
        if (storage.bytesAvailable()<kFreeReserve) { lowSpace=true; cancel.cancel(); }
        if (progress) progress(n,b);
    });
    Counts actual, after;
    if (!written.ok || cancel.cancelled()) {
        QFile::remove(temp);
        r.error=lowSpace?QStringLiteral("Insufficient free space during backup"):written.error;
        if (r.error.isEmpty()) r.error=QStringLiteral("Backup cancelled");
        return r;
    }
    expected.fileEntries=written.fileEntries;
    if (written.torrents!=expected.torrents || written.fileRows!=expected.fileRows
        || !inspectDump(temp,actual,&r.error,&cancel,progress) || !same(expected,actual)
        || !sourceCounts(db,after) || after.torrents!=expected.torrents || after.files!=expected.files
        || after.totalSize!=expected.totalSize || after.fileRows!=expected.fileRows || !repository->primaryTablesAvailable()) {
        QFile::remove(temp);
        if (r.error.isEmpty()) r.error=QStringLiteral("Backup does not match the source database");
        return r;
    }
    QString digest;
    if (!hashFile(temp,&digest,&r.error,&cancel) || cancel.cancelled() || !QFile::rename(temp,final)) {
        QFile::remove(temp);
        if (r.error.isEmpty()) r.error=QStringLiteral("Could not publish verified backup");
        return r;
    }
    const QJsonObject m{{"kind","krats-index-backup-v1"},{"database",identity(o)},{"file",basename},
        {"createdUtc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},{"sha256",digest},
        {"bytes",QString::number(QFileInfo(final).size())},{"torrents",QString::number(actual.torrents)},
        {"files",QString::number(actual.files)},{"totalSize",QString::number(actual.totalSize)},
        {"fileRows",QString::number(actual.fileRows)},{"fileEntries",QString::number(actual.fileEntries)}};
    QSaveFile meta(manifestPath(final));
    const auto json=QJsonDocument(m).toJson(QJsonDocument::Compact);
    if (!meta.open(QIODevice::WriteOnly) || meta.write(json)!=json.size() || !meta.commit()) {
        r.error=QStringLiteral("Backup data saved but manifest could not be published; previous copies preserved"); return r;
    }
    r.ok=true; r.path=final;
    qInfo()<<"[Backup] published"<<final<<"torrents"<<actual.torrents<<"fileRows"<<actual.fileRows<<"fileEntries"<<actual.fileEntries;
    // Never let an unexpectedly smaller index rotate away a larger known copy.
    bool decreased=false;
    for (const auto& g:prior) if (g.torrents>actual.torrents) decreased=true;
    if (decreased) {
        qWarning()<<"[Backup] index smaller than an older generation; retaining all previous copies";
    } else if (o.retention>0) {
        const auto all=generations(o);
        for (int i=o.retention;i<all.size();++i) {
            if (all[i].path==final) continue;
            if (QFile::remove(all[i].path)) QFile::remove(manifestPath(all[i].path));
        }
    }
    return r;
}
}
