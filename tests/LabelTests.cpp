#include "core/AppPreferences.h"
#include "core/AtomicFileWriter.h"
#include "core/Label.h"
#include "core/LabelPlusDocument.h"
#include "core/Project.h"
#include "core/ProjectMetadataService.h"
#include "mobile/MobileLabelModel.h"
#include "services/automation/AutomationManifestParser.h"
#include "services/automation/AutomationService.h"
#include "services/label/LabelClipboardService.h"
#include "services/label/LabelEditController.h"
#include "services/label/LabelNavigator.h"
#include "services/label/LabelPastePlanner.h"
#include "services/label/LabelVisibility.h"
#include "services/preferences/PreferenceStore.h"
#include "services/project/PageSourceInfoService.h"
#include "services/project/ProjectController.h"
#include "services/project/ProjectImageRenameService.h"
#include "services/project/ProjectImageValidator.h"
#include "services/project/ProjectMergeService.h"
#include "services/project/ProjectPageOrderService.h"
#include "services/project/SaveChangesDecision.h"
#include "services/project/SessionStateStore.h"
#include "services/proofread/LabelSequenceDiffService.h"
#include "services/proofread/ProjectComparisonService.h"
#include "services/proofread/ProofreadReportService.h"
#include "services/proofread/ReviewChangeClassifier.h"
#include "services/proofread/ReviewMetadataService.h"
#include "services/proofread/TextDiffHtmlRenderer.h"
#include "services/proofread/TextDiffService.h"
#include "ui/canvas/CanvasLabelItems.h"
#include "ui/canvas/CanvasLabelTextEditController.h"
#include "ui/canvas/CanvasLabelTextEditor.h"
#include "ui/canvas/ImageCanvas.h"
#include "ui/labeltable/LabelEditDelegates.h"
#include "ui/labeltable/LabelSelectionController.h"
#include "ui/labeltable/LabelTableModel.h"
#include "ui/labeltable/LabelTableView.h"
#include "ui/project/PageOrderListModel.h"

#include <QAbstractItemModelTester>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeySequence>
#include <QListWidget>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTableView>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtTest/QtTest>

#include <expected>
#include <memory>
#include <optional>
#include <ranges>

using labelqt::core::Label;
using labelqt::core::LabelPlusDocument;

namespace {

class PaintEventCounter final : public QObject {
public:
    int count{0};

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Paint) {
            ++count;
        }
        return QObject::eventFilter(watched, event);
    }
};

labelqt::services::LabelEditCommandTexts testCommandTexts()
{
    return {
        QStringLiteral("Add"),      QStringLiteral("Edit"),       QStringLiteral("Group"),
        QStringLiteral("Move"),     QStringLiteral("Delete"),     QStringLiteral("Reorder"),
        QStringLiteral("Paste"),    QStringLiteral("Add group"),  QStringLiteral("Remove group"),
        QStringLiteral("Add %1 %2 label %3"),
        QStringLiteral("Delete %1 %2 label %3"),
        QStringLiteral("Edit %1 %2 label %3"),
        QStringLiteral("Change %1 %2 label %3"),
        QStringLiteral("Move %1 %2 label %3"),
        QStringLiteral("Reorder labels on %1"),
        QStringLiteral("Paste %2 label(s) on %1"),
        QStringLiteral("Add group %1"),
        QStringLiteral("Remove group %1"),
    };
}

QJsonArray mergeSourcesMetadata(const labelqt::core::Project& project)
{
    return labelqt::core::ProjectMetadataService::metadataObject(project.commentLines())
        .value(QStringLiteral("mergeSources"))
        .toArray();
}

void setMergeSources(labelqt::core::Project& project, const QHash<QString, labelqt::services::PageSourceInfo>& sources)
{
    labelqt::services::PageSourceInfoService::rewriteCommentLinesForCurrentImageOrder(project, sources);
}

void saveFingerprintTestImage(const QString& path, QRect blackArea)
{
    QImage image(QSize(96, 96), QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.fillRect(blackArea, Qt::black);
    painter.end();
    QVERIFY(image.save(path));
}

labelqt::services::ProjectImageRenameOptions imageRenameOptions(const QString& pattern, int startIndex,
                                                                 QVector<int> orderedImageIndexes = {})
{
    return {pattern, startIndex, std::move(orderedImageIndexes)};
}

bool showCanvasWithLabels(ImageCanvas& canvas, QVector<Label> labels, QSize imageSize = QSize(200, 200))
{
    canvas.resize(640, 480);
    canvas.show();
    if (!QTest::qWaitForWindowExposed(&canvas)) {
        return false;
    }

    canvas.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
    canvas.setVisibleGroups({QStringLiteral("框内"), QStringLiteral("框外")});
    canvas.setImage(QStringLiteral("test.png"), QImage(imageSize, QImage::Format_ARGB32_Premultiplied), labels);
    return true;
}

} // namespace

