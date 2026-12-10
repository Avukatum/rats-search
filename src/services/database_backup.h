#ifndef RATS_SERVICE_DATABASE_BACKUP_H
#define RATS_SERVICE_DATABASE_BACKUP_H
#include "services/database_worker.h"
#include <QDateTime>
#include <QString>
#include <functional>
namespace rats::data { class Database; class TorrentRepository; }
namespace rats::service {
// Private logical backup. Called only before any app-owned database writers
// start. Never reuse the peer-serving snapshot or prune arbitrary user files.
class DatabaseBackup {
public:
    struct Options {
        QString dataDirectory, directory, clientVersion;
        bool enabled = true, requested = false;
        int intervalHours = 8, retention = 3;
    };
    struct Result { bool attempted = false, ok = false; QString path, error; };
    static QString directory(const Options& options);
    static bool due(const QDateTime& last, const QDateTime& now, int intervalHours);
    static QDateTime lastSuccessful(const Options& options);
    static bool verify(const QString& path, QString* error = nullptr);
    static Result runAtStartup(data::Database*, data::TorrentRepository*, const Options&, const CancelToken&,
        const std::function<void()>& started = {}, const std::function<void(qint64,qint64)>& progress = {});
};
}
#endif
