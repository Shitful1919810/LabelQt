#include "core/LabelPlusDocument.h"

#include "core/AtomicFileWriter.h"
#include "core/ProjectIdentityService.h"
#include "core/ProjectMetadataService.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringConverter>
#include <QTextStream>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace labelqt::core {

namespace {
const QRegularExpression imageLineRegex(R"(^>>>>>>>>\[(.*?)\]<<<<<<<<$)");
const QRegularExpression labelLineRegex(R"(^----------------\[(\d+)\]----------------\[([0-9.]+),([0-9.]+),(\d+)\]$)");

[[noreturn]] void invalidDocument()
{
    throw std::runtime_error(
        QCoreApplication::translate("LabelPlusDocument", "Invalid LabelPlus document structure.").toStdString());
}

QString normalizedText(QString text)
{
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return text;
}

QString bodyText(QString text)
{
    text = normalizedText(std::move(text));
    while (text.endsWith(QLatin1Char('\n'))) {
        text.chop(1);
    }
    return text;
}

QString textDigest(const QString& text)
{
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString imageNameFor(const ImageEntry& image)
{
    return image.name.isEmpty() ? QFileInfo(image.path).fileName() : image.name;
}

QJsonObject checkedMetadata(const Project& project)
{
    const auto result = ProjectMetadataService::tryMetadataObject(project.commentLines());
    if (!result)
        throw std::runtime_error(result.error().toStdString());

    // Saving regenerates these sections. Reject damaged originals before they can be replaced.
    const auto identities = result->value("identities");
    if (!identities.isUndefined() && identities.toObject().value("version").toInt() != 1)
        invalidDocument();
    if (result->contains("imagePaths")) {
        const auto section = result->value("imagePaths").toObject();
        if (section.value("version").toInt() != 1 || !section.value("paths").isObject())
            invalidDocument();
        const auto paths = section.value("paths").toObject();
        for (auto it = paths.constBegin(); it != paths.constEnd(); ++it) {
            const auto path = it.value().toString();
            if (path.isEmpty() || path.contains(QChar::Null) || !path.isValidUtf16())
                invalidDocument();
        }
    }
    if (result->contains("labelText")) {
        const auto section = result->value("labelText").toObject();
        if (section.value("version").toInt() != 1 || !section.value("entries").isArray())
            invalidDocument();
        QSet<std::pair<QString, int>> seen;
        for (const auto& value : section.value("entries").toArray()) {
            const auto item = value.toObject();
            const auto image = item.value("image").toString();
            const int index = item.value("label").toInt(-1);
            const auto original = item.value("text").toString();
            if (image.isEmpty() || index < 0 || seen.contains({image, index}) || !item.value("text").isString() ||
                original.contains(QChar::Null) || !original.isValidUtf16() ||
                textDigest(bodyText(original)) != item.value("bodySha256").toString())
                invalidDocument();
            seen.insert({image, index});
        }
    }
    return *result;
}

QByteArray readFileBytes(const QString& filePath)
{
    const QFileInfo info(filePath);
    if ((info.exists() && !info.isFile()) || (info.isSymLink() && !info.exists()))
        throw std::runtime_error(
            QCoreApplication::translate("AtomicFileWriter", "Not a regular file: %1").arg(filePath).toStdString());
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        throw std::runtime_error(QStringLiteral("Cannot open %1").arg(filePath).toStdString());
    }

    const auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        throw std::runtime_error(file.errorString().toStdString());
    }
    return bytes;
}

void writeTextFile(const QString& filePath, const QString& content)
{
    const auto result = AtomicFileWriter::write(filePath, content.toUtf8());
    if (!result) {
        throw std::runtime_error(result.error().toStdString());
    }
}

QString imagePathFor(const QString& baseFolder, const QString& imageName)
{
    return QDir(baseFolder).filePath(imageName);
}

int groupIndex(const QStringList& groups, const QString& group)
{
    const int index = static_cast<int>(groups.indexOf(group));
    if (index < 0)
        invalidDocument();
    return index + 1;
}