class LabelTests final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("LabelQtTests"));
        QCoreApplication::setApplicationName(QStringLiteral("LabelQtTests"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                           QDir::temp().filePath(QStringLiteral("labelqt_test_settings")));
    }

    void positionIsClamped()
    {
        Label label("text", "group", QPointF(-1.0, 2.0));

        QCOMPARE(label.position().x(), 0.0);
        QCOMPARE(label.position().y(), 1.0);
    }

    void labelPlusDocumentRoundTrips()
    {
        const QString dirPath = QDir::temp().filePath("labelqt_parser_test");
        QDir().mkpath(dirPath);
        const QString filePath = QDir(dirPath).filePath("translation.txt");

        QFile file(filePath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream stream(&file);
        stream.setEncoding(QStringConverter::Utf8);
        stream << "1,0\n-\n框内\n框外\n-\n\n"
               << ">>>>>>>>[01.png]<<<<<<<<\n"
               << "----------------[1]----------------[0.170,0.344,2]\n"
               << "题目：憧憬的回忆\n\n";
        file.close();

        auto project = LabelPlusDocument::loadFromFile(filePath);

        QCOMPARE(project.groups().size(), 2);
        QCOMPARE(project.images().size(), 1);
        QCOMPARE(project.images().first().labels.size(), 1);
        QCOMPARE(project.images().first().labels.first().group(), QStringLiteral("框外"));

        LabelPlusDocument::saveToFile(project, filePath);
        auto reloaded = LabelPlusDocument::loadFromFile(filePath);
        QCOMPARE(reloaded.images().first().labels.first().text(), QStringLiteral("题目：憧憬的回忆"));
    }

    void labelNavigatorMovesAcrossVisibleLabels()
    {
        labelqt::core::Project project;
        project.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().last().labels.append(Label(QStringLiteral("a"), QStringLiteral("框内"), {}));
        project.images().last().labels.append(Label(QStringLiteral("b"), QStringLiteral("框外"), {}));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("002.png"), {}, {}});
        project.images().last().labels.append(Label(QStringLiteral("c"), QStringLiteral("框内"), {}));
        project.images().last().labels.append(Label(QStringLiteral("d"), QStringLiteral("框外"), {}));

        const QStringList visibleGroups{QStringLiteral("框内"), QStringLiteral("框外")};
        const auto next = labelqt::services::LabelNavigator::nextVisibleLabel(project, {0, 1, visibleGroups});
        QVERIFY(next.isValid());
        QCOMPARE(next.imageIndex, 1);
        QCOMPARE(next.labelIndex, 0);

        const auto previous = labelqt::services::LabelNavigator::previousVisibleLabel(project, {1, 0, visibleGroups});
        QVERIFY(previous.isValid());
        QCOMPARE(previous.imageIndex, 0);
        QCOMPARE(previous.labelIndex, 1);
    }

    void labelNavigatorRespectsVisibleGroups()
    {
        labelqt::core::Project project;
        project.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().last().labels.append(Label(QStringLiteral("a"), QStringLiteral("框外"), {}));
        project.images().last().labels.append(Label(QStringLiteral("b"), QStringLiteral("框内"), {}));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("002.png"), {}, {}});
        project.images().last().labels.append(Label(QStringLiteral("c"), QStringLiteral("框外"), {}));
        project.images().last().labels.append(Label(QStringLiteral("d"), QStringLiteral("框内"), {}));

        const QStringList visibleGroups{QStringLiteral("框内")};
        const auto next = labelqt::services::LabelNavigator::nextVisibleLabel(project, {0, 1, visibleGroups});
        QVERIFY(next.isValid());
        QCOMPARE(next.imageIndex, 1);
        QCOMPARE(next.labelIndex, 1);

        const auto previous = labelqt::services::LabelNavigator::previousVisibleLabel(project, {1, 1, visibleGroups});
        QVERIFY(previous.isValid());
        QCOMPARE(previous.imageIndex, 0);
        QCOMPARE(previous.labelIndex, 1);
    }

    void saveChangesDecisionMapsPromptChoices()
    {
        using labelqt::services::SaveChangesAction;
        using labelqt::services::SaveChangesChoice;
        using labelqt::services::SaveChangesDecision;

        QCOMPARE(SaveChangesDecision::actionForChoice(SaveChangesChoice::Save),
                 SaveChangesAction::SaveThenContinue);
        QCOMPARE(SaveChangesDecision::actionForChoice(SaveChangesChoice::Discard),
                 SaveChangesAction::ContinueWithoutSaving);
        QCOMPARE(SaveChangesDecision::actionForChoice(SaveChangesChoice::Cancel), SaveChangesAction::Cancel);
    }

    void labelTextEditorHeightUsesConfiguredMaximumRows()
    {
        LabelTextDelegate delegate;
        delegate.setMaximumTextRows(5);

        QStandardItemModel model(1, 1);
        const QModelIndex index = model.index(0, 0);
        model.setData(index, QStringLiteral("one line"), Qt::EditRole);

        QWidget parent;
        int lastHeight = 0;
        connect(&delegate, &LabelTextDelegate::editorHeightHintChanged, &parent,
                [&](const QPersistentModelIndex& changed, int height) {
                    QCOMPARE(changed, index);
                    lastHeight = height;
                });

        QStyleOptionViewItem option;
        option.rect = QRect(0, 0, 240, 24);
        auto* editor = qobject_cast<QPlainTextEdit*>(delegate.createEditor(&parent, option, index));
        QVERIFY(editor != nullptr);
        delegate.setEditorData(editor, index);

        const auto expectedHeightForRows = [editor](int rows) {
            constexpr int verticalPadding = 8;
            return editor->fontMetrics().lineSpacing() * rows + verticalPadding;
        };

        QTRY_COMPARE(lastHeight, expectedHeightForRows(5));

        editor->setPlainText(QStringLiteral("1\n2\n3\n4\n5\n6\n7\n8"));
        QCOMPARE(lastHeight, expectedHeightForRows(5));

        delegate.setMaximumTextRows(2);
        QSignalSpy heights(&delegate, &LabelTextDelegate::editorHeightHintChanged);
        delegate.updateEditorGeometry(editor, option, index);
        QCoreApplication::processEvents();
        QCOMPARE(heights.count(), 0);
        QCOMPARE(delegate.sizeHint(option, index).height(), expectedHeightForRows(2));
    }

    void canvasLabelBubbleHtmlWrapsLongLinesAndMarksRealNewlines()
    {
        const QString html = canvasLabelBubbleHtml(3, QStringLiteral("abcdef\nxyz"), QColor(Qt::red), 3);

        QVERIFY(html.contains(QStringLiteral("<table")));
        QVERIFY(html.contains(QStringLiteral("#3:</td>")));
        QVERIFY(!html.contains(QStringLiteral("#3</span> :")));
        QVERIFY(html.contains(QStringLiteral("abc<br/>def")));
        QCOMPARE(html.count(QStringLiteral("↵")), 1);
        QTextDocument document;
        document.setHtml(html);
        const auto marker = document.find(QStringLiteral("↵"));
        QVERIFY(!marker.isNull());
        QCOMPARE(marker.charFormat().background().style(), Qt::NoBrush);
        QCOMPARE(marker.charFormat().foreground().style(), Qt::NoBrush);
        QVERIFY(html.contains(QStringLiteral("xyz")));

        const QString emoji = QString::fromUcs4(U"😀");
        const QString emojiHtml = canvasLabelBubbleHtml(3, QStringLiteral("a") + emoji + QStringLiteral("b"),
                                                        QColor(Qt::red), 1);
        QVERIFY(emojiHtml.contains(emoji));
    }

    void labelClipboardRoundTripsLabels()
    {
        labelqt::services::ClipboardLabels labels;
        labels.sourceImageName = QStringLiteral("001.png");
        labels.pasteBehavior = labelqt::services::ClipboardLabels::PasteBehavior::PreservePositionOnPaste;
        labels.labels.append(Label(QStringLiteral("hello"), QStringLiteral("框内"), QPointF(0.2, 0.3)));
        labels.labels.append(Label(QStringLiteral("world"), QStringLiteral("框外"), QPointF(0.7, 0.8)));

        std::unique_ptr<QMimeData> mimeData(labelqt::services::LabelClipboardService::createMimeData(labels));
        QVERIFY(mimeData->hasFormat(QString::fromLatin1(labelqt::services::LabelClipboardService::mimeType)));
        QCOMPARE(mimeData->text(), QStringLiteral("hello\n\nworld"));

        const labelqt::services::ClipboardLabels restored =
            labelqt::services::LabelClipboardService::readMimeData(mimeData.get());
        const std::expected<labelqt::services::ClipboardLabels, QString> expectedRestored =
            labelqt::services::LabelClipboardService::tryReadMimeData(mimeData.get());
        QVERIFY(expectedRestored.has_value());
        QCOMPARE(restored.sourceImageName, QStringLiteral("001.png"));
        QCOMPARE(restored.pasteBehavior,
                 labelqt::services::ClipboardLabels::PasteBehavior::PreservePositionOnPaste);
        QCOMPARE(restored.labels.size(), 2);
        QCOMPARE(restored.labels.at(0).text(), QStringLiteral("hello"));
        QCOMPARE(restored.labels.at(0).group(), QStringLiteral("框内"));
        QCOMPARE(restored.labels.at(0).position(), QPointF(0.2, 0.3));
        QCOMPARE(restored.labels.at(1).text(), QStringLiteral("world"));
    }

    void labelClipboardReportsInvalidData()
    {
        QMimeData mimeData;
        mimeData.setData(QString::fromLatin1(labelqt::services::LabelClipboardService::mimeType),
                         QByteArrayLiteral("{not-json"));

        const std::expected<labelqt::services::ClipboardLabels, QString> restored =
            labelqt::services::LabelClipboardService::tryReadMimeData(&mimeData);
        QVERIFY(!restored.has_value());
        QVERIFY(restored.error().contains(QStringLiteral("not valid JSON")));

        const labelqt::services::ClipboardLabels fallback =
            labelqt::services::LabelClipboardService::readMimeData(&mimeData);
        QVERIFY(fallback.labels.isEmpty());
    }

    void pastedLabelsAreInsertedAfterSelectedLabelAndUndoable()
    {
        labelqt::core::Project project;
        project.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().last().labels.append(Label(QStringLiteral("a"), QStringLiteral("框内"), QPointF(0.1, 0.1)));
        project.images().last().labels.append(Label(QStringLiteral("b"), QStringLiteral("框外"), QPointF(0.2, 0.2)));

        labelqt::core::UndoStack undoStack;
        QVector<int> selectedIndexes;
        labelqt::services::LabelEditController controller(project, undoStack, testCommandTexts());
        controller.setCallbacks({}, [&selectedIndexes](int, QVector<int> indexes) { selectedIndexes = indexes; }, {},
                                {}, {});

        QVector<Label> pastedLabels{
            Label(QStringLiteral("p1"), QStringLiteral("框内"), QPointF(0.3, 0.3)),
            Label(QStringLiteral("p2"), QStringLiteral("框外"), QPointF(0.4, 0.4)),
        };
        const labelqt::services::LabelEditResult result = controller.pasteLabels(0, pastedLabels, 0);

        QVERIFY(result.changed);
        QCOMPARE(result.selectedLabelIndexes, QVector<int>({1, 2}));
        QCOMPARE(project.images().first().labels.size(), 4);
        QCOMPARE(project.images().first().labels.at(0).text(), QStringLiteral("a"));
        QCOMPARE(project.images().first().labels.at(1).text(), QStringLiteral("p1"));
        QCOMPARE(project.images().first().labels.at(2).text(), QStringLiteral("p2"));
        QCOMPARE(project.images().first().labels.at(3).text(), QStringLiteral("b"));

        undoStack.undo();
        QCOMPARE(project.images().first().labels.size(), 2);
        QVERIFY(selectedIndexes.isEmpty());

        undoStack.redo();
        QCOMPARE(project.images().first().labels.size(), 4);
        QCOMPARE(selectedIndexes, QVector<int>({1, 2}));
    }

    void cutPasteUndoRedoRestoresSelectionState()
    {
        labelqt::core::Project project;
        project.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().last().labels.append(Label(QStringLiteral("a"), QStringLiteral("框内"), QPointF(0.1, 0.1)));
        project.images().last().labels.append(Label(QStringLiteral("b"), QStringLiteral("框外"), QPointF(0.2, 0.2)));
        project.images().last().labels.append(Label(QStringLiteral("c"), QStringLiteral("框内"), QPointF(0.3, 0.3)));

        labelqt::core::UndoStack undoStack;
        QVector<int> selectedIndexes;
        int clearedImageIndex = -1;
        labelqt::services::LabelEditController controller(project, undoStack, testCommandTexts());
        controller.setCallbacks({}, [&selectedIndexes](int, QVector<int> indexes) { selectedIndexes = indexes; },
                                [&clearedImageIndex, &selectedIndexes](int imageIndex) {
                                    clearedImageIndex = imageIndex;
                                    selectedIndexes.clear();
                                },
                                {}, {});

        QVector<Label> cutLabels{
            project.images().first().labels.at(0),
            project.images().first().labels.at(1),
        };
        labelqt::services::LabelEditResult deleteResult = controller.deleteLabels(0, {0, 1});
        QVERIFY(deleteResult.changed);
        QVERIFY(project.images().first().labels.at(0).isDeleted());
        QVERIFY(project.images().first().labels.at(1).isDeleted());

        undoStack.undo();
        QCOMPARE(selectedIndexes, QVector<int>({0, 1}));
        QVERIFY(!project.images().first().labels.at(0).isDeleted());
        QVERIFY(!project.images().first().labels.at(1).isDeleted());

        undoStack.redo();
        QCOMPARE(clearedImageIndex, 0);
        QVERIFY(project.images().first().labels.at(0).isDeleted());
        QVERIFY(project.images().first().labels.at(1).isDeleted());

        labelqt::services::LabelEditResult pasteResult = controller.pasteLabels(0, cutLabels, 2);
        QVERIFY(pasteResult.changed);
        QCOMPARE(pasteResult.selectedLabelIndexes, QVector<int>({3, 4}));
        QCOMPARE(project.images().first().labels.at(3).text(), QStringLiteral("a"));
        QCOMPARE(project.images().first().labels.at(4).text(), QStringLiteral("b"));

        undoStack.undo();
        QVERIFY(selectedIndexes.isEmpty());
        QCOMPARE(project.images().first().labels.size(), 3);

        undoStack.redo();
        QCOMPARE(project.images().first().labels.size(), 5);
        QCOMPARE(selectedIndexes, QVector<int>({3, 4}));
    }

    void batchMoveLabelsIsUndoableAndRestoresSelection()
    {
        labelqt::core::Project project;
        project.setGroups({QStringLiteral("框内")});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().last().labels.append(Label(QStringLiteral("a"), QStringLiteral("框内"), QPointF(0.2, 0.2)));
        project.images().last().labels.append(Label(QStringLiteral("b"), QStringLiteral("框内"), QPointF(0.4, 0.4)));
        project.images().last().labels.append(Label(QStringLiteral("c"), QStringLiteral("框内"), QPointF(0.8, 0.8)));

        labelqt::core::UndoStack undoStack;
        QVector<int> selectedIndexes;
        labelqt::services::LabelEditController controller(project, undoStack, testCommandTexts());
        for (const auto& name : QStringList{"-", "a\nb", "a\rb", QString("a") + QChar::Null + "b"})
            QVERIFY(!controller.addGroup(name).changed);
        QCOMPARE(project.groups(), QStringList{QStringLiteral("框内")});
        controller.setCallbacks({}, [&selectedIndexes](int, QVector<int> indexes) { selectedIndexes = indexes; }, {},
                                {}, {});

        QVERIFY(!controller.setLabelPositions(0, {0, 0}, {{0.3, 0.3}, {0.5, 0.5}}).changed);
        QCOMPARE(project.images().first().labels.at(0).position(), QPointF(0.2, 0.2));
        QVERIFY(!undoStack.canUndo());

        const labelqt::services::LabelEditResult result =
            controller.setLabelPositions(0, {0, 1}, {QPointF(0.3, 0.3), QPointF(0.5, 0.5)});

        QVERIFY(result.changed);
        QCOMPARE(result.selectedLabelIndexes, QVector<int>({0, 1}));
        QCOMPARE(project.images().first().labels.at(0).position(), QPointF(0.3, 0.3));
        QCOMPARE(project.images().first().labels.at(1).position(), QPointF(0.5, 0.5));

        undoStack.undo();
        QCOMPARE(project.images().first().labels.at(0).position(), QPointF(0.2, 0.2));
        QCOMPARE(project.images().first().labels.at(1).position(), QPointF(0.4, 0.4));
        QCOMPARE(selectedIndexes, QVector<int>({0, 1}));

        undoStack.redo();
        QCOMPARE(project.images().first().labels.at(0).position(), QPointF(0.3, 0.3));
        QCOMPARE(project.images().first().labels.at(1).position(), QPointF(0.5, 0.5));
        QCOMPARE(selectedIndexes, QVector<int>({0, 1}));
    }

    void pastedLabelPositionsStayInsideImageBounds()
    {
        labelqt::core::ImageEntry image{QStringLiteral("001.png"), {}, {}};
        image.labels.append(Label(QStringLiteral("existing"), QStringLiteral("框内"), QPointF(0.98, 0.98)));
        const QVector<Label> labels{
            Label(QStringLiteral("pasted"), QStringLiteral("框内"), QPointF(0.99, 0.99)),
        };

        const QVector<Label> adjusted = labelqt::services::LabelPastePlanner::labelsAdjustedForPaste(
            labels, image, QSet<QString>{QStringLiteral("框内")},
            {labelqt::services::LabelPastePlanner::PasteBehavior::OffsetOnPaste, std::nullopt});

        QCOMPARE(adjusted.size(), 1);
        QVERIFY(adjusted.first().position().x() >= 0.0);
        QVERIFY(adjusted.first().position().x() <= 1.0);
        QVERIFY(adjusted.first().position().y() >= 0.0);
        QVERIFY(adjusted.first().position().y() <= 1.0);
    }

    void cutPastePreservesOriginalPosition()
    {
        labelqt::core::ImageEntry image{QStringLiteral("001.png"), {}, {}};
        image.labels.append(Label(QStringLiteral("existing"), QStringLiteral("框内"), QPointF(0.2, 0.2)));
        const QVector<Label> labels{
            Label(QStringLiteral("cut"), QStringLiteral("框内"), QPointF(0.2, 0.2)),
        };

        const QVector<Label> adjusted = labelqt::services::LabelPastePlanner::labelsAdjustedForPaste(
            labels, image, QSet<QString>{QStringLiteral("框内")},
            {labelqt::services::LabelPastePlanner::PasteBehavior::PreservePositionOnPaste, std::nullopt});

        QCOMPARE(adjusted.size(), 1);
        QCOMPARE(adjusted.first().position(), QPointF(0.2, 0.2));
    }

    void anchoredPasteMovesLabelsToAnchor()
    {
        labelqt::core::ImageEntry image{QStringLiteral("001.png"), {}, {}};
        const QVector<Label> labels{
            Label(QStringLiteral("a"), QStringLiteral("框内"), QPointF(0.2, 0.2)),
            Label(QStringLiteral("b"), QStringLiteral("框内"), QPointF(0.4, 0.4)),
        };

        const QVector<Label> adjusted = labelqt::services::LabelPastePlanner::labelsAdjustedForPaste(
            labels, image, QSet<QString>{QStringLiteral("框内")},
            {labelqt::services::LabelPastePlanner::PasteBehavior::OffsetOnPaste, QPointF(0.6, 0.6)});

        QCOMPARE(adjusted.size(), 2);
        QCOMPARE(adjusted.at(0).position(), QPointF(0.5, 0.5));
        QCOMPARE(adjusted.at(1).position(), QPointF(0.7, 0.7));
    }

    void appPreferencesLoadsAutomationShortcuts()
    {
        const QByteArray json = R"({
            "automation": {
                "shortcuts": {
                    "official:test:word_count": "Ctrl+Alt+W",
                    "official:test:bad": 12,
                    "": "Ctrl+Alt+E"
                }
            }
        })";

        const labelqt::core::AppPreferencesLoadResult result = labelqt::core::AppPreferences::loadFromJson(json);

        QCOMPARE(result.preferences.automationShortcuts().size(), 1);
        QCOMPARE(result.preferences.automationShortcuts().value(QStringLiteral("official:test:word_count")),
                 QKeySequence(QStringLiteral("Ctrl+Alt+W")));
        QCOMPARE(result.warnings.size(), 2);
    }

    void appPreferencesRejectsNumbersAboveDocumentedBounds()
    {
        const QByteArray json = R"({
            "labelMarker": {"diameter": 100000},
            "labelTable": {"maxTextRows": 100000},
            "markerTextBubble": {"fontPointSize": 100000}
        })";

        const auto result = labelqt::core::AppPreferences::loadFromJson(json);
        QCOMPARE(result.preferences.labelMarkerDiameterPixels(), 20.0);
        QCOMPARE(result.preferences.labelTableMaxTextRows(), 4);
        QCOMPARE(result.preferences.markerTextBubbleFontPointSize(), 0.0);
        QCOMPARE(result.warnings.size(), 3);
    }

    void labelEditControllerRejectsLabelWithUnknownGroup()
    {
        labelqt::core::Project project;
        project.setGroups({QStringLiteral("dialogue")});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        labelqt::core::UndoStack undoStack;
        labelqt::services::LabelEditController controller(project, undoStack, testCommandTexts());

        const auto result = controller.addLabel(
            0, Label(QStringLiteral("text"), QStringLiteral("unknown"), QPointF(0.5, 0.5)));

        QVERIFY(!result.changed);
        QVERIFY(project.images().first().labels.isEmpty());
        QVERIFY(!undoStack.canUndo());
    }


    void automationRunnerReportsMissingPythonAsFailure()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());

        const QString scriptPath = directory.filePath(QStringLiteral("script.py"));
        QFile scriptFile(scriptPath);
        QVERIFY(scriptFile.open(QIODevice::WriteOnly | QIODevice::Text));
        scriptFile.write("print('should not run')\n");
        scriptFile.close();

        QVERIFY(labelqt::core::AtomicFileWriter::write(directory.filePath("script.json"), R"({
            "apiVersion":2, "entry":"script.py", "name":"Missing Python",
            "task":{"scope":"project","read":[],"write":[]}})"));
        const auto package = labelqt::services::AutomationManifestParser::parsePackage(directory.path(), false);
        QVERIFY(package);
        const auto& script = package->first();

        labelqt::services::AutomationPythonSettings pythonSettings;
        pythonSettings.command = directory.filePath(QStringLiteral("definitely_missing_python"));

        labelqt::services::AutomationRunner runner;
        bool finished = false;
        labelqt::services::AutomationRunResult result;
        connect(&runner, &labelqt::services::AutomationRunner::finished, this,
                [&finished, &result](const labelqt::services::AutomationRunResult& runResult) {
                    result = runResult;
                    finished = true;
                });

        runner.start(script, {}, {}, {}, {}, pythonSettings);
        if (!finished) {
            QEventLoop loop;
            connect(&runner, &labelqt::services::AutomationRunner::finished, &loop, &QEventLoop::quit);
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            loop.exec();
        }

        QVERIFY(finished);
        QVERIFY(!result.success);
        QVERIFY(!result.error.isEmpty());
        QVERIFY(result.error.contains(QStringLiteral("Python")) || result.error.contains(QStringLiteral("Failed")));
    }

    void desktopAndMobileLabelProjectionsAgree()
    {
        using labelqt::mobile::MobileLabelModel;
        QVector<Label> labels{Label("first", "dialogue", {}), Label("second", "sound", {}),
                              Label("third", "dialogue", {})};
        LabelTableModel desktop;
        MobileLabelModel mobile;
        const QAbstractItemModelTester desktopTester(&desktop, QAbstractItemModelTester::FailureReportingMode::QtTest);
        const QAbstractItemModelTester mobileTester(&mobile, QAbstractItemModelTester::FailureReportingMode::QtTest);
        desktop.setLabelsProvider([&labels] { return &labels; });
        const QStringList groups{"dialogue", "sound"};
        for (int deletedMask = 0; deletedMask < 8; ++deletedMask) {
            for (int index = 0; index < labels.size(); ++index)
                labels[index].setDeleted((deletedMask & (1 << index)) != 0);
            for (int groupMask = 0; groupMask < 4; ++groupMask) {
                QStringList visible;
                for (int group = 0; group < groups.size(); ++group)
                    if (groupMask & (1 << group))
                        visible.append(groups[group]);
                desktop.setGroupFilter(visible);
                mobile.refresh(labels, visible, groups);
                QCOMPARE(desktop.rowCount(), mobile.rowCount());
                for (int row = 0; row < desktop.rowCount(); ++row) {
                    const auto& label = labels.at(desktop.sourceIndexForRow(row));
                    QVERIFY(!label.isDeleted());
                    QVERIFY(visible.contains(label.group()));
                    QCOMPARE(mobile.index(row).data(MobileLabelModel::Number).toInt(), row + 1);
                    QCOMPARE(labelqt::services::LabelVisibility::displayNumber(
                                 labels, {visible.cbegin(), visible.cend()}, desktop.sourceIndexForRow(row)),
                             row + 1);
                    QCOMPARE(mobile.index(row).data(MobileLabelModel::Number),
                             desktop.index(row, LabelTableModel::NumberColumn).data());
                    QCOMPARE(mobile.index(row).data(MobileLabelModel::Key).toString(),
                             label.id().toString(QUuid::WithoutBraces));
                }
            }
        }
    }

    void labelTableModelPassesModelTesterAndFiltersGroups()
    {
        QVector<Label> labels{
            Label(QStringLiteral("inside"), QStringLiteral("框内"), {0.2, 0.3}),
            Label(QStringLiteral("outside"), QStringLiteral("框外"), {0.4, 0.5}),
            Label(QStringLiteral("deleted"), QStringLiteral("框内"), {0.6, 0.7}),
        };
        labels[2].setDeleted(true);

        LabelTableModel model;
        const QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);
        model.setGroups({QStringLiteral("框内"), QStringLiteral("框外")}, {});
        model.setLabelsProvider([&labels] { return &labels; });
        model.setGroupFilter({QStringLiteral("框内"), QStringLiteral("框外")});

        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.data(model.index(0, LabelTableModel::NumberColumn)).toInt(), 1);
        QCOMPARE(model.data(model.index(1, LabelTableModel::NumberColumn)).toInt(), 2);
        QCOMPARE(model.sourceIndexForRow(0), 0);
        QCOMPARE(model.sourceIndexForRow(1), 1);

        model.setGroupFilter({QStringLiteral("框外")});
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0, LabelTableModel::NumberColumn)).toInt(), 1);
        QCOMPARE(model.sourceIndexForRow(0), 1);
        QCOMPARE(model.rowForSourceIndex(0), -1);
        QCOMPARE(model.rowForSourceIndex(1), 0);
        QCOMPARE(model.labelContext().sourceIndexesInVisibleRowRange(0, 0), QVector<int>({1}));
    }

    void groupFilterSelectionDropsHiddenLabels()
    {
        labelqt::core::ImageEntry image{QStringLiteral("001.png"), {}, {}};
        image.labels.append(Label(QStringLiteral("inside"), QStringLiteral("框内"), {0.2, 0.3}));
        image.labels.append(Label(QStringLiteral("outside"), QStringLiteral("框外"), {0.4, 0.5}));
        image.labels.append(Label(QStringLiteral("inside 2"), QStringLiteral("框内"), {0.6, 0.7}));

        LabelTableModel model;
        model.setGroups({QStringLiteral("框内"), QStringLiteral("框外")}, {});
        model.setLabelsProvider([&image] { return &image.labels; });
        model.setGroupFilter({QStringLiteral("框内"), QStringLiteral("框外")});

        QTableView tableView;
        tableView.setModel(&model);
        ImageCanvas canvas;
        canvas.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        canvas.setVisibleGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        canvas.setImage(QStringLiteral("test.png"), QImage(200, 200, QImage::Format_ARGB32_Premultiplied),
                        image.labels);

        LabelSelectionController controller;
        QVector<int> detailsUpdates;
        controller.setWidgets(&model, &tableView, &canvas);
        controller.setCallbacks(
            [&image, &detailsUpdates](int sourceIndex) {
                const bool valid = sourceIndex >= 0 && sourceIndex < image.labels.size();
                if (valid) {
                    detailsUpdates.append(sourceIndex);
                }
                return valid;
            },
            []() {}, {});

        QVERIFY(controller.selectIndexes({0, 1}, 1));
        QCOMPARE(controller.selectedLabelIndexes(), QVector<int>({0, 1}));

        const QVector<int> previousSelectedIndexes = controller.selectedLabelIndexes();
        model.setGroupFilter({QStringLiteral("框内")});
        canvas.setVisibleGroups({QStringLiteral("框内")});
        QVERIFY(controller.selectIndexes(previousSelectedIndexes, 1));
        QCOMPARE(controller.selectedLabelIndexes(), QVector<int>({0}));
        QCOMPARE(detailsUpdates.last(), 0);
    }

    void labelTableModelEditRequestsDoNotMutateLabelsDirectly()
    {
        QVector<Label> labels{
            Label(QStringLiteral("inside"), QStringLiteral("框内"), {0.2, 0.3}),
            Label(QStringLiteral("outside"), QStringLiteral("框外"), {0.4, 0.5}),
        };

        LabelTableModel model;
        model.setGroups({QStringLiteral("框内"), QStringLiteral("框外")}, {});
        model.setLabelsProvider([&labels] { return &labels; });
        model.setGroupFilter({QStringLiteral("框内"), QStringLiteral("框外")});

        QSignalSpy editSpy(&model, &LabelTableModel::labelEditRequested);
        QVERIFY(model.setData(model.index(0, LabelTableModel::TextColumn), QStringLiteral("changed"), Qt::EditRole));
        QCOMPARE(editSpy.count(), 1);
        QCOMPARE(editSpy.first().at(0).toInt(), 0);
        QCOMPARE(editSpy.first().at(1).toInt(), static_cast<int>(LabelTableModel::TextColumn));
        QCOMPARE(editSpy.first().at(2).toString(), QStringLiteral("changed"));
        QCOMPARE(labels.first().text(), QStringLiteral("inside"));

        QVERIFY(!model.setData(model.index(0, LabelTableModel::GroupColumn), QStringLiteral("不存在"), Qt::EditRole));
        QCOMPARE(editSpy.count(), 1);
    }

    void labelTableModelIgnoresStaleVisibleRowsAfterBackingStoreShrinks()
    {
        QVector<Label> labels{
            Label(QStringLiteral("inside"), QStringLiteral("框内"), {0.2, 0.3}),
            Label(QStringLiteral("outside"), QStringLiteral("框外"), {0.4, 0.5}),
        };

        LabelTableModel model;
        const QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);
        model.setGroups({QStringLiteral("框内"), QStringLiteral("框外")}, {});
        model.setLabelsProvider([&labels] { return &labels; });
        model.setGroupFilter({QStringLiteral("框内"), QStringLiteral("框外")});
        QCOMPARE(model.rowCount(), 2);

        labels.removeLast();
        QCOMPARE(model.sourceIndexForRow(1), -1);
        QCOMPARE(model.rowForSourceIndex(1), -1);
        QVERIFY(!model.data(model.index(1, LabelTableModel::TextColumn)).isValid());
        QVERIFY(!model.setData(model.index(1, LabelTableModel::TextColumn), QStringLiteral("changed"), Qt::EditRole));
    }

    void labelTableModelDropRequestsSourceIndexesInVisibleOrder()
    {
        QVector<Label> labels{
            Label(QStringLiteral("a"), QStringLiteral("框内"), {0.1, 0.1}),
            Label(QStringLiteral("b"), QStringLiteral("框外"), {0.2, 0.2}),
            Label(QStringLiteral("c"), QStringLiteral("框内"), {0.3, 0.3}),
        };

        LabelTableModel model;
        model.setGroups({QStringLiteral("框内"), QStringLiteral("框外")}, {});
        model.setLabelsProvider([&labels] { return &labels; });
        model.setGroupFilter({QStringLiteral("框内"), QStringLiteral("框外")});

        const QModelIndexList draggedIndexes{
            model.index(0, LabelTableModel::NumberColumn),
            model.index(0, LabelTableModel::TextColumn),
            model.index(2, LabelTableModel::NumberColumn),
        };
        std::unique_ptr<QMimeData> mimeData(model.mimeData(draggedIndexes));
        QSignalSpy reorderSpy(&model, &LabelTableModel::labelsReorderRequested);

        QVERIFY(model.dropMimeData(mimeData.get(), Qt::MoveAction, 1, 0, {}));
        QCOMPARE(reorderSpy.count(), 1);
        QCOMPARE(qvariant_cast<QVector<int>>(reorderSpy.first().at(0)), QVector<int>({0, 2}));
        QCOMPARE(reorderSpy.first().at(1).toInt(), 1);
    }

    void labelTableViewRepaintsSelectionWhenFocusMovesToBottomEditor()
    {
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* table = new LabelTableView(&window);
        auto* editor = new QPlainTextEdit(&window);
        QStandardItemModel model(1, 3, &window);
        model.setData(model.index(0, 0), QStringLiteral("1"));
        model.setData(model.index(0, 1), QStringLiteral("text"));
        model.setData(model.index(0, 2), QStringLiteral("group"));
        table->setModel(&model);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->selectRow(0);
        layout->addWidget(table);
        layout->addWidget(editor);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        table->setFocus();
        QCoreApplication::processEvents();
        PaintEventCounter paintCounter;
        table->viewport()->installEventFilter(&paintCounter);

        editor->setFocus();
        QCoreApplication::processEvents();

        QVERIFY(table->selectionModel()->isRowSelected(0, QModelIndex()));
        QVERIFY(paintCounter.count > 0);
        table->viewport()->removeEventFilter(&paintCounter);
    }

    void pageOrderListModelPassesModelTesterAndKeepsPagesAfterDragDrop()
    {
        labelqt::core::Project project;
        for (int i = 0; i < 6; ++i) {
            project.images().append(
                labelqt::core::ImageEntry{QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0')), {}, {}});
        }

        PageOrderListModel model(project);
        const QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);

        std::unique_ptr<QMimeData> firstMove(model.mimeData({model.index(1, PageOrderListModel::ImageNameColumn),
                                                             model.index(2, PageOrderListModel::ImageNameColumn)}));
        QVERIFY(firstMove != nullptr);
        QVERIFY(model.dropMimeData(firstMove.get(), Qt::MoveAction, 5, 0, {}));
        QCOMPARE(model.pageOrder(), QVector<int>({0, 3, 4, 1, 2, 5}));
        QCOMPARE(model.lastMovedSourceIndexes(), QVector<int>({1, 2}));
        QVERIFY(!model.dropMimeData(firstMove.get(), Qt::MoveAction, 0, 0, {}));
        PageOrderListModel other(project);
        std::unique_ptr<QMimeData> foreign(other.mimeData({other.index(0, 0)}));
        QVERIFY(!model.dropMimeData(foreign.get(), Qt::MoveAction, 3, 0, {}));

        std::unique_ptr<QMimeData> secondMove(model.mimeData({model.index(3, PageOrderListModel::OriginalIndexColumn),
                                                              model.index(4, PageOrderListModel::ImageNameColumn)}));
        QVERIFY(secondMove != nullptr);
        QVERIFY(model.dropMimeData(secondMove.get(), Qt::MoveAction, 0, PageOrderListModel::OriginalIndexColumn, {}));
        QCOMPARE(model.pageOrder(), QVector<int>({1, 2, 0, 3, 4, 5}));

        QVector<int> sortedOrder = model.pageOrder();
        std::sort(sortedOrder.begin(), sortedOrder.end());
        QCOMPARE(sortedOrder, QVector<int>({0, 1, 2, 3, 4, 5}));
    }

    void pageOrderListModelRemoveKeepsReasonableSelection()
    {
        labelqt::core::Project project;
        for (int i = 0; i < 4; ++i) {
            project.images().append(
                labelqt::core::ImageEntry{QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0')), {}, {}});
        }

        PageOrderListModel model(project);
        model.removeSourceIndexes({1, 2});

        QCOMPARE(model.pageOrder(), QVector<int>({0, 3}));
        QCOMPARE(model.lastMovedSourceIndexes(), QVector<int>({3}));
        QCOMPARE(model.rowForSourceIndex(3), 1);
        QCOMPARE(project.images().size(), 4);
    }

    void pageOrderListModelSeparatesLiveRenamePreviewFromQueuedRename()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString imagePath = QDir(dir.path()).filePath(QStringLiteral("004.jpg"));
        QFile imageFile(imagePath);
        QVERIFY(imageFile.open(QIODevice::WriteOnly));
        imageFile.write("image");
        imageFile.close();

        labelqt::core::Project project;
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("004.jpg"), imagePath, {}});

        PageOrderListModel model(project);
        const labelqt::services::ProjectImageRenamePlan plan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("cover"), 1, {0}));
        QVERIFY(plan.isValid());

        model.setRenamePlan(plan);
        QCOMPARE(model.data(model.index(0, PageOrderListModel::RenamePreviewColumn), Qt::DisplayRole).toString(),
                 QString());
        QCOMPARE(model.data(model.index(0, PageOrderListModel::RenameStatusColumn), Qt::DisplayRole).toString(),
                 QStringLiteral("Will be renamed to cover.jpg"));

        model.setPendingRenamePlan(plan);
        QCOMPARE(model.data(model.index(0, PageOrderListModel::RenamePreviewColumn), Qt::DisplayRole).toString(),
                 QStringLiteral("cover.jpg"));
        QCOMPARE(model.data(model.index(0, PageOrderListModel::RenameStatusColumn), Qt::DisplayRole).toString(),
                 QStringLiteral("Will be renamed to cover.jpg"));

        const labelqt::services::ProjectImageRenamePlan laterLivePreview =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("page_{index}"), 1, {0}));
        QVERIFY(laterLivePreview.isValid());
        model.setRenamePlan(laterLivePreview);
        QCOMPARE(model.data(model.index(0, PageOrderListModel::RenamePreviewColumn), Qt::DisplayRole).toString(),
                 QStringLiteral("cover.jpg"));
        QCOMPARE(model.data(model.index(0, PageOrderListModel::RenameStatusColumn), Qt::DisplayRole).toString(),
                 QStringLiteral("Will be renamed to page_1.jpg"));

        model.clearPendingRenamePlan();
        QCOMPARE(model.data(model.index(0, PageOrderListModel::RenamePreviewColumn), Qt::DisplayRole).toString(),
                 QString());
    }

    void pageOrderListModelDisplaysMissingPageRenameAsFileReference()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString replacementPath = QDir(dir.path()).filePath(QStringLiteral("replacement.jpg"));
        QImage replacementImage(2, 2, QImage::Format_RGB32);
        replacementImage.fill(Qt::white);
        QVERIFY(replacementImage.save(replacementPath));

        labelqt::core::Project project;
        project.setFilePath(QDir(dir.path()).filePath(QStringLiteral("project.txt")));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("missing.png"),
                                                          QDir(dir.path()).filePath(QStringLiteral("missing.png")),
                                                          {}});

        PageOrderListModel model(project);
        QCOMPARE(model.data(model.index(0, PageOrderListModel::RenameStatusColumn), Qt::DisplayRole).toString(),
                 QStringLiteral("Image missing"));

        const labelqt::services::ProjectImageRenamePlan plan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("replacement"), 1, {0}));
        QVERIFY(plan.isValid());
        QVERIFY(plan.items.first().referenceOnly);
        model.setPendingRenamePlan(plan);
        model.setRenamePlan(plan);

        QCOMPARE(model.data(model.index(0, PageOrderListModel::RenamePreviewColumn), Qt::DisplayRole).toString(),
                 QStringLiteral("replacement.jpg"));
        QCOMPARE(model.data(model.index(0, PageOrderListModel::RenameStatusColumn), Qt::DisplayRole).toString(),
                 QStringLiteral("Will point to replacement.jpg"));
    }

    void plainSelectionRequiresMatchingPageContent()
    {
        QTemporaryDir directory;
        labelqt::core::Project project;
        project.setFilePath(directory.filePath("project.txt"));
        project.setGroups({"group"});
        project.images().append({"page.png", {}, {Label("deleted", "group", {})}});
        auto& page = project.images()[0];
        page.labels[0].setDeleted(true);
        page.labels.append(Label("first", "group", {}));
        page.labels.append(Label("second", "group", {}));
        labelqt::services::ProjectSessionState state;
        state.captureSelection(page, {1, 2}, 2);
        labelqt::services::SessionStateStore store;
        store.saveProjectSession(project.filePath(), state);
        state = store.loadProjectSession(project.filePath());
        QVERIFY(state.isValid);
        auto loaded = LabelPlusDocument::parse(LabelPlusDocument::serialize(project), project.filePath());
        QVERIFY(loaded.images()[0].id != page.id);
        QCOMPARE(state.resolveLabelIndexes(loaded), QVector<int>({0, 1}));
        QCOMPARE(state.resolvePrimaryLabelIndex(loaded), 1);
        loaded.images()[0].labels.swapItemsAt(0, 1);
        QVERIFY(state.resolveLabelIndexes(loaded).isEmpty());
        QCOMPARE(state.resolvePrimaryLabelIndex(loaded), -1);
    }

    void sessionStateStorePersistsMultiSelectedLabels()
    {
        const QString projectPath =
            QDir::temp().filePath(QStringLiteral("labelqt_session_%1.txt").arg(QUuid::createUuid().toString()));
        QFile projectFile(projectPath);
        QVERIFY(projectFile.open(QIODevice::WriteOnly | QIODevice::Text));
        projectFile.close();

        labelqt::services::ProjectSessionState state;
        state.isValid = true;
        state.imageName = QStringLiteral("012.png");
        state.imageIndex = 6;
        state.zoomPercent = 175;
        state.viewCenter = QPointF(0.25, 0.75);
        state.selectedLabelIndex = 5;
        state.selectedLabelIndexes = {1, 5, 8};

        labelqt::services::SessionStateStore store;
        store.saveProjectSession(projectPath, state);
        const labelqt::services::ProjectSessionState loaded = store.loadProjectSession(projectPath);

        QVERIFY(loaded.isValid);
        QCOMPARE(loaded.imageName, QStringLiteral("012.png"));
        QCOMPARE(loaded.imageIndex, 6);
        QCOMPARE(loaded.zoomPercent, 175);
        QCOMPARE(loaded.viewCenter, QPointF(0.25, 0.75));
        QCOMPARE(loaded.selectedLabelIndex, 5);
        QCOMPARE(loaded.selectedLabelIndexes, QVector<int>({1, 5, 8}));
    }

    void sessionStateStorePreservesReviewWidthWhenAddingPreview()
    {
        labelqt::services::SessionStateStore store;
        store.saveProofreadingChangesColumnWidths({150, 60, 90, 180, 130});
        const QVector<int> defaults{124, 48, 65, 92, 175, 106};
        QCOMPARE(store.proofreadingChangesColumnWidths(defaults), QVector<int>({150, 60, 90, 180, 175, 130}));
        store.saveProofreadingChangesColumnWidths(defaults);
        QCOMPARE(store.proofreadingChangesColumnWidths(defaults), defaults);
    }

    void sessionStateStoreKeepsFileDialogScopesSeparate()
    {
        const QString openPath =
            QDir::temp().filePath(QStringLiteral("labelqt_open_scope_%1/project.txt")
                                      .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        const QString exportPath =
            QDir::temp().filePath(QStringLiteral("labelqt_export_scope_%1/report.html")
                                      .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QVERIFY(QDir().mkpath(QFileInfo(openPath).absolutePath()));
        QVERIFY(QDir().mkpath(QFileInfo(exportPath).absolutePath()));

        labelqt::services::SessionStateStore store;
        store.saveLastFileDialogPath(labelqt::services::FileDialogScope::OpenProject, openPath);
        store.saveLastFileDialogPath(labelqt::services::FileDialogScope::ExportProofreadingReport, exportPath);

        QCOMPARE(store.lastFileDialogDirectory(labelqt::services::FileDialogScope::OpenProject),
                 QFileInfo(openPath).absolutePath());
        QCOMPARE(store.lastFileDialogDirectory(labelqt::services::FileDialogScope::ExportProofreadingReport),
                 QFileInfo(exportPath).absolutePath());
    }

    void projectImageValidatorFindsMissingImages()
    {
        const QString dirPath = QDir::temp().filePath(QStringLiteral("labelqt_missing_images_test"));
        QDir().mkpath(dirPath);

        const QString existingPath = QDir(dirPath).filePath(QStringLiteral("001.png"));
        QFile existingFile(existingPath);
        QVERIFY(existingFile.open(QIODevice::WriteOnly));
        existingFile.close();

        labelqt::core::Project project;
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), existingPath, {}});
        project.images().append(labelqt::core::ImageEntry{
            QStringLiteral("002.png"), QDir(dirPath).filePath(QStringLiteral("002.png")), {}});

        const QVector<labelqt::services::MissingProjectImage> missingImages =
            labelqt::services::ProjectImageValidator::missingImages(project);

        QCOMPARE(missingImages.size(), 1);
        QCOMPARE(missingImages.first().imageIndex, 1);
        QCOMPARE(missingImages.first().imageName, QStringLiteral("002.png"));
        QCOMPARE(missingImages.first().imagePath, QDir(dirPath).filePath(QStringLiteral("002.png")));
    }

    void projectControllerExpectedInterfacesReportSkippedAndNoImages()
    {
        const QString dirPath = QDir::temp().filePath(QStringLiteral("labelqt_project_controller_expected_test"));
        QDir directory(dirPath);
        if (directory.exists()) {
            directory.removeRecursively();
        }
        QVERIFY(QDir().mkpath(dirPath));

        labelqt::services::ProjectController controller;
        const std::expected<QString, labelqt::services::NewProjectError> newProject =
            controller.tryCreateProjectFromImageDirectory(dirPath, QStringLiteral("translation"),
                                                          {QStringLiteral("框内"), QStringLiteral("框外")}, false);
        QVERIFY(!newProject.has_value());
        QCOMPARE(newProject.error().code, labelqt::services::NewProjectError::Code::NoImages);

        const std::expected<std::optional<QString>, QString> backup =
            controller.tryPerformAutoBackup(labelqt::core::AppPreferences{});
        QVERIFY(backup.has_value());
        QVERIFY(!backup->has_value());
    }

    void imageCanvasCtrlClickMarkerEmitsMultiSelectClickWhenCtrlMovesMarker()
    {
        ImageCanvas canvas;
        canvas.resize(640, 480);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));

        QVector<Label> labels{
            Label(QStringLiteral("first"), QStringLiteral("框内"), {0.5, 0.5}),
            Label(QStringLiteral("second"), QStringLiteral("框外"), {0.7, 0.5}),
        };
        canvas.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        canvas.setVisibleGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        canvas.setImage(QStringLiteral("test.png"), QImage(200, 200, QImage::Format_ARGB32_Premultiplied), labels);

        const QPoint markerPosition = canvas.mapFromGlobal(canvas.globalPositionForLabel(0));
        QSignalSpy clickSpy(&canvas, &ImageCanvas::labelClicked);
        QSignalSpy moveSpy(&canvas, &ImageCanvas::labelMoveRequested);

        QTest::mouseClick(canvas.viewport(), Qt::LeftButton, Qt::ControlModifier, markerPosition);

        QCOMPARE(clickSpy.count(), 1);
        QCOMPARE(moveSpy.count(), 0);
        QCOMPARE(clickSpy.first().at(0).toInt(), 0);
        QVERIFY(qvariant_cast<Qt::KeyboardModifiers>(clickSpy.first().at(1)).testFlag(Qt::ControlModifier));
    }

    void imageCanvasCtrlDragMarkerMovesLabelWithoutStartingViewPan()
    {
        ImageCanvas canvas;
        QVector<Label> labels{Label(QStringLiteral("first"), QStringLiteral("框内"), {0.5, 0.5})};
        QVERIFY(showCanvasWithLabels(canvas, labels));

        const QPoint markerPosition = canvas.mapFromGlobal(canvas.globalPositionForLabel(0));
        const QPoint dragPosition = markerPosition + QPoint(QApplication::startDragDistance() + 30, 0);
        QSignalSpy clickSpy(&canvas, &ImageCanvas::labelClicked);
        QSignalSpy moveSpy(&canvas, &ImageCanvas::labelMoveRequested);

        QTest::mousePress(canvas.viewport(), Qt::LeftButton, Qt::ControlModifier, markerPosition);
        QTest::mouseMove(canvas.viewport(), dragPosition);
        QTest::mouseRelease(canvas.viewport(), Qt::LeftButton, Qt::ControlModifier, dragPosition);

        QCOMPARE(clickSpy.count(), 0);
        QCOMPARE(moveSpy.count(), 1);
        QCOMPARE(moveSpy.first().at(0).toInt(), 0);
        const QPointF movedPosition = moveSpy.first().at(1).toPointF();
        QVERIFY(movedPosition.x() > 0.5);
    }

    void imageCanvasMultiDragRequiresEveryTarget()
    {
        ImageCanvas canvas;
        QVector<Label> labels{Label(QStringLiteral("first"), QStringLiteral("框内"), {0.3, 0.5}),
                              Label(QStringLiteral("second"), QStringLiteral("框内"), {0.7, 0.5})};
        QVERIFY(showCanvasWithLabels(canvas, labels));
        canvas.setSelectedLabels({0, 1});
        auto* viewport = canvas.viewport();
        const auto start = viewport->mapFromGlobal(canvas.globalPositionForLabel(0));
        const auto end = start + QPoint(QApplication::startDragDistance() + 30, 0);
        QSignalSpy single(&canvas, &ImageCanvas::labelMoveRequested);
        QSignalSpy batch(&canvas, &ImageCanvas::labelsMoveRequested);

        QTest::mousePress(viewport, Qt::LeftButton, Qt::ControlModifier, start);
        QTest::mouseMove(viewport, end);
        labels[1].setText(QStringLiteral("updated"));
        canvas.setLabels(labels);
        QCOMPARE(viewport->mapFromGlobal(canvas.globalPositionForLabel(0)), end);
        labels[1].setDeleted(true);
        canvas.setLabels(labels);
        QCOMPARE(viewport->mapFromGlobal(canvas.globalPositionForLabel(0)), start);
        QTest::mouseRelease(viewport, Qt::LeftButton, Qt::ControlModifier, end);
        QVERIFY(single.isEmpty());
        QVERIFY(batch.isEmpty());
    }

    void imageCanvasCtrlDragMarkerWorksThroughSelectedTextBubble()
    {
        ImageCanvas canvas;
        QVector<Label> labels{
            Label(QStringLiteral("long selected text bubble that overlaps nearby markers"), QStringLiteral("框内"),
                  {0.42, 0.5}),
            Label(QStringLiteral("covered marker"), QStringLiteral("框内"), {0.52, 0.5}),
        };
        QVERIFY(showCanvasWithLabels(canvas, labels));
        canvas.setSelectedLabels({0});

        const QPoint markerPosition = canvas.mapFromGlobal(canvas.globalPositionForLabel(1));
        const QPoint dragPosition = markerPosition + QPoint(QApplication::startDragDistance() + 30, 0);
        QSignalSpy moveSpy(&canvas, &ImageCanvas::labelMoveRequested);

        QTest::mousePress(canvas.viewport(), Qt::LeftButton, Qt::ControlModifier, markerPosition);
        QTest::mouseMove(canvas.viewport(), dragPosition);
        QTest::mouseRelease(canvas.viewport(), Qt::LeftButton, Qt::ControlModifier, dragPosition);

        QCOMPARE(moveSpy.count(), 1);
        QCOMPARE(moveSpy.first().at(0).toInt(), 1);
        const QPointF movedPosition = moveSpy.first().at(1).toPointF();
        QVERIFY(movedPosition.x() > 0.52);
    }

    void imageCanvasCtrlDragSelectedMarkersMovesSelectionTogether()
    {
        ImageCanvas canvas;
        canvas.resize(640, 480);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));

        QVector<Label> labels{
            Label(QStringLiteral("first"), QStringLiteral("框内"), {0.4, 0.5}),
            Label(QStringLiteral("second"), QStringLiteral("框内"), {0.6, 0.5}),
        };
        canvas.setGroups({QStringLiteral("框内")});
        canvas.setVisibleGroups({QStringLiteral("框内")});
        canvas.setImage(QStringLiteral("test.png"), QImage(200, 200, QImage::Format_ARGB32_Premultiplied), labels);
        canvas.setSelectedLabels({0, 1});

        const QPoint markerPosition = canvas.mapFromGlobal(canvas.globalPositionForLabel(0));
        const QPoint dragPosition = markerPosition + QPoint(QApplication::startDragDistance() + 30, 0);
        QSignalSpy singleMoveSpy(&canvas, &ImageCanvas::labelMoveRequested);
        QSignalSpy batchMoveSpy(&canvas, &ImageCanvas::labelsMoveRequested);

        QTest::mousePress(canvas.viewport(), Qt::LeftButton, Qt::ControlModifier, markerPosition);
        QTest::mouseMove(canvas.viewport(), dragPosition);
        QTest::mouseRelease(canvas.viewport(), Qt::LeftButton, Qt::ControlModifier, dragPosition);

        QCOMPARE(singleMoveSpy.count(), 0);
        QCOMPARE(batchMoveSpy.count(), 1);
        const QVector<int> movedIndexes = qvariant_cast<QVector<int>>(batchMoveSpy.first().at(0));
        const QVector<QPointF> movedPositions = qvariant_cast<QVector<QPointF>>(batchMoveSpy.first().at(1));
        QCOMPARE(movedIndexes, QVector<int>({0, 1}));
        QCOMPARE(movedPositions.size(), 2);
        QVERIFY(movedPositions.at(0).x() > 0.4);
        QVERIFY(movedPositions.at(1).x() > 0.6);
    }

    void imageCanvasCtrlDragUnselectedMarkerMovesOnlyThatMarker()
    {
        ImageCanvas canvas;
        canvas.resize(640, 480);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));

        QVector<Label> labels{
            Label(QStringLiteral("first"), QStringLiteral("框内"), {0.4, 0.5}),
            Label(QStringLiteral("second"), QStringLiteral("框内"), {0.6, 0.5}),
        };
        canvas.setGroups({QStringLiteral("框内")});
        canvas.setVisibleGroups({QStringLiteral("框内")});
        canvas.setImage(QStringLiteral("test.png"), QImage(200, 200, QImage::Format_ARGB32_Premultiplied), labels);
        canvas.setSelectedLabels({0});

        connect(&canvas, &ImageCanvas::labelSelected, &canvas, [&canvas](int index) { canvas.setSelectedLabel(index); });
        QSignalSpy selectionSpy(&canvas, &ImageCanvas::labelSelected);
        QSignalSpy singleMoveSpy(&canvas, &ImageCanvas::labelMoveRequested);
        QSignalSpy batchMoveSpy(&canvas, &ImageCanvas::labelsMoveRequested);

        const QPoint markerPosition = canvas.mapFromGlobal(canvas.globalPositionForLabel(1));
        const QPoint dragPosition = markerPosition + QPoint(QApplication::startDragDistance() + 30, 0);

        QTest::mousePress(canvas.viewport(), Qt::LeftButton, Qt::ControlModifier, markerPosition);
        QTest::mouseMove(canvas.viewport(), dragPosition);
        QCOMPARE(selectionSpy.count(), 1);
        QCOMPARE(selectionSpy.first().at(0).toInt(), 1);
        QTest::mouseRelease(canvas.viewport(), Qt::LeftButton, Qt::ControlModifier, dragPosition);

        QCOMPARE(batchMoveSpy.count(), 0);
        QCOMPARE(singleMoveSpy.count(), 1);
        QCOMPARE(singleMoveSpy.first().at(0).toInt(), 1);
        const QPointF movedPosition = singleMoveSpy.first().at(1).toPointF();
        QVERIFY(movedPosition.x() > 0.6);
    }

    void imageCanvasWheelZoomKeepsScenePointUnderCursor()
    {
        ImageCanvas canvas;
        canvas.resize(640, 480);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));

        canvas.setGroups({QStringLiteral("框内")});
        canvas.setVisibleGroups({QStringLiteral("框内")});
        canvas.setImage(QStringLiteral("test.png"), QImage(400, 400, QImage::Format_ARGB32_Premultiplied), {});
        canvas.setZoomPercent(100);
        connect(&canvas, &ImageCanvas::zoomPercentChanged, &canvas, &ImageCanvas::setZoomPercent);

        const QVector<QPointF> anchors{
            QPointF(480.0, 300.0),
            QPointF(80.0, 80.0),
            QPointF(560.0, 390.0),
        };
        for (const QPointF& anchor : anchors) {
            canvas.setZoomPercent(100);
            const QPointF sceneBefore = canvas.mapToScene(anchor.toPoint());
            for (int i = 0; i < 18; ++i) {
                QWheelEvent event(anchor, canvas.viewport()->mapToGlobal(anchor.toPoint()), QPoint(), QPoint(0, 120),
                                  Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QApplication::sendEvent(canvas.viewport(), &event);
            }
            const QPointF sceneAfter = canvas.mapToScene(anchor.toPoint());

            const QPointF drift = sceneAfter - sceneBefore;
            QVERIFY2(std::abs(drift.x()) < 1.0,
                     qPrintable(QStringLiteral("anchor: %1,%2 x drift: %3, before: %4, after: %5")
                                    .arg(anchor.x())
                                    .arg(anchor.y())
                                    .arg(drift.x())
                                    .arg(sceneBefore.x())
                                    .arg(sceneAfter.x())));
            QVERIFY2(std::abs(drift.y()) < 1.0,
                     qPrintable(QStringLiteral("anchor: %1,%2 y drift: %3, before: %4, after: %5")
                                    .arg(anchor.x())
                                    .arg(anchor.y())
                                    .arg(drift.y())
                                    .arg(sceneBefore.y())
                                    .arg(sceneAfter.y())));
            QCOMPARE(canvas.zoomPercent(), 280);
        }
    }

    void canvasSymbolPickerDoesNotSubmitEditor()
    {
        ImageCanvas canvas;
        QVERIFY(showCanvasWithLabels(canvas, {Label("text", "A", {0.5, 0.5})}, QSize(400, 400)));
        CanvasLabelTextEditController controller;
        QSignalSpy committed(&controller, &CanvasLabelTextEditController::textCommitted);
        controller.open(&canvas, 0, 0, "text", canvas.font());
        auto* editor = canvas.findChild<CanvasLabelTextEditor*>();
        QVERIFY(editor);
        QTRY_VERIFY(controller.hasEditorFocus());
        auto* button = editor->findChild<QToolButton*>("specialSymbolButton");
        QVERIFY(button);
        QTest::mouseClick(button, Qt::LeftButton);
        auto* popup = canvas.findChild<QListWidget*>("specialSymbolPopup");
        QVERIFY(popup && popup->isVisible());
        const auto heart = popup->viewport()->mapTo(&canvas, popup->visualItemRect(popup->item(0)).center());
        QTest::mouseClick(canvas.windowHandle(), Qt::LeftButton, Qt::NoModifier, heart);
        QCoreApplication::processEvents();
        QVERIFY(controller.hasEditorFocus());
        QCOMPARE(editor->text(), QStringLiteral("text♡"));
        QCOMPARE(committed.count(), 0);
        QTest::keyClick(editor->editor(), Qt::Key_A, Qt::AltModifier);
        const auto start = editor->editor()->viewport()->mapTo(&canvas, QPoint(2, 6));
        QTest::mouseClick(canvas.windowHandle(), Qt::LeftButton, Qt::NoModifier, start);
        QCoreApplication::processEvents();
        QVERIFY(!canvas.findChild<QListWidget*>("specialSymbolPopup"));
        QCOMPARE(committed.count(), 0);
        QVERIFY(controller.hasEditorFocus());
        QCOMPARE(editor->editor()->textCursor().position(), 0);
        QTest::keyClick(editor->editor(), Qt::Key_A, Qt::AltModifier);
        QTest::keyClick(editor->editor(), Qt::Key_Escape);
        QVERIFY(controller.isEditing());
        QTest::keyClick(editor->editor(), Qt::Key_Escape);
        QVERIFY(!controller.isEditing());
        QCOMPARE(committed.count(), 0);
    }

    void canvasLabelTextEditorFollowsMarkerDuringWheelZoom()
    {
        ImageCanvas canvas;
        const QVector<Label> labels{
            Label(QStringLiteral("text"), QStringLiteral("框内"), QPointF(0.5, 0.5)),
        };
        QVERIFY(showCanvasWithLabels(canvas, labels, QSize(400, 400)));
        canvas.setZoomPercent(100);

        CanvasLabelTextEditController controller;
        controller.open(&canvas, 0, 0, labels.first().text(), canvas.font());
        auto* editor = canvas.viewport()->findChild<CanvasLabelTextEditor*>();
        QVERIFY(editor != nullptr);

        const auto expectedEditorPosition = [&]() {
            QPoint position = canvas.viewport()->mapFromGlobal(canvas.globalPositionForLabel(0) + QPoint(12, 18));
            position.setX(std::clamp(position.x(), 0, canvas.viewport()->width() - editor->width()));
            position.setY(std::clamp(position.y(), 0, canvas.viewport()->height() - editor->height()));
            return position;
        };
        QCOMPARE(editor->pos(), expectedEditorPosition());
        const QPoint initialEditorPosition = editor->pos();

        const QPointF zoomAnchor(80.0, 80.0);
        QWheelEvent event(zoomAnchor, canvas.viewport()->mapToGlobal(zoomAnchor.toPoint()), QPoint(), QPoint(0, 120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas.viewport(), &event);
        QCoreApplication::processEvents();

        QCOMPARE(editor->pos(), expectedEditorPosition());
        QVERIFY(editor->pos() != initialEditorPosition);
        controller.cancel();
    }

    void imageCanvasResizeKeepsVisualCenterAfterManualZoom()
    {
        ImageCanvas canvas;
        canvas.resize(640, 480);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));

        canvas.setGroups({QStringLiteral("框内")});
        canvas.setVisibleGroups({QStringLiteral("框内")});
        canvas.setImage(QStringLiteral("test.png"), QImage(1200, 1200, QImage::Format_ARGB32_Premultiplied), {});
        canvas.setZoomPercent(160);

        const QPoint oldViewportCenter = canvas.viewport()->rect().center();
        const QPointF sceneBefore = canvas.mapToScene(oldViewportCenter);

        for (int width = 660; width <= 840; width += 20) {
            canvas.resize(width, 480);
            QApplication::processEvents();
        }

        const QPoint newViewportCenter = canvas.viewport()->rect().center();
        const QPointF sceneAfter = canvas.mapToScene(newViewportCenter);
        const QPointF drift = sceneAfter - sceneBefore;
        QVERIFY2(std::abs(drift.x()) < 1.0,
                 qPrintable(QStringLiteral("x drift: %1, before: %2, after: %3")
                                .arg(drift.x())
                                .arg(sceneBefore.x())
                                .arg(sceneAfter.x())));
        QVERIFY2(std::abs(drift.y()) < 1.0,
                 qPrintable(QStringLiteral("y drift: %1, before: %2, after: %3")
                                .arg(drift.y())
                                .arg(sceneBefore.y())
                                .arg(sceneAfter.y())));
    }

    void projectMergeUsesSingleInvolvedPageAutomatically()
    {
        const QString dirPath = QDir::temp().filePath("labelqt_merge_single_test");
        QDir().mkpath(dirPath);

        labelqt::core::Project firstProject;
        firstProject.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        firstProject.images().append(labelqt::core::ImageEntry{QStringLiteral("002.png"), {}, {}});
        firstProject.images().last().labels.append(Label(QStringLiteral("second"), QStringLiteral("框外"), {}));
        firstProject.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        firstProject.images().last().labels.append(Label(QStringLiteral("first"), QStringLiteral("框内"), {}));

        labelqt::core::Project secondProject;
        secondProject.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        secondProject.images().append(labelqt::core::ImageEntry{QStringLiteral("003.png"), {}, {}});
        secondProject.images().last().labels.append(Label(QStringLiteral("third"), QStringLiteral("框外"), {}));

        const QString firstPath = QDir(dirPath).filePath("first.txt");
        const QString secondPath = QDir(dirPath).filePath("second.txt");
        LabelPlusDocument::saveToFile(firstProject, firstPath);
        LabelPlusDocument::saveToFile(secondProject, secondPath);

        const auto plan = labelqt::services::ProjectMergeService::createPlan({firstPath, secondPath});

        QVERIFY(plan.conflicts.isEmpty());
        QCOMPARE(plan.mergedProject.images().size(), 3);
        QCOMPARE(plan.mergedProject.images().at(0).name, QStringLiteral("001.png"));
        QCOMPARE(plan.mergedProject.images().at(1).name, QStringLiteral("002.png"));
        QCOMPARE(plan.mergedProject.images().at(2).name, QStringLiteral("003.png"));
        QCOMPARE(plan.mergedProject.images().at(0).labels.first().text(), QStringLiteral("first"));
        QCOMPARE(plan.mergedProject.images().at(1).labels.first().text(), QStringLiteral("second"));
        QCOMPARE(plan.mergedProject.images().at(2).labels.first().text(), QStringLiteral("third"));

        const QString mergedPath = QDir(dirPath).filePath("merged.txt");
        const labelqt::core::Project merged =
            labelqt::services::ProjectMergeService::mergedProjectWithSelections(plan, {}, mergedPath);
        QVERIFY(merged.commentLines().contains(QStringLiteral("# LabelQtMetadata v1")));
        const QJsonArray sources = mergeSourcesMetadata(merged);
        QCOMPARE(sources.size(), 2);
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("firstImage")).toString(), QStringLiteral("001.png"));
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("lastImage")).toString(), QStringLiteral("002.png"));
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("pageCount")).toInt(), 2);
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("labelCount")).toInt(), 2);
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("sourceIndex")).toInt(), 1);
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("sourcePath")).toString(), QStringLiteral("first.txt"));
        QCOMPARE(sources.at(1).toObject().value(QStringLiteral("firstImage")).toString(), QStringLiteral("003.png"));
        QCOMPARE(sources.at(1).toObject().value(QStringLiteral("lastImage")).toString(), QStringLiteral("003.png"));
        QCOMPARE(sources.at(1).toObject().value(QStringLiteral("pageCount")).toInt(), 1);
        QCOMPARE(sources.at(1).toObject().value(QStringLiteral("sourceIndex")).toInt(), 2);
        QCOMPARE(sources.at(1).toObject().value(QStringLiteral("sourcePath")).toString(), QStringLiteral("second.txt"));
    }

    void projectMergeCreatesConflictForMultipleInvolvedProjects()
    {
        const QString dirPath = QDir::temp().filePath("labelqt_merge_conflict_test");
        QDir().mkpath(dirPath);

        labelqt::core::Project firstProject;
        firstProject.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        firstProject.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        firstProject.images().last().labels.append(Label(QStringLiteral("first"), QStringLiteral("框内"), {}));

        labelqt::core::Project secondProject;
        secondProject.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        secondProject.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        secondProject.images().last().labels.append(Label(QStringLiteral("second"), QStringLiteral("框外"), {}));

        const QString firstPath = QDir(dirPath).filePath("first.txt");
        const QString secondPath = QDir(dirPath).filePath("second.txt");
        LabelPlusDocument::saveToFile(firstProject, firstPath);
        LabelPlusDocument::saveToFile(secondProject, secondPath);

        const auto plan = labelqt::services::ProjectMergeService::createPlan({firstPath, secondPath});

        QCOMPARE(plan.conflicts.size(), 1);
        QCOMPARE(plan.conflicts.first().candidates.size(), 2);

        const QString mergedPath = QDir(dirPath).filePath("merged.txt");
        const labelqt::core::Project merged =
            labelqt::services::ProjectMergeService::mergedProjectWithSelections(plan, {1}, mergedPath);
        QCOMPARE(merged.images().size(), 1);
        QCOMPARE(merged.images().first().labels.first().text(), QStringLiteral("second"));
        const QJsonArray sources = mergeSourcesMetadata(merged);
        QCOMPARE(sources.size(), 1);
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("firstImage")).toString(), QStringLiteral("001.png"));
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("lastImage")).toString(), QStringLiteral("001.png"));
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("sourceIndex")).toInt(), 2);
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("sourcePath")).toString(), QStringLiteral("second.txt"));
    }

    void projectMergeAppliesFinalPageOrderBeforeSourceComments()
    {
        const QString dirPath = QDir::temp().filePath("labelqt_merge_page_order_test");
        QDir().mkpath(dirPath);

        labelqt::core::Project firstProject;
        firstProject.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        firstProject.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        firstProject.images().last().labels.append(Label(QStringLiteral("first"), QStringLiteral("框内"), {}));
        firstProject.images().append(labelqt::core::ImageEntry{QStringLiteral("002.png"), {}, {}});
        firstProject.images().last().labels.append(Label(QStringLiteral("second"), QStringLiteral("框内"), {}));

        labelqt::core::Project secondProject;
        secondProject.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        secondProject.images().append(labelqt::core::ImageEntry{QStringLiteral("003.png"), {}, {}});
        secondProject.images().last().labels.append(Label(QStringLiteral("third"), QStringLiteral("框外"), {}));

        const QString firstPath = QDir(dirPath).filePath("first.txt");
        const QString secondPath = QDir(dirPath).filePath("second.txt");
        LabelPlusDocument::saveToFile(firstProject, firstPath);
        LabelPlusDocument::saveToFile(secondProject, secondPath);

        const auto plan = labelqt::services::ProjectMergeService::createPlan({firstPath, secondPath});
        const QString mergedPath = QDir(dirPath).filePath("merged.txt");
        const labelqt::core::Project merged =
            labelqt::services::ProjectMergeService::mergedProjectWithSelections(plan, {}, mergedPath, {2, 0, 1});

        QCOMPARE(merged.images().size(), 3);
        QCOMPARE(merged.images().at(0).name, QStringLiteral("003.png"));
        QCOMPARE(merged.images().at(1).name, QStringLiteral("001.png"));
        QCOMPARE(merged.images().at(2).name, QStringLiteral("002.png"));
        const QJsonArray sources = mergeSourcesMetadata(merged);
        QCOMPARE(sources.size(), 2);
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("firstImage")).toString(), QStringLiteral("003.png"));
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("lastImage")).toString(), QStringLiteral("003.png"));
        QCOMPARE(sources.at(0).toObject().value(QStringLiteral("sourceIndex")).toInt(), 2);
        QCOMPARE(sources.at(1).toObject().value(QStringLiteral("firstImage")).toString(), QStringLiteral("001.png"));
        QCOMPARE(sources.at(1).toObject().value(QStringLiteral("lastImage")).toString(), QStringLiteral("002.png"));
        QCOMPARE(sources.at(1).toObject().value(QStringLiteral("sourceIndex")).toInt(), 1);
    }

    void pageSourceInfoServiceExpandsMergeSourceRanges()
    {
        const QString dirPath = QDir::temp().filePath("labelqt_page_source_info_test");
        QDir().mkpath(dirPath);

        labelqt::core::Project project;
        project.setFilePath(QDir(dirPath).filePath("merged.txt"));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("003.png"), {}, {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("002.png"), {}, {}});
        setMergeSources(project, {
                                     {QStringLiteral("003.png"), {2, QDir(dirPath).filePath("parts/b.txt")}},
                                     {QStringLiteral("001.png"), {1, QDir(dirPath).filePath("a.txt")}},
                                     {QStringLiteral("002.png"), {1, QDir(dirPath).filePath("a.txt")}},
                                 });

        const auto sources = labelqt::services::PageSourceInfoService::sourcesForProject(project);
        QCOMPARE(sources.size(), 3);
        QCOMPARE(sources.value(QStringLiteral("003.png")).sourceIndex, 2);
        QCOMPARE(sources.value(QStringLiteral("003.png")).sourcePath, QDir(dirPath).filePath("parts/b.txt"));
        QCOMPARE(sources.value(QStringLiteral("001.png")).sourceIndex, 1);
        QCOMPARE(sources.value(QStringLiteral("002.png")).sourceIndex, 1);
        QCOMPARE(sources.value(QStringLiteral("001.png")).sourcePath, QDir(dirPath).filePath("a.txt"));
    }

    void projectPageOrderServiceReordersImages()
    {
        labelqt::core::Project project;
        const QString dirPath = QDir::temp().filePath("labelqt_page_order_service_test");
        QDir().mkpath(dirPath);
        project.setFilePath(QDir(dirPath).filePath("merged.txt"));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("002.png"), {}, {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("003.png"), {}, {}});
        setMergeSources(project, {
                                     {QStringLiteral("001.png"), {1, QDir(dirPath).filePath("a.txt")}},
                                     {QStringLiteral("002.png"), {1, QDir(dirPath).filePath("a.txt")}},
                                     {QStringLiteral("003.png"), {2, QDir(dirPath).filePath("b.txt")}},
                                 });

        QVERIFY(labelqt::services::ProjectPageOrderService::isValidOrder({2, 0, 1}, 3));
        QVERIFY(labelqt::services::ProjectPageOrderService::isValidOrder({2, 0}, 3));
        QVERIFY(!labelqt::services::ProjectPageOrderService::isValidOrder({2, 2, 1}, 3));
        QVERIFY(labelqt::services::ProjectPageOrderService::isIdentityOrder({0, 1, 2}));

        labelqt::services::ProjectPageOrderService::reorderImages(project, {2, 0});
        QCOMPARE(project.images().size(), 2);
        QCOMPARE(project.images().at(0).name, QStringLiteral("003.png"));
        QCOMPARE(project.images().at(1).name, QStringLiteral("001.png"));

        const auto sources = labelqt::services::PageSourceInfoService::sourcesForProject(project);
        QCOMPARE(sources.value(QStringLiteral("003.png")).sourceIndex, 2);
        QCOMPARE(sources.value(QStringLiteral("001.png")).sourceIndex, 1);
        const QJsonArray sourceMetadata = mergeSourcesMetadata(project);
        QCOMPARE(sourceMetadata.at(0).toObject().value(QStringLiteral("firstImage")).toString(),
                 QStringLiteral("003.png"));
        QCOMPARE(sourceMetadata.at(1).toObject().value(QStringLiteral("firstImage")).toString(),
                 QStringLiteral("001.png"));
        QCOMPARE(sourceMetadata.at(1).toObject().value(QStringLiteral("lastImage")).toString(),
                 QStringLiteral("001.png"));
    }

    void projectPageOrderServiceKeepsSourcesAttachedToImageNames()
    {
        labelqt::core::Project project;
        const QString dirPath = QDir::temp().filePath("labelqt_page_order_sources_test");
        QDir().mkpath(dirPath);
        project.setFilePath(QDir(dirPath).filePath("merged.txt"));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("002.png"), {}, {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("003.png"), {}, {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("004.png"), {}, {}});
        project.setCommentLines({QStringLiteral("# ordinary comment")});
        setMergeSources(project, {
                                     {QStringLiteral("001.png"), {1, QDir(dirPath).filePath("a.txt")}},
                                     {QStringLiteral("002.png"), {1, QDir(dirPath).filePath("a.txt")}},
                                     {QStringLiteral("003.png"), {2, QDir(dirPath).filePath("b.txt")}},
                                     {QStringLiteral("004.png"), {2, QDir(dirPath).filePath("b.txt")}},
                                 });

        labelqt::services::ProjectPageOrderService::reorderImages(project, {2, 0, 3, 1});

        QCOMPARE(project.images().at(0).name, QStringLiteral("003.png"));
        QCOMPARE(project.images().at(1).name, QStringLiteral("001.png"));
        QCOMPARE(project.images().at(2).name, QStringLiteral("004.png"));
        QCOMPARE(project.images().at(3).name, QStringLiteral("002.png"));

        const auto sources = labelqt::services::PageSourceInfoService::sourcesForProject(project);
        QCOMPARE(sources.value(QStringLiteral("001.png")).sourceIndex, 1);
        QCOMPARE(sources.value(QStringLiteral("002.png")).sourceIndex, 1);
        QCOMPARE(sources.value(QStringLiteral("003.png")).sourceIndex, 2);
        QCOMPARE(sources.value(QStringLiteral("004.png")).sourceIndex, 2);
        QCOMPARE(sources.value(QStringLiteral("001.png")).sourcePath, QDir(dirPath).filePath(QStringLiteral("a.txt")));
        QCOMPARE(sources.value(QStringLiteral("003.png")).sourcePath, QDir(dirPath).filePath(QStringLiteral("b.txt")));
        QCOMPARE(project.commentLines().first(), QStringLiteral("# ordinary comment"));
        const QJsonArray sourceMetadata = mergeSourcesMetadata(project);
        QCOMPARE(sourceMetadata.size(), 4);
        QCOMPARE(sourceMetadata.at(0).toObject().value(QStringLiteral("firstImage")).toString(),
                 QStringLiteral("003.png"));
        QCOMPARE(sourceMetadata.at(1).toObject().value(QStringLiteral("firstImage")).toString(),
                 QStringLiteral("001.png"));
        QCOMPARE(sourceMetadata.at(2).toObject().value(QStringLiteral("firstImage")).toString(),
                 QStringLiteral("004.png"));
        QCOMPARE(sourceMetadata.at(3).toObject().value(QStringLiteral("firstImage")).toString(),
                 QStringLiteral("002.png"));
    }

    void projectImageRenameServiceRendersSupportedPatternTokens()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString imagePath = QDir(dir.path()).filePath(QStringLiteral("old.name.png"));
        QFile imageFile(imagePath);
        QVERIFY(imageFile.open(QIODevice::WriteOnly));
        imageFile.write("image");
        imageFile.close();

        labelqt::core::Project project;
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("old.name.png"), imagePath, {}});

        auto renderedName = [&project](const QString& pattern, int startIndex) {
            return labelqt::services::ProjectImageRenameService::createPlan(project, imageRenameOptions(pattern, startIndex))
                .items.first()
                .newName;
        };

        QCOMPARE(renderedName(QStringLiteral("{index}"), 12), QStringLiteral("12.png"));
        QCOMPARE(renderedName(QStringLiteral("{index:03}"), 7), QStringLiteral("007.png"));
        QCOMPARE(renderedName(QStringLiteral("page_{index:04}_{stem}"), 12),
                 QStringLiteral("page_0012_old.name.png"));
        QCOMPARE(renderedName(QStringLiteral("{stem}_copy"), 1), QStringLiteral("old.name_copy.png"));
    }

    void projectImageRenameServiceRejectsInvalidPatternSyntax()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString imagePath = QDir(dir.path()).filePath(QStringLiteral("old.name.png"));
        QFile imageFile(imagePath);
        QVERIFY(imageFile.open(QIODevice::WriteOnly));
        imageFile.write("image");
        imageFile.close();

        labelqt::core::Project project;
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("old.name.png"), imagePath, {}});

        auto expectInvalidPattern = [&project](const QString& pattern) {
            const labelqt::services::ProjectImageRenamePlan plan =
                labelqt::services::ProjectImageRenameService::createPlan(project, imageRenameOptions(pattern, 1));
            QVERIFY(!plan.isValid());
            QCOMPARE(plan.items.size(), 1);
            QVERIFY(!plan.items.first().error.isEmpty());
        };

        expectInvalidPattern(QString());
        expectInvalidPattern(QStringLiteral("{index:bad}"));
        expectInvalidPattern(QStringLiteral("{unknown}"));
        expectInvalidPattern(QStringLiteral("prefix}"));
        expectInvalidPattern(QStringLiteral("{stem"));

        const labelqt::services::ProjectImageRenamePlan directoryPlan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("sub/{index}"), 1));
        QVERIFY(!directoryPlan.isValid());
    }

    void projectImageRenameServiceKeepsRelativeImageDirectory()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("pages")));
        const QString imagePath = QDir(dir.path()).filePath(QStringLiteral("pages/old.png"));
        QFile imageFile(imagePath);
        QVERIFY(imageFile.open(QIODevice::WriteOnly));
        imageFile.write("image");
        imageFile.close();

        labelqt::core::Project project;
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("pages/old.png"), imagePath, {}});

        const labelqt::services::ProjectImageRenamePlan plan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("{index:03}"), 7));
        QVERIFY(plan.isValid());
        QCOMPARE(plan.items.first().newName, QStringLiteral("pages/007.png"));
        QCOMPARE(plan.items.first().newPath, QDir(dir.path()).filePath(QStringLiteral("pages/007.png")));
    }

    void projectImageRenameServiceRejectsDuplicateTargets()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString firstPath = QDir(dir.path()).filePath(QStringLiteral("a.png"));
        const QString secondPath = QDir(dir.path()).filePath(QStringLiteral("b.png"));
        for (const QString& path : {firstPath, secondPath}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("image");
        }

        labelqt::core::Project project;
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("a.png"), firstPath, {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("b.png"), secondPath, {}});

        const labelqt::services::ProjectImageRenamePlan plan =
            labelqt::services::ProjectImageRenameService::createPlan(project, imageRenameOptions(QStringLiteral("same"), 1));
        QVERIFY(!plan.isValid());
        QVERIFY(std::ranges::all_of(plan.items, [](const auto& item) { return !item.error.isEmpty(); }));
    }

    void projectImageRenameServiceMergesQueuedPlans()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString firstPath = QDir(dir.path()).filePath(QStringLiteral("a.png"));
        const QString secondPath = QDir(dir.path()).filePath(QStringLiteral("b.png"));
        for (const QString& path : {firstPath, secondPath}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("image");
        }

        labelqt::core::Project project;
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("a.png"), firstPath, {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("b.png"), secondPath, {}});

        const labelqt::services::ProjectImageRenamePlan firstPlan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("cover"), 1, {0}));
        const labelqt::services::ProjectImageRenamePlan secondPlan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("page_{index}"), 1, {1}));
        QVERIFY(firstPlan.isValid());
        QVERIFY(secondPlan.isValid());

        const labelqt::services::ProjectImageRenamePlan mergedPlan =
            labelqt::services::ProjectImageRenameService::mergePlans(firstPlan, secondPlan);
        QVERIFY(mergedPlan.isValid());
        QCOMPARE(mergedPlan.items.at(0).included, true);
        QCOMPARE(mergedPlan.items.at(0).newName, QStringLiteral("cover.png"));
        QCOMPARE(mergedPlan.items.at(1).included, true);
        QCOMPARE(mergedPlan.items.at(1).newName, QStringLiteral("page_1.png"));

        const labelqt::services::ProjectImageRenamePlan conflictingPlan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("cover"), 1, {1}));
        QVERIFY(conflictingPlan.isValid());
        const labelqt::services::ProjectImageRenamePlan invalidMergedPlan =
            labelqt::services::ProjectImageRenameService::mergePlans(firstPlan, conflictingPlan);
        QVERIFY(!invalidMergedPlan.isValid());
        QVERIFY(!invalidMergedPlan.error.isEmpty());
        QVERIFY(!invalidMergedPlan.items.at(0).error.isEmpty());
        QVERIFY(!invalidMergedPlan.items.at(1).error.isEmpty());
    }

    void projectImageRenameServiceUpdatesMissingPageReferenceToActualSuffix()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("fixed")));
        const QString replacementPath = QDir(dir.path()).filePath(QStringLiteral("fixed/page.jpg"));
        QImage replacementImage(2, 2, QImage::Format_RGB32);
        replacementImage.fill(Qt::white);
        QVERIFY(replacementImage.save(replacementPath));

        labelqt::core::Project project;
        project.setFilePath(QDir(dir.path()).filePath(QStringLiteral("project.txt")));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("fixed/missing.png"),
                                                          QDir(dir.path()).filePath(QStringLiteral("fixed/missing.png")),
                                                          {}});
        project.images().last().labels.append(Label(QStringLiteral("baseline"), QStringLiteral("框内"), QPointF(0.2, 0.3)));
        setMergeSources(project, {{QStringLiteral("fixed/missing.png"), {1, QDir(dir.path()).filePath("part-a.txt")}}});
        const labelqt::services::ReviewMetadata metadata =
            labelqt::services::ReviewMetadataService::captureBaseline(project);
        project.setCommentLines(
            labelqt::services::ReviewMetadataService::rewriteCommentLines(project.commentLines(), metadata));

        const labelqt::services::ProjectImageRenamePlan plan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("page"), 1, {0}));
        QVERIFY(plan.isValid());
        QVERIFY(plan.hasChanges());
        QVERIFY(plan.items.first().referenceOnly);
        QCOMPARE(plan.items.first().newName, QStringLiteral("fixed/page.jpg"));
        QCOMPARE(plan.items.first().newPath, replacementPath);

        const std::expected<void, QString> result =
            labelqt::services::ProjectImageRenameService::applyPlan(project, plan);
        QVERIFY(result.has_value());
        QCOMPARE(project.images().first().name, QStringLiteral("fixed/page.jpg"));
        QCOMPARE(project.images().first().path, replacementPath);

        const auto sources = labelqt::services::PageSourceInfoService::sourcesForProject(project);
        QCOMPARE(sources.value(QStringLiteral("fixed/page.jpg")).sourceIndex, 1);
        const labelqt::services::ReviewMetadata migratedMetadata =
            labelqt::services::ReviewMetadataService::metadataForProject(project);
        QVERIFY(migratedMetadata.hasBaseline());
        QCOMPARE(migratedMetadata.baselineFor(QStringLiteral("fixed/page.jpg"), 0).text, QStringLiteral("baseline"));
    }

    void projectImageRenameServiceRejectsDuplicateMissingPageReferenceTargets()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString replacementPath = QDir(dir.path()).filePath(QStringLiteral("page.jpg"));
        QImage replacementImage(2, 2, QImage::Format_RGB32);
        replacementImage.fill(Qt::black);
        QVERIFY(replacementImage.save(replacementPath));

        labelqt::core::Project project;
        project.setFilePath(QDir(dir.path()).filePath(QStringLiteral("project.txt")));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("missing-a.png"),
                                                          QDir(dir.path()).filePath(QStringLiteral("missing-a.png")),
                                                          {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("missing-b.png"),
                                                          QDir(dir.path()).filePath(QStringLiteral("missing-b.png")),
                                                          {}});

        const labelqt::services::ProjectImageRenamePlan firstPlan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("page"), 1, {0}));
        const labelqt::services::ProjectImageRenamePlan secondPlan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("page"), 1, {1}));
        QVERIFY(firstPlan.isValid());
        QVERIFY(secondPlan.isValid());

        const labelqt::services::ProjectImageRenamePlan mergedPlan =
            labelqt::services::ProjectImageRenameService::mergePlans(firstPlan, secondPlan);
        QVERIFY(!mergedPlan.isValid());
        QVERIFY(!mergedPlan.error.isEmpty());
    }

    void projectImageRenameServiceRejectsMissingPageReferenceToExistingProjectImage()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString replacementPath = QDir(dir.path()).filePath(QStringLiteral("page.jpg"));
        QImage replacementImage(2, 2, QImage::Format_RGB32);
        replacementImage.fill(Qt::black);
        QVERIFY(replacementImage.save(replacementPath));

        labelqt::core::Project project;
        project.setFilePath(QDir(dir.path()).filePath(QStringLiteral("project.txt")));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("missing.png"),
                                                          QDir(dir.path()).filePath(QStringLiteral("missing.png")),
                                                          {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("page.jpg"), replacementPath, {}});

        const labelqt::services::ProjectImageRenamePlan plan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("page"), 1, {0}));
        QVERIFY(!plan.isValid());
        QVERIFY(!plan.items.first().error.isEmpty());
    }

    void projectImageRenameServiceMergePreservesMissingReferenceErrors()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString replacementPath = QDir(dir.path()).filePath(QStringLiteral("page.jpg"));
        QImage replacementImage(2, 2, QImage::Format_RGB32);
        replacementImage.fill(Qt::black);
        QVERIFY(replacementImage.save(replacementPath));

        labelqt::core::Project project;
        project.setFilePath(QDir(dir.path()).filePath(QStringLiteral("project.txt")));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("missing-a.png"),
                                                          QDir(dir.path()).filePath(QStringLiteral("missing-a.png")),
                                                          {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("missing-b.png"),
                                                          QDir(dir.path()).filePath(QStringLiteral("missing-b.png")),
                                                          {}});

        const labelqt::services::ProjectImageRenamePlan validPlan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("page"), 1, {0}));
        const labelqt::services::ProjectImageRenamePlan invalidPlan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("absent"), 1, {1}));
        QVERIFY(validPlan.isValid());
        QVERIFY(!invalidPlan.isValid());
        QVERIFY(!invalidPlan.items.at(1).error.isEmpty());

        const labelqt::services::ProjectImageRenamePlan mergedPlan =
            labelqt::services::ProjectImageRenameService::mergePlans(validPlan, invalidPlan);
        QVERIFY(!mergedPlan.isValid());
        QVERIFY(!mergedPlan.items.at(1).error.isEmpty());
    }

    void projectImageRenameServiceRenamesOnlySelectedOrderedImages()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString firstPath = QDir(dir.path()).filePath(QStringLiteral("a.png"));
        const QString secondPath = QDir(dir.path()).filePath(QStringLiteral("b.png"));
        const QString thirdPath = QDir(dir.path()).filePath(QStringLiteral("c.png"));
        for (const QString& path : {firstPath, secondPath, thirdPath}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("image");
        }

        labelqt::core::Project project;
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("a.png"), firstPath, {}});
        project.images().last().labels.append(Label(QStringLiteral("first"), QStringLiteral("框内"), QPointF(0.1, 0.2)));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("b.png"), secondPath, {}});
        project.images().last().labels.append(Label(QStringLiteral("second"), QStringLiteral("框内"), QPointF(0.3, 0.4)));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("c.png"), thirdPath, {}});
        project.images().last().labels.append(Label(QStringLiteral("third"), QStringLiteral("框内"), QPointF(0.5, 0.6)));
        setMergeSources(project, {
                                     {QStringLiteral("a.png"), {1, QDir(dir.path()).filePath("part-a.txt")}},
                                     {QStringLiteral("b.png"), {2, QDir(dir.path()).filePath("part-b.txt")}},
                                     {QStringLiteral("c.png"), {3, QDir(dir.path()).filePath("part-c.txt")}},
                                 });
        const labelqt::services::ReviewMetadata metadata =
            labelqt::services::ReviewMetadataService::captureBaseline(project);
        project.setCommentLines(
            labelqt::services::ReviewMetadataService::rewriteCommentLines(project.commentLines(), metadata));

        const labelqt::services::ProjectImageRenamePlan plan =
            labelqt::services::ProjectImageRenameService::createPlan(
                project, imageRenameOptions(QStringLiteral("p{index:02}"), 5, {2, 0}));
        QVERIFY(plan.isValid());
        QCOMPARE(plan.items.at(0).included, true);
        QCOMPARE(plan.items.at(0).newName, QStringLiteral("p06.png"));
        QCOMPARE(plan.items.at(1).included, false);
        QCOMPARE(plan.items.at(1).newName, QStringLiteral("b.png"));
        QCOMPARE(plan.items.at(2).included, true);
        QCOMPARE(plan.items.at(2).newName, QStringLiteral("p05.png"));

        const std::expected<void, QString> result =
            labelqt::services::ProjectImageRenameService::applyPlan(project, plan);
        QVERIFY(result.has_value());
        QVERIFY(QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("p06.png"))));
        QVERIFY(QFileInfo::exists(secondPath));
        QVERIFY(QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("p05.png"))));
        QCOMPARE(project.images().at(0).name, QStringLiteral("p06.png"));
        QCOMPARE(project.images().at(1).name, QStringLiteral("b.png"));
        QCOMPARE(project.images().at(2).name, QStringLiteral("p05.png"));

        const auto sources = labelqt::services::PageSourceInfoService::sourcesForProject(project);
        QCOMPARE(sources.value(QStringLiteral("p06.png")).sourceIndex, 1);
        QCOMPARE(sources.value(QStringLiteral("b.png")).sourceIndex, 2);
        QCOMPARE(sources.value(QStringLiteral("p05.png")).sourceIndex, 3);
        const labelqt::services::ReviewMetadata migratedMetadata =
            labelqt::services::ReviewMetadataService::metadataForProject(project);
        QVERIFY(migratedMetadata.hasBaseline());
        QCOMPARE(migratedMetadata.baselineFor(QStringLiteral("p06.png"), 0).text, QStringLiteral("first"));
        QCOMPARE(migratedMetadata.baselineFor(QStringLiteral("b.png"), 0).text, QStringLiteral("second"));
        QCOMPARE(migratedMetadata.baselineFor(QStringLiteral("p05.png"), 0).text, QStringLiteral("third"));
    }

    void projectImageRenameServiceRollsBackEarlierFilesWhenALaterRenameFails()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString firstPath = QDir(dir.path()).filePath(QStringLiteral("a.png"));
        const QString secondPath = QDir(dir.path()).filePath(QStringLiteral("b.png"));
        for (const QString& path : {firstPath, secondPath}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("image");
        }

        labelqt::core::Project project;
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("a.png"), firstPath, {}});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("b.png"), secondPath, {}});
        const auto plan = labelqt::services::ProjectImageRenameService::createPlan(
            project, imageRenameOptions(QStringLiteral("page_{index}"), 1));
        QVERIFY(plan.isValid());
        QVERIFY(QFile::remove(secondPath));

        const auto result = labelqt::services::ProjectImageRenameService::applyPlan(project, plan);

        QVERIFY(!result.has_value());
        QVERIFY(QFileInfo::exists(firstPath));
        QVERIFY(!QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("page_1.png"))));
        QCOMPARE(project.images().at(0).name, QStringLiteral("a.png"));
        QCOMPARE(project.images().at(1).name, QStringLiteral("b.png"));
    }

    void projectImageRenameServiceRenamesFilesAndMigratesMetadata()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString firstPath = QDir(dir.path()).filePath(QStringLiteral("b.png"));
        const QString secondPath = QDir(dir.path()).filePath(QStringLiteral("a.png"));
        {
            QFile file(firstPath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("first");
        }
        {
            QFile file(secondPath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("second");
        }

        labelqt::core::Project project;
        project.setFilePath(QDir(dir.path()).filePath(QStringLiteral("project.txt")));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("b.png"), firstPath, {}});
        project.images().last().labels.append(Label(QStringLiteral("baseline"), QStringLiteral("框内"), QPointF(0.2, 0.3)));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("a.png"), secondPath, {}});
        setMergeSources(project, {
                                     {QStringLiteral("b.png"), {1, QDir(dir.path()).filePath("part-a.txt")}},
                                     {QStringLiteral("a.png"), {2, QDir(dir.path()).filePath("part-b.txt")}},
                                 });
        const labelqt::services::ReviewMetadata metadata =
            labelqt::services::ReviewMetadataService::captureBaseline(project);
        project.setCommentLines(
            labelqt::services::ReviewMetadataService::rewriteCommentLines(project.commentLines(), metadata));

        const labelqt::services::ProjectImageRenamePlan plan =
            labelqt::services::ProjectImageRenameService::createPlan(project,
                                                                     imageRenameOptions(QStringLiteral("{index:03}"), 1));
        QVERIFY(plan.isValid());
        QCOMPARE(plan.items.at(0).newName, QStringLiteral("001.png"));
        QCOMPARE(plan.items.at(1).newName, QStringLiteral("002.png"));

        const std::expected<void, QString> result =
            labelqt::services::ProjectImageRenameService::applyPlan(project, plan);
        QVERIFY(result.has_value());
        QVERIFY(!QFileInfo::exists(firstPath));
        QVERIFY(!QFileInfo::exists(secondPath));
        QVERIFY(QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("001.png"))));
        QVERIFY(QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("002.png"))));
        QCOMPARE(project.images().at(0).name, QStringLiteral("001.png"));
        QCOMPARE(project.images().at(1).name, QStringLiteral("002.png"));

        const auto sources = labelqt::services::PageSourceInfoService::sourcesForProject(project);
        QCOMPARE(sources.value(QStringLiteral("001.png")).sourceIndex, 1);
        QCOMPARE(sources.value(QStringLiteral("002.png")).sourceIndex, 2);
        const labelqt::services::ReviewMetadata migratedMetadata =
            labelqt::services::ReviewMetadataService::metadataForProject(project);
        QVERIFY(migratedMetadata.hasBaseline());
        QCOMPARE(migratedMetadata.baselineFor(QStringLiteral("001.png"), 0).text, QStringLiteral("baseline"));
    }

    void mergeSourceAndReviewCommentBlocksDoNotConflict()
    {
        const QString dirPath = QDir::temp().filePath("labelqt_comment_blocks_test");
        QDir().mkpath(dirPath);

        labelqt::core::Project project;
        project.setFilePath(QDir(dirPath).filePath("merged.txt"));
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().last().labels.append(
            labelqt::core::Label(QStringLiteral("旧译文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        setMergeSources(project, {{QStringLiteral("001.png"), {1, QDir(dirPath).filePath("a.txt")}}});

        const labelqt::services::ReviewMetadata metadata =
            labelqt::services::ReviewMetadataService::captureBaseline(project);
        project.setCommentLines(
            labelqt::services::ReviewMetadataService::rewriteCommentLines(project.commentLines(), metadata));

        QVERIFY(project.commentLines().contains(QStringLiteral("# LabelQtMetadata v1")));
        QCOMPARE(labelqt::services::PageSourceInfoService::sourcesForProject(project).size(), 1);
        QVERIFY(labelqt::services::ReviewMetadataService::metadataForProject(project).hasBaseline());

        labelqt::services::PageSourceInfoService::rewriteCommentLinesForCurrentImageOrder(
            project, labelqt::services::PageSourceInfoService::sourcesForProject(project));

        QVERIFY(project.commentLines().contains(QStringLiteral("# LabelQtMetadata v1")));
        QCOMPARE(labelqt::services::PageSourceInfoService::sourcesForProject(project).size(), 1);
        QVERIFY(labelqt::services::ReviewMetadataService::metadataForProject(project).hasBaseline());
    }

    void labelPlusDocumentPreservesCommentLines()
    {
        const QString dirPath = QDir::temp().filePath("labelqt_comment_test");
        QDir().mkpath(dirPath);
        const QString filePath = QDir(dirPath).filePath("translation.txt");

        labelqt::core::Project project;
        project.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        project.setSourceName(QStringLiteral("source.zip"));
        project.setCommentLines({QStringLiteral("# ordinary comment")});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().last().labels.append(Label(QStringLiteral("text"), QStringLiteral("框内"), {}));

        LabelPlusDocument::saveToFile(project, filePath);

        const auto reloaded = LabelPlusDocument::loadFromFile(filePath);
        QCOMPARE(reloaded.sourceName(), QStringLiteral("source.zip"));
        QVERIFY(reloaded.commentLines().contains(QStringLiteral("# ordinary comment")));
        QVERIFY(!reloaded.commentLines().contains(QStringLiteral("# LabelQtMetadata v1")));
        QVERIFY(!LabelPlusDocument::serialize(reloaded).contains("# payload="));
        QCOMPARE(reloaded.images().size(), 1);
        QCOMPARE(reloaded.images().first().labels.first().text(), QStringLiteral("text"));
    }

    void plainSavePrunesOnlyRedundantMetadata()
    {
        using labelqt::core::ProjectMetadataService;
        QTemporaryDir directory;
        const auto path = directory.filePath("project.txt");
        labelqt::core::Project project;
        project.setFilePath(path);
        project.setGroups({"dialogue"});
        project.setCommentLines({"# note"});
        project.images().append({"page.png", directory.filePath("page.png"), {Label("a\nb", "dialogue", {})}});
        const auto legacy =
            LabelPlusDocument::serialize(project, LabelPlusDocument::CommentPolicy::PreserveWithIdentities);
        QVERIFY(legacy.contains("# payload="));
        auto loaded = LabelPlusDocument::parse(legacy, path);
        QCOMPARE(loaded.id(), project.id());
        const auto plain = LabelPlusDocument::serialize(loaded);
        QVERIFY(!plain.contains("LabelQtMetadata"));
        QVERIFY(plain.contains("# note"));
        QCOMPARE(plain, LabelPlusDocument::serialize(project));
        auto dotted = project;
        dotted.images().first().name = "./page.png";
        QVERIFY(!LabelPlusDocument::serialize(dotted).contains("# payload="));
        auto& page = loaded.images().first();
        page.labels.first().setText("a\nb\n");
        page.path = directory.filePath("other/actual.png");
        const auto restored = LabelPlusDocument::parse(LabelPlusDocument::serialize(loaded), path);
        const auto metadata = ProjectMetadataService::metadataObject(restored.commentLines());
        QCOMPARE(metadata.keys(), QStringList({"imagePaths", "labelText"}));
        QCOMPARE(restored.images().first().labels.first().text(), "a\nb\n");
        QCOMPARE(restored.images().first().path, page.path);
        auto reverted = restored;
        reverted.images() = project.images();
        QCOMPARE(LabelPlusDocument::serialize(reverted), plain);
    }

    void labelPlusDocumentPreservesReviewMetadataWithoutLabelIds()
    {
        const QString dirPath = QDir::temp().filePath("labelqt_review_metadata_test");
        QDir().mkpath(dirPath);
        const QString filePath = QDir(dirPath).filePath("translation.txt");

        labelqt::core::Project project;
        project.setGroups({QStringLiteral("框内"), QStringLiteral("框外")});
        project.images().append(labelqt::core::ImageEntry{QStringLiteral("001.png"), {}, {}});
        project.images().last().labels.append(Label(QStringLiteral("text"), QStringLiteral("框内"), {}));

        const labelqt::services::ReviewMetadata metadata =
            labelqt::services::ReviewMetadataService::captureBaseline(project);
        project.setCommentLines(
            labelqt::services::ReviewMetadataService::rewriteCommentLines(project.commentLines(), metadata));

        LabelPlusDocument::saveToFile(project, filePath);

        const auto reloaded = LabelPlusDocument::loadFromFile(filePath);
        QVERIFY(reloaded.commentLines().contains(QStringLiteral("# LabelQtMetadata v1")));
        QCOMPARE(reloaded.images().size(), 1);
        QVERIFY(labelqt::services::ReviewMetadataService::metadataForProject(reloaded).hasBaseline());
        const QJsonObject metadataObject = labelqt::core::ProjectMetadataService::metadataObject(reloaded.commentLines());
        QVERIFY(!metadataObject.contains(QStringLiteral("labelIds")));
    }

    void desktopColorSchemeMigration()
    {
        using labelqt::core::AppPreferences;
        using labelqt::core::ColorScheme;
        QCOMPARE(AppPreferences::loadFromJson("{}").preferences.colorScheme(), ColorScheme::FollowSystem);
        const auto load = [](const QString& style) {
            const QJsonObject appearance{{"style", style}};
            return AppPreferences::loadFromJson(QJsonDocument(QJsonObject{{"appearance", appearance}}).toJson());
        };
        for (const auto* legacy : {"system", "", "Fusion", "Qlementine"}) {
            const auto result = load(QString::fromLatin1(legacy));
            QVERIFY(result.warnings.isEmpty());
            QCOMPARE(result.preferences.colorScheme(), ColorScheme::FollowSystem);
            const auto appearance = result.preferences.toJsonDocument().object().value("appearance").toObject();
            QCOMPARE(appearance.value("style").toString(), QStringLiteral("Qlementine"));
        }
        const auto light = load(QStringLiteral("Qlementine Light"));
        QCOMPARE(light.preferences.colorScheme(), ColorScheme::Light);
        QCOMPARE(AppPreferences::loadFromJson(light.preferences.toJsonDocument().toJson()).preferences.colorScheme(),
                 ColorScheme::Light);
    }

    void preferencesReadMarkerFloatingPointSizes()
    {
        const QString dirPath = QDir::temp().filePath("labelqt_preferences_test");
        QDir().mkpath(dirPath);
        const QString filePath = QDir(dirPath).filePath("preference.json");

        QFile file(filePath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream stream(&file);
        stream.setEncoding(QStringConverter::Utf8);
        stream << "{\n"
               << "  \"appearance\": {\n"
               << "    \"style\": \"Fusion\",\n"
               << "    \"theme\": \"breezeDark\"\n"
               << "  },\n"
               << "  \"labelMarker\": {\n"
               << "    \"diameter\": 4.5,\n"
               << "    \"fontPointSize\": 2.5\n"
               << "  },\n"
               << "  \"labelTable\": {\n"
               << "    \"fontFamily\": \"Noto Serif CJK SC\",\n"
               << "    \"fontPointSize\": 11.5,\n"
               << "    \"maxTextRows\": 4\n"
               << "  },\n"
               << "  \"labelTextEditor\": {\n"
               << "    \"fontFamily\": \"Noto Sans Mono\",\n"
               << "    \"fontPointSize\": 12.5\n"
               << "  },\n"
               << "  \"markerTextBubble\": {\n"
               << "    \"fontFamily\": \"Noto Sans CJK SC\",\n"
               << "    \"fontPointSize\": 9.5,\n"
               << "    \"maxLineCharacters\": 24,\n"
               << "    \"opacity\": 0.75\n"
               << "  },\n"
               << "  \"canvasLabelTextEditor\": {\n"
               << "    \"opacity\": 0.6\n"
               << "  },\n"
               << "  \"proofreading\": {\n"
               << "    \"textDiffCleanup\": \"semantic\"\n"
               << "  },\n"
               << "  \"input\": {\n"
               << "    \"moveLabelModifier\": \"ctrl+shift\",\n"
               << "    \"previousLabelModifier\": \"ctrl\",\n"
               << "    \"nextLabelShortcut\": \"Tab\",\n"
               << "    \"previousPageShortcut\": \"Alt+Left\",\n"
               << "    \"nextPageShortcut\": \"Alt+Right\",\n"
               << "    \"editLabelTextShortcut\": \"Return\",\n"
               << "    \"commitLabelTextShortcut\": \"Ctrl+Return\",\n"
               << "    \"deleteLabelShortcut\": \"Ctrl+D\",\n"
               << "    \"undoShortcut\": \"Ctrl+Z\",\n"
               << "    \"redoShortcut\": \"Ctrl+Shift+Z\"\n"
               << "  },\n"
               << "  \"backupPath\": \"custom-bak\",\n"
               << "  \"backupIntervalSeconds\": 30,\n"
               << "  \"groupStyles\": [\n"
               << "    {\n"
               << "      \"groupColor\": \"#ff3835\",\n"
               << "      \"markerDiameter\": 4.5,\n"
               << "      \"fontPointSize\": 2.5,\n"
               << "      \"markerStyle\": \"circle\"\n"
               << "    },\n"
               << "    {\n"
               << "      \"groupColor\": \"#5ba8ec\",\n"
               << "      \"markerDiameter\": 5.5,\n"
               << "      \"fontPointSize\": 3.5,\n"
               << "      \"markerStyle\": \"square\"\n"
               << "    }\n"
               << "  ]\n"
               << "}\n";
        file.close();

        const auto result = labelqt::services::PreferenceStore::readPreferences(filePath);

        QVERIFY(result.warnings.isEmpty());
        QCOMPARE(result.preferences.labelMarkerDiameterPixels(), 4.5);
        QCOMPARE(result.preferences.labelMarkerFontPointSize(), 2.5);
        QCOMPARE(result.preferences.labelTableMaxTextRows(), 4);
        QCOMPARE(result.preferences.labelTableFontFamily(), QStringLiteral("Noto Serif CJK SC"));
        QCOMPARE(result.preferences.labelTableFontPointSize(), 11.5);
        QCOMPARE(result.preferences.labelTextEditorFontFamily(), QStringLiteral("Noto Sans Mono"));
        QCOMPARE(result.preferences.labelTextEditorFontPointSize(), 12.5);
        QCOMPARE(result.preferences.markerTextBubbleFontFamily(), QStringLiteral("Noto Sans CJK SC"));
        QCOMPARE(result.preferences.markerTextBubbleFontPointSize(), 9.5);
        QCOMPARE(result.preferences.markerTextBubbleMaxLineCharacters(), 24);
        QCOMPARE(result.preferences.markerTextBubbleOpacity(), 0.75);
        QCOMPARE(result.preferences.canvasLabelTextEditorOpacity(), 0.6);
        const labelqt::core::AppPreferencesLoadResult serializedResult =
            labelqt::core::AppPreferences::loadFromJson(result.preferences.toJsonDocument().toJson());
        QVERIFY(serializedResult.warnings.isEmpty());
        QCOMPARE(serializedResult.preferences.markerTextBubbleMaxLineCharacters(), 24);
        QCOMPARE(serializedResult.preferences.markerTextBubbleOpacity(), 0.75);
        QCOMPARE(serializedResult.preferences.canvasLabelTextEditorOpacity(), 0.6);
        QCOMPARE(serializedResult.preferences.alternateNextLabelShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Ctrl+Down"));
        QCOMPARE(result.preferences.colorScheme(), labelqt::core::ColorScheme::Dark);
        QCOMPARE(serializedResult.preferences.colorScheme(), result.preferences.colorScheme());
        QVERIFY(!result.preferences.toJsonDocument().object().value("appearance").toObject().contains("theme"));
        QVERIFY(result.preferences.textDiffCleanupMode() == labelqt::core::TextDiffCleanupMode::Semantic);
        QCOMPARE(result.preferences.moveLabelModifiers(), Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(result.preferences.previousLabelModifiers(), Qt::ControlModifier);
        QCOMPARE(result.preferences.undoShortcut().toString(QKeySequence::PortableText), QStringLiteral("Ctrl+Z"));
        QCOMPARE(result.preferences.redoShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Ctrl+Shift+Z"));
        QCOMPARE(result.preferences.nextLabelShortcut().toString(QKeySequence::PortableText), QStringLiteral("Tab"));
        QCOMPARE(result.preferences.previousPageShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Alt+Left"));
        QCOMPARE(result.preferences.nextPageShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Alt+Right"));
        QCOMPARE(result.preferences.editLabelTextShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Return"));
        QCOMPARE(result.preferences.commitLabelTextShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Ctrl+Return"));
        QCOMPARE(result.preferences.deleteLabelShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Ctrl+D"));
        QCOMPARE(result.preferences.backupPath(), QStringLiteral("custom-bak"));
        QCOMPARE(result.preferences.backupIntervalSeconds(), 30);
        QCOMPARE(result.preferences.groupStyles().size(), 2);
        QCOMPARE(result.preferences.groupStyles().at(0).groupColor, QColor(QStringLiteral("#ff3835")));
        QCOMPARE(result.preferences.groupStyles().at(1).markerDiameter, 5.5);
        QCOMPARE(result.preferences.groupStyles().at(1).fontPointSize, 3.5);
        QVERIFY(result.preferences.groupStyles().at(1).markerShape == labelqt::core::MarkerShape::Square);
    }

    void appPreferencesUsesDefaultGroupStyles()
    {
        const labelqt::core::AppPreferencesLoadResult result = labelqt::core::AppPreferences::loadFromJson("{}");

        QVERIFY(result.warnings.isEmpty());
        QCOMPARE(result.preferences.groupStyles().size(), 3);
        QCOMPARE(result.preferences.groupStyles().at(0).groupColor, QColor(QStringLiteral("#ef4444")));
        QCOMPARE(result.preferences.groupStyles().at(0).markerDiameter, 20.0);
        QCOMPARE(result.preferences.groupStyles().at(0).fontPointSize, 10.0);
        QVERIFY(result.preferences.groupStyles().at(0).markerShape == labelqt::core::MarkerShape::Circle);
        QCOMPARE(result.preferences.groupStyles().at(1).groupColor, QColor(QStringLiteral("#2563eb")));
        QVERIFY(result.preferences.groupStyles().at(1).markerShape == labelqt::core::MarkerShape::Square);
        QCOMPARE(result.preferences.groupStyles().at(2).groupColor, QColor(QStringLiteral("#10b981")));
        QVERIFY(result.preferences.groupStyles().at(2).markerShape == labelqt::core::MarkerShape::Circle);
    }

    void preferencesUseDefaultsWhenFileIsMissing()
    {
        const QString filePath = QDir::temp().filePath("labelqt_missing_preference.json");
        QFile::remove(filePath);

        const auto result = labelqt::services::PreferenceStore::readPreferences(filePath);

        QVERIFY(result.warnings.isEmpty());
        QCOMPARE(result.preferences.labelMarkerDiameterPixels(), 20.0);
        QCOMPARE(result.preferences.groupStyles().size(), 3);
    }

    void preferencesWarnOnInvalidJson()
    {
        const QString dirPath = QDir::temp().filePath("labelqt_preferences_test");
        QDir().mkpath(dirPath);
        const QString filePath = QDir(dirPath).filePath("broken-preference.json");

        QFile file(filePath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        file.write("{");
        file.close();

        const auto result = labelqt::services::PreferenceStore::readPreferences(filePath);

        QVERIFY(!result.warnings.isEmpty());
        QCOMPARE(result.preferences.labelMarkerDiameterPixels(), 20.0);
        QCOMPARE(result.preferences.labelMarkerFontPointSize(), 10.0);
        QCOMPARE(result.preferences.labelTableMaxTextRows(), 4);
        QCOMPARE(result.preferences.labelTableFontFamily(), QString());
        QCOMPARE(result.preferences.labelTableFontPointSize(), 0.0);
        QCOMPARE(result.preferences.labelTextEditorFontFamily(), QString());
        QCOMPARE(result.preferences.labelTextEditorFontPointSize(), 0.0);
        QCOMPARE(result.preferences.markerTextBubbleFontFamily(), QString());
        QCOMPARE(result.preferences.markerTextBubbleFontPointSize(), 0.0);
        QCOMPARE(result.preferences.markerTextBubbleMaxLineCharacters(),
                 labelqt::core::defaultMarkerTextBubbleMaxLineCharacters);
        QCOMPARE(result.preferences.colorScheme(), labelqt::core::ColorScheme::FollowSystem);
        QCOMPARE(result.preferences.moveLabelModifiers(), Qt::ControlModifier);
        QCOMPARE(result.preferences.previousLabelModifiers(), Qt::ControlModifier);
        QCOMPARE(result.preferences.undoShortcut().toString(QKeySequence::PortableText), QStringLiteral("Ctrl+Z"));
        QCOMPARE(result.preferences.redoShortcut().toString(QKeySequence::PortableText), QStringLiteral("Ctrl+Shift+Z"));
        QCOMPARE(result.preferences.nextLabelShortcut().toString(QKeySequence::PortableText), QStringLiteral("Tab"));
        QCOMPARE(result.preferences.previousPageShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Ctrl+Left"));
        QCOMPARE(result.preferences.nextPageShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Ctrl+Right"));
        QCOMPARE(result.preferences.editLabelTextShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Return"));
        QCOMPARE(result.preferences.commitLabelTextShortcut().toString(QKeySequence::PortableText),
                 QStringLiteral("Ctrl+Return"));
        QCOMPARE(result.preferences.backupPath(), QStringLiteral("bak"));
        QCOMPARE(result.preferences.backupIntervalSeconds(), 200);
        QCOMPARE(result.preferences.groupStyles().size(), 3);
        QCOMPARE(result.preferences.groupStyles().at(0).groupColor, QColor(QStringLiteral("#ef4444")));
    }

    void reviewMetadataRoundTripsCommentBlock()
    {
        labelqt::core::Project project;
        project.setCommentLines({QStringLiteral("plain comment")});
        labelqt::core::ImageEntry image;
        image.name = QStringLiteral("001.png");
        image.labels.append(labelqt::core::Label(QStringLiteral("旧译文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        project.images().append(image);

        const labelqt::services::ReviewMetadata metadata =
            labelqt::services::ReviewMetadataService::captureBaseline(project);

        project.setCommentLines(
            labelqt::services::ReviewMetadataService::rewriteCommentLines(project.commentLines(), metadata));
        QVERIFY(project.commentLines().contains(QStringLiteral("# LabelQtMetadata v1")));
        QVERIFY(project.commentLines().contains(QStringLiteral("# compression=qCompress")));
        QVERIFY(project.commentLines().contains(QStringLiteral("# encoding=base64")));
        QVERIFY(std::ranges::none_of(project.commentLines(), [](const QString& line) {
            return line.contains(QStringLiteral("旧译文"));
        }));
        QVERIFY(project.commentLines().contains(QStringLiteral("plain comment")));

        const labelqt::services::ReviewMetadata parsed =
            labelqt::services::ReviewMetadataService::metadataForProject(project);
        QVERIFY(parsed.hasBaseline());
        const labelqt::services::ReviewLabelSnapshot parsedEntry = parsed.baselineFor(QStringLiteral("001.png"), 0);
        QCOMPARE(parsedEntry.imageName, QStringLiteral("001.png"));
        QCOMPARE(parsedEntry.labelIndex, 0);
        QCOMPARE(parsedEntry.text, QStringLiteral("旧译文"));
        QCOMPARE(parsedEntry.group, QStringLiteral("框内"));
        QCOMPARE(parsedEntry.position, QPointF(0.25, 0.5));
    }

    void reviewMetadataIgnoresLegacyPlainJsonCommentBlock()
    {
        labelqt::core::Project project;
        project.setCommentLines({
            QStringLiteral("# LabelQtReview v1"),
            QStringLiteral("# "
                           "{\"version\":1,\"mode\":\"baseline\",\"labels\":[{\"page\":\"001.png\",\"labelIndex\":0,"
                           "\"text\":\"旧译文\",\"group\":\"框内\",\"x\":0.25,\"y\":0.5}]}"),
            QStringLiteral("# EndLabelQtReview"),
        });

        const labelqt::services::ReviewMetadata parsed =
            labelqt::services::ReviewMetadataService::metadataForProject(project);

        QVERIFY(!parsed.hasBaseline());
    }

    void reviewMetadataDetectsProjectChanges()
    {
        labelqt::core::Project project;
        labelqt::core::ImageEntry image;
        image.name = QStringLiteral("001.png");
        image.labels.append(labelqt::core::Label(QStringLiteral("旧译文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        image.labels.append(labelqt::core::Label(QStringLiteral("会删除"), QStringLiteral("框外"), QPointF(0.75, 0.5)));
        project.images().append(image);

        const labelqt::services::ReviewMetadata metadata =
            labelqt::services::ReviewMetadataService::captureBaseline(project);
        project.images()[0].labels[0].setText(QStringLiteral("新译文"));
        project.images()[0].labels[1].setDeleted(true);
        project.images()[0].labels.append(
            labelqt::core::Label(QStringLiteral("新增"), QStringLiteral("框内"), QPointF(0.5, 0.5)));

        const QVector<labelqt::services::ReviewChange> changes =
            labelqt::services::ReviewMetadataService::changesForProject(project, metadata);

        QCOMPARE(changes.size(), 3);
        QVERIFY(std::ranges::any_of(changes, [](const labelqt::services::ReviewChange& change) {
            return change.kind == labelqt::services::ReviewChangeKind::Modified && change.textChanged;
        }));
        QVERIFY(std::ranges::any_of(changes, [](const labelqt::services::ReviewChange& change) {
            return change.kind == labelqt::services::ReviewChangeKind::Deleted;
        }));
        QVERIFY(std::ranges::any_of(changes, [](const labelqt::services::ReviewChange& change) {
            return change.kind == labelqt::services::ReviewChangeKind::Added;
        }));
    }

    void reviewMetadataDetectsLabelOrderChangesBySequenceDiff()
    {
        labelqt::core::Project project;
        labelqt::core::ImageEntry image;
        image.name = QStringLiteral("001.png");
        image.labels.append(labelqt::core::Label(QStringLiteral("第一句"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        image.labels.append(labelqt::core::Label(QStringLiteral("第二句"), QStringLiteral("框内"), QPointF(0.35, 0.5)));
        image.labels.append(labelqt::core::Label(QStringLiteral("第三句"), QStringLiteral("框内"), QPointF(0.45, 0.5)));
        image.labels.append(labelqt::core::Label(QStringLiteral("第四句"), QStringLiteral("框内"), QPointF(0.55, 0.5)));
        project.images().append(image);

        const labelqt::services::ReviewMetadata metadata =
            labelqt::services::ReviewMetadataService::captureBaseline(project);

        labelqt::core::Label movedLabel = project.images()[0].labels.takeAt(3);
        project.images()[0].labels.insert(1, std::move(movedLabel));

        const QVector<labelqt::services::ReviewChange> changes =
            labelqt::services::ReviewMetadataService::changesForProject(project, metadata);

        QCOMPARE(changes.size(), 1);
        QVERIFY(std::ranges::all_of(changes, [](const labelqt::services::ReviewChange& change) {
            return change.kind == labelqt::services::ReviewChangeKind::Modified && change.orderChanged &&
                   !change.textChanged && !change.groupChanged && !change.positionChanged;
        }));

        QCOMPARE(changes.first().baselineLabelIndex, 3);
        QCOMPARE(changes.first().currentLabelIndex, 1);
    }

    void projectComparisonDetectsReorderedLabelsBySequenceDiff()
    {
        labelqt::core::Project baselineProject;
        labelqt::core::ImageEntry baselineImage;
        baselineImage.name = QStringLiteral("001.png");
        baselineImage.labels.append(
            labelqt::core::Label(QStringLiteral("第一句"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        baselineImage.labels.append(
            labelqt::core::Label(QStringLiteral("第二句"), QStringLiteral("框内"), QPointF(0.35, 0.5)));
        baselineProject.images().append(baselineImage);

        labelqt::core::Project currentProject;
        labelqt::core::ImageEntry currentImage;
        currentImage.name = QStringLiteral("001.png");
        currentImage.labels.append(
            labelqt::core::Label(QStringLiteral("第二句"), QStringLiteral("框内"), QPointF(0.35, 0.5)));
        currentImage.labels.append(
            labelqt::core::Label(QStringLiteral("第一句"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        currentProject.images().append(currentImage);

        const QVector<labelqt::services::ReviewChange> changes =
            labelqt::services::ProjectComparisonService::changesBetweenProjects(baselineProject, currentProject);

        QCOMPARE(changes.size(), 1);
        QCOMPARE(changes.first().kind, labelqt::services::ReviewChangeKind::Modified);
        QVERIFY(changes.first().orderChanged);
        QVERIFY(!changes.first().textChanged);
        QVERIFY(!changes.first().groupChanged);
        QVERIFY(!changes.first().positionChanged);
    }

    void projectComparisonTreatsSecondProjectAsTarget()
    {
        labelqt::core::Project currentProject;
        labelqt::core::ImageEntry currentImage;
        currentImage.name = QStringLiteral("001.png");
        currentImage.labels.append(
            labelqt::core::Label(QStringLiteral("既有文本"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        currentProject.images().append(currentImage);

        labelqt::core::Project targetProject = currentProject;
        targetProject.images().first().labels.append(
            labelqt::core::Label(QStringLiteral("目标新增"), QStringLiteral("框内"), QPointF(0.45, 0.5)));

        const QVector<labelqt::services::ReviewChange> changes =
            labelqt::services::ProjectComparisonService::changesBetweenProjects(currentProject, targetProject);

        QCOMPARE(changes.size(), 1);
        QCOMPARE(changes.first().kind, labelqt::services::ReviewChangeKind::Added);
        QCOMPARE(changes.first().current.text, QStringLiteral("目标新增"));
    }

    void projectComparisonMatchesPagesByNormalizedImageName()
    {
        labelqt::core::Project baselineProject;
        labelqt::core::ImageEntry baselineImage;
        baselineImage.name = QStringLiteral("draft/001.png");
        baselineImage.labels.append(
            labelqt::core::Label(QStringLiteral("旧译文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        baselineProject.images().append(baselineImage);

        labelqt::core::Project currentProject;
        labelqt::core::ImageEntry currentImage;
        currentImage.name = QStringLiteral("proofread/001.png");
        currentImage.labels.append(
            labelqt::core::Label(QStringLiteral("新译文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        currentProject.images().append(currentImage);

        QVERIFY(!labelqt::services::ProjectComparisonService::shouldOfferOrderPageMatching(baselineProject,
                                                                                           currentProject));
        const QVector<labelqt::services::ReviewChange> changes =
            labelqt::services::ProjectComparisonService::changesBetweenProjects(baselineProject, currentProject);

        QCOMPARE(changes.size(), 1);
        QCOMPARE(changes.first().imageName, QStringLiteral("proofread/001.png"));
        QCOMPARE(changes.first().baselineImageName, QStringLiteral("draft/001.png"));
        QCOMPARE(changes.first().kind, labelqt::services::ReviewChangeKind::Modified);
        QVERIFY(changes.first().textChanged);
    }

    void projectComparisonCanMatchPagesByOrder()
    {
        labelqt::core::Project baselineProject;
        labelqt::core::ImageEntry baselineImage;
        baselineImage.name = QStringLiteral("draft-a.png");
        baselineImage.labels.append(
            labelqt::core::Label(QStringLiteral("旧译文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        baselineProject.images().append(baselineImage);

        labelqt::core::Project currentProject;
        labelqt::core::ImageEntry currentImage;
        currentImage.name = QStringLiteral("proofread-b.png");
        currentImage.labels.append(
            labelqt::core::Label(QStringLiteral("新译文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        currentProject.images().append(currentImage);

        QVERIFY(labelqt::services::ProjectComparisonService::shouldOfferOrderPageMatching(baselineProject,
                                                                                          currentProject));
        const QVector<labelqt::services::ReviewChange> nameChanges =
            labelqt::services::ProjectComparisonService::changesBetweenProjects(
                baselineProject, currentProject, labelqt::services::ProjectPageMatchMode::ByName);
        QCOMPARE(nameChanges.size(), 2);

        const QVector<labelqt::services::ReviewChange> orderChanges =
            labelqt::services::ProjectComparisonService::changesBetweenProjects(
                baselineProject, currentProject, labelqt::services::ProjectPageMatchMode::ByOrder);
        QCOMPARE(orderChanges.size(), 1);
        QCOMPARE(orderChanges.first().imageName, QStringLiteral("proofread-b.png"));
        QCOMPARE(orderChanges.first().baselineImageName, QStringLiteral("draft-a.png"));
        QCOMPARE(orderChanges.first().kind, labelqt::services::ReviewChangeKind::Modified);
        QVERIFY(orderChanges.first().textChanged);
    }

    void projectComparisonMatchesRemainingPagesByImageFingerprint()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString baselineFirstPath = QDir(dir.path()).filePath(QStringLiteral("draft-a.png"));
        const QString baselineSecondPath = QDir(dir.path()).filePath(QStringLiteral("draft-b.png"));
        const QString currentFirstPath = QDir(dir.path()).filePath(QStringLiteral("proofread-x.png"));
        const QString currentSecondPath = QDir(dir.path()).filePath(QStringLiteral("proofread-y.png"));
        saveFingerprintTestImage(baselineFirstPath, QRect(8, 8, 24, 24));
        saveFingerprintTestImage(currentSecondPath, QRect(8, 8, 24, 24));
        saveFingerprintTestImage(baselineSecondPath, QRect(56, 56, 24, 24));
        saveFingerprintTestImage(currentFirstPath, QRect(56, 56, 24, 24));

        labelqt::core::Project baselineProject;
        labelqt::core::ImageEntry baselineFirst;
        baselineFirst.name = QStringLiteral("draft-a.png");
        baselineFirst.path = baselineFirstPath;
        baselineFirst.labels.append(
            labelqt::core::Label(QStringLiteral("第一页旧文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        baselineProject.images().append(baselineFirst);
        labelqt::core::ImageEntry baselineSecond;
        baselineSecond.name = QStringLiteral("draft-b.png");
        baselineSecond.path = baselineSecondPath;
        baselineSecond.labels.append(
            labelqt::core::Label(QStringLiteral("第二页旧文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        baselineProject.images().append(baselineSecond);

        labelqt::core::Project currentProject;
        labelqt::core::ImageEntry currentFirst;
        currentFirst.name = QStringLiteral("proofread-x.png");
        currentFirst.path = currentFirstPath;
        currentFirst.labels.append(
            labelqt::core::Label(QStringLiteral("第二页新文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        currentProject.images().append(currentFirst);
        labelqt::core::ImageEntry currentSecond;
        currentSecond.name = QStringLiteral("proofread-y.png");
        currentSecond.path = currentSecondPath;
        currentSecond.labels.append(
            labelqt::core::Label(QStringLiteral("第一页新文"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        currentProject.images().append(currentSecond);

        QVERIFY(!labelqt::services::ProjectComparisonService::shouldOfferOrderPageMatching(baselineProject,
                                                                                           currentProject));
        const QVector<labelqt::services::ReviewChange> changes =
            labelqt::services::ProjectComparisonService::changesBetweenProjects(baselineProject, currentProject);

        QCOMPARE(changes.size(), 2);
        QVERIFY(std::ranges::any_of(changes, [](const labelqt::services::ReviewChange& change) {
            return change.baselineImageName == QStringLiteral("draft-a.png") &&
                   change.imageName == QStringLiteral("proofread-y.png") && change.textChanged;
        }));
        QVERIFY(std::ranges::any_of(changes, [](const labelqt::services::ReviewChange& change) {
            return change.baselineImageName == QStringLiteral("draft-b.png") &&
                   change.imageName == QStringLiteral("proofread-x.png") && change.textChanged;
        }));
    }

    void labelSequenceDiffPrioritizesNearbyMarkerPositions()
    {
        labelqt::services::ReviewLabelSnapshot baseline;
        baseline.imageName = QStringLiteral("001.png");
        baseline.group = QStringLiteral("框内");
        baseline.position = QPointF(0.5, 0.5);
        baseline.labelIndex = 0;

        labelqt::services::ReviewLabelSnapshot current = baseline;

        baseline.text = QStringLiteral("魔理沙");
        current.text = QStringLiteral("魔理呀");
        QVector<labelqt::services::LabelSequenceDiffEntry> sameIndexShortEntries =
            labelqt::services::LabelSequenceDiffService::diff({baseline}, {current});
        QCOMPARE(sameIndexShortEntries.size(), 1);
        QCOMPARE(sameIndexShortEntries.first().baselineLabelIndex, 0);
        QCOMPARE(sameIndexShortEntries.first().currentLabelIndex, 0);

        baseline.text = QStringLiteral("完全不同的一句话");
        current.text = QStringLiteral("另一条不相关文本");
        current.labelIndex = 1;
        current.position = QPointF(0.75, 0.5);
        QVector<labelqt::services::LabelSequenceDiffEntry> farDifferentEntries =
            labelqt::services::LabelSequenceDiffService::diff({baseline}, {current});
        QCOMPARE(farDifferentEntries.size(), 2);
        QVERIFY(std::ranges::any_of(farDifferentEntries, [](const labelqt::services::LabelSequenceDiffEntry& entry) {
            return entry.baselineLabelIndex == 0 && entry.currentLabelIndex < 0;
        }));
        QVERIFY(std::ranges::any_of(farDifferentEntries, [](const labelqt::services::LabelSequenceDiffEntry& entry) {
            return entry.baselineLabelIndex < 0 && entry.currentLabelIndex == 1;
        }));

        baseline.text = QStringLiteral("魔理沙");
        current.text = QStringLiteral("魔理呀");
        current.position = QPointF(0.512, 0.512);
        QVector<labelqt::services::LabelSequenceDiffEntry> slightlyMovedShortEntries =
            labelqt::services::LabelSequenceDiffService::diff({baseline}, {current});
        QCOMPARE(slightlyMovedShortEntries.size(), 1);
        QCOMPARE(slightlyMovedShortEntries.first().baselineLabelIndex, 0);
        QCOMPARE(slightlyMovedShortEntries.first().currentLabelIndex, 1);

        baseline.text = QStringLiteral("唔唔");
        current.text = QStringLiteral("啊啊啊");
        current.labelIndex = 1;
        current.position = QPointF(0.525, 0.515);
        QVector<labelqt::services::LabelSequenceDiffEntry> nearbyDifferentShortEntries =
            labelqt::services::LabelSequenceDiffService::diff({baseline}, {current});
        QCOMPARE(nearbyDifferentShortEntries.size(), 1);
        QCOMPARE(nearbyDifferentShortEntries.first().baselineLabelIndex, 0);
        QCOMPARE(nearbyDifferentShortEntries.first().currentLabelIndex, 1);

        baseline.text = QStringLiteral("魔理沙说");
        current.text = QStringLiteral("魔理沙呀");
        current.labelIndex = 1;
        current.position = QPointF(0.58, 0.5);
        QVector<labelqt::services::LabelSequenceDiffEntry> normalEntries =
            labelqt::services::LabelSequenceDiffService::diff({baseline}, {current});
        QCOMPARE(normalEntries.size(), 1);
        QCOMPARE(normalEntries.first().baselineLabelIndex, 0);
        QCOMPARE(normalEntries.first().currentLabelIndex, 1);
    }

    void reviewMetadataBuildsBaselinePreviewLabels()
    {
        labelqt::core::Project project;
        labelqt::core::ImageEntry image;
        image.name = QStringLiteral("001.png");
        image.labels.append(labelqt::core::Label(QStringLiteral("会删除"), QStringLiteral("框内"), QPointF(0.25, 0.5)));
        project.images().append(image);

        const labelqt::services::ReviewMetadata metadata =
            labelqt::services::ReviewMetadataService::captureBaseline(project);
        project.images()[0].labels[0].setDeleted(true);
        project.images()[0].labels.append(
            labelqt::core::Label(QStringLiteral("新增"), QStringLiteral("框外"), QPointF(0.75, 0.5)));

        const QVector<labelqt::core::Label> baselineLabels =
            labelqt::services::ReviewMetadataService::baselineImageLabels(project, metadata, QStringLiteral("001.png"));

        QCOMPARE(baselineLabels.size(), 2);
        QCOMPARE(baselineLabels.at(0).text(), QStringLiteral("会删除"));
        QVERIFY(!baselineLabels.at(0).isDeleted());
        QVERIFY(baselineLabels.at(1).isDeleted());
    }

    void reviewMetadataRewriteRemovesEmptyBlock()
    {
        const QStringList commentLines = {
            QStringLiteral("keep me"),
            QStringLiteral("# LabelQtReview v1"),
            QStringLiteral("# {\"version\":1,\"labels\":[{\"page\":\"001.png\",\"labelIndex\":0,\"status\":\"confirmed\"}]}"),
            QStringLiteral("# EndLabelQtReview"),
        };

        labelqt::services::ReviewMetadata metadata;
        const QStringList rewritten =
            labelqt::services::ReviewMetadataService::rewriteCommentLines(commentLines, metadata);

        QCOMPARE(rewritten, QStringList{QStringLiteral("keep me")});
    }

    void textDiffServiceSplitsMultipleChangedRegions()
    {
        const QVector<labelqt::services::TextDiffChunk> chunks =
            labelqt::services::TextDiffService::diff(QStringLiteral("欢迎光临\n你是谁"),
                                                     QStringLiteral("欢迎光临啊\n你是谁呢"));

        QVERIFY(std::ranges::any_of(chunks, [](const labelqt::services::TextDiffChunk& chunk) {
            return chunk.operation == labelqt::services::TextDiffOperation::Insert && chunk.text == QStringLiteral("啊");
        }));
        QVERIFY(std::ranges::any_of(chunks, [](const labelqt::services::TextDiffChunk& chunk) {
            return chunk.operation == labelqt::services::TextDiffOperation::Insert && chunk.text == QStringLiteral("呢");
        }));
        QVERIFY(std::ranges::any_of(chunks, [](const labelqt::services::TextDiffChunk& chunk) {
            return chunk.operation == labelqt::services::TextDiffOperation::Equal && chunk.text.contains(QStringLiteral("你是谁"));
        }));
    }

    void textDiffServiceAppliesSemanticCleanup()
    {
        labelqt::services::TextDiffService::setCleanupMode(labelqt::core::TextDiffCleanupMode::Semantic);
        const QVector<labelqt::services::TextDiffChunk> chunks =
            labelqt::services::TextDiffService::diff(QStringLiteral("The cat in the hat."),
                                                     QStringLiteral("The dog in a hat."));

        QVERIFY(!chunks.isEmpty());
        QVERIFY(std::ranges::any_of(chunks, [](const labelqt::services::TextDiffChunk& chunk) {
            return chunk.operation == labelqt::services::TextDiffOperation::Delete;
        }));
        QVERIFY(std::ranges::any_of(chunks, [](const labelqt::services::TextDiffChunk& chunk) {
            return chunk.operation == labelqt::services::TextDiffOperation::Insert;
        }));
        labelqt::services::TextDiffService::setCleanupMode(labelqt::core::TextDiffCleanupMode::Auto);
    }

    void textDiffServiceNeverRunsUnsafeSemanticCleanupForCjk()
    {
        const QString before = QStringLiteral("登顶所见绝美风景的代价是");
        const QString after = QStringLiteral("登顶见到绝美风景的代价是");
        labelqt::services::TextDiffService::setCleanupMode(labelqt::core::TextDiffCleanupMode::Raw);
        const auto raw = labelqt::services::TextDiffService::diff(before, after);
        labelqt::services::TextDiffService::setCleanupMode(labelqt::core::TextDiffCleanupMode::Semantic);
        const auto guardedSemantic = labelqt::services::TextDiffService::diff(before, after);

        QCOMPARE(guardedSemantic, raw);
        labelqt::services::TextDiffService::setCleanupMode(labelqt::core::TextDiffCleanupMode::Auto);
    }

    void textDiffServiceAutoModeKeepsCjkRawDiff()
    {
        labelqt::services::TextDiffService::setCleanupMode(labelqt::core::TextDiffCleanupMode::Auto);
        const QVector<labelqt::services::TextDiffChunk> chunks =
            labelqt::services::TextDiffService::diff(QStringLiteral("结果不知怎的\n反而激发起我的好奇了…"),
                                                     QStringLiteral("结果自那之后\n反而激起了\n我的好奇心…"));

        QVERIFY(std::ranges::any_of(chunks, [](const labelqt::services::TextDiffChunk& chunk) {
            return chunk.operation == labelqt::services::TextDiffOperation::Equal &&
                   chunk.text == QStringLiteral("结果");
        }));
        QVERIFY(std::ranges::any_of(chunks, [](const labelqt::services::TextDiffChunk& chunk) {
            return chunk.operation == labelqt::services::TextDiffOperation::Equal &&
                   chunk.text.contains(QStringLiteral("我的好奇"));
        }));
    }

    void textDiffServicePreservesInputsAfterSemanticCleanup()
    {
        auto assertPreserved = [](const QString& beforeText, const QString& afterText) {
            const QVector<labelqt::services::TextDiffChunk> chunks =
                labelqt::services::TextDiffService::diff(beforeText, afterText);

            QString reconstructedBefore;
            QString reconstructedAfter;
            for (const labelqt::services::TextDiffChunk& chunk : chunks) {
                switch (chunk.operation) {
                case labelqt::services::TextDiffOperation::Equal:
                    reconstructedBefore += chunk.text;
                    reconstructedAfter += chunk.text;
                    break;
                case labelqt::services::TextDiffOperation::Delete:
                    reconstructedBefore += chunk.text;
                    break;
                case labelqt::services::TextDiffOperation::Insert:
                    reconstructedAfter += chunk.text;
                    break;
                }
            }

            QCOMPARE(reconstructedBefore, beforeText);
            QCOMPARE(reconstructedAfter, afterText);
        };

        assertPreserved(QStringLiteral("登顶所见绝美风景的代价是"),
                        QStringLiteral("登顶见到绝美风景的代价是"));
        assertPreserved(QStringLiteral("请酒店帮忙安排了出租车\n"
                                       "往返大约两小时。\n"
                                       "每人约1200日元。\n"
                                       "(2019年当时)"),
                        QStringLiteral("请酒店帮忙\n"
                                       "安排了出租车\n"
                                       "往返大约两小时。\n"
                                       "每人约2000日元\n"
                                       "(当时是2019年)"));
    }

    void textDiffServiceHandlesUnrelatedParagraphs()
    {
        const QString beforeText =
            QStringLiteral("勇者 魔理沙 出现了！\n这里是一段很长的旧稿文本，用来模拟毫不相干的工程。")
                .repeated(20);
        const QString afterText = QStringLiteral("初次见面的朋友们，很高兴认识你。\n我是本书的作者。").repeated(20);

        const QVector<labelqt::services::TextDiffChunk> chunks =
            labelqt::services::TextDiffService::diff(beforeText, afterText);

        QVERIFY(!chunks.isEmpty());
        QVERIFY(std::ranges::any_of(chunks, [](const labelqt::services::TextDiffChunk& chunk) {
            return chunk.operation == labelqt::services::TextDiffOperation::Delete;
        }));
        QVERIFY(std::ranges::any_of(chunks, [](const labelqt::services::TextDiffChunk& chunk) {
            return chunk.operation == labelqt::services::TextDiffOperation::Insert;
        }));
    }

    void textDiffHtmlRendererShowsLineBreakMarkers()
    {
        const QString html = labelqt::services::TextDiffHtmlRenderer::renderInlineDiff(
            QStringLiteral("第一行\n第二行"), QStringLiteral("第一行第二行"), QStringLiteral("No text change."));

        QVERIFY(html.contains(QStringLiteral("<img alt=\"[LF]\"")));
        QVERIFY(html.contains(QStringLiteral("<br/>")));
        QVERIFY(html.contains(QStringLiteral("data:image/png;base64,")));
    }

    void textDiffHtmlRendererRendersReorderedPhraseInline()
    {
        const QString html = labelqt::services::TextDiffHtmlRenderer::renderInlineDiff(
            QStringLiteral("独自一人去还不够熟练"), QStringLiteral("还没熟练到能独自一人去"),
            QStringLiteral("No text change."));

        QVERIFY(html.contains(QStringLiteral("独自一人去")));
        QVERIFY(html.contains(QStringLiteral("还没")));
        QVERIFY(html.contains(QStringLiteral("text-decoration:line-through")));
        QVERIFY(!html.contains(QStringLiteral("margin-bottom")));
    }

    void textDiffHtmlRendererKeepsLongLocalEditsInline()
    {
        const QString beforeText = QStringLiteral(
            "我一直觉得自己绝对不可能去海外旅行\n"
            "（主要是觉得语言方面肯定不行）\n"
            "所以真的非常感谢愿意陪我一起去的朋友们。\n"
            "下次也请多多关照！");
        const QString afterText = QStringLiteral(
            "我一直觉得自己是\n"
            "绝对不可能去国外旅行的\n"
            "（主要是觉得语言方面肯定不行）\n"
            "所以真的非常感谢愿意陪我一起去的朋友们。\n"
            "下次也请多多关照！");

        const QString html = labelqt::services::TextDiffHtmlRenderer::renderInlineDiff(beforeText, afterText,
                                                                                       QStringLiteral("No text change."));

        QVERIFY(!html.contains(QStringLiteral("margin-bottom")));
        QVERIFY(html.contains(QStringLiteral("<img alt=\"[LF]\"")));
        QVERIFY(html.contains(QStringLiteral("background:#14532d")));
        QVERIFY(html.contains(QStringLiteral("background:#7f1d1d")));
    }

    void reviewChangeClassifierSplitsTextAndFormatFacets()
    {
        labelqt::services::ReviewChange contentChange;
        contentChange.kind = labelqt::services::ReviewChangeKind::Modified;
        contentChange.textChanged = true;
        contentChange.baseline.text = QStringLiteral("这么一说");
        contentChange.current.text = QStringLiteral("这么说来确实");
        const QVector<labelqt::services::ReviewChangeFacet> contentFacets =
            labelqt::services::ReviewChangeClassifier::facets(contentChange);
        QVERIFY(contentFacets.contains(labelqt::services::ReviewChangeFacet::Text));
        QVERIFY(!contentFacets.contains(labelqt::services::ReviewChangeFacet::Format));

        labelqt::services::ReviewChange punctuationChange;
        punctuationChange.kind = labelqt::services::ReviewChangeKind::Modified;
        punctuationChange.textChanged = true;
        punctuationChange.baseline.text = QStringLiteral("你好");
        punctuationChange.current.text = QStringLiteral("你好！");
        const QVector<labelqt::services::ReviewChangeFacet> punctuationFacets =
            labelqt::services::ReviewChangeClassifier::facets(punctuationChange);
        QVERIFY(!punctuationFacets.contains(labelqt::services::ReviewChangeFacet::Text));
        QVERIFY(punctuationFacets.contains(labelqt::services::ReviewChangeFacet::Format));

        labelqt::services::ReviewChange mixedChange;
        mixedChange.kind = labelqt::services::ReviewChangeKind::Modified;
        mixedChange.textChanged = true;
        mixedChange.groupChanged = true;
        mixedChange.baseline.text = QStringLiteral("你好");
        mixedChange.current.text = QStringLiteral("你好呀！");
        const QVector<labelqt::services::ReviewChangeFacet> mixedFacets =
            labelqt::services::ReviewChangeClassifier::facets(mixedChange);
        QVERIFY(mixedFacets.contains(labelqt::services::ReviewChangeFacet::Text));
        QVERIFY(mixedFacets.contains(labelqt::services::ReviewChangeFacet::Format));
        QVERIFY(mixedFacets.contains(labelqt::services::ReviewChangeFacet::Group));
    }

    void proofreadReportServiceWritesHtml()
    {
        labelqt::services::ReviewChange change;
        change.imageName = QStringLiteral("001.png");
        change.imageIndex = 0;
        change.labelIndex = 1;
        change.baselineLabelIndex = 1;
        change.currentLabelIndex = 1;
        change.kind = labelqt::services::ReviewChangeKind::Modified;
        change.baseline.text = QStringLiteral("欢迎光临");
        change.current.text = QStringLiteral("欢迎光临啊");
        change.baseline.group = QStringLiteral("框内");
        change.current.group = QStringLiteral("框外");
        change.baseline.position = QPointF(0.25, 0.5);
        change.current.position = QPointF(0.30, 0.5);
        change.textChanged = true;
        change.groupChanged = true;
        change.positionChanged = true;

        QTemporaryDir temporaryDir;
        QVERIFY(temporaryDir.isValid());
        const QString imagePath = temporaryDir.filePath(QStringLiteral("001.png"));
        QImage image(24, 12, QImage::Format_RGB32);
        image.fill(Qt::white);
        QVERIFY(image.save(imagePath));

        labelqt::core::ImageEntry beforeImage;
        beforeImage.name = QStringLiteral("001.png");
        beforeImage.path = imagePath;
        labelqt::core::Project beforeProject;
        beforeProject.images().append(beforeImage);

        labelqt::core::ImageEntry currentImage = beforeImage;
        labelqt::core::Project currentProject;
        currentProject.images().append(currentImage);

        const labelqt::services::ProofreadReportTexts texts{
            .title = QStringLiteral("校对报告"),
            .generatedAt = QStringLiteral("生成时间"),
            .totalChanges = QStringLiteral("变更总数"),
            .page = QStringLiteral("页面"),
            .label = QStringLiteral("标签"),
            .changeType = QStringLiteral("变更"),
            .summary = QStringLiteral("摘要"),
            .textDifference = QStringLiteral("文本差异"),
            .groupChange = QStringLiteral("类别变化"),
            .markerChange = QStringLiteral("标记变化"),
            .orderChange = QStringLiteral("顺序变化"),
            .before = QStringLiteral("修改前"),
            .after = QStringLiteral("修改后"),
            .added = QStringLiteral("新增"),
            .deleted = QStringLiteral("删除"),
            .modified = QStringLiteral("修改"),
            .text = QStringLiteral("文本"),
            .format = QStringLiteral("格式"),
            .group = QStringLiteral("类别"),
            .marker = QStringLiteral("标记"),
            .order = QStringLiteral("顺序"),
            .noTextChange = QStringLiteral("文本未变化"),
            .filter = QStringLiteral("筛选"),
            .review = {},
            .manualPair = {},
            .reviewStates = {},
        };

        const QString html = labelqt::services::ProofreadReportService::htmlReport(
            {change}, beforeProject, currentProject, texts, QStringLiteral("页面：001.png；变更：修改；摘要：文本"));
        QVERIFY(html.contains(QStringLiteral("<!doctype html>")));
        QVERIFY(html.contains(QStringLiteral("<table>")));
        QVERIFY(html.contains(QStringLiteral("page-section")));
        QVERIFY(html.contains(QStringLiteral("image-overlay")));
        QVERIFY(html.contains(QStringLiteral("marker marker-modified")));
        QVERIFY(!html.contains(QStringLiteral("<th class=\"column-page\">")));
        QVERIFY(html.contains(QStringLiteral("欢迎光临")));
        QVERIFY(html.contains(QStringLiteral("啊")));
        QVERIFY(html.contains(QStringLiteral("类别")));
        QVERIFY(html.contains(QStringLiteral("筛选")));
        QVERIFY(html.contains(QStringLiteral("页面：001.png；变更：修改；摘要：文本")));
        QVERIFY(!html.contains(QStringLiteral("工程：demo.txt")));
        QVERIFY(html.contains(QStringLiteral("<td>2</td>")));
        QVERIFY(!html.contains(QStringLiteral("002")));

        const QString reportPath = temporaryDir.filePath(QStringLiteral("report.html"));
        labelqt::services::ProofreadReportOptions options;
        const std::expected<void, QString> result = labelqt::services::ProofreadReportService::saveHtmlReport(
            reportPath, {change}, beforeProject, currentProject, texts, {}, options);
        QVERIFY(result.has_value());

        QFile reportFile(reportPath);
        QVERIFY(reportFile.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString savedHtml = QString::fromUtf8(reportFile.readAll());
        QVERIFY(savedHtml.contains(QStringLiteral("校对报告")));
        QVERIFY(savedHtml.contains(QStringLiteral("data:image/jpeg;base64,")));
        QCOMPARE(savedHtml.count(QStringLiteral("data:image/jpeg;base64,")), 1);
        QVERIFY(!savedHtml.contains(QStringLiteral("file://")));
        QVERIFY(savedHtml.contains(QStringLiteral("image-pair")));
    }
};

QTEST_MAIN(LabelTests)

#include "LabelTests.moc"
