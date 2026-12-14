#include "FeedbackImage.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>

namespace labelqt::services {
// Decode exactly the bytes whose digest matched the frozen source, including EXIF orientation.
QImage FeedbackImage::load(const ReviewPage& page)
{
    QFile file(page.path);
    const QFileInfo info(file);
    if (!info.isFile() || info.isSymLink() || info.size() > maxFileBytes || !file.open(QIODevice::ReadOnly))
        return {};
    auto bytes = file.read(maxFileBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > maxFileBytes || page.digest.isEmpty() ||
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256) != page.digest)
        return {};
    QBuffer data(&bytes);
    data.open(QIODevice::ReadOnly);
    QImageReader reader(&data);
    reader.setAutoTransform(true);
    auto size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > 24000000)
        return {};
    auto source = reader.read();
    if (source.isNull() || source.size() != page.size)
        return {};
    return source;
}
QImage FeedbackImage::tile(const QImage& source, QRectF crop, int width, int height)
{
    if (source.isNull() || crop.isEmpty())
        return {};
    const QRectF box(crop.x() * source.width(), crop.y() * source.height(), crop.width() * source.width(),
                     crop.height() * source.height());
    QImage out(box.size().scaled(width, height, Qt::KeepAspectRatio).toSize().expandedTo({1, 1}), QImage::Format_RGB32);
    if (out.isNull())
        return {};
    out.fill(Qt::white);
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(out.rect(), source, box);
    return out;
}
QRectF FeedbackImage::context(QRectF region, QSize size)
{
    const double dx = qMax(0.06, (0.42 - region.width()) / 2);
    const double dy = dx * size.width() / size.height();
    return region.adjusted(-dx, -dy, dx, dy).intersected({0, 0, 1, 1});
}
void FeedbackImage::mark(QImage& image, QRectF crop, const core::ReviewIssue& issue, bool distinguishStatus)
{
    if (image.isNull() || issue.missing() || crop.isEmpty())
        return;
    QPainter p(&image);
    const auto scaleX = image.width() / crop.width(), scaleY = image.height() / crop.height();
    const QRectF box((issue.region.x() - crop.x()) * scaleX, (issue.region.y() - crop.y()) * scaleY,
                     issue.region.width() * scaleX, issue.region.height() * scaleY);
    p.setRenderHint(QPainter::Antialiasing);
    const bool done = distinguishStatus && issue.resolved;
    const auto color = done ? QColor("#087663") : QColor("#d44621");
    for (const auto& pen : {QPen(Qt::white, 8), QPen(color, 5, done ? Qt::DashLine : Qt::SolidLine)}) {
        p.setPen(pen);
        if (box.isNull())
            p.drawEllipse(box.center(), 22, 22);
        else
            p.drawRect(box.adjusted(-3, -3, 3, 3));
    }
}
QByteArray FeedbackImage::render() const
{
    if (page.size.isEmpty())
        return {};
    const auto crop = context(issue.region, page.size);
    if (crop.isEmpty())
        return {};
    auto result = tile(load(page), crop, original ? 620 : 960);
    mark(result, crop, issue);
    const auto reference = original ? tile(load(*original), crop, 620) : QImage{};
    if (result.isNull() || (original && reference.isNull()))
        return {};
    const int width = original ? 1300 : 1000;
    const auto number = issue.number ? QStringLiteral("#%1  ").arg(issue.number) : QString{};
    const auto title = number + category + QStringLiteral("  /  ") + QFileInfo(page.name).fileName();
    QFont font;
    font.setPixelSize(28);
    font.setBold(true);
    const QFontMetrics metrics(font);
    constexpr int flags = Qt::TextWrapAnywhere | Qt::AlignLeft | Qt::AlignTop;
    const auto height = [&](const QString& text) {
        return metrics.boundingRect(QRect(0, 0, width - 48, 10000), flags, text).height();
    };
    const int top = height(title) + 42;
    const int bottom = top + qMax(result.height(), reference.height()) + 24;
    const int total = bottom + (issue.note.isEmpty() ? 0 : height(issue.note) + 24);
    if (total > 5000)
        return {};
    QImage out(width, total, QImage::Format_RGB32);
    if (out.isNull())
        return {};
    out.fill(QColor("#f4f6fa"));
    QPainter p(&out);
    p.setFont(font);
    p.setPen(QColor("#192b40"));
    p.drawText(QRect(24, 18, width - 48, top - 18), flags, title);
    if (original)
        p.drawImage(330 - reference.width() / 2, top, reference);
    const int left = (original ? 970 : 500) - result.width() / 2;
    p.drawImage(left, top, result);
    p.drawText(QRect(24, bottom, width - 48, total - bottom), flags, issue.note);
    p.end();
    QBuffer png;
    png.open(QIODevice::WriteOnly);
    return out.save(&png, "PNG") ? png.data() : QByteArray{};
}
} // namespace labelqt::services