QStringList commentLinesWithMetadata(const Project& project, bool preserveIdentities)
{
    QJsonObject metadata = checkedMetadata(project);
    metadata.remove(QStringLiteral("labelIds"));
    metadata.remove(QStringLiteral("identities"));
    metadata.remove(QStringLiteral("imagePaths"));
    metadata.remove(QStringLiteral("labelText"));
    // Path/text overrides and merge provenance do not reference UUIDs.
    // Review data and unknown extensions may depend on persistent identities.
    const bool hasReferences =
        std::ranges::any_of(metadata.keys(), [](const QString& key) { return key != "mergeSources"; });
    if (preserveIdentities || hasReferences)
        metadata.insert(QStringLiteral("identities"), ProjectIdentityService::encode(project));
    QJsonObject imagePaths;
    const QDir directory(QFileInfo(project.filePath()).absolutePath());
    for (const ImageEntry& image : project.images()) {
        if (!image.path.isEmpty()) {
            const QString relative = directory.relativeFilePath(QFileInfo(image.path).absoluteFilePath());
            if (relative != QDir::cleanPath(imageNameFor(image)))
                imagePaths.insert(imageNameFor(image), relative);
        }
    }
    if (!imagePaths.isEmpty())
        metadata.insert(QStringLiteral("imagePaths"),
                        QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("paths"), imagePaths}});
    QJsonArray textOverrides;
    for (const ImageEntry& image : project.images()) {
        int visibleIndex = 0;
        for (const Label& label : image.labels) {
            if (label.isDeleted())
                continue;
            const QString body = bodyText(label.text());
            if (body != label.text()) {
                textOverrides.append(QJsonObject{{QStringLiteral("image"), imageNameFor(image)},
                                                 {QStringLiteral("label"), visibleIndex},
                                                 {QStringLiteral("bodySha256"), textDigest(body)},
                                                 {QStringLiteral("text"), label.text()}});
            }
            ++visibleIndex;
        }
    }
    if (!textOverrides.isEmpty()) {
        metadata.insert(QStringLiteral("labelText"),
                        QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("entries"), textOverrides}});
    }
    return labelqt::core::ProjectMetadataService::rewriteCommentLines(project.commentLines(), metadata);
}

void restoreTextMetadata(Project& project, const QJsonObject& section)
{
    for (const QJsonValue& value : section.value(QStringLiteral("entries")).toArray()) {
        const QJsonObject item = value.toObject();
        ImageEntry* image = project.imageByName(item.value(QStringLiteral("image")).toString());
        const int labelIndex = item.value(QStringLiteral("label")).toInt(-1);
        if (image == nullptr || labelIndex < 0 || labelIndex >= image->labels.size())
            continue;
        Label& label = image->labels[labelIndex];
        const QString original = item.value(QStringLiteral("text")).toString();
        if (bodyText(original) == label.text()) {
            label.setText(original);
        }
    }
}

void validateSerializable(const Project& project)
{
    if (project.sourceName().contains(QLatin1Char('\n')) || project.sourceName().contains(QLatin1Char('\r')) ||
        project.sourceName().contains(QChar::Null) || !project.sourceName().isValidUtf16())
        invalidDocument();
    for (const auto& comment : project.commentLines()) {
        const auto line = comment.trimmed();
        if (comment.contains(QChar::Null) || !comment.isValidUtf16() || comment.contains(QLatin1Char('\r')) ||
            comment.contains(QLatin1Char('\n')) || imageLineRegex.match(line).hasMatch() ||
            line.startsWith(QStringLiteral("关联文件:")))
            invalidDocument();
    }
    for (const QString& group : project.groups()) {
        if (!LabelPlusDocument::isValidGroupName(group))
            invalidDocument();
    }
    for (const ImageEntry& image : project.images()) {
        const auto name = imageNameFor(image);
        if (name.contains(QLatin1Char('\n')) || name.contains(QLatin1Char('\r')) || name.contains(QChar::Null) ||
            !name.isValidUtf16() || image.path.contains(QChar::Null) || !image.path.isValidUtf16())
            invalidDocument();
        for (const Label& label : image.labels) {
            if (label.isDeleted())
                continue;
            if (!std::isfinite(label.position().x()) || !std::isfinite(label.position().y()) ||
                !label.group().isValidUtf16())
                invalidDocument();
            if (const auto valid = LabelPlusDocument::validateLabelText(label.text()); !valid)
                throw std::runtime_error(valid.error().toStdString());
        }
    }
}
} // namespace

std::expected<void, QString> LabelPlusDocument::validateLabelText(const QString& text)
{
    if (text.contains(QChar::Null) || !text.isValidUtf16())
        return std::unexpected(QCoreApplication::translate("LabelPlusDocument", "Invalid LabelPlus document structure."));
    for (const auto& line : normalizedText(text).split(QLatin1Char('\n'))) {
        const auto trimmed = line.trimmed();
        if (imageLineRegex.match(trimmed).hasMatch() || labelLineRegex.match(trimmed).hasMatch())
            return std::unexpected(QCoreApplication::translate(
                "LabelPlusDocument", "A label contains a reserved header line. Saving was canceled."));
    }
    return {};
}

