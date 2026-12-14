#include "ReviewPageSidebar.h"
#include "services/imagereview/ImageReviewSession.h"
#include "ui/widgets/WorkspaceTools.h"

#include <QListView>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

using namespace labelqt::services;
namespace {
class PageDelegate final : public QStyledItemDelegate {
public:
    PageDelegate(QWidget* parent, QPalette palette)
        : QStyledItemDelegate(parent), m_link(workspaceui::icon("link-2", palette))
    {
        palette.setColor(QPalette::ButtonText,
                         palette.color(QPalette::Window).lightness() < 128 ? QColor("#ffc857") : QColor("#a96200"));
        m_missing = workspaceui::icon("unlink-2", palette);
        m_warning = workspaceui::icon("triangle-alert", palette);
    }
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        return {0, std::max(34, option.fontMetrics.height() + 14)};
    }

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        const bool bad = index.data(ReviewPageList::Unreadable).toBool();
        const bool paired = index.data(ReviewPageList::Paired).toBool();
        option->decorationPosition = QStyleOptionViewItem::Right;
        option->decorationSize = {17, 17};
        option->icon = bad ? m_warning : paired ? m_link : m_missing;
        if (option->icon.isNull())
            option->text = index.data(Qt::ToolTipRole).toString();
        else
            option->features |= QStyleOptionViewItem::HasDecoration;
    }

private:
    QIcon m_link, m_missing, m_warning;
};
} // namespace

ReviewPageSidebar::ReviewPageSidebar(ImageReviewSession& session, QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* heading = new QLabel(tr("All pages"), this);
    heading->setContentsMargins(10, 0, 6, 0);
    heading->setMinimumHeight(36);
    auto font = heading->font();
    font.setBold(true);
    heading->setFont(font);
    layout->addWidget(heading);
    layout->addWidget(workspaceui::divider(this, Qt::Horizontal));
    auto* list = new QListView(this);
    list->setObjectName("reviewPages");
    list->setModel(session.pages());
    list->setItemDelegate(new PageDelegate(list, parent->palette()));
    list->setUniformItemSizes(true);
    list->setTextElideMode(Qt::ElideMiddle);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setFrameShape(QFrame::NoFrame);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    layout->addWidget(list, 1);
    setFixedWidth(std::clamp(fontMetrics().horizontalAdvance("00000000000000000000"), 164, 248));

    connect(list->selectionModel(), &QItemSelectionModel::currentChanged, &session,
            [&session](const QModelIndex& index) {
                if (index.isValid() && index.row() != session.index())
                    session.navigate(index.row());
            });
    connect(&session, &ImageReviewSession::currentChanged, list, [list, &session] {
        const auto current = session.pages()->index(session.index(), 0);
        list->setCurrentIndex(current);
        if (current.isValid())
            list->scrollTo(current);
    });
}
