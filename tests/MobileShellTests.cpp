#include "core/LabelPlusDocument.h"
#include "mobile/MobileDocument.h"
#include "mobile/MobileImageReview.h"
#include "mobile/MobileReviewController.h"
#include "mobile/MobileSearchController.h"
#include "mobile/MobileWorkspaceController.h"
#include "platform/android/AndroidFileBridge.h"
#include "services/proofread/TextDiffHtmlRenderer.h"

#include <QFile>
#include <QImage>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

class MobileShellTests : public QObject {
    Q_OBJECT
    // Repeater delegates have a visual parent but need not be QObject children of their container.
    static QQuickItem* findItem(QQuickItem* parent, const QString& name)
    {
        if (parent->objectName() == name)
            return parent;
        for (auto* child : parent->childItems())
            if (auto* found = findItem(child, name))
                return found;
        return nullptr;
    }

    static void checkImageReview(QQuickWindow* window, labelqt::mobile::MobileDocument& document,
                                 labelqt::mobile::MobileImageReview& imageReview, const QString& key,
                                 const QString& screenshots)
    {
        window->resize(320, 640);
        const auto editorSelection = document.selectedLabel();
        QVERIFY(!editorSelection.isEmpty());
        auto* reviewAction = window->findChild<QObject*>("imageReviewAction");
        auto* popup = window->findChild<QObject*>("imageReviewPage");
        QVERIFY(reviewAction && popup);
        QVERIFY(QMetaObject::invokeMethod(reviewAction, "triggered"));
        QTRY_VERIFY(popup->property("opened").toBool());
        auto* pair = qobject_cast<labelqt::services::ImageReviewPair*>(imageReview.pair());
        auto* a = popup->findChild<QQuickItem*>("reviewOriginal");
        auto* b = popup->findChild<QQuickItem*>("reviewResult");
        auto* hold = popup->findChild<QQuickItem*>("reviewHold");
        auto* chooser = popup->findChild<QQuickItem*>("reviewWorkspace");
        auto* next = popup->findChild<QQuickItem*>("reviewNextLabel");
        auto* back = popup->findChild<QQuickItem*>("reviewBack");
        auto* sync = popup->findChild<QQuickItem*>("reviewSync");
        auto* fit = popup->findChild<QQuickItem*>("reviewFit");
        QVERIFY(pair && a && b && hold && chooser && next && back && sync && fit);
        QTRY_COMPARE(imageReview.session()->originalTitle(), document.title());
        auto* overlay = popup->property("parent").value<QQuickItem*>();
        QVERIFY(overlay);
        const auto setInsets = [overlay, popup](QMarginsF margins) {
            return QQmlProperty::write(overlay, "SafeArea.additionalMargins", QVariant::fromValue(margins),
                                       qmlContext(popup));
        };
        QVERIFY(setInsets({0, 36, 0, 24}));
        QTRY_VERIFY(back->mapToScene({0, 0}).y() >= 36);
        QTRY_COMPARE(popup->property("bottomPadding").toInt(), 24);
        auto* chooseResult = popup->findChild<QQuickItem*>("reviewChooseSource");
        QVERIFY(chooseResult && chooseResult->isVisible());
        if (!screenshots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-invite.png")));
        auto* sources = popup->findChild<QObject*>("reviewSources");
        QVERIFY(sources);
        QVERIFY(QMetaObject::invokeMethod(chooseResult, "click"));
        QTRY_VERIFY(sources->property("opened").toBool());
        QTRY_VERIFY(chooser->isVisible());
        if (!screenshots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-invite-options.png")));
        QVERIFY(!popup->findChild<QQuickItem*>("reviewOriginalWorkspace")->isVisible());
        QVERIFY(chooser->setProperty("currentIndex", 0));
        QVERIFY(QMetaObject::invokeMethod(chooser, "activated", Q_ARG(int, 0)));
        QTRY_VERIFY(!sources->property("visible").toBool());
        QTRY_VERIFY(pair->ready());
        QVERIFY(pair->linked());
        QVERIFY(!a->isVisible() && b->isVisible());
        const auto centre = [](QQuickItem* item) { return item->mapToScene(item->boundingRect().center()).toPoint(); };
        auto* caption = popup->findChild<QQuickItem*>("reviewResultCaption");
        auto* counter = popup->findChild<QQuickItem*>("reviewResultPage");
        auto* pages = popup->findChild<QObject*>("reviewPages");
        QVERIFY(caption && counter && pages);
        QTRY_VERIFY(b->height() > 320);
        if (!screenshots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-phone.png")));
        auto* feedback = imageReview.session()->feedback();
        auto* mark = popup->findChild<QQuickItem*>("reviewMark");
        auto* panel = popup->findChild<QObject*>("reviewIssuesPanel");
        QVERIFY(mark && panel && mark->isVisible());
        const auto start = centre(b);
        pair->result()->moveTo({.6, .6}, 2.4);
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(window, start + QPoint(0, -24), 35);
        QTest::mouseMove(window, start + QPoint(0, -54), 35);
        QTRY_VERIFY(pair->result()->center().y() > .61);
        QVERIFY(QMetaObject::invokeMethod(panel, "showList"));
        QTRY_VERIFY(panel->property("opened").toBool());
        const auto beforePanel = pair->result()->center();
        QTest::mouseMove(window, start + QPoint(0, -112), 35);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, start + QPoint(0, -112));
        QCOMPARE(pair->result()->center(), beforePanel);
        QVERIFY(QMetaObject::invokeMethod(panel, "close"));
        QTRY_VERIFY(!panel->property("visible").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(fit));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(mark));
        QTRY_VERIFY(feedback->marking());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(b));
        QTRY_VERIFY(panel->property("opened").toBool());
        // The scrim cancels only the top dialog. A tap must not leak to the canvas or navigation.
        const auto outside = centre(back);
        QVERIFY(outside.y() < panel->property("y").toReal());
        auto tap = QTest::touchEvent(window, QTest::createTouchDevice(), false);
        tap.press(0, outside, window).commit();
        tap.release(0, outside, window).commit();
        QTRY_VERIFY(!panel->property("visible").toBool());
        QVERIFY(popup->property("opened").toBool());
        QVERIFY(!feedback->editing() && feedback->issues().isEmpty());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(mark));
        QTRY_VERIFY(feedback->marking());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(b));
        QTRY_VERIFY(panel->property("opened").toBool());
        if (!screenshots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-edit.png")));
        // A docked keyboard consumes the bottom inset only, not a matching top inset.
        auto* note = panel->findChild<QQuickItem*>("reviewNote");
        auto* save = panel->findChild<QQuickItem*>("reviewSaveIssue");
        QVERIFY(note && save);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(note));
        QTRY_VERIFY(note->hasActiveFocus());
        QVERIFY(setInsets({0, 36, 0, 290}));
        auto* scroll = panel->property("contentItem").value<QQuickItem*>();
        QVERIFY(scroll);
        const auto cursorVisible = [&] {
            const auto caret = note->mapRectToScene(note->property("cursorRectangle").toRectF());
            auto bounds = scroll->mapRectToScene(scroll->boundingRect());
            return caret.top() >= bounds.top() - 1 && caret.bottom() <= bounds.bottom() + 1 && bounds.top() >= 36 &&
                   bounds.bottom() <= 350 && bounds.height() > 70;
        };
        QTRY_VERIFY(cursorVisible());
        QTest::keyClick(window, Qt::Key_H);
        for (int i = 0; i < 8; ++i)
            QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, Qt::Key_I);
        QTRY_VERIFY(cursorVisible());
        QVERIFY(centre(save).y() < 350);
        if (!screenshots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-keyboard.png")));
        QVERIFY(setInsets({0, 36, 0, 24}));
        QVERIFY(note->setProperty("text", "Hello"));
        QTest::qWait(100);
        auto* render = panel->findChild<QQuickItem*>("reviewRender");
        QVERIFY(render);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(render));
        QTRY_VERIFY(panel->property("previewing").toBool());
        QVERIFY(!QImage::fromData(feedback->png()).isNull());
        QVERIFY(feedback->issues().isEmpty());
        if (!screenshots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-preview.png")));
        auto* recordAndShare = panel->findChild<QQuickItem*>("reviewRecordAndShare");
        auto* returnToEditor = findItem(window->contentItem(), "reviewPreviewBack");
        QVERIFY(recordAndShare && returnToEditor);
        auto* transfer = popup->property("controller").value<QObject*>();
        QVERIFY(transfer);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(recordAndShare));
        QTRY_COMPARE(panel->property("number").toInt(), 1);
        QCOMPARE(feedback->recordPreview(), 1);
        QTRY_VERIFY(!transfer->property("busy").toBool());
        const auto output = transfer->property("lastExport").toString();
        QVERIFY(output.endsWith("/feedback.png"));
        QVERIFY(transfer->property("lastExportIsReview").toBool());
        QFile shared(output);
        QVERIFY(shared.open(QIODevice::ReadOnly));
        QCOMPARE(shared.readAll(), feedback->png());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(returnToEditor));
        QTRY_VERIFY(!panel->property("previewing").toBool());
        QCOMPARE(panel->property("title").toString(), "#1");
        QVERIFY(feedback->png().isEmpty());
        QVERIFY(!feedback->recordPreview());
        QCOMPARE(feedback->issues().size(), 1);
        QVERIFY(!feedback->canPass());
        feedback->cancel();
        QTRY_VERIFY(!panel->property("visible").toBool());
        feedback->mark();
        feedback->select({.25, .25, .3, .2});
        QTRY_VERIFY(panel->property("opened").toBool());
        QVERIFY(feedback->save(1, "Second issue", false));
        QTRY_VERIFY(!panel->property("visible").toBool());
        const auto saved = feedback->issues();
        feedback->open(2);
        QTRY_VERIFY(panel->property("opened").toBool());
        QVERIFY(note->setProperty("text", "Unsaved"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, outside);
        QTRY_VERIFY(!panel->property("visible").toBool());
        QVERIFY(!feedback->editing());
        QCOMPARE(feedback->issues(), saved);
        QVERIFY(QMetaObject::invokeMethod(panel, "showList"));
        QTRY_VERIFY(panel->property("opened").toBool());
        auto* undoReview = panel->findChild<QQuickItem*>("undoReviewEdit");
        auto* redoReview = panel->findChild<QQuickItem*>("redoReviewEdit");
        QVERIFY(undoReview && redoReview);
        const auto redoPoint = centre(redoReview);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(undoReview));
        QTRY_COMPARE(feedback->issues().size(), 1);
        QTest::qWait(50);
        QCOMPARE(centre(redoReview), redoPoint);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, redoPoint);
        QTRY_COMPARE(feedback->issues(), saved);
        auto* reportButton = panel->findChild<QQuickItem*>("openReviewReport");
        auto* sheet = popup->findChild<QObject*>("reviewReportSheet");
        QVERIFY(reportButton && sheet);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(reportButton));
        QTRY_VERIFY(sheet->property("opened").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, outside);
        QTRY_VERIFY(!sheet->property("visible").toBool());
        QVERIFY(panel->property("opened").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(reportButton));
        QTRY_VERIFY(sheet->property("opened").toBool());
        auto* submit = findItem(window->contentItem(), "shareReviewReport");
        QVERIFY(submit);
        for (const auto size : {QSize(800, 320), QSize(1080, 800), QSize(320, 640)}) {
            window->resize(size);
            QTest::qWait(100);
            QVERIFY(submit->isVisible() && submit->isEnabled());
            QVERIFY(submit->mapRectToScene(submit->boundingRect()).bottom() <= size.height());
            if (!screenshots.isEmpty())
                QVERIFY(
                    window->grabWindow().save(QDir(screenshots).filePath(QString("report-%1.png").arg(size.width()))));
        }
        auto* unresolved = sheet->findChild<QQuickItem*>("reportUnresolved");
        QVERIFY(unresolved);
        const auto buttonPos = centre(unresolved);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, buttonPos);
        QTRY_VERIFY(!submit->isEnabled());
        QCOMPARE(centre(unresolved), buttonPos);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, buttonPos);
        QTRY_VERIFY(submit->isEnabled());
        auto* subject = sheet->findChild<QQuickItem*>("reportSubject");
        auto* translation = sheet->findChild<QQuickItem*>("reportTranslation");
        QVERIFY(subject && translation);
        QCOMPARE(subject->property("count").toInt(), 2);
        const auto choose = [](QQuickItem* combo, int index) {
            return combo->setProperty("currentIndex", index) &&
                   QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, index));
        };
        QVERIFY(choose(subject, 1));
        QVERIFY(translation->property("count").toInt() > 1);
        QVERIFY(choose(translation, 1));
        QCOMPARE(subject->property("currentIndex").toInt(), 1);
        QVERIFY(choose(subject, 0));
        QCOMPARE(translation->property("currentIndex").toInt(), 0);
        auto* reportLayout = sheet->findChild<QQuickItem*>("reviewReportLayout");
        QVERIFY(reportLayout);
        QVERIFY(choose(reportLayout, 1));
        QVERIFY(choose(reportLayout, 0));
        QVERIFY(choose(subject, 1));
        QCOMPARE(translation->property("currentIndex").toInt(), 1);
        auto* pdfName = sheet->findChild<QQuickItem*>("reviewPdfName");
        QVERIFY(pdfName);
        pdfName->setProperty("text", "review-test");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(submit));
        QTRY_VERIFY(!sheet->property("visible").toBool());
        QVERIFY(transfer->property("lastExportIsReview").toBool());
        QFile pdf(transfer->property("lastExport").toString());
        QVERIFY(pdf.fileName().endsWith("/review-test.pdf") && pdf.open(QIODevice::ReadOnly));
        QVERIFY(pdf.readAll().trimmed().endsWith("%%EOF"));
        QVERIFY(QMetaObject::invokeMethod(panel, "close"));
        QTRY_VERIFY(!panel->property("visible").toBool());
        imageReview.session()->undo();
        QCOMPARE(feedback->issues().size(), 1);
        imageReview.session()->undo();
        QVERIFY(feedback->issues().isEmpty());
        QVERIFY(feedback->canPass());
        auto* intake = imageReview.session()->intake();
        auto* revision = popup->findChild<QObject*>("reviewRevision");
        QVERIFY(revision);
        auto candidate = labelqt::services::ReviewSource::project(document.controller().project(), 0,
                                                                  std::make_shared<std::atomic_bool>(false));
        QVERIFY(candidate);
        candidate->title = "Revision-02.zip";
        candidate->pages[0].digest = QByteArray(32, 'z');
        QVERIFY(intake->stage(*candidate));
        QTRY_VERIFY(revision->property("opened").toBool());
        QVERIFY(!b->isEnabled());
        for (const auto size : {QSize(320, 640), QSize(800, 320), QSize(1080, 800)}) {
            window->resize(size);
            QTest::qWait(100);
            auto* apply = findItem(window->contentItem(), "applyRevision");
            QVERIFY(apply && apply->isVisible());
            QVERIFY(apply->mapRectToScene(apply->boundingRect()).bottom() <= size.height());
            if (!screenshots.isEmpty())
                QVERIFY(window->grabWindow().save(
                    QDir(screenshots).filePath(QString("revision-%1.png").arg(size.width()))));
        }
        window->resize(320, 640);
        QVERIFY(QMetaObject::invokeMethod(revision, "reject"));
        QTRY_VERIFY(!intake->pending());
        QTRY_VERIFY(!revision->property("visible").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(caption));
        QTRY_VERIFY(a->isVisible() && !b->isVisible());
        auto* pin = popup->findChild<QQuickItem*>("reviewSwitch");
        QVERIFY(pin && pin->isVisible());
        QVERIFY(hold->isVisible());
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, centre(hold));
        QTRY_VERIFY(!a->isVisible() && b->isVisible());
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, centre(hold));
        QTRY_VERIFY(a->isVisible() && !b->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(pin));
        QTRY_VERIFY(!a->isVisible() && b->isVisible());
        pair->result()->moveTo({0.7, 0.4}, 2.0);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(counter));
        QTRY_VERIFY(pages->property("opened").toBool());
        auto* currentRow = findItem(window->contentItem(), "reviewRow0");
        QVERIFY(currentRow && currentRow->isVisible());
        if (!screenshots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-list.png")));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(currentRow));
        QTRY_VERIFY(!pages->property("visible").toBool());
        QCOMPARE(pair->result()->zoom(), 2.0);
        auto* originalTitle = popup->findChild<QQuickItem*>("reviewOriginalTitle");
        QVERIFY(sources && originalTitle);
        QVERIFY(QMetaObject::invokeMethod(sources, "open"));
        QTRY_VERIFY(sources->property("opened").toBool());
        QCOMPARE(originalTitle->property("text").toString(), document.title());
        QVERIFY(originalTitle->property("lineCount").toInt() == 2);
        QVERIFY(originalTitle->mapToScene({originalTitle->width(), 0}).x() <= window->width());
        QVERIFY(sources->property("y").toReal() >= 36);
        if (!screenshots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-chosen.png")));
        QVERIFY(QMetaObject::invokeMethod(sources, "close"));
        QTRY_VERIFY(!sources->property("visible").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(sync));
        QTRY_VERIFY(!pair->linked());
        pair->original()->moveTo({0.2, 0.3}, 3.0);
        pair->result()->moveTo({0.6, 0.7}, 4.0);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(fit));
        QTRY_COMPARE(pair->result()->zoom(), 1.0);
        QCOMPARE(pair->original()->zoom(), 3.0);
        pair->result()->moveTo({0.7, 0.4}, 2.0);
        QCOMPARE(pair->original()->center(), QPointF(0.2, 0.3));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(sync));
        QTRY_VERIFY(pair->linked());
        QCOMPARE(pair->result()->center(), QPointF(0.7, 0.4));
        QCOMPARE(pair->original()->zoom(), 2.0);
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, centre(hold));
        QTRY_VERIFY(a->isVisible() && !b->isVisible());
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, centre(hold));
        QTRY_VERIFY(!a->isVisible() && b->isVisible());
        QCOMPARE(pair->original()->center(), QPointF(0.7, 0.4));
        QVERIFY(setInsets({32, 0, 12, 0}));
        QTRY_VERIFY(back->mapToScene({0, 0}).x() >= 32);
        QTRY_VERIFY(fit->mapToScene({fit->width(), 0}).x() <= window->width() - 12);
        QVERIFY(setInsets({}));
        auto* show = popup->findChild<QQuickItem*>("reviewShowLabels");
        auto* groups = popup->findChild<QQuickItem*>("reviewGroups");
        auto* filter = popup->findChild<QObject*>("reviewFilter");
        QVERIFY(show && groups && filter);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(show));
        QTRY_VERIFY(a->isVisible() && !b->isVisible());
        QTRY_VERIFY(groups->isVisible() && groups->width() > 0 && centre(groups).x() > centre(show).x());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(groups));
        QTRY_VERIFY(filter->property("opened").toBool());
        auto* group = findItem(window->contentItem(), "reviewGroup0");
        QVERIFY(group);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(group));
        QTRY_COMPARE(pair->count(), 0);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(group));
        QTRY_COMPARE(pair->count(), 1);
        QCOMPARE(pair->original()->center(), QPointF(0.7, 0.4));
        QVERIFY(QMetaObject::invokeMethod(filter, "close"));
        QTRY_VERIFY(!filter->property("visible").toBool());
        QTRY_VERIFY(next->isVisible() && next->isEnabled());
        QTRY_VERIFY(centre(next).x() < window->width());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(next));
        QTRY_COMPARE(pair->selectedText(), QStringLiteral("Updated\ntext"));
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, centre(hold));
        QTRY_VERIFY(!a->isVisible() && b->isVisible());
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, centre(hold));
        QTRY_VERIFY(a->isVisible() && !b->isVisible());
        QCOMPARE(pair->row(), 0);
        QCOMPARE(pair->result()->center(), QPointF(0.3, 0.25));
        QCOMPARE(pair->result()->zoom(), 2.0);
        const auto markerCenter = centre(a);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, markerCenter + QPoint(80, 0));
        QTRY_COMPARE(pair->row(), -1);
        QCOMPARE(document.selectedLabel(), editorSelection);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, markerCenter);
        QTRY_COMPARE(pair->row(), 0);
        QCOMPARE(pair->original()->center(), QPointF(0.3, 0.25));
        QVERIFY(window->setProperty("canvasTool", 1));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, markerCenter + QPoint(40, -30));
        QCOMPARE(document.controller().project().images().first().labels.size(), 1);
        QCOMPARE(document.selectedLabel(), editorSelection);
        QVERIFY(window->setProperty("canvasTool", 0));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, markerCenter);
        QTRY_COMPARE(pair->row(), 0);
        for (const auto size : {QSize(320, 640), QSize(760, 540), QSize(1080, 800), QSize(800, 320)}) {
            window->resize(size);
            const bool wide = size.width() >= 720 && size.height() - 60 >= 410;
            QTRY_VERIFY(a->isVisible() && b->isVisible() == wide);
            QTRY_VERIFY(a->height() >= 160);
            QCOMPARE(pair->original()->center(), QPointF(0.3, 0.25));
            if (wide) {
                auto* split = popup->findChild<QQuickItem*>("reviewSplit");
                QVERIFY(split && split->isVisible());
                QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(split));
                QTRY_VERIFY(a->isVisible() && !b->isVisible());
                QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(split));
                QTRY_VERIFY(a->isVisible() && b->isVisible());
                QCOMPARE(pair->original()->zoom(), 2.0);
            }
            if (!screenshots.isEmpty()) {
                QTest::qWait(100);
                QVERIFY(
                    window->grabWindow().save(QDir(screenshots).filePath(QString("review-%1.png").arg(size.width()))));
            }
        }
        window->resize(320, 640);
        imageReview.session()->setSideBySide(false);
        QVERIFY(QMetaObject::invokeMethod(popup, "close"));
        QTRY_VERIFY(!popup->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(reviewAction, "triggered"));
        QTRY_VERIFY(popup->property("opened").toBool());
        QTRY_VERIFY(pair->ready());
        QTRY_COMPARE(pair->original()->zoom(), 2.0);
        QCOMPARE(pair->original()->center(), QPointF(0.3, 0.25));
        QVERIFY(pair->originalPinned());
        QVERIFY(!imageReview.session()->sideBySide());
        auto* pairing = popup->findChild<QObject*>("reviewPairing");
        auto* choices = pairing->findChild<QQuickItem*>("reviewDetach");
        auto* pairButton = popup->findChild<QQuickItem*>("reviewPairButton");
        QVERIFY(pairing && choices && pairButton);
        QVERIFY(pairButton->property("iconName").toString() == "files");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(pairButton));
        QTRY_VERIFY(pairing->property("opened").toBool());
        QVERIFY(choices->isEnabled());
        if (!screenshots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-pair.png")));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(choices));
        QVERIFY(imageReview.session()->hasResult());
        auto* applyPair = pairing->findChild<QQuickItem*>("submitDialogButton");
        QVERIFY(applyPair && applyPair->isEnabled());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(applyPair));
        QTRY_VERIFY(!pairing->property("visible").toBool());
        QVERIFY(!imageReview.session()->hasResult());
        QCOMPARE(imageReview.session()->pageCount(), 2);
        imageReview.session()->undo();
        QTRY_VERIFY(pair->ready());
        auto* selector = popup->findChild<QQuickItem*>("reviewLabelSource");
        QVERIFY(selector && !selector->isVisible());
        auto source = labelqt::services::ReviewSource::project(document.controller().project(), 0,
                                                               std::make_shared<std::atomic_bool>(false));
        QVERIFY(source);
        auto second = source->layers.first();
        second.name = "revision.txt";
        second.pages[0].first().setText("Revision");
        source->layers.append(second);
        imageReview.session()->setSource(true, std::move(*source));
        QTRY_VERIFY(selector->isVisible());
        QCOMPARE(selector->property("currentIndex").toInt(), -1);
        QVERIFY(!show->isVisible());
        QVERIFY(QMetaObject::invokeMethod(selector, "activated", Q_ARG(int, 0)));
        QTRY_COMPARE(pair->count(), 1);
        pair->setFilter({});
        QCOMPARE(pair->count(), 0);
        QVERIFY(QMetaObject::invokeMethod(selector, "activated", Q_ARG(int, 1)));
        QTRY_COMPARE(pair->count(), 1);
        QCOMPARE(pair->labels().first().text(), "Revision");
        QCOMPARE(selector->property("currentText").toString(), "revision.txt");
        QVERIFY(a->isVisible() && !b->isVisible());
        QTRY_VERIFY(next->mapToScene({next->width(), 0}).x() <= window->width());
        if (!screenshots.isEmpty()) {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-layers.png")));
        }
        QCOMPARE(document.controller().project().images().first().labels.first().text(), "Updated\ntext");
        auto more = labelqt::services::ReviewSource::project(document.controller().project(), 0,
                                                             std::make_shared<std::atomic_bool>(false));
        QVERIFY(more);
        auto extra = more->pages.first();
        extra.name = "chapter-02.png";
        more->pages.append(extra);
        imageReview.session()->setSource(false, std::move(*more));
        QTRY_VERIFY(pair->ready());
        auto* advance = popup->findChild<QQuickItem*>("reviewNextPage");
        QTRY_VERIFY(advance && advance->isVisible() && advance->isEnabled());
        QTRY_VERIFY(hold->isVisible() && centre(hold).x() > centre(advance).x());
        auto* pass = popup->findChild<QQuickItem*>("reviewPass");
        QVERIFY(pass);
        for (int width : {320, 360, 412}) {
            window->resize(width, 720);
            QTest::qWait(80);
            qreal edge = 0;
            for (auto* button : {show, mark, pass, advance, hold}) {
                if (!button->isVisible())
                    continue;
                const auto rect = button->mapRectToScene(button->boundingRect());
                QVERIFY(rect.left() >= edge - 1 && rect.right() <= width + 1 && rect.width() >= 48 &&
                        rect.height() >= 48);
                edge = rect.right();
                auto* content = button->property("contentItem").value<QQuickItem*>();
                QVERIFY(content && content->implicitWidth() <= button->width() + 1);
            }
            if (!screenshots.isEmpty())
                QVERIFY(window->grabWindow().save(QDir(screenshots).filePath(QString("bar-%1.png").arg(width))));
        }
        window->resize(320, 640);
        if (!screenshots.isEmpty()) {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(QDir(screenshots).filePath("review-book.png")));
        }
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(advance));
        QTRY_COMPARE(imageReview.session()->index(), 1);
        QVERIFY(!imageReview.session()->hasOriginal());
        imageReview.chooseWorkspace(key);
        QVERIFY(QMetaObject::invokeMethod(popup, "close"));
        QTRY_VERIFY(!popup->property("visible").toBool());
        QVERIFY(!pair->ready());
        QVERIFY(imageReview.session()->originalSource().isEmpty());
        QVERIFY(imageReview.session()->resultSource().isEmpty());
    }

    QTemporaryDir m_settings;