bool LabelPlusDocument::isValidGroupName(const QString& group)
{
    return !group.isEmpty() && group.isValidUtf16() && group == group.trimmed() && group != QStringLiteral("-") &&
           !group.contains(QLatin1Char('\n')) && !group.contains(QLatin1Char('\r')) && !group.contains(QChar::Null);
}

Project LabelPlusDocument::loadFromFile(const QString& filePath)
{
    return readFromFile(filePath).project;
}

LoadedProjectDocument LabelPlusDocument::readFromFile(const QString& filePath)
{
    return readFromBytes(readFileBytes(filePath), filePath);
}

LoadedProjectDocument LabelPlusDocument::readFromBytes(const QByteArray& bytes, const QString& filePath,
                                                       const DocumentReadLimits* limits)
{
    const auto encoding = QStringConverter::encodingForData(bytes).value_or(QStringConverter::Utf8);
    const int unitBytes = encoding == QStringConverter::Utf32LE || encoding == QStringConverter::Utf32BE   ? 4
                          : encoding == QStringConverter::Utf16LE || encoding == QStringConverter::Utf16BE ? 2
                                                                                                           : 1;
    // Some Qt versions do not report incomplete UTF-32 code units, even with Stateless.
    if (bytes.size() % unitBytes != 0)
        invalidDocument();
    // A complete document is one conversion: incomplete final code units must fail too.
    QStringDecoder decoder(encoding, QStringConverter::Flag::Stateless);
    const QString text = decoder(bytes);
    if (decoder.hasError() || !text.isValidUtf16() || text.contains(QChar::Null))
        invalidDocument();
    if (unitBytes == 4) {
        // Qt can silently normalize invalid UTF-32 scalars. Require a lossless conversion.
        QStringEncoder encoder(encoding, QStringConverter::Flag::WriteBom);
        const QByteArray encoded = encoder(text);
        if (encoder.hasError() || encoded != bytes)
            invalidDocument();
    }
    // Hash the same raw bytes we parsed, including BOM and original line endings.
    return {parse(text, filePath, limits), QCryptographicHash::hash(bytes, QCryptographicHash::Sha256)};
}

void LabelPlusDocument::saveToFile(const Project& project, const QString& filePath)
{
    Project output = project;
    output.setFilePath(filePath);
    writeTextFile(filePath, serialize(output));
}

