#include "core/ImageNameOrder.h"
#include "core/LabelPlusDocument.h"

#include <QApplication>
#include <QBuffer>
#include <QImage>
#include <QStringConverter>
#include <QSvgRenderer>
#include <QTextBoundaryFinder>

using namespace labelqt::core;

// Runs against the release Qt feature set without pulling QtTest into the static triplet.
int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    const auto text = QStringLiteral("中文 繁體 日本語 ♡ ♥ e\u0301 \U0001f600");
    const auto source = QStringLiteral("1,0\n-\ngroup\n-\n>>>>>>>>[001.png]<<<<<<<<\n"
                                       "----------------[1]----------------[0.1,0.2,1]\n%1\n\n")
                            .arg(text);
    for (auto encoding : {QStringConverter::Utf8, QStringConverter::Utf16LE, QStringConverter::Utf32LE}) {
        QStringEncoder encoder(encoding, QStringConverter::Flag::WriteBom);
        const QByteArray bytes = encoder(source);
        const auto doc = LabelPlusDocument::readFromBytes(bytes, QStringLiteral("工程.txt"));
        if (doc.project.images().size() != 1 || doc.project.images().first().labels.size() != 1 ||
            doc.project.images().first().labels.first().text() != text)
            qFatal("Unicode document decoding failed");
    }
    QTextBoundaryFinder boundary(QTextBoundaryFinder::Grapheme, QStringLiteral("e\u0301\U0001f600"));
    if (boundary.toNextBoundary() != 2 || boundary.toNextBoundary() != 4 ||
        !imageNameLess(QStringLiteral("第2頁.png"), QStringLiteral("第10頁.png")))
        qFatal("Grapheme boundaries or natural page order failed");

    QImage image(8, 8, QImage::Format_RGB32);
    image.fill(Qt::white);
    for (const char* format : {"JPEG", "PNG"}) {
        QBuffer buffer;
        if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, format) ||
            QImage::fromData(buffer.data()).size() != image.size())
            qFatal("Image codec failed: %s", format);
    }
    // Exercise XML's named codec lookup. Missing codecs must not abort the process
    // or prevent a subsequent UTF-8 page from loading.
    const auto svg = [](const QByteArray& encoding, const QByteArray& title) {
        return "<?xml version='1.0' encoding='" + encoding +
               "'?>"
               "<svg xmlns='http://www.w3.org/2000/svg' width='8' height='8'><title>" +
               title + "</title><circle r='2'/></svg>";
    };
    const bool legacy = QSvgRenderer(svg("Shift_JIS", QByteArray::fromHex("93fa967b8cea"))).isValid();
    qInfo("Shift_JIS SVG accepted: %s", legacy ? "yes" : "no");
    if (!QSvgRenderer(svg("UTF-8", QStringLiteral("日本語").toUtf8())).isValid())
        qFatal("UTF-8 SVG support missing");
}