private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName("LabelQtMobileShellTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
    }

    void sequentialPairingPreview()
    {
        QTemporaryDir directory;
        const auto shots = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        const auto samples = qEnvironmentVariable("LABELQT_PAIRING_SAMPLES");
        QTranslator translator;
        if (!samples.isEmpty()) {
            QVERIFY(translator.load(QCoreApplication::applicationDirPath() + "/../src/mobile/labelqt_zh_CN.qm"));
            QCoreApplication::installTranslator(&translator);
        }
        labelqt::services::ImageReviewSession session(directory.path());
        QImage sheet(120, 160, QImage::Format_RGB32);
        sheet.fill(Qt::white);
        const auto sample = directory.filePath("sample.png");
        QVERIFY(sheet.save(sample));
        for (const bool original : {true, false}) {
            labelqt::services::ReviewSource source;
            for (int i = 0; i < 32; ++i) {
                const auto name =
                    original ? QString("53746064_p%1.jpg").arg(i) : QString("p%1.png").arg(i, 3, 10, QLatin1Char('0'));
                const auto file = samples.isEmpty() ? sample : samples + (original ? "/original/" : "/result/") + name;
                source.pages.append({name, file, QByteArray(32, 'x'), sheet.size(), {}});
            }
            session.setSource(original, std::move(source));
        }
        session.navigate(8);
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.rootContext()->setContextProperty("testSession", &session);
        engine.loadData("import QtQuick\nimport QtQuick.Controls\nimport QtQuick.Controls.Material\n"
                        "ApplicationWindow { visible: true; width: 460; height: 820; property bool dark: false; "
                        "Material.theme: dark ? Material.Dark : Material.Light; "
                        "Material.accent: dark ? '#6ec4ff' : '#006eb3'; "
                        "ReviewPairing { objectName: 'dialog'; session: testSession } }",
                        QUrl::fromLocalFile(LABELQT_SOURCE_DIR "/src/mobile/qml/PairingTest.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto* dialog = window->findChild<QObject*>("dialog");
        auto* choices = window->findChild<QQuickItem*>("reviewCandidates");
        auto* sequence = window->findChild<QQuickItem*>("reviewSequence");
        auto* quantity = window->findChild<QQuickItem*>("reviewQuantity");
        auto* rows = window->findChild<QQuickItem*>("reviewPairRows");
        auto* submit = window->findChild<QQuickItem*>("submitDialogButton");
        QVERIFY(dialog && choices && sequence && quantity && rows && submit);
        const auto click = [window](QQuickItem* item) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              item->mapToScene(item->boundingRect().center()).toPoint());
        };
        const auto capture = [&](const QString& name) {
            if (shots.isEmpty())
                return;
            QVERIFY(QDir().mkpath(shots));
            QTest::qWait(600);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath(name + ".png")));
        };
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!submit->isEnabled());
        QCOMPARE(rows->property("count").toInt(), 32);
        QCOMPARE(session.resultName(), "p008.png");
        QVERIFY(!session.pairing()->info(8)["inference"].toString().isEmpty());
        window->resize(320, 640);
        QTRY_COMPARE(window->width(), 320);
        for (const auto* name : {"pairOriginal8", "pairResult8"}) {
            QTRY_VERIFY(findItem(rows, name));
            QTRY_VERIFY(findItem(rows, name)->width() >= 90);
        }
        capture("phone-auto-pair");
        window->resize(460, 820);
        // Start a manual sequence from an empty draft without changing the saved mapping.
        session.pairing()->detach(session.pairing()->filtered(0, {}));
        QTRY_COMPARE(rows->property("count").toInt(), 64);
        auto* stage = window->findChild<QQuickItem*>("pairStage");
        auto* preview = window->findChild<QQuickItem*>("pairSequenceRows");
        QVERIFY(stage && preview);
        click(sequence);
        QTRY_VERIFY(choices->isVisible());
        QTRY_VERIFY(findItem(choices, "reviewCandidate8"));
        QTest::qWait(150);
        auto* option = findItem(choices, "reviewCandidate8");
        QVERIFY(option);
        click(option);
        QTRY_VERIFY(stage->isEnabled());
        capture("pair-choice");
        click(stage);
        QTRY_COMPARE(preview->property("count").toInt(), 24);
        QCOMPARE(quantity->property("value").toInt(), 24);
        capture("pair-preview");
        QTRY_VERIFY(preview->height() > 180);
        QTest::qWait(150);
        const auto start = preview->mapToScene(preview->boundingRect().center()).toPoint();
        auto touch = QTest::touchEvent(window, QTest::createTouchDevice(), false);
        touch.press(0, start, window).commit();
        for (int i = 1; i <= 5; ++i) {
            QTest::qWait(25);
            touch.move(0, start - QPoint(0, i * 22), window).commit();
        }
        QTest::qWait(160);
        touch.release(0, start - QPoint(0, 110), window).commit();
        QTRY_VERIFY(preview->property("contentY").toReal() > 40);
        for (auto size : {QSize(320, 640), QSize(800, 320), QSize(360, 480)}) {
            window->resize(size);
            QTest::qWait(100);
            QVERIFY(preview->height() >= 38);
            const auto button = stage->mapRectToScene(stage->boundingRect());
            QVERIFY(button.top() >= 0 && button.bottom() <= size.height());
            QVERIFY(button.left() >= 0 && button.right() <= size.width());
            capture(QString("pair-%1").arg(size.width()));
        }
        window->resize(460, 820);
        QTest::qWait(120);
        quantity->setProperty("value", 8);
        QTRY_COMPARE(preview->property("count").toInt(), 8);
        click(stage);
        QTRY_VERIFY(!stage->isVisible());
        QTRY_VERIFY(submit->isEnabled());
        QVERIFY(!session.canUndo());
        QCOMPARE(session.pairing()->paired(), 8);
        capture("phone-pair");
        window->resize(360, 780);
        const auto* background = dialog->property("background").value<QQuickItem*>();
        QVERIFY(background);
        QVERIFY(background->property("color").value<QColor>().lightness() > 128);
        window->setProperty("dark", true);
        QTRY_VERIFY(background->property("color").value<QColor>().lightness() < 128);
        capture("pair-dark");
        QTest::qWait(100);
        click(submit);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(session.resultName(), "p008.png");
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!submit->isEnabled());
        auto* detach = window->findChild<QQuickItem*>("reviewDetach");
        QVERIFY(detach);
        click(detach);
        QTRY_VERIFY(submit->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(session.resultName(), "p008.png");
        session.navigate(session.pageCount() - 1);
        QVERIFY(!session.hasOriginal());
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        click(sequence);
        QTRY_VERIFY(choices->isVisible());
        QTRY_VERIFY(findItem(choices, "reviewCandidate31"));
        QTest::qWait(150);
        auto* last = findItem(choices, "reviewCandidate31");
        QVERIFY(last);
        QTRY_VERIFY(last->mapToItem(choices, last->boundingRect().center()).y() < choices->height());
        click(last);
        click(stage);
        QTRY_COMPARE(preview->property("count").toInt(), 1);
        click(stage);
        QTRY_VERIFY(!stage->isVisible());
        click(submit);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(session.originalName(), "53746064_p31.jpg");
        QCOMPARE(session.resultName(), "p031.png");
        QVERIFY(warnings.isEmpty());
    }

    void workspaceDiagnosticIsPlainWrappedAndKeepsMenuAccessible()
    {
        labelqt::mobile::MobileWorkspaceModel model;
        labelqt::services::WorkspaceInfo entry;
        entry.id = "broken";
        entry.title = "Retained project";
        entry.diagnostic = "<b>Cannot inspect this project</b>: " + QString(120, QLatin1Char('x'));
        model.replace({entry});
        QQmlEngine engine;
        QQuickWindow window;
        QQmlComponent component(&engine,
                                QUrl::fromLocalFile(LABELQT_SOURCE_DIR "/src/mobile/qml/WorkspaceBrowser.qml"));
        std::unique_ptr<QObject> object(component.createWithInitialProperties(
            {{"workspaceModel", QVariant::fromValue(&model)}, {"showHeading", false}}));
        QVERIFY2(object, qPrintable(component.errorString()));
        auto* browser = qobject_cast<QQuickItem*>(object.get());
        QVERIFY(browser);
        browser->setParentItem(window.contentItem());
        browser->setSize({320, 640});
        window.resize(320, 640);
        window.show();
        QTRY_VERIFY(findItem(browser, "workspaceDiagnostic_broken"));
        auto* warning = findItem(browser, "workspaceDiagnostic_broken");
        auto* manage = findItem(browser, "manageWorkspace_broken");
        auto* open = findItem(browser, "openWorkspace_broken");
        QVERIFY(warning && manage && open);
        for (const int width : {320, 220, 840}) {
            window.resize(width, 640);
            browser->setWidth(width);
            QTest::qWait(50);
            QVERIFY(warning->isVisible());
            QCOMPARE(warning->property("textFormat").toInt(), int(Qt::PlainText));
            QCOMPARE(warning->property("text").toString(), entry.diagnostic);
            const auto warningBounds = warning->mapRectToScene(warning->boundingRect());
            const auto menuBounds = manage->mapRectToScene(manage->boundingRect());
            const auto rowBounds = open->mapRectToScene(open->boundingRect());
            QVERIFY(warningBounds.right() <= menuBounds.left());
            QVERIFY(warningBounds.bottom() <= rowBounds.bottom());
            QVERIFY(menuBounds.right() <= width);
            QVERIFY(manage->width() >= 48 && manage->height() >= 48);
            if (width == 220)
                QVERIFY(warning->height() > 24);
        }
        entry.diagnostic.clear();
        model.replace({entry});
        QTRY_VERIFY(!warning->isVisible());
        QCOMPARE(findItem(browser, "manageWorkspace_broken"), manage);
        entry.diagnostic = "Updated inspection failure";
        model.replace({entry});
        QTRY_VERIFY(warning->isVisible());
        QCOMPARE(warning->property("text").toString(), entry.diagnostic);
    }

    void searchRangeTracksProjectAndEquivalentQueriesKeepResults()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto writeProject = [&](const QString& name, int count) {
            labelqt::core::Project project;
            project.setFilePath(directory.filePath(name + ".txt"));
            project.setGroups({"Dialogue"});
            for (int i = 0; i < count; ++i) {
                labelqt::core::ImageEntry page;
                page.name = QString::number(i) + ".png";
                page.path = directory.filePath(page.name);
                page.labels.append(labelqt::core::Label("needle", "Dialogue", {0.5, 0.5}));
                project.images().append(page);
            }
            QFile output(project.filePath());
            if (!output.open(QIODevice::WriteOnly))
                return QString{};
            output.write(labelqt::core::LabelPlusDocument::serialize(project).toUtf8());
            return project.filePath();
        };
        const auto large = writeProject("large", 10);
        const auto small = writeProject("small", 3);
        QVERIFY(!large.isEmpty() && !small.isEmpty());
        labelqt::mobile::MobileDocument document;
        labelqt::mobile::MobileSearchController search(document);
        MobileReviewController review(document.controller(), document.undoStack());
        QVERIFY(document.openProject(large));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(LABELQT_SOURCE_DIR "/src/mobile/qml/InspectionPanel.qml"));
        std::unique_ptr<QObject> panel(component.createWithInitialProperties(
            {{"document", QVariant::fromValue(&document)},
             {"search", QVariant::fromValue(&search)},
             {"review", QVariant::fromValue(&review)},
             {"finishEditing", QVariant::fromValue(engine.evaluate("(function() { return true; })"))}}));
        QVERIFY2(panel, qPrintable(component.errorString()));
        auto* scope = panel->findChild<QObject*>("searchPageScope");
        auto* first = panel->findChild<QObject*>("searchFirstPage");
        auto* last = panel->findChild<QObject*>("searchLastPage");
        auto* input = panel->findChild<QObject*>("labelSearchInput");
        QVERIFY(scope && first && last && input);
        scope->setProperty("currentIndex", 2);
        QVERIFY(QMetaObject::invokeMethod(scope, "activated", Q_ARG(int, 2)));
        first->setProperty("value", 8);
        input->setProperty("text", "needle");
        QTRY_VERIFY(!search.busy());
        QCOMPARE(search.results().size(), 3);
        QVERIFY(document.openProject(small));
        QTRY_COMPARE(first->property("value").toInt(), 3);
        QCOMPARE(last->property("value").toInt(), 3);
        QTRY_VERIFY(!search.busy());
        QCOMPARE(search.results().size(), 1);
        QCOMPARE(search.results().first().toMap().value("pageName").toString(), "2.png");

        // Programmatic expansion also updates the effective range, without a user signal.
        QVERIFY(document.openProject(large));
        QTRY_COMPARE(last->property("value").toInt(), 10);
        QTRY_VERIFY(!search.busy());
        QCOMPARE(search.results().size(), 8);
        QVERIFY(search.navigate(0));
        QTest::qWait(250);
        QSignalSpy changed(&search, &labelqt::mobile::MobileSearchController::changed);
        const auto results = search.results();
        search.configure("needle", false, 2, 2, 9, true, {"ignored"});
        document.setTitle("Only a display change");
        QTest::qWait(250);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(search.results(), results);
        QCOMPARE(search.current(), 0);

        search.configure("needle", false, 0, 0, -1, false, {"Dialogue", "Other"});
        QTRY_VERIFY(!search.busy());
        changed.clear();
        search.configure("needle", false, 0, 99, 100, false, {"Other", "Dialogue", "Dialogue"});
        QTest::qWait(250);
        QCOMPARE(changed.count(), 0);
    }

    void newlineMarkersRenderWithoutSymbolFonts_data()
    {
        QTest::addColumn<QString>("before");
        QTest::addColumn<QString>("after");
        QTest::addColumn<QColor>("background");
        QTest::newRow("equal") << QString("\n") << QString("\n") << QColor("#475569");
        QTest::newRow("insert") << QString{} << QString("\n") << QColor("#14532d");
        QTest::newRow("delete") << QString("\n") << QString{} << QColor("#7f1d1d");
    }

    void newlineMarkersRenderWithoutSymbolFonts()
    {
        QFETCH(QString, before);
        QFETCH(QString, after);
        QFETCH(QColor, background);
        const auto html = labelqt::services::TextDiffHtmlRenderer::renderInlineDiff(before, after, {}, true);
        QVERIFY(!html.contains(QChar(0x21b5)));
        QCOMPARE(html.count("<img "), 1);
        QCOMPARE(html.count("<br/>"), 1);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("sampleHtml", html);
        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\nText { width: 160; height: 64; textFormat: Text.RichText; text: sampleHtml }", QUrl{});
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QQuickWindow window;
        window.resize(160, 64);
        window.setColor(Qt::white);
        std::unique_ptr<QObject> object(component.create());
        auto* item = qobject_cast<QQuickItem*>(object.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(150);
        const auto image = window.grabWindow();
        QVERIFY(!image.isNull());
        int coloredPixels = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixelColor(x, y) == background)
                    ++coloredPixels;
        QVERIFY2(coloredPixels > 30, qPrintable(QString::number(coloredPixels)));
    }

    void editorAndResponsiveLayout()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage page(800, 1200, QImage::Format_RGB32);
        page.fill(Qt::white);
        QPainter painter(&page);
        painter.setPen(Qt::black);
        painter.drawRect(40, 40, 720, 1120);
        painter.drawLine(40, 600, 760, 600);
        painter.end();
        QVERIFY(page.save(directory.filePath("page.png")));
        labelqt::core::Project project;
        project.setFilePath(directory.filePath("project.txt"));
        project.setGroups({QStringLiteral("Dialogue"), QStringLiteral("Background")});
        labelqt::core::ImageEntry entry;
        entry.name = QStringLiteral("page.png");
        entry.path = directory.filePath(entry.name);
        entry.labels.append(
            labelqt::core::Label(QStringLiteral("Hello\nworld"), QStringLiteral("Dialogue"), {0.3, 0.25}));
        project.images().append(entry);
        QFile output(project.filePath());
        QVERIFY(output.open(QIODevice::WriteOnly));
        output.write(labelqt::core::LabelPlusDocument::serialize(project).toUtf8());
        output.close();

        labelqt::mobile::MobileDocument document;
        labelqt::mobile::MobileSearchController search(document);
        labelqt::mobile::MobileWorkspaceController workspace(document, directory.filePath("workspaces"));
        labelqt::mobile::MobileImageReview imageReview(document, workspace, labelqt::core::defaultLabelGroupStyles());
        labelqt::platform::AndroidFileBridge files;
        MobileReviewController review(document.controller(), document.undoStack());
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&warnings](const QList<QQmlError>& errors) {
            for (const auto& error : errors)
                warnings.append(error.toString());
        });
        engine.rootContext()->setContextProperty("mobileDocument", &document);
        engine.rootContext()->setContextProperty("mobileSearch", &search);
        engine.rootContext()->setContextProperty("workspaceController", &workspace);
        engine.rootContext()->setContextProperty("androidFiles", &files);
        engine.rootContext()->setContextProperty("mobileReview", &review);
        engine.rootContext()->setContextProperty("mobileImageReview", &imageReview);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LABELQT_SOURCE_DIR "/src/mobile/qml/Main.qml")));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        auto* home = window->findChild<QQuickItem*>(QStringLiteral("homeProjects"));
        QVERIFY(home && home->isVisible());
        auto* aboutAction = window->findChild<QObject*>(QStringLiteral("aboutAction"));
        auto* shareLast = window->findChild<QObject*>(QStringLiteral("shareLastExportAction"));
        QVERIFY(shareLast);
        QVERIFY(!shareLast->property("visible").toBool());
        auto* aboutDialog = window->findChild<QObject*>(QStringLiteral("aboutDialog"));
        auto* aboutVersion = window->findChild<QQuickItem*>(QStringLiteral("aboutVersion"));
        QVERIFY(aboutAction && aboutDialog && aboutVersion);
        QTRY_COMPARE(aboutAction->property("y").toReal(), 0.0);
        QVERIFY(QMetaObject::invokeMethod(aboutAction, "triggered"));
        QTRY_VERIFY(aboutDialog->property("opened").toBool());
        QVERIFY(aboutVersion->property("text").toString().contains(QCoreApplication::applicationVersion()));
        const auto aboutScreenshots = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        if (!aboutScreenshots.isEmpty()) {
            QVERIFY(QDir().mkpath(aboutScreenshots));
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(QDir(aboutScreenshots).filePath("about.png")));
        }
        QVERIFY(QMetaObject::invokeMethod(aboutDialog, "close"));
        QTRY_VERIFY(!aboutDialog->property("visible").toBool());
        window->resize(320, 640);
        auto* incoming = window->findChild<QObject*>("incomingDialog");
        QVERIFY(incoming);
        workspace.offerLocal(QUrl::fromLocalFile(project.filePath()));
        QTRY_VERIFY(incoming->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(incoming, "reject"));
        QTRY_VERIFY(workspace.incomingName().isEmpty());
        QVERIFY(QFileInfo::exists(project.filePath()));
        QCOMPARE(workspace.workspaces()->rowCount(), 0);
        auto* startReview = window->findChild<QQuickItem*>("homeImageReview");
        QVERIFY(startReview && startReview->isVisible());
        QVERIFY(QMetaObject::invokeMethod(startReview, "click"));
        auto* emptyReview = window->findChild<QObject*>("imageReviewPage");
        auto* sources = window->findChild<QObject*>("reviewSources");
        QVERIFY(sources && emptyReview);
        QTRY_VERIFY(sources->property("opened").toBool());
        if (!aboutScreenshots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(aboutScreenshots).filePath("review-sources.png")));
        QVERIFY(QMetaObject::invokeMethod(sources, "close"));
        QTRY_VERIFY(!sources->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(emptyReview, "close"));
        QTRY_VERIFY(!emptyReview->property("visible").toBool());
        workspace.offerLocal(QUrl::fromLocalFile(project.filePath()));
        QTRY_VERIFY(incoming->property("opened").toBool());
        auto* importProject = incoming->findChild<QQuickItem*>("incomingProject");
        QVERIFY(importProject && importProject->isVisible());
        const auto importPoint = importProject->mapToScene(importProject->boundingRect().center()).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, importPoint);
        QTRY_VERIFY(!incoming->property("visible").toBool());
        QTRY_COMPARE(workspace.workspaces()->rowCount(), 1);
        QTRY_VERIFY(!workspace.busy());
        const auto key = workspace.workspaces()->entries().first().id;
        const auto screenshots = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        if (!screenshots.isEmpty()) {
            QVERIFY(QDir().mkpath(screenshots));
            for (const auto size : {QSize(320, 640), QSize(1080, 800)}) {
                window->resize(size);
                QTest::qWait(100);
                QVERIFY(
                    window->grabWindow().save(QDir(screenshots).filePath(QString("home-%1.png").arg(size.width()))));
            }
        }
        workspace.filterHome("no-such-project", true);
        QCOMPARE(workspace.homeProjects()->rowCount(), 0);
        QCOMPARE(workspace.workspaces()->rowCount(), 1);
        workspace.filterHome({}, false);
        QCOMPARE(workspace.homeProjects()->rowCount(), 1);
        QVERIFY(QMetaObject::invokeMethod(home, "openRequested", Q_ARG(QString, key)));
        QVERIFY(document.opened());
        QVERIFY(!home->isVisible());
        document.setTitle(QStringLiteral("Preview project - a long display name for a small phone screen"));
        document.selectLabel(document.controller().project().images().first().labels.first().id().toString());
        QTRY_VERIFY(window->findChild<QQuickItem*>(QStringLiteral("labelTextEditor")));
        auto* editor = window->findChild<QQuickItem*>(QStringLiteral("labelTextEditor"));
        QCOMPARE(editor->property("text").toString(), QStringLiteral("Hello\nworld"));
        editor->forceActiveFocus();
        QVERIFY(editor->setProperty("text", QStringLiteral("Updated\ntext")));
        QVERIFY(document.commitText());
        QVERIFY(document.save());
        QCOMPARE(document.controller().project().images().first().labels.first().text(),
                 QStringLiteral("Updated\ntext"));
        checkImageReview(window, document, imageReview, key, screenshots);
        QVERIFY(!QTest::currentTestFailed());
        QCOMPARE(editor->property("text").toString(), QStringLiteral("Updated\ntext"));
        document.undo();
        QCOMPARE(editor->property("text").toString(), QStringLiteral("Hello\nworld"));

        const auto screenshotDirectory = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        auto* canvas = window->findChild<QQuickItem*>(QStringLiteral("projectCanvas"));
        QVERIFY(canvas);
        for (const auto size : {QSize(360, 800), QSize(1080, 800), QSize(360, 480), QSize(360, 360), QSize(800, 320)}) {
            window->resize(size);
            QTest::qWait(100);
            QVERIFY(editor->width() > 150);
            QVERIFY(editor->height() > 40);
            QVERIFY2(canvas->height() >= 120, qPrintable(QString::number(canvas->height())));
            const auto bounds = editor->mapRectToItem(window->contentItem(), editor->boundingRect());
            QVERIFY2(bounds.left() >= 0 && bounds.right() <= size.width() + 1,
                     qPrintable(QString::number(bounds.right())));
            QVERIFY(bounds.bottom() <= size.height() + 1);
            const auto imageBounds = canvas->mapRectToItem(window->contentItem(), canvas->boundingRect());
            auto* tabs = window->findChild<QQuickItem*>("mainTabs");
            QVERIFY(tabs);
            const auto bar = tabs->mapRectToItem(window->contentItem(), tabs->boundingRect());
            if (window->property("wide").toBool()) {
                QVERIFY(imageBounds.right() <= bounds.left());
                QVERIFY(bar.left() >= imageBounds.right());
                QVERIFY(bar.bottom() < bounds.top());
            }
            else {
                QVERIFY(imageBounds.bottom() <= bounds.top());
                if (tabs->isVisible())
                    QVERIFY(bar.top() >= bounds.bottom());
            }
            const auto screenshot = window->grabWindow();
            QVERIFY(!screenshot.isNull());
            if (!screenshotDirectory.isEmpty()) {
                QVERIFY(QDir().mkpath(screenshotDirectory));
                QVERIFY(screenshot.save(
                    QDir(screenshotDirectory)
                        .filePath(QStringLiteral("mobile-%1x%2.png").arg(size.width()).arg(size.height()))));
            }
        }
        // Exercise normal chrome too: all packaged icon sources must load without font fallback.
        canvas->forceActiveFocus();
        window->resize({360, 800});
        QTest::qWait(100);
        QVERIFY(!window->property("editingText").toBool());
        auto* title = window->findChild<QQuickItem*>(QStringLiteral("projectTitle"));
        QVERIFY(title && title->isVisible());
        QVERIFY(title->width() >= 100);
        QVERIFY(title->property("text").toString().startsWith(QStringLiteral("Preview project")));
        auto* shareButton = window->findChild<QQuickItem*>("openShare");
        auto* sheet = window->findChild<QObject*>("shareSheet");
        QVERIFY(shareButton && shareButton->isVisible() && sheet);
        QVERIFY(QMetaObject::invokeMethod(shareButton, "click"));
        QTRY_VERIFY(sheet->property("opened").toBool());
        QVERIFY(!window->findChild<QObject*>("shareGroupsAction"));
        QVERIFY(window->findChild<QObject*>("shareZipAction"));
        QVERIFY(window->findChild<QObject*>("sharePdfAction"));
        if (!screenshotDirectory.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshotDirectory).filePath("share-sheet.png")));
        QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
        QTRY_VERIFY(!sheet->property("visible").toBool());
        auto* focusMarker = window->findChild<QQuickItem*>(QStringLiteral("focusMarkerButton"));
        // Android Back can dismiss the IME while leaving TextArea focus intact.
        // Focus alone must not hide navigation or leave an armed canvas mode without an exit.
        window->setProperty("canvasTool", 1);
        editor->forceActiveFocus();
        QVERIFY(window->property("editingText").toBool());
        QVERIFY(!window->property("compactEditor").toBool());
        auto* canvasTools = window->findChild<QQuickItem*>("canvasTools");
        auto* pageNavigation = window->findChild<QQuickItem*>("pageNavigation");
        auto* mainTabs = window->findChild<QQuickItem*>("mainTabs");
        auto* browseTool = window->findChild<QQuickItem*>("browseTool");
        QVERIFY(canvasTools && pageNavigation && mainTabs && browseTool);
        QVERIFY(canvasTools->isVisible() && pageNavigation->isVisible() && mainTabs->isVisible());
        window->resize(800, 320);
        QTest::qWait(100);
        QVERIFY(window->property("compactEditor").toBool());
        QVERIFY(canvasTools->isVisible());
        QVERIFY(canvas->height() > 40);
        const auto toolBounds = canvasTools->mapRectToItem(window->contentItem(), canvasTools->boundingRect());
        QVERIFY(toolBounds.bottom() <= window->contentItem()->height());
        QVERIFY(QMetaObject::invokeMethod(browseTool, "clicked"));
        QCOMPARE(window->property("canvasTool").toInt(), 0);
        QVERIFY(!window->property("editingText").toBool());
        window->resize(360, 800);
        QVERIFY(focusMarker);
        window->setProperty("panel", 1);
        QTest::qWait(100);
        QVERIFY(QMetaObject::invokeMethod(focusMarker, "clicked"));
        QTRY_COMPARE(window->property("panel").toInt(), 0);
        auto* searchInput = window->findChild<QQuickItem*>(QStringLiteral("labelSearchInput"));
        QVERIFY(searchInput);
        auto* searchButton = window->findChild<QObject*>("navigateSearch");
        QVERIFY(searchButton);
        window->setProperty("canvasTool", 1);
        QVERIFY(QMetaObject::invokeMethod(searchButton, "clicked"));
        QCOMPARE(window->property("panel").toInt(), 2);
        QCOMPARE(window->property("canvasTool").toInt(), 0);
        searchInput->setProperty("text", "Hello");
        QTRY_VERIFY(!search.busy());
        QCOMPARE(search.results().size(), 1);
        for (const auto size : {QSize(360, 800), QSize(800, 320), QSize(1080, 800)}) {
            window->resize(size);
            QTest::qWait(150);
            if (size.width() >= 840) {
                QVERIFY(title->width() >= 100);
                const auto nav = pageNavigation->mapRectToScene(pageNavigation->boundingRect());
                QVERIFY(qAbs(nav.center().x() - window->width() / 2.) < 2);
                QVERIFY(title->mapRectToScene(title->boundingRect()).right() <= nav.left());
            }
            auto* results = window->findChild<QQuickItem*>(QStringLiteral("searchResults"));
            QVERIFY(results && results->isVisible());
            QVERIFY(results->height() > 0);
            QVERIFY(results->mapRectToScene(results->boundingRect()).bottom() <= size.height() + 1);
            if (!screenshotDirectory.isEmpty())
                QVERIFY(window->grabWindow().save(
                    QDir(screenshotDirectory)
                        .filePath(QString("search-%1x%2.png").arg(size.width()).arg(size.height()))));
        }
        window->setProperty("panel", 0);
        if (!screenshotDirectory.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshotDirectory).filePath("mobile-browse.png")));

        QVERIFY(review.startRound());
        auto* reviewButton = window->findChild<QQuickItem*>("navigateReview");
        QVERIFY(reviewButton && reviewButton->isVisible());
        QVERIFY(QMetaObject::invokeMethod(reviewButton, "clicked"));
        QCOMPARE(window->property("panel").toInt(), 3);
        QVERIFY(!searchInput->isVisible());
        auto* inspect = window->findChild<QQuickItem*>("inspectionImageReview");
        QTRY_VERIFY(inspect && inspect->isVisible() && inspect->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(inspect, "click"));
        QTRY_VERIFY(emptyReview->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(emptyReview, "close"));
        QTRY_VERIFY(!emptyReview->property("visible").toBool());
        QCOMPARE(window->property("panel").toInt(), 3);
        auto* noteDialog = window->findChild<QObject*>("reviewNoteDialog");
        auto* noteText = window->findChild<QQuickItem*>("reviewNoteText");
        auto* noteScope = window->findChild<QQuickItem*>("noteTargetScope");
        auto* tabs = window->findChild<QQuickItem*>("inspectionTabs");
        QVERIFY(noteDialog && noteText && noteScope && tabs);
        QVERIFY(QMetaObject::invokeMethod(noteDialog, "createNote"));
        QTRY_VERIFY(noteDialog->property("opened").toBool());
        QCOMPARE(noteScope->property("currentIndex").toInt(), 0);
        noteScope->setProperty("currentIndex", 1);
        noteText->setProperty("text", "Page comment <b>not HTML</b>");
        auto* noteSubmit = noteDialog->findChild<QQuickItem*>("submitDialogButton");
        QVERIFY(noteSubmit);
        for (const auto size : {QSize(360, 800), QSize(800, 320)}) {
            window->resize(size);
            QTest::qWait(150);
            const auto bounds = noteSubmit->mapRectToScene(noteSubmit->boundingRect());
            QVERIFY(bounds.top() >= 0 && bounds.bottom() <= size.height());
            if (!screenshotDirectory.isEmpty())
                QVERIFY(window->grabWindow().save(
                    QDir(screenshotDirectory)
                        .filePath(QString("note-editor-%1x%2.png").arg(size.width()).arg(size.height()))));
        }
        QVERIFY(QMetaObject::invokeMethod(noteDialog, "submitRequested"));
        QTRY_VERIFY(!noteDialog->property("visible").toBool());
        QCOMPARE(review.notes().size(), 1);
        QVERIFY(review.notes().first().toMap().value("labelKey").toString().isEmpty());
        QVERIFY(review.addNote(document.pageId(), document.selectedLabel(), "Explain this wording"));
        tabs->setProperty("currentIndex", 1);
        for (const auto size : {QSize(360, 800), QSize(800, 320), QSize(1080, 800)}) {
            window->resize(size);
            QTest::qWait(150);
            auto* notes = window->findChild<QQuickItem*>("proofreadNotes");
            QVERIFY(notes && notes->isVisible() && notes->height() >= 48);
            QVERIFY(notes->mapRectToScene(notes->boundingRect()).bottom() <= size.height() + 1);
            if (!screenshotDirectory.isEmpty())
                QVERIFY(window->grabWindow().save(
                    QDir(screenshotDirectory)
                        .filePath(QString("notes-%1x%2.png").arg(size.width()).arg(size.height()))));
        }
        QVERIFY(QMetaObject::invokeMethod(noteDialog, "createNote"));
        QTRY_VERIFY(noteDialog->property("opened").toBool());
        noteText->setProperty("text", "Stale draft");
        QVERIFY(review.addNote(document.pageId(), {}, "Intervening edit"));
        QVERIFY(QMetaObject::invokeMethod(noteDialog, "submitRequested"));
        QVERIFY(noteDialog->property("visible").toBool());
        QCOMPARE(review.notes().size(), 3);
        QVERIFY(!review.error().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(noteDialog, "reject"));
        QTRY_VERIFY(!noteDialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(window, "changeReviewState"));
        auto* roundDialog = window->findChild<QObject*>("reviewRoundDialog");
        QVERIFY(roundDialog);
        QTRY_VERIFY(roundDialog->property("opened").toBool());
        QCOMPARE(review.roundState(), "active");
        QVERIFY(QMetaObject::invokeMethod(roundDialog, "submitRequested"));
        QTRY_VERIFY(!roundDialog->property("visible").toBool());
        QCOMPARE(review.roundState(), "completed");
        QVERIFY(QMetaObject::invokeMethod(noteDialog, "showNote", Q_ARG(QVariant, review.notes().first())));
        QTRY_VERIFY(noteDialog->property("opened").toBool());
        QVERIFY(noteText->property("readOnly").toBool());
        QVERIFY(QMetaObject::invokeMethod(noteDialog, "reject"));
        QTRY_VERIFY(!noteDialog->property("visible").toBool());
        window->setProperty("panel", 0);

        QVERIFY(QMetaObject::invokeMethod(shareButton, "click"));
        QTRY_VERIFY(sheet->property("opened").toBool());
        auto* pdfAction = window->findChild<QObject*>("sharePdfAction");
        auto* pdfDialog = window->findChild<QObject*>("sharePdfDialog");
        auto* pdfName = window->findChild<QQuickItem*>("reportFileName");
        QVERIFY(pdfAction && pdfDialog && pdfName);
        QVERIFY(pdfAction->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(pdfAction, "click"));
        QTRY_VERIFY(pdfDialog->property("opened").toBool());
        QCOMPARE(pdfName->property("text").toString(), workspace.suggestedReportName());
        pdfName->setProperty("text", "../invalid");
        QVERIFY(QMetaObject::invokeMethod(pdfDialog, "submitRequested"));
        QVERIFY(pdfDialog->property("visible").toBool());
        QVERIFY(!workspace.busy());
        auto* pdfSubmit = pdfDialog->findChild<QQuickItem*>("submitDialogButton");
        QVERIFY(pdfSubmit);
        for (const auto size : {QSize(360, 800), QSize(800, 320)}) {
            window->resize(size);
            QTest::qWait(100);
            const auto bounds = pdfSubmit->mapRectToScene(pdfSubmit->boundingRect());
            QVERIFY(bounds.top() >= 0 && bounds.bottom() <= size.height());
            if (!screenshotDirectory.isEmpty())
                QVERIFY(window->grabWindow().save(
                    QDir(screenshotDirectory)
                        .filePath(QString("share-pdf-%1x%2.png").arg(size.width()).arg(size.height()))));
        }
        QVERIFY(QMetaObject::invokeMethod(pdfDialog, "reject"));
        QTRY_VERIFY(!pdfDialog->property("visible").toBool());

        auto* drawer = window->findChild<QObject*>(QStringLiteral("projectsDrawer"));
        auto* openProjects = window->findChild<QQuickItem*>(QStringLiteral("openProjectsButton"));
        auto* closeProjects = window->findChild<QQuickItem*>(QStringLiteral("closeProjectsButton"));
        QVERIFY(drawer && openProjects && closeProjects);
        workspace.importLocal(QUrl::fromLocalFile(project.filePath()));
        QTRY_COMPARE(workspace.workspaces()->rowCount(), 2);
        QTRY_VERIFY(!workspace.busy());
        const auto selected = document.selectedLabel();
        for (const auto size : {QSize(320, 640), QSize(1080, 800)}) {
            window->resize(size);
            QTest::qWait(100);
            for (int method = 0; method < 4; ++method) {
                QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                                  openProjects->mapToScene(openProjects->boundingRect().center()).toPoint());
                QTRY_VERIFY(drawer->property("opened").toBool());
                QVERIFY(drawer->property("width").toReal() <= size.width() - 48);
                const auto closeBounds = closeProjects->mapRectToScene(closeProjects->boundingRect());
                QVERIFY(closeBounds.left() >= 0 && closeBounds.right() <= size.width());
                QVERIFY(closeProjects->width() >= 48 && closeProjects->height() >= 48);
                if (!screenshotDirectory.isEmpty() && method == 0)
                    QVERIFY(window->grabWindow().save(
                        QDir(screenshotDirectory).filePath(QString("projects-%1.png").arg(size.width()))));
                if (method == 0)
                    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, closeBounds.center().toPoint());
                else if (method == 1)
                    QTest::keyClick(window, Qt::Key_Escape);
                else if (method == 2)
                    QTest::keyClick(window, Qt::Key_Back);
                else
                    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, {size.width() - 16, size.height() / 2});
                QTRY_VERIFY2(!drawer->property("visible").toBool(), qPrintable(QString("Close method %1").arg(method)));
                QCOMPARE(document.selectedLabel(), selected);
            }
        }
        QVERIFY(QMetaObject::invokeMethod(shareButton, "click"));
        QTRY_VERIFY(sheet->property("opened").toBool());
        auto* shareAction = window->findChild<QObject*>(QStringLiteral("shareZipAction"));
        auto* shareDialog = window->findChild<QObject*>(QStringLiteral("shareZipDialog"));
        auto* shareName = window->findChild<QQuickItem*>(QStringLiteral("shareZipName"));
        QVERIFY(shareAction && shareDialog && shareName);
        QVERIFY(QMetaObject::invokeMethod(shareAction, "click"));
        QTRY_VERIFY(shareDialog->property("opened").toBool());
        auto* footer = shareDialog->property("footer").value<QObject*>();
        QVERIFY(footer);
        QCOMPARE(footer->property("count").toInt(), 2);
        QCOMPARE(shareName->property("text").toString(), workspace.suggestedShareName());
        window->resize({360, 800});
        QTest::qWait(100);
        if (!screenshotDirectory.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(screenshotDirectory).filePath("share-name.png")));
        QVERIFY(shareName->setProperty("text", QStringLiteral("../invalid.zip")));
        auto* submit = shareDialog->findChild<QQuickItem*>(QStringLiteral("submitDialogButton"));
        QVERIFY(submit);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          submit->mapToScene(submit->boundingRect().center()).toPoint());
        QTest::qWait(300);
        QVERIFY(shareDialog->property("visible").toBool());
        QVERIFY(!workspace.busy());
        QVERIFY(!workspace.message().isEmpty());
        for (const auto size : {QSize(320, 480), QSize(800, 320)}) {
            window->resize(size);
            QTest::qWait(100);
            const auto bounds = submit->mapRectToScene(submit->boundingRect());
            QVERIFY(bounds.top() >= 0 && bounds.bottom() <= size.height());
            QVERIFY(bounds.left() >= 0 && bounds.right() <= size.width());
            if (!screenshotDirectory.isEmpty())
                QVERIFY(window->grabWindow().save(
                    QDir(screenshotDirectory)
                        .filePath(QString("share-%1x%2.png").arg(size.width()).arg(size.height()))));
        }
        QVERIFY(QMetaObject::invokeMethod(shareDialog, "close"));
        QVERIFY(workspace.exportProject("retry-share"));
        QTRY_VERIFY(!workspace.busy());
        QVERIFY2(!workspace.lastExport().isEmpty(), qPrintable(workspace.message()));
        auto* actions = window->findChild<QObject*>("projectActionsMenu");
        QVERIFY(actions);
        QVERIFY(QMetaObject::invokeMethod(actions, "open"));
        QTRY_VERIFY(shareLast->property("visible").toBool());
        QSignalSpy exportReady(&workspace, &labelqt::mobile::MobileWorkspaceController::exportReady);
        const auto exported = workspace.lastExport();
        QVERIFY(QMetaObject::invokeMethod(shareLast, "click"));
        QCOMPARE(exportReady.count(), 1);
        QCOMPARE(exportReady.first().first().toString(), exported);
        QVERIFY(QFile::remove(exported));
        QVERIFY(QMetaObject::invokeMethod(shareLast, "click"));
        QCOMPARE(exportReady.count(), 1);
        QVERIFY(!shareLast->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(actions, "close"));
        QTRY_VERIFY(!actions->property("visible").toBool());
        checkPagePicker(window, document, screenshotDirectory);
        checkGroupKeyboard(window, screenshotDirectory);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

