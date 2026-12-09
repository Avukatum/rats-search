#ifndef SEARCHRESULTMODEL_H
#define SEARCHRESULTMODEL_H

#include "domain/torrent.h"
#include <QAbstractTableModel>
#include <QVector>
#include <QSet>
#include <QPointer>
namespace rats::app { class FavoritesStore; }

/**
 * @brief SearchResultModel - Table model for displaying search results
 * Supports both torrent search results and file search results with highlighted
 * paths. Rows are stored as rats::domain::SearchHit (torrent + how it was
 * matched).
 */
class SearchResultModel : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column { NameColumn = 0, SizeColumn, SeedersColumn, LeechersColumn, DateColumn, ColumnCount };

    // Custom data roles, read by TorrentItemDelegate.
    enum DataRole {
        ContentTypeRole = Qt::UserRole + 1, // domain::ContentType id
        MatchingPathsRole = Qt::UserRole + 2, // QStringList of highlighted file paths
        RemoteRole = Qt::UserRole + 3, // true if absent from the local index
        RefreshingRole = Qt::UserRole + 4,
        FavoriteRole = Qt::UserRole + 5
    };

    explicit SearchResultModel(QObject* parent = nullptr);
    ~SearchResultModel();

    // QAbstractTableModel interface
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;

    // Custom methods for torrent results
    void setResults(const QVector<rats::domain::SearchHit>& results);
    void addResult(const rats::domain::SearchHit& result);
    void clearResults();
    bool containsHash(const QString& hash) const;
    void updateCounts(const QString& hash, int seeders, int leechers, int completed);
    void setLocalTorrent(const rats::domain::Torrent& torrent);
    void setRefreshing(const QString& hash, bool active);
    void setFavoritesStore(rats::app::FavoritesStore* store);

    // File search results methods
    void addFileResult(const rats::domain::SearchHit& result);
    void addFileResults(const QVector<rats::domain::SearchHit>& results);

    // Access methods
    rats::domain::Torrent getTorrent(int row) const;
    // Full hit including remote provenance (source peer), needed to fetch a
    // remote torrent's file list on demand.
    rats::domain::SearchHit getHit(int row) const;
    int resultCount() const { return results_.size(); }

private:
    void mergeFileResultIntoExisting(const rats::domain::SearchHit& fileResult);
    void applyCurrentSort();

    QVector<rats::domain::SearchHit> results_;
    QSet<QString> refreshing_;
    QPointer<rats::app::FavoritesStore> favorites_;
    int sortColumn_ = -1;
    Qt::SortOrder sortOrder_ = Qt::DescendingOrder;
};

#endif // SEARCHRESULTMODEL_H
