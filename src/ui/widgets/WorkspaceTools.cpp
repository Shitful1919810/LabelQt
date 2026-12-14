#include "WorkspaceTools.h"
#include <QImageReader>
#include <QPainter>
#include <QToolButton>

namespace workspaceui {

QIcon icon(const QString& name, const QPalette& palette)
{
    QImageReader reader(QStringLiteral(":/icons/%1.svg").arg(name));
    reader.setScaledSize({48, 48});
    const auto mask = QPixmap::fromImage(reader.read());
    if (mask.isNull())
        return {};
    QIcon result;
    for (const auto mode : {QIcon::Normal, QIcon::Selected}) {
        auto pixmap = mask;
        QPainter painter(&pixmap);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(pixmap.rect(),
                         palette.color(mode == QIcon::Selected ? QPalette::HighlightedText : QPalette::ButtonText));
        painter.end();
        result.addPixmap(pixmap, mode);
    }
    return result;
}

QToolButton* tool(QWidget* parent, const QString& name, const QString& text, bool caption)
{
    auto* button = new QToolButton(parent);
    button->ensurePolished();
    button->setText(text);
    button->setAccessibleName(text);
    button->setToolTip(text);
    button->setAutoRaise(true);
    button->setIcon(icon(name, button->palette()));
    button->setIconSize({19, 19});
    button->setMinimumSize(32, 32);
    button->setToolButtonStyle(button->icon().isNull() ? Qt::ToolButtonTextOnly
                               : caption               ? Qt::ToolButtonTextBesideIcon
                                                       : Qt::ToolButtonIconOnly);
    return button;
}

QFrame* divider(QWidget* parent, Qt::Orientation orientation)
{
    auto* line = new QFrame(parent);
    line->setFrameShape(orientation == Qt::Vertical ? QFrame::VLine : QFrame::HLine);
    line->setFrameShadow(QFrame::Plain);
    line->setStyleSheet("color: palette(mid);");
    return line;
}

Caption::Caption(QWidget* parent) : QLabel(parent)
{
    setTextFormat(Qt::PlainText);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
}

void Caption::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setPen(palette().color(foregroundRole()));
    painter.drawText(contentsRect(), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                     fontMetrics().elidedText(text(), Qt::ElideMiddle, contentsRect().width()));
}

} // namespace workspaceui