Project LabelPlusDocument::parse(const QString& content, const QString& filePath, const DocumentReadLimits* limits)
{
    Project project;
    project.setFilePath(filePath);

    const QFileInfo txtInfo(filePath);
    const QString baseFolder = txtInfo.absolutePath();
    QString normalized = normalizedText(content);
    if (normalized.startsWith(QChar::ByteOrderMark))
        normalized.remove(0, 1);
    if (limits && normalized.count(QLatin1Char('\n')) >= limits->lines)
        throw std::length_error("lines");
    const QStringList lines = normalized.split(QLatin1Char('\n'));
    qsizetype labelCount = 0;

    int sectionSeparatorCount = 0;
    QStringList groups;
    ImageEntry* currentImage = nullptr;
    Label* currentLabel = nullptr;
    QStringList pendingLines;
    bool hasVersion = false;

    auto commitText = [&]() {
        if (currentLabel == nullptr) {
            return;
        }
        while (!pendingLines.isEmpty() && pendingLines.last().isEmpty())
            pendingLines.removeLast();
        currentLabel->setText(pendingLines.join(QLatin1Char('\n')));
        pendingLines.clear();
        currentLabel = nullptr;
    };

    for (const QString& rawLine : lines) {
        const QString line = sectionSeparatorCount < 2 ? rawLine.trimmed() : rawLine;
        if (!hasVersion) {
            if (line.isEmpty())
                continue;
            if (line != QStringLiteral("1,0"))
                invalidDocument();
            hasVersion = true;
            continue;
        }
        if (sectionSeparatorCount < 2 && line == "-") {
            ++sectionSeparatorCount;
            if (sectionSeparatorCount == 2) {
                if (groups.isEmpty())
                    groups = {QStringLiteral("框内"), QStringLiteral("框外")};
                if (limits && groups.size() > limits->groups)
                    throw std::length_error("groups");
                project.setGroups(std::move(groups));
            }
            continue;
        }

        if (sectionSeparatorCount == 0) {
            if (!line.isEmpty())
                invalidDocument();
            continue;
        }

        if (sectionSeparatorCount == 1) {
            if (!line.isEmpty()) {
                if (!isValidGroupName(line))
                    invalidDocument();
                if (limits && groups.size() >= limits->groups)
                    throw std::length_error("groups");
                groups.append(line);
            }
            continue;
        }

        const QString structureLine = line.trimmed();
        if (currentImage == nullptr && structureLine.startsWith(QStringLiteral("关联文件:"))) {
            project.setSourceName(structureLine.mid(QStringLiteral("关联文件:").size()).trimmed());
            continue;
        }

        const QRegularExpressionMatch imageMatch = imageLineRegex.match(structureLine);
        if (imageMatch.hasMatch()) {
            commitText();
            if (limits && project.images().size() >= limits->pages)
                throw std::length_error("pages");

            const QString imageName = imageMatch.captured(1);
            ImageEntry entry;
            entry.name = imageName;
            entry.path = imagePathFor(baseFolder, imageName);
            project.images().append(std::move(entry));
            currentImage = &project.images().last();
            continue;
        }

        if (sectionSeparatorCount >= 2 && currentImage == nullptr && currentLabel == nullptr) {
            if (!line.isEmpty())
                project.commentLines().append(line);
            continue;
        }

        const QRegularExpressionMatch labelMatch = labelLineRegex.match(structureLine);
        if (labelMatch.hasMatch() && currentImage != nullptr) {
            commitText();
            if (limits && (currentImage->labels.size() >= limits->pageLabels || labelCount >= limits->labels))
                throw std::length_error("labels");
            ++labelCount;

            bool xOk = false;
            bool yOk = false;
            const double x = labelMatch.captured(2).toDouble(&xOk);
            const double y = labelMatch.captured(3).toDouble(&yOk);
            const int rawGroupIndex = labelMatch.captured(4).toInt();
            if (!xOk || !yOk || x > 1 || y > 1 || rawGroupIndex <= 0 || rawGroupIndex > project.groups().size())
                invalidDocument();
            const QString group = project.groups().at(rawGroupIndex - 1);

            currentImage->labels.append(Label(QString(), group, QPointF(x, y)));
            currentLabel = &currentImage->labels.last();
            continue;
        }

        if (currentLabel != nullptr && sectionSeparatorCount >= 2) {
            pendingLines.append(line);
        } else if (!structureLine.isEmpty()) {
            // Before the first label, an unrecognized line would otherwise disappear on save.
            invalidDocument();
        }
    }

    commitText();
    if (!hasVersion || sectionSeparatorCount != 2)
        invalidDocument();
    const auto metadata = checkedMetadata(project);
    restoreTextMetadata(project, metadata.value("labelText").toObject());
    const QJsonObject paths = metadata.value("imagePaths").toObject();
    if (!paths.isEmpty()) {
        const QJsonObject entries = paths.value(QStringLiteral("paths")).toObject();
        for (ImageEntry& image : project.images()) {
            if (entries.contains(image.name)) {
                const auto value = entries.value(image.name);
                image.path = QDir::cleanPath(QDir(baseFolder).absoluteFilePath(value.toString()));
            }
        }
    }

    const auto identitySection = metadata.value("identities");
    const auto identities = ProjectIdentityService::restore(project, identitySection.toObject());
    if (!identities)
        throw std::runtime_error(identities.error().toStdString());
    return project;
}

QString LabelPlusDocument::serialize(const Project& project, CommentPolicy comments)
{
    validateSerializable(project);
    if (!ProjectIdentityService::valid(project))
        invalidDocument();
    QStringList groups = project.groups();
    if (groups.isEmpty()) {
        groups = {QStringLiteral("框内"), QStringLiteral("框外")};
    }

    QString output;
    QTextStream stream(&output);
    stream.setEncoding(QStringConverter::Utf8);

    stream << "1,0\n";
    stream << "-\n";
    for (const QString& group : groups) {
        stream << group << '\n';
    }
    stream << "-\n";
    if (comments != CommentPolicy::Omit) {
        if (!project.sourceName().isEmpty()) {
            stream << QStringLiteral("关联文件:") << project.sourceName() << "\n";
        }
        for (const QString& commentLine :
             commentLinesWithMetadata(project, comments == CommentPolicy::PreserveWithIdentities)) {
            stream << commentLine << '\n';
        }
    }
    stream << '\n';

    for (const ImageEntry& image : project.images()) {
        const QString imageName = imageNameFor(image);
        stream << ">>>>>>>>[" << imageName << "]<<<<<<<<\n";

        int visibleIndex = 1;
        for (const Label& label : image.labels) {
            if (label.isDeleted()) {
                continue;
            }

            const QPointF position = label.position();
            stream << "----------------[" << visibleIndex++ << "]----------------["
                   << QString::number(position.x(), 'f', 3) << ',' << QString::number(position.y(), 'f', 3) << ','
                   << groupIndex(groups, label.group()) << "]\n";
            stream << bodyText(label.text()) << "\n\n";
        }

        stream << '\n';
    }

    return output;
}

} // namespace labelqt::core
