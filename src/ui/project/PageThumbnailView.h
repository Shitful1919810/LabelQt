#pragma once

#include <QListView>

class PageThumbnailView final : public QListView {
public:
    explicit PageThumbnailView(QWidget* parent);
    void setTileWidth(int width);

protected:
    void dropEvent(QDropEvent* event) override;
};
