#include "ReviewReportWriter.h"
#include <QPainter>
#include <QPdfWriter>
#include <QTextLayout>

namespace labelqt::services {
namespace {
const QColor ink{"#192930"}, muted{"#53606e"}, green{"#087663"}, orange{"#b53616"}, rule{"#cfdada"};
constexpr int headingHeight = 42, gap = 22, sectionHeight = 62, overviewHeight = 200, overviewGap = 10;
struct Line {
    QString text;
    QColor color;
    int height;
};
struct Cell {
    ReviewReportEntry entry;
    QList<Line> lines;
    int cursor{};
    int height{headingHeight};
};
class PdfWriter final : public ReviewReportWriter {
    QPdfWriter pdf;
    QPainter painter;
    int width{}, pageNumber{}, nextY{}, bottom{};
    int sectionTop{};
    bool hasRows{};
    QString reportTitle, summary;
    QList<Line> filters;
    void font(int size, bool bold = false)
    {
        QFont f;
        f.setPixelSize(size);
        f.setBold(bold);
        painter.setFont(f);
    }
    void label(QRect rect, const QString& value, QColor color, int size, bool bold = false,
               Qt::Alignment alignment = Qt::AlignLeft)
    {
        font(size, bold);
        painter.setPen(color);
        painter.drawText(rect, int(alignment | Qt::AlignVCenter) | Qt::TextSingleLine,
                         painter.fontMetrics().elidedText(value, Qt::ElideMiddle, rect.width()));
    }
    void picture(const QImage& image, QRect area, const QString& tag = {})
    {
        if (image.isNull())
            return;
        QRect rect(QPoint(), image.size().scaled(area.size(), Qt::KeepAspectRatio));
        rect.moveCenter(area.center());
        painter.drawImage(rect, image);
        if (!tag.isEmpty()) {
            const QRect badge(rect.topLeft(), QSize(24, 24));
            painter.fillRect(badge, Qt::white);
            label(badge, tag, ink, 14, true, Qt::AlignHCenter);
        }
    }
    // Measure against the PDF device before choosing a row break. Keep selectable text rather than
    // flattening notes into an image. Each run is bounded by the current row, not the whole report.
    void wrap(QList<Line>& lines, QString value, int w, QColor color)
    {
        if (value.isEmpty())
            return;
        value.replace('\n', QChar::LineSeparator);
        font(16);
        // Balance short two-line captions without reflowing explicit line breaks.
        if (value.size() < 160 && !value.contains(QChar::LineSeparator)) {
            const int advance = painter.fontMetrics().horizontalAdvance(value);
            if (advance > w && advance < w * 1.6)
                w = qMax(w * 2 / 3, advance / 2 + 24);
        }
        QTextOption options;
        options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        QTextLayout layout(value, painter.font(), painter.device());
        layout.setTextOption(options);
        layout.beginLayout();
        while (true) {
            auto row = layout.createLine();
            if (!row.isValid())
                break;
            row.setLineWidth(w);
            auto text = value.mid(row.textStart(), row.textLength());
            if (text.endsWith(QChar::LineSeparator))
                text.chop(1);
            lines.append({text, color, qCeil(row.height()) + 2});
        }
        layout.endLayout();
    }
    void drawLine(const Line& line, int x, int y, int w)
    {
        font(16);
        painter.setPen(line.color);
        painter.drawText(QRect(x, y, w, line.height), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, line.text);
    }
    bool newSheet()
    {
        if (pageNumber && !pdf.newPage())
            return false;
        ++pageNumber;
        nextY = 0;
        hasRows = false;
        label({0, bottom + 9, width - 100, 29}, reportTitle, muted, 14);
        label({width - 96, bottom + 9, 96, 29}, QString::number(pageNumber), muted, 14, true, Qt::AlignRight);
        painter.fillRect(0, bottom + 6, width, 1, rule);
        return true;
    }
    bool startReport()
    {
        if (!newSheet())
            return false;
        if (!summary.isEmpty()) {
            label({0, 0, width, 26}, summary, green, 16, true);
            nextY = 28;
        }
        for (const auto& line : filters) {
            if (nextY + line.height > bottom - 540 && !newSheet())
                return false;
            drawLine(line, 0, nextY, width);
            nextY += line.height;
        }
        nextY += 5;
        return true;
    }
    void section(const ReportPageView& v)
    {
        const int y = nextY;
        label({0, y, 112, 46}, "LabelQt", green, 23, true);
        const auto title = v.name.isEmpty() ? v.heading : v.heading + "   /   " + v.name;
        label({116, y, width - 550, 46}, title, ink, 21, true);
        label({width - 425, y, 425, 46}, v.totals, green, 16, true, Qt::AlignRight);
        painter.fillRect(0, y + 48, width, 2, ink);
        nextY += sectionHeight;
        sectionTop = nextY;
        if (v.overview.isNull())
            return;
        if (v.annotated)
            picture(v.overview, {0, nextY, overviewWidth(), bottom - nextY});
        else {
            picture(v.overview, {0, nextY, width, overviewHeight});
            nextY += overviewHeight + overviewGap;
        }
    }
    int overviewWidth() const
    {
        return width * 44 / 100;
    }
    Cell measure(const ReportPageView& v, const ReviewReportEntry& e, int w, int imageHeight)
    {
        Cell c{e, {}};
        if (e.name != v.name)
            wrap(c.lines, e.name, w, muted);
        wrap(c.lines, e.warning, w, orange);
        wrap(c.lines, e.issue.note, w, ink);
        wrap(c.lines, e.translation, w, green);
        if (e.original || (!v.annotated && e.result))
            c.height += imageHeight + 8;
        for (const auto& line : c.lines)
            c.height += line.height;
        return c;
    }
    void heading(const ReviewReportEntry& e, int x, int y, int w)
    {
        const QColor accent = e.issue.resolved ? green : orange;
        const QString number = "#" + QString::number(e.issue.number);
        font(16, true);
        const int badgeWidth = painter.fontMetrics().horizontalAdvance(number) + 14;
        const QRect badge(x, y + 5, badgeWidth, 29);
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent);
        painter.drawRoundedRect(badge, 4, 4);
        label(badge, number, Qt::white, 16, true, Qt::AlignHCenter);
        font(15, true);
        const int status = painter.fontMetrics().horizontalAdvance(e.status) + 4;
        label({x + badgeWidth + 10, y, w - badgeWidth - status - 16, 38}, e.category, ink, 18, true);
        label({x + w - status, y, status, 38}, e.status, accent, 15, true, Qt::AlignRight);
    }
    bool draw(Cell& c, const ReportPageView& v, int x, int y, int w, int h, bool first, int& end)
    {
        heading(c.entry, x, y, w);
        y += headingHeight;
        if (first) {
            const auto t = v.tile(c.entry);
            if (!t)
                return false;
            const bool paired = !t->a.isNull() && !t->b.isNull();
            const int part = paired ? (w - 10) / 2 : w;
            picture(t->a, {x, y, part, h}, "A");
            picture(t->b, {x + w - part, y, part, h}, paired ? "B" : "");
            if (!t->a.isNull() || !t->b.isNull())
                y += h + 8;
        }
        while (c.cursor < c.lines.size()) {
            const auto& line = c.lines.at(c.cursor);
            if (y + line.height > bottom)
                break;
            drawLine(line, x, y, w);
            y += line.height;
            ++c.cursor;
        }
        end = qMax(end, y);
        return true;
    }

public:
    explicit PdfWriter(QIODevice& device) : pdf(&device) {}
    bool begin(const ReviewReportContent& content) override
    {
        reportTitle = content.title;
        if (content.pages.size() > 1)
            summary = content.summary;
        pdf.setTitle(reportTitle);
        pdf.setPageSize(QPageSize(QPageSize::A4));
        pdf.setPageOrientation(QPageLayout::Landscape);
        pdf.setPageMargins(QMarginsF(9, 6, 9, 6), QPageLayout::Millimeter);
        pdf.setResolution(110);
        if (!painter.begin(&pdf))
            return false;
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        width = pdf.width();
        bottom = pdf.height() - 39;
        wrap(filters, content.filters, width, muted);
        return startReport();
    }
    bool page(const ReportPageView& v, const ImageReviewReportService::Canceled& stop) override
    {
        const int offset = v.annotated && !v.overview.isNull() ? overviewWidth() + 32 : 0;
        const int cols = v.annotated ? 1 : v.columns;
        const int w = (width - offset - (cols - 1) * gap) / cols;
        const int count = int(v.page.entries.size());
        const int overviewSpace = !v.annotated && !v.overview.isNull() ? overviewHeight + overviewGap : 0;
        // Size detail crops against a fresh section, never the remainder of the preceding group.
        const int rowSpace = bottom - sectionHeight - overviewSpace - gap;
        const int h = v.annotated ? 150 : qBound(164, rowSpace / 2 - 110, 232);
        for (int i = 0; i < count; i += cols) {
            if (stop())
                return false;
            QList<Cell> row;
            int tallest = 0;
            for (int j = i; j < qMin(count, i + cols); ++j) {
                row.append(measure(v, v.page.entries.at(j), w, h));
                tallest = qMax(tallest, row.last().height);
            }
            // Keep each source heading with its first row. Only the paper cursor survives
            // a change of source; images remain owned by this synchronous page() call.
            const bool startsGroup = i == 0;
            const int required = tallest + (startsGroup ? sectionHeight + overviewSpace : 0);
            const bool pageBreak = hasRows && ((startsGroup && v.annotated) || nextY + required > bottom);
            if (pageBreak && !newSheet())
                return false;
            if (startsGroup || pageBreak)
                section(v);
            else
                painter.fillRect(offset, nextY - gap / 2, width - offset, 1, rule);
            const int padding = v.annotated && !v.overview.isNull() && count <= 6
                                    ? qMax(0, (qMin(128, (bottom - sectionTop + gap) / count) - gap - tallest) / 2)
                                    : 0;
            nextY += qMin(padding, qMax(0, bottom - nextY - tallest));
            bool first = true, more;
            do {
                more = false;
                int end = nextY;
                for (int col = 0; col < row.size(); ++col) {
                    auto& cell = row[col];
                    if (!first && cell.cursor == cell.lines.size())
                        continue;
                    if (stop() || !draw(cell, v, offset + col * (w + gap), nextY, w, h, first, end))
                        return false;
                    more |= cell.cursor < cell.lines.size();
                }
                hasRows = true;
                nextY = end + gap + padding;
                if (more) {
                    if (!newSheet())
                        return false;
                    section(v);
                    first = false;
                }
            } while (more);
        }
        return true;
    }
    bool finish() override
    {
        return painter.end();
    }
};
} // namespace
std::unique_ptr<ReviewReportWriter> ReviewReportWriter::pdf(QIODevice& device)
{
    return std::make_unique<PdfWriter>(device);
}
} // namespace labelqt::services
