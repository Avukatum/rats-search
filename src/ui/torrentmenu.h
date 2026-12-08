#ifndef RATS_UI_TORRENTMENU_H
#define RATS_UI_TORRENTMENU_H

#include "domain/torrent.h"

#include <QString>
#include <functional>

class QMenu;
class QObject;

namespace rats {
namespace app { class FavoritesStore; }
namespace ui {

// Optional feedback hook: a front-end with a status bar shows the message,
// others leave it unset.
using NotifyFn = std::function<void(const QString& message)>;

// Append the same actions, in the same order, to every torrent context menu.
// Optional callbacks let each tab keep its existing export and details path.
using TorrentAction = std::function<void(const rats::domain::Torrent&)>;
void addTorrentActions(QMenu* menu, QObject* context, const rats::domain::Torrent& torrent,
                       NotifyFn notify = {});
void addStandardTorrentMenu(QMenu* menu, QObject* context, const rats::domain::Torrent& torrent,
                            app::FavoritesStore* favorites, TorrentAction exportTorrent,
                            TorrentAction showDetails, NotifyFn notify = {});

} // namespace ui
} // namespace rats

#endif // RATS_UI_TORRENTMENU_H
