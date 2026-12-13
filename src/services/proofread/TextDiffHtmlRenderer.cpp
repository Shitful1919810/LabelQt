#include "services/proofread/TextDiffHtmlRenderer.h"

#include "services/proofread/TextDiffService.h"

#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <QPainterPath>

#include <array>

namespace labelqt::services {
namespace {

QString newlineImage(const QColor& background)
{
    // Inline PNG works in Quick/Widgets rich text, browsers and PDF without a symbol font or external resource.
    QImage image(56, 48, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(4, 4);
    painter.setPen(Qt::NoPen);
    painter.setBrush(background);
    painter.drawRoundedRect(QRectF(0, 0, 14, 12), 2, 2);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(Qt::white, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPainterPath arrow;
    arrow.moveTo(10.5, 2.5);
    arrow.lineTo(10.5, 7);
    arrow.lineTo(3.5, 7);
    arrow.moveTo(5.5, 4.5);
    arrow.lineTo(3, 7);
    arrow.lineTo(5.5, 9.5);
    painter.drawPath(arrow);
    painter.end();
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return QStringLiteral("<img alt=\"[LF]\" width=\"14\" height=\"12\" src=\"data:image/png;base64,%1\"/><br/>")
        .arg(QString::fromLatin1(png.toBase64()));
}

QString newlineMarkerHtml(TextDiffOperation operation)
{
    // Immutable function-local initialization is safe for concurrent report workers.
    static const std::array markers{newlineImage(QColor("#475569")), newlineImage(QColor("#14532d")),
                                    newlineImage(QColor("#7f1d1d"))};
    return markers.at(static_cast<size_t>(operation));
}

QString styledSpan(const QString& text, const QString& style)
{
    if (text.isEmpty()) {
        return {};
    }
    if (style.isEmpty()) {
        return text.toHtmlEscaped();
    }
    return QStringLiteral("<span style=\"%1\">%2</span>").arg(style, text.toHtmlEscaped());
}

QString escapedDiffText(const QString& text, const QString& textStyle, TextDiffOperation operation)
{
    QString html;
    QString segment;
    for (const QChar ch : text) {
        if (ch == QLatin1Char('\n')) {
            html += styledSpan(segment, textStyle);
            segment.clear();
            html += newlineMarkerHtml(operation);
            continue;
        }
        segment.append(ch);
    }
    html += styledSpan(segment, textStyle);
    return html;
}

QString formatChunk(const TextDiffChunk& chunk)
{
    QString style;
    if (chunk.operation == TextDiffOperation::Delete)
        style = QStringLiteral("background:#7f1d1d;color:#ffffff;text-decoration:line-through;");
    else if (chunk.operation == TextDiffOperation::Insert)
        style = QStringLiteral("background:#14532d;color:#ffffff;");
    return escapedDiffText(chunk.text, style, chunk.operation);
}

QString paragraph(const QString& text)
{
    return QStringLiteral("<p style=\"line-height:1.45;white-space:pre-wrap\">") + text + QStringLiteral("</p>");
}

} // namespace

TextDiffHtmlRenderer::Columns TextDiffHtmlRenderer::renderColumns(const QString& beforeText, const QString& afterText)
{
    Columns columns;
    for (const auto& chunk : TextDiffService::diff(beforeText, afterText)) {
        const auto html = formatChunk(chunk);
        if (chunk.operation != TextDiffOperation::Insert)
            columns.before += html;
        if (chunk.operation != TextDiffOperation::Delete)
            columns.after += html;
    }
    return {paragraph(columns.before), paragraph(columns.after)};
}

QString TextDiffHtmlRenderer::escapedText(QString text)
{
    return text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
}

QString TextDiffHtmlRenderer::renderInlineDiff(const QString& beforeText, const QString& afterText,
                                               const QString& noTextChangeText, bool showUnchangedText)
{
    if (beforeText == afterText && !showUnchangedText) {
        return QStringLiteral("<p>%1</p>").arg(escapedText(noTextChangeText));
    }

    QString html;
    for (const auto& chunk : TextDiffService::diff(beforeText, afterText))
        html += formatChunk(chunk);
    return paragraph(html);
}

} // namespace labelqt::services
