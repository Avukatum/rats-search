#include "searchresultmodel.h"
#include "app/favorites_store.h"
#include "domain/content.h"
#include "format.h"
#include <QDateTime>
#include <QHash>
#include <QPair>
#include <algorithm>

using rats::domain::SearchHit;
using rats::domain::Torrent;

SearchResultModel::SearchResultModel(QObject* parent) : QAbstractTableModel(parent) { }

SearchResultModel::~SearchResultModel() { }

int SearchResultModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return results_.size();
}

int SearchResultModel::columnCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return ColumnCount;
}

void SearchResultModel::setFavoritesStore(rats::app::FavoritesStore* store)
{
    if (favorites_) disconnect(favorites_.data(), nullptr, this, nullptr);
    favorites_ = store;
    auto refresh = [this] {
        if (rowCount()) emit dataChanged(index(0, NameColumn), index(rowCount()-1, NameColumn), {FavoriteRole});
    };
    if (store) connect(store, &rats::app::FavoritesStore::favoritesChanged, this, refresh);
    refresh();
}

QVariant SearchResultModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= results_.size()) {
        return QVariant();
    }

    const SearchHit& hit = results_[index.row()];
    const Torrent& torrent = hit.torrent;

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case NameColumn:
            return torrent.name;
        case SizeColumn:
            return rats::ui::formatSize(torrent.size);
        case SeedersColumn:
            return torrent.knownSeeders();
        case LeechersColumn:
            return torrent.knownLeechers();
        case DateColumn:
            return rats::ui::formatDate(torrent.added);
        default:
            return QVariant();
        }
    } else if (role == Qt::TextAlignmentRole) {
        switch (index.column()) {
        case SeedersColumn:
        case LeechersColumn:
            return Qt::AlignCenter;
        case SizeColumn:
            return Qt::AlignRight;
        default:
            return Qt::AlignLeft;
        }
    } else if (role == Qt::ToolTipRole) {
        QString tip = QString("Info Hash: %1\nSeeders: %2\nLeechers: %3\nSize: %4\nFiles: %5")
                          .arg(torrent.hash)
                          .arg(rats::ui::formatCount(torrent.knownSeeders()))
                          .arg(rats::ui::formatCount(torrent.knownLeechers()))
                          .arg(rats::ui::formatSize(torrent.size))
                          .arg(torrent.files);
        // The row is tinted for these; say why, and name the peer it came from.
        if (hit.remote) {
            tip += QLatin1Char('\n')
                + (hit.sourcePeerId.isEmpty() ? tr("Not indexed locally — found on a remote peer")
                                              : tr("Not indexed locally — from peer %1").arg(hit.sourcePeerId.left(8)));
        }
        if (refreshing_.contains(torrent.hash.toLower()))
            tip += QLatin1Char('\n') + tr("Refreshing data...");
        return tip;
    }
    // Custom roles for delegate
    else if (role == ContentTypeRole) {
        // Content type as domain enum id (delegate converts back to ContentType)
        return rats::domain::toId(torrent.contentType);
    } else if (role == MatchingPathsRole) {
        // Highlighted file path snippets
        return hit.matchingPaths;
    } else if (role == RemoteRole) {
        return hit.remote;
    } else if (role == FavoriteRole) {
        return favorites_ && favorites_->isFavorite(torrent.hash);
    } else if (role == RefreshingRole) {
        return refreshing_.contains(torrent.hash.toLower());
    }

    return QVariant();
}

QVariant SearchResultModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return QVariant();
    }

    switch (section) {
    case NameColumn:
        return tr("Name");
    case SizeColumn:
        return tr("Size");
    case SeedersColumn:
        return tr("Seeders");
    case LeechersColumn:
        return tr("Leechers");
    case DateColumn:
        return tr("Date");
    default:
        return QVariant();
    }
}

void SearchResultModel::setRefreshing(const QString& hash, bool active)
{
    const QString key = hash.toLower();
    if (refreshing_.contains(key) == active) return;
    if (active) refreshing_.insert(key);
    else refreshing_.remove(key);
    for (int i = 0; i < results_.size(); ++i)
        if (results_[i].torrent.hash.compare(key, Qt::CaseInsensitive) == 0)
            emit dataChanged(index(i, 0), index(i, ColumnCount - 1), {RefreshingRole, Qt::ToolTipRole});
}

