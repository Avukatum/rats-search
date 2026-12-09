#include "torrenttablewidget.h"
#include "searchresultmodel.h"
#include "torrentitemdelegate.h"
#include "torrentmenu.h"
#include "app/application.h"
#include "app/favorites_store.h"
#include "data/torrent_repository.h"
#include "services/tracker_service.h"

#include <QHeaderView>
#include <QMenu>
#include <QTableView>
#include <QVBoxLayout>

TorrentTableWidget::TorrentTableWidget(QWidget* parent) : QWidget(parent)
{
    mainLayout_ = new QVBoxLayout(this);
    // Top margin keeps the page's own content off the main tab bar — without it
    // the category tabs of the Top page butt straight up against the tabs above
    // them and the two rows read as one.
    mainLayout_->setContentsMargins(0, 8, 0, 0);
    mainLayout_->setSpacing(0);

    setupTable();
}

TorrentTableWidget::~TorrentTableWidget() = default;

void TorrentTableWidget::setupTable()
{
    tableView_ = new QTableView(this);
    model_ = new SearchResultModel(this);
    TorrentItemDelegate* delegate = new TorrentItemDelegate(this);

    tableView_->setModel(model_);
    tableView_->setItemDelegate(delegate);
    tableView_->setSelectionBehavior(QAbstractItemView::SelectRows);
    tableView_->setSelectionMode(QAbstractItemView::SingleSelection);
    tableView_->setAlternatingRowColors(true);
    // Start with no sort indicator, so enabling sorting does not immediately
    // re-sort by column 0 and destroy the order the page loaded with (top = by
    // seeders, feed = by date). SearchResultModel::sort() then takes over on the
    // first header click, and setResults() re-applies it across refreshes.
    tableView_->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    tableView_->setSortingEnabled(true);
    tableView_->horizontalHeader()->setStretchLastSection(true);
    tableView_->verticalHeader()->setVisible(false);
    tableView_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tableView_->setShowGrid(false);
    tableView_->setMouseTracking(true);
    tableView_->setContextMenuPolicy(Qt::CustomContextMenu);

    // Column widths (Name / Size / Seeders / Leechers / Date)
    tableView_->setColumnWidth(0, 500);
    tableView_->setColumnWidth(1, 100);
    tableView_->setColumnWidth(2, 80);
    tableView_->setColumnWidth(3, 80);
    tableView_->setColumnWidth(4, 120);

    connect(tableView_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
        [this](const QModelIndex& current, const QModelIndex&) { handleSelectionRow(current); });
    connect(tableView_, &QTableView::doubleClicked, this, &TorrentTableWidget::handleDoubleClicked);
    connect(tableView_, &QTableView::customContextMenuRequested, this, &TorrentTableWidget::handleContextMenu);

    mainLayout_->addWidget(tableView_, 1);
}

void TorrentTableWidget::setApplication(rats::app::Application* app)
{
    app_ = app;
    model_->setFavoritesStore(app_ ? app_->favorites() : nullptr);
    if (app_ && app_->trackers()) {
        connect(app_->trackers(), &rats::service::TrackerService::countsUpdated,
            model_, &SearchResultModel::updateCounts, Qt::UniqueConnection);
        connect(app_->trackers(), &rats::service::TrackerService::refreshStateChanged,
            model_, &SearchResultModel::setRefreshing, Qt::UniqueConnection);
        for (const auto& hash : app_->trackers()->activeChecks())
            model_->setRefreshing(hash, true);
    }
    if (app_ && app_->torrents()) {
        connect(app_->torrents(), &rats::data::TorrentRepository::torrentUpdated, this,
            [this](const QString& hash) {
                if (!model_->containsHash(hash)) return;
                if (const auto stored = app_->torrents()->get(hash, false))
                    model_->updateCounts(hash, stored->knownSeeders(), stored->knownLeechers(), stored->knownCompleted());
            });
    }
    onApplicationSet();
}

void TorrentTableWidget::onApplicationSet()
{
    refresh();
}

void TorrentTableWidget::onSelectionChanged(const rats::domain::Torrent&, bool)
{
    // Default: no-op.
}

rats::domain::Torrent TorrentTableWidget::selectedTorrent() const
{
    QModelIndex index = tableView_->currentIndex();
    if (index.isValid()) {
        return model_->getTorrent(index.row());
    }
    return rats::domain::Torrent();
}

QStringList TorrentTableWidget::loadedHashes() const
{
    QStringList hashes;
    for (int i = 0; i < model_->rowCount(); ++i)
        hashes.append(model_->getTorrent(i).hash);
    return hashes;
}

QHeaderView* TorrentTableWidget::columnHeader() const
{
    return tableView_->horizontalHeader();
}

void TorrentTableWidget::setResults(const QVector<rats::domain::SearchHit>& hits)
{
    model_->setResults(hits);
}

void TorrentTableWidget::setTorrents(const QVector<rats::domain::Torrent>& torrents)
{
    QVector<rats::domain::SearchHit> hits;
    hits.reserve(torrents.size());
    for (const rats::domain::Torrent& t : torrents) {
        rats::domain::SearchHit hit;
        hit.torrent = t;
        // Feed/favorites and previously loaded pages may carry old snapshots.
        if (app_ && app_->torrents()) {
            if (const auto stored = app_->torrents()->get(t.hash, false)) {
                hit.torrent.applyKnownCounts(stored->knownSeeders(), stored->knownLeechers(), stored->knownCompleted());
            }
        }
        if (app_ && app_->trackers()) app_->trackers()->applyRecentCounts(hit.torrent);
        hits.append(hit);
    }
    model_->setResults(hits);
}

void TorrentTableWidget::handleSelectionRow(const QModelIndex& current)
{
    if (current.isValid()) {
        rats::domain::Torrent torrent = model_->getTorrent(current.row());
        bool valid = torrent.isValid();
        onSelectionChanged(torrent, valid);
        if (valid) {
            emit torrentSelected(torrent);
        }
    } else {
        onSelectionChanged(rats::domain::Torrent(), false);
    }
}

void TorrentTableWidget::handleDoubleClicked(const QModelIndex& index)
{
    if (index.isValid()) {
        rats::domain::Torrent torrent = model_->getTorrent(index.row());
        if (torrent.isValid()) {
            emit torrentDoubleClicked(torrent);
        }
    }
}

void TorrentTableWidget::handleContextMenu(const QPoint& pos)
{
    QModelIndex index = tableView_->indexAt(pos);
    if (!index.isValid())
        return;

    rats::domain::Torrent torrent = model_->getTorrent(index.row());
    if (!torrent.isValid())
        return;

    QMenu* menu = buildContextMenu(torrent);
    if (!menu)
        return;
    menu->exec(tableView_->viewport()->mapToGlobal(pos));
    menu->deleteLater();
}

QMenu* TorrentTableWidget::buildContextMenu(const rats::domain::Torrent& torrent)
{
    QMenu* menu = new QMenu(this);
    rats::ui::addStandardTorrentMenu(menu, this, torrent, app_ ? app_->favorites() : nullptr,
        [this](const rats::domain::Torrent& t) { emit exportTorrentRequested(t); },
        [this](const rats::domain::Torrent& t) {
            for (int row = 0; row < model_->rowCount(); ++row) {
                if (model_->getTorrent(row).hash == t.hash) {
                    tableView_->setCurrentIndex(model_->index(row, 0));
                    break;
                }
            }
            emit torrentSelected(t);
        });

    return menu;
}