private:
    static void checkGroupKeyboard(QQuickWindow* window, const QString& dir)
    {
        window->resize(760, 320);
        auto* dialog = window->findChild<QObject*>("groupsDialog");
        QVERIFY(dialog);
        auto* field = dialog->findChild<QQuickItem*>("newGroup");
        auto* overlay = dialog->property("parent").value<QQuickItem*>();
        QVERIFY(field && overlay);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        field->forceActiveFocus();
        const auto margins = QMarginsF(18, 12, 0, 142);
        QVERIFY(QQmlProperty::write(overlay, "SafeArea.additionalMargins", QVariant::fromValue(margins),
                                    qmlContext(dialog)));
        QTest::qWait(120);
        // TextInput's boundingRect describes glyphs rather than the control's hit area.
        const auto fieldRect = field->mapRectToScene(QRectF(0, 0, field->width(), field->height()));
        auto* footer = dialog->property("footer").value<QQuickItem*>();
        QVERIFY(footer);
        const auto buttons = footer->mapRectToScene(footer->boundingRect());
        QVERIFY(fieldRect.top() >= margins.top() && fieldRect.bottom() <= buttons.top());
        QVERIFY(buttons.bottom() <= window->height() - margins.bottom());
        QVERIFY(fieldRect.contains(field->mapRectToScene(field->property("cursorRectangle").toRectF())));
        if (!dir.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(dir).filePath("groups-keyboard.png")));
        QVERIFY(fieldRect.height() >= 40);
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(QQmlProperty::write(overlay, "SafeArea.additionalMargins", QVariant::fromValue(QMarginsF{}),
                                    qmlContext(dialog)));
    }

    static void checkPagePicker(QQuickWindow* window, labelqt::mobile::MobileDocument& document, const QString& dir)
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        labelqt::core::Project book;
        book.setGroups({"Dialogue"});
        book.setFilePath(tmp.filePath("book.txt"));
        QImage page(40, 60, QImage::Format_RGB32);
        page.fill(Qt::white);
        for (int i = 0; i < 52; ++i) {
            labelqt::core::ImageEntry entry;
            entry.name = QString("53746064_p%1.png").arg(i);
            entry.path = tmp.filePath(entry.name);
            QVERIFY(page.save(entry.path));
            book.images().append(entry);
        }
        QFile file(book.filePath());
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(labelqt::core::LabelPlusDocument::serialize(book).toUtf8());
        file.close();
        QVERIFY(document.openProject(book.filePath()));
        document.setPage(23);
        window->resize(360, 780);
        QVERIFY(window->setProperty("panel", 0));
        auto* picker = window->findChild<QQuickItem*>("projectPagePicker");
        auto* dialog = window->findChild<QObject*>("projectPages");
        auto* canvas = window->findChild<QQuickItem*>("projectCanvas");
        QVERIFY(picker && dialog && canvas);
        QTest::qWait(120);
        const auto centre = [](QQuickItem* item) { return item->mapToScene(item->boundingRect().center()).toPoint(); };
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(picker));
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto* list = findItem(window->contentItem(), "projectPageList");
        QVERIFY(list && !canvas->isEnabled());
        auto* current = findItem(list, "projectRow23");
        QVERIFY(current);
        QVERIFY(qAbs(centre(current).y() - centre(list).y()) < 30);
        if (!dir.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(dir).filePath("project-pages.png")));
        auto touch = QTest::touchEvent(window, QTest::createTouchDevice(), false);
        for (int direction : {-1, 1}) {
            const auto start = centre(list);
            const auto before = list->property("contentY").toReal();
            touch.press(0, start, window).commit();
            for (int i = 1; i <= 7; ++i) {
                QTest::qWait(25);
                touch.move(0, start + QPoint(0, i * direction * 22), window).commit();
                if (i == 4) {
                    const auto position = list->property("contentY").toReal();
                    QVERIFY(document.save());
                    QTest::qWait(30);
                    QCOMPARE(list->property("contentY").toReal(), position);
                }
            }
            QTest::qWait(170);
            touch.release(0, start + QPoint(0, direction * 154), window).commit();
            QTRY_VERIFY((before - list->property("contentY").toReal()) * direction > 60);
            QTRY_VERIFY(!list->property("moving").toBool());
            QVERIFY(dialog->property("opened").toBool());
            QCOMPARE(document.pageIndex(), 23);
        }
        window->resize(760, 320);
        QTest::qWait(150);
        auto* target = findItem(list, "projectRow24");
        QVERIFY(target && target->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(target));
        QTRY_COMPARE(document.pageIndex(), 24);
        QTRY_VERIFY(canvas->isEnabled());
    }
};

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    app.setApplicationVersion(QStringLiteral("0.1.0-test"));
    QQuickStyle::setStyle(QStringLiteral("Material"));
    MobileShellTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "MobileShellTests.moc"
