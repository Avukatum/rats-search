#include "services/indexing_service.h"

#include "data/torrent_repository.h"
#include "domain/content_classifier.h"
#include "services/filter_policy.h"

#include <QDebug>
#include <QSet>
#include <QStringList>

namespace rats::service {

IndexingService::IndexingService(data::TorrentRepository* repository, FilterPolicy* filter, QObject* parent)
    : QObject(parent), repository_(repository), filter_(filter)
{
}

IndexingService::Result IndexingService::insert(domain::Torrent torrent, bool checkAutomatically)
{
    Result result;
    if (!repository_->writable()) { result.error = QStringLiteral("Database writes are blocked"); return result; }

    if (!torrent.isValid()) {
        result.error = QStringLiteral("Invalid hash");
        return result;
    }
    if (torrent.name.isEmpty()) {
        result.error = QStringLiteral("Empty torrent name");
        return result;
    }

    // One lookup serves both halves of this method: it answers the dedup question
    // below and is handed to add() further down, so a torrent the crawler has
    // never seen costs a single docid query instead of one here and another
    // inside add().
    const data::TorrentRepository::RowSlot slot = repository_->resolve(torrent.hash, /*withRow*/ true);
    if (!slot.lookupOk) { result.error = QStringLiteral("Database lookup failed"); return result; }

    // Already indexed? Merge what the incoming copy adds over the stored one
    // (e.g. from a peer) and return the stored entity.
    if (slot.stored) {
        domain::Torrent existing = *slot.stored;
        result.success = true;
        result.alreadyExists = true;
        result.torrent = existing;

        // Backfill the file list when the stored copy has none but the incoming
        // one does. This heals a metadata-only row into a complete torrent
        // instead of leaving the two out of sync.
        if (!torrent.fileList.isEmpty()) {
            bool filesOk = false;
            const auto files = repository_->filesOf(existing.hash, &filesOk);
            if (!filesOk || ((existing.files == 0 || files.isEmpty()) && !repository_->updateFiles(existing.hash, torrent.fileList))) {
                result.success = result.alreadyExists = false;
                result.error = QStringLiteral("Database file list lookup or write failed");
                return result;
            }
            if (existing.files == 0 || files.isEmpty()) {
                existing.fileList = torrent.fileList;
                existing.files = torrent.fileList.size();
                result.torrent = existing;
            }
        }

        if (torrent.good > existing.good || torrent.bad > existing.bad) {
            existing.good = qMax(existing.good, torrent.good);
            existing.bad = qMax(existing.bad, torrent.bad);
            if (!repository_->update(existing)) {
                result.success = result.alreadyExists = false;
                result.error = QStringLiteral("Database update failed");
                return result;
            }
            result.torrent = existing;
        }
        return result;
    }

    if (torrent.contentType == domain::ContentType::Unknown)
        domain::ContentClassifier::classify(torrent);

    if (filter_) {
        if (const QString reason = filter_->rejectionReason(torrent); !reason.isEmpty()) {
            qInfo() << "[Indexing] rejected" << torrent.hash << "-" << reason;
            result.error = QStringLiteral("Rejected: ") + reason;
            return result;
        }
    }

    // The slot resolved above is still the one this hash maps to; add() only has
    // to trust it, not look it up again.
    if (!repository_->add(torrent, slot)) {
        result.error = slot.collided() ? QStringLiteral("Row id belongs to a different torrent")
                                       : QStringLiteral("Database insert failed");
        return result;
    }

    result.success = true;
    result.torrent = torrent;
    qInfo() << "[Indexing] indexed" << torrent.hash << torrent.name.left(50)
            << "size:" << (torrent.size / (1024 * 1024)) << "MB files:" << torrent.files;

    emit torrentIndexed(torrent);
    if (checkAutomatically) emit torrentIndexedForScrape(torrent);
    return result;
}

IndexingService::BatchResult IndexingService::insertBatch(
    QVector<domain::Torrent> torrents, const BatchOptions& options)
{
    BatchResult result;
    if (!repository_->writable()) { result.error = QStringLiteral("Database writes are blocked"); return result; }
    if (torrents.isEmpty())
        return result;

    // 1. Validate and de-duplicate inside the batch itself. A dump can carry the
    //    same hash twice (two exports concatenated); letting both through would
    //    insert one row and then treat the second one as new as well.
    QVector<domain::Torrent> candidates;
    candidates.reserve(torrents.size());
    QSet<QString> seen;
    for (const domain::Torrent& t : torrents) {
        if (!t.isValid() || t.name.isEmpty()) {
            ++result.invalid;
            continue;
        }
        if (seen.contains(t.hash))
            continue;
        seen.insert(t.hash);
        candidates.append(t);
    }
    if (candidates.isEmpty())
        return result;

    // 2. Dedupe against the index with one lookup for the whole batch instead of
    //    a get() per torrent. Like insert(), this happens BEFORE classification
    //    and filtering: an already-stored torrent keeps its row and merges, and
    //    is never re-classified or re-judged by a filter it predates.
    QStringList hashes;
    hashes.reserve(candidates.size());
    for (const domain::Torrent& t : candidates)
        hashes << t.hash;
    QSet<QString> collided;
    bool lookupOk = false;
    const QHash<QString, domain::Torrent> existing = repository_->getMany(hashes, &collided, &lookupOk);
    if (!lookupOk) { result.error = QStringLiteral("Database batch lookup failed"); return result; }
    QStringList fileHashes;
    if (options.mergeExisting) {
        for (const auto& t : candidates)
            if (existing.contains(t.hash) && !t.fileList.isEmpty()) fileHashes << t.hash;
    }
    QHash<QString, QVector<domain::File>> existingFiles;
    if (!fileHashes.isEmpty()) {
        existingFiles = repository_->filesOf(fileHashes, &lookupOk);
        if (!lookupOk) { result.error = QStringLiteral("Database file list lookup failed"); return result; }
    }

    QVector<domain::Torrent> fresh;
    fresh.reserve(candidates.size());

    for (domain::Torrent& incoming : candidates) {
        // A torrent whose row id is held by a different one cannot be written
        // without destroying that one, so it is dropped here rather than in the
        // repository — the batch write below has no way to skip a single row.
        if (collided.contains(incoming.hash)) {
            ++result.collided;
            continue;
        }

        auto it = existing.constFind(incoming.hash);
        if (it == existing.constEnd()) {
            if (incoming.contentType == domain::ContentType::Unknown)
                domain::ContentClassifier::classify(incoming);
            if (options.applyFilters && filter_ && !filter_->accepts(incoming)) {
                ++result.rejected;
                continue;
            }
            fresh.append(incoming);
            continue;
        }

        ++result.merged;
        if (!options.mergeExisting)
            continue;

        // Same merge rules as insert(): heal a metadata-only row with the file
        // list the incoming copy carries, and keep the higher vote counts.
        domain::Torrent stored = *it;
        // Keep the in-memory copy in step with what updateFiles() just wrote:
        // update() below REPLACEs the whole row from this snapshot, so a stale
        // files == 0 here would undo the backfill and leave the row claiming no
        // files while the files table holds the list — which also re-triggers
        // this branch (and its statistics delta) on every later import.
        if (!incoming.fileList.isEmpty() && (stored.files == 0 || existingFiles.value(stored.hash).isEmpty())) {
            if (!repository_->updateFiles(stored.hash, incoming.fileList)) {
                result.error = QStringLiteral("Database file list write failed");
                return result;
            }
            stored.fileList = incoming.fileList;
            stored.files = incoming.fileList.size();
        }

        if (incoming.good > stored.good || incoming.bad > stored.bad) {
            stored.good = qMax(stored.good, incoming.good);
            stored.bad = qMax(stored.bad, incoming.bad);
            if (!repository_->update(stored)) { result.error = QStringLiteral("Database update failed"); return result; }
        }
    }

    // 3. Everything genuinely new goes in as one multi-row write.
    if (!fresh.isEmpty()) {
        bool writeOk = false;
        result.inserted = repository_->addMany(fresh, &writeOk);
        if (!writeOk) result.error = QStringLiteral("Database batch write failed");
    }

    return result;
}

bool IndexingService::accepts(const domain::Torrent& torrent) const
{
    return !filter_ || filter_->accepts(torrent);
}

} // namespace rats::service