void SearchResultModel::setResults(const QVector<SearchHit>& results)
{
    beginResetModel();
    results_ = results;
    endResetModel();
    applyCurrentSort();
}

void SearchResultModel::addResult(const SearchHit& result)
{
    // Check for duplicates by hash
    for (int i = 0; i < results_.size(); ++i) {
        if (results_[i].torrent.hash.compare(result.torrent.hash, Qt::CaseInsensitive) == 0) {
            // Same torrent from two sources: local wins. A peer usually answers
            // after the local query has already filled the table, so without this
            // the row would keep the "remote" tint for a torrent we do have.
            if (results_[i].remote && !result.remote) {
                setLocalTorrent(result.torrent);
            }
            return; // Already exists
        }
    }

    beginInsertRows(QModelIndex(), results_.size(), results_.size());
    results_.append(result);
    endInsertRows();
    applyCurrentSort();
}

void SearchResultModel::clearResults()
{
    beginResetModel();
    results_.clear();
    endResetModel();
}

bool SearchResultModel::containsHash(const QString& hash) const
{
    return std::any_of(results_.cbegin(), results_.cend(), [&](const SearchHit& hit) {
        return hit.torrent.hash.compare(hash, Qt::CaseInsensitive) == 0;
    });
}

void SearchResultModel::updateCounts(const QString& hash, int seeders, int leechers, int completed)
{
    for (int i = 0; i < results_.size(); ++i) {
        auto& t = results_[i].torrent;
        if (t.hash.compare(hash, Qt::CaseInsensitive) != 0)
            continue;
        const bool changed = (seeders >= 0 && seeders != t.knownSeeders())
            || (leechers >= 0 && leechers != t.knownLeechers())
            || (completed >= 0 && completed != t.knownCompleted());
        if (!changed) return;
        t.applyKnownCounts(seeders, leechers, completed);
        emit dataChanged(index(i, 0), index(i, ColumnCount - 1), { Qt::DisplayRole, Qt::ToolTipRole });
        if (sortColumn_ == SeedersColumn || sortColumn_ == LeechersColumn)
            applyCurrentSort();
        return;
    }
}

void SearchResultModel::setLocalTorrent(const Torrent& torrent)
{
    for (int i = 0; i < results_.size(); ++i) {
        auto& hit = results_[i];
        if (hit.torrent.hash.compare(torrent.hash, Qt::CaseInsensitive) != 0)
            continue;
        const bool wasRemote = hit.remote;
        const bool countsChanged = hit.torrent.knownSeeders() != torrent.knownSeeders()
            || hit.torrent.knownLeechers() != torrent.knownLeechers();
        hit.torrent = torrent;
        hit.remote = false;
        hit.sourcePeerId.clear();
        // Refresh tint, tooltip and counts; preserve file-match paths and flags.
        emit dataChanged(index(i, 0), index(i, ColumnCount - 1));
        if ((wasRemote || countsChanged) && (sortColumn_ == SeedersColumn || sortColumn_ == LeechersColumn))
            applyCurrentSort();
        return;
    }
}

Torrent SearchResultModel::getTorrent(int row) const
{
    if (row >= 0 && row < results_.size()) {
        return results_[row].torrent;
    }
    return Torrent();
}

SearchHit SearchResultModel::getHit(int row) const
{
    if (row >= 0 && row < results_.size()) {
        return results_[row];
    }
    return SearchHit();
}

// =========================================================================
// File Search Results Methods
// =========================================================================

void SearchResultModel::addFileResult(const SearchHit& result)
{
    mergeFileResultIntoExisting(result);
}

void SearchResultModel::addFileResults(const QVector<SearchHit>& results)
{
    for (const SearchHit& result : results) {
        mergeFileResultIntoExisting(result);
    }
}

