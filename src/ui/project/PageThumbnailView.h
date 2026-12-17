#pragma once

#include <QListView>

class PageThumbnailView final : public QListView {
public:
    static constexpr int defaultTileWidth = 160;
    explicit PageThumbnailView(QWidget* parent);
    void setTileWidth(int width);

protected:
    void dropEvent(QDropEvent* event) override;
};
