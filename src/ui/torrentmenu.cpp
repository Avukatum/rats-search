#include "torrentmenu.h"
#include "app/favorites_store.h"
#include <QCoreApplication>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QMenu>
#include <QUrl>

namespace rats {
namespace ui {

void addTorrentActions(QMenu* menu, QObject* context, const rats::domain::Torrent& torrent, NotifyFn notify)
{
    QAction* magnetAction = menu->addAction(QObject::tr("Open Magnet Link"));
    QObject::connect(magnetAction, &QAction::triggered, context,
        [torrent]() { QDesktopServices::openUrl(QUrl(torrent.magnetLink())); });

    QAction* copyHashAction = menu->addAction(QObject::tr("Copy Info Hash"));
    QObject::connect(copyHashAction, &QAction::triggered, context, [torrent, notify]() {
        QApplication::clipboard()->setText(torrent.hash);
        if (notify)
            notify(QObject::tr("Hash copied to clipboard"));
    });

    QAction* copyMagnetAction = menu->addAction(QObject::tr("Copy Magnet Link"));
    QObject::connect(copyMagnetAction, &QAction::triggered, context, [torrent, notify]() {
        QApplication::clipboard()->setText(torrent.magnetLink());
        if (notify)
            notify(QObject::tr("Magnet link copied to clipboard"));
    });
}

void addStandardTorrentMenu(QMenu* menu, QObject* context, const rats::domain::Torrent& torrent,
                            app::FavoritesStore* favorites, TorrentAction exportTorrent,
                            TorrentAction showDetails, NotifyFn notify)
{
    addTorrentActions(menu, context, torrent, notify);
    // Reuse existing translation context for all tabs.
    auto tr = [](const char* text) { return QCoreApplication::translate("MainWindow", text); };
    if (favorites) {
        menu->addSeparator();
        const bool remove = favorites->isFavorite(torrent.hash);
        auto* action = menu->addAction(remove ? tr("⭐ Remove from Favorites") : tr("⭐ Add to Favorites"));
        QObject::connect(action, &QAction::triggered, context, [favorites, torrent, remove, notify, tr] {
            if (remove) {
                if (favorites->remove(torrent.hash) && notify) notify(tr("Removed from favorites"));
            } else {
                if (favorites->add(torrent) && notify) notify(tr("Added to favorites: %1").arg(torrent.name));
            }
        });
    }
    if (exportTorrent || showDetails) menu->addSeparator();
    if (exportTorrent) {
        auto* action = menu->addAction(tr("💾 Export to .torrent file..."));
        QObject::connect(action, &QAction::triggered, context, [torrent, exportTorrent] { exportTorrent(torrent); });
    }
    if (showDetails) {
        auto* action = menu->addAction(tr("Show Details"));
        QObject::connect(action, &QAction::triggered, context, [torrent, showDetails] { showDetails(torrent); });
    }
}

} // namespace ui
} // namespace rats