void SearchResultModel::mergeFileResultIntoExisting(const SearchHit& fileResult)
{
    // Check if this torrent already exists in results
    for (int i = 0; i < results_.size(); ++i) {
        if (results_[i].torrent.hash.compare(fileResult.torrent.hash, Qt::CaseInsensitive) == 0) {
            // Merge the matching paths into existing result
            const auto plainPath = [](QString path) {
                return path.remove(QStringLiteral("<b>")).remove(QStringLiteral("</b>"));
            };
            for (const QString& path : fileResult.matchingPaths) {
                const QString plain = plainPath(path);
                const auto& existing = results_[i].matchingPaths;
                if (std::none_of(existing.cbegin(), existing.cend(), [&](const QString& old) {
                        return plainPath(old) == plain;
                    })) {
                    results_[i].matchingPaths.append(path);
                }
            }
            // Keep fromFileMatch if either is a file match
            if (fileResult.fromFileMatch) {
                results_[i].fromFileMatch = true;
            }
            // A local match for a row a peer answered first proves we do have the
            // torrent, so the row stops being remote (see addResult()).
            if (results_[i].remote && !fileResult.remote) {
                setLocalTorrent(fileResult.torrent);
                return; // setLocalTorrent already notified all roles, including size hint
            }
            // Emit dataChanged for all columns of this row, including
            // Qt::SizeHintRole so the view recalculates the row height to accommodate
            // the file paths
            QModelIndex topLeft = index(i, 0);
            QModelIndex bottomRight = index(i, ColumnCount - 1);
            emit dataChanged(
                topLeft, bottomRight, { MatchingPathsRole, RemoteRole, Qt::ToolTipRole, Qt::SizeHintRole });
            return;
        }
    }

    // Torrent doesn't exist, add as new result
    beginInsertRows(QModelIndex(), results_.size(), results_.size());
    results_.append(fileResult);
    endInsertRows();
    applyCurrentSort();
}

void SearchResultModel::sort(int column, Qt::SortOrder order)
{
    if (column < 0 || column >= ColumnCount) {
        return;
    }

    sortColumn_ = column;
    sortOrder_ = order;
    applyCurrentSort();
}

void SearchResultModel::applyCurrentSort()
{
    if (sortColumn_ < 0 || sortColumn_ >= ColumnCount || results_.isEmpty()) {
        return;
    }

    const int column = sortColumn_;
    const Qt::SortOrder order = sortOrder_;

    emit layoutAboutToBeChanged();

    // Capture persistent indexes by hash so we can remap them after sorting
    const QModelIndexList oldPersistent = persistentIndexList();
    QVector<QPair<QPersistentModelIndex, QString>> persistentByHash;
    persistentByHash.reserve(oldPersistent.size());
    for (const QModelIndex& idx : oldPersistent) {
        if (idx.row() >= 0 && idx.row() < results_.size()) {
            persistentByHash.append({ QPersistentModelIndex(idx), results_[idx.row()].torrent.hash });
        }
    }

    auto lessThan = [column](const SearchHit& a, const SearchHit& b) {
        switch (column) {
        case NameColumn:
            return a.torrent.name.localeAwareCompare(b.torrent.name) < 0;
        case SizeColumn:
            return a.torrent.size < b.torrent.size;
        case SeedersColumn:
            return a.torrent.seeders < b.torrent.seeders;
        case LeechersColumn:
            return a.torrent.leechers < b.torrent.leechers;
        case DateColumn:
            return a.torrent.added < b.torrent.added;
        }
        return false;
    };

    std::stable_sort(results_.begin(), results_.end(), [&](const SearchHit& a, const SearchHit& b) {
        auto known = [column](const Torrent& t) {
            if (column == SeedersColumn) return t.knownSeeders() >= 0;
            if (column == LeechersColumn) return t.knownLeechers() >= 0;
            return true;
        };
        if (known(a.torrent) != known(b.torrent)) return known(a.torrent);
        return order == Qt::AscendingOrder ? lessThan(a, b) : lessThan(b, a);
    });

    // Rebuild a hash -> new row map to remap persistent indexes
    QHash<QString, int> rowByHash;
    rowByHash.reserve(results_.size());
    for (int i = 0; i < results_.size(); ++i) {
        rowByHash.insert(results_[i].torrent.hash, i);
    }
    for (const auto& pair : persistentByHash) {
        const int newRow = rowByHash.value(pair.second, -1);
        if (newRow >= 0) {
            changePersistentIndex(pair.first, index(newRow, pair.first.column()));
        } else {
            changePersistentIndex(pair.first, QModelIndex());
        }
    }

    emit layoutChanged();
}
