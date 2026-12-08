#ifndef FAVORITESWIDGET_H
#define FAVORITESWIDGET_H

#include "torrenttablewidget.h"

class QLabel;

/**
 * @brief FavoritesWidget - user's bookmarked torrents.
 *
 * Thin subclass of TorrentTableWidget: loads via app_->favorites()->favorites(),
 * refreshes on the FavoritesStore favoritesChanged signal and adds a
 * header and empty state. Standard context menu handles favorite removal.
 */
class FavoritesWidget : public TorrentTableWidget {
    Q_OBJECT

public:
    explicit FavoritesWidget(QWidget* parent = nullptr);

protected:
    void refresh() override;
    void onApplicationSet() override;
private:
    void setupControls();

    QLabel* statusLabel_ = nullptr;
    QLabel* emptyLabel_ = nullptr;
};

#endif // FAVORITESWIDGET_H
