#include "ui/imagereview/ImageReviewWindow.h"
#include "ui/imagereview/ReviewCanvas.h"
#include "ui/widgets/GroupFilterComboBox.h"
#include "ui/widgets/ThemeManager.h"
#ifdef LABELQT_DESKTOP_ARCHIVES
#include "services/transfer/ReviewArchive.h"
#include "services/transfer/TransferSupport.h"
#endif

#include <QCheckBox>
#include <QComboBox>
#include <QGraphicsPixmapItem>
#include <QImageReader>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>

using labelqt::core::Label;
using labelqt::services::ImageReviewPair;

class ImageReviewTests final : public QObject {
    Q_OBJECT
private slots:
    void feedbackRendering()
    {
        using namespace labelqt::services;
        QTemporaryDir directory;
        const auto path = directory.filePath("test.png");
        QImage image(320, 480, QImage::Format_RGB32);
        image.fill(Qt::white);
        image.setText("Description", "private");
        QVERIFY(image.save(path));
        const auto images = ReviewSource::files({path}, std::make_shared<std::atomic_bool>(false));
        QVERIFY(images);
        ImageReviewSession session(directory.path());
        session.setSource(true, *images);
        session.setSource(false, *images);
        session.pair()->setImageSizes(image.size(), image.size(), {320, 480});
        auto* f = session.feedback();
        f->mark();
        f->select({0.2, 0.3, 0.2, 0.4});
        QVERIFY(f->render(0, "Hello", false, true));
        QTRY_VERIFY(!f->busy());
        const auto result = QImage::fromData(f->png());
        QCOMPARE(result.width(), 1300);
        QVERIFY(!result.textKeys().contains("Description"));
        QVERIFY(!session.canUndo());
        QVERIFY(f->render(0, "Changed", false, false));
        f->cancel();
        QTRY_VERIFY(!f->busy());
        QVERIFY(f->png().isEmpty());
        image.fill(Qt::blue);
        QVERIFY(image.save(path));
        f->mark();
        f->select({0.1, 0.2, 0, 0});
        QVERIFY(f->render(0, {}, false, false));
        QTRY_VERIFY(!f->busy());
        QVERIFY(!session.error().isEmpty());
        QVERIFY(f->png().isEmpty());
    }

    void reopenLastComparison()
    {
        QTemporaryDir directory;
        QStringList paths;
        QImage page(400, 800, QImage::Format_RGB32);
        page.fill(Qt::white);
        for (const auto* name : {"1.png", "2.png"}) {
            paths.append(directory.filePath(name));
            QVERIFY(page.save(paths.last()));
        }
        QPointF center;
        qreal scale{};
        {
            ImageReviewWindow window({}, nullptr, directory.path());
            window.begin({}, -1);
            window.show();
            window.openImages(true, paths);
            window.openImages(false, paths);
            auto* next = window.findChild<QToolButton*>("reviewNextPage");
            auto* split = window.findChild<QToolButton*>("reviewSplit");
            auto* swap = window.findChild<QToolButton*>("reviewSwitch");
            auto* linked = window.findChild<QToolButton*>("reviewLink");
            auto* a = window.findChild<ImageCanvas*>("reviewOriginal");
            QVERIFY(next && split && swap && linked && a);
            QTRY_VERIFY(linked->isEnabled() && next->isEnabled());
            next->click();
            QTRY_VERIFY(linked->isEnabled());
            split->click();
            swap->click();
            QTRY_VERIFY(a->isVisible());
            QCoreApplication::processEvents();
            const auto anchor = a->viewport()->rect().center() + QPoint(-60, 120);
            QWheelEvent wheel(anchor, a->viewport()->mapToGlobal(anchor), {}, {0, 360}, Qt::NoButton, Qt::NoModifier,
                              Qt::NoScrollPhase, false);
            QApplication::sendEvent(a->viewport(), &wheel);
            center = a->normalizedViewCenter();
            scale = a->transform().m11();
            QVERIFY(window.close());
        }
        ImageReviewWindow window({}, nullptr, directory.path());
        window.begin({}, -1);
        window.show();
        auto* list = window.findChild<QListView*>("reviewPages");
        auto* a = window.findChild<ImageCanvas*>("reviewOriginal");
        auto* b = window.findChild<ImageCanvas*>("reviewResult");
        QVERIFY(list && a && b);
        QTRY_COMPARE(list->currentIndex().row(), 1);
        QTRY_VERIFY(a->isVisible() && !b->isVisible());
        QTRY_COMPARE(a->transform().m11(), scale);
        QTRY_VERIFY(QLineF(a->normalizedViewCenter(), center).length() < 0.005);
    }

    void sidebarAndTheme()
    {
        QTemporaryDir directory;
        const auto oldStyle = qApp->styleSheet();
        const auto restore = qScopeGuard([&] { qApp->setStyleSheet(oldStyle); });
        QVERIFY(labelqt::ui::applyApplicationTheme("breezeDark"));
        ImageReviewWindow window({});
        window.resize(980, 660);
        window.show();
        QStringList names;
        QImage page(400, 600, QImage::Format_RGB32);
        page.fill(Qt::white);
        for (int i = 0; i < 10; ++i) {
            names.append(directory.filePath(QStringLiteral("%1.png").arg(i + 1, 3, 10, QLatin1Char('0'))));
            QVERIFY(page.save(names.last()));
        }
        window.openImages(true, names);
        names.removeAt(3);
        window.openImages(false, names);
        auto* list = window.findChild<QListView*>("reviewPages");
        auto* next = window.findChild<QToolButton*>("reviewNextPage");
        auto* correct = window.findChild<QPushButton*>("reviewCorrect");
        QVERIFY(list && next && correct);
        QTRY_VERIFY(correct->isEnabled());
        QCOMPARE(list->model()->rowCount(), 10);
        list->setCurrentIndex(list->model()->index(2, 0));
        next->click();
        QCOMPARE(list->currentIndex().row(), 3);
        QVERIFY(!list->currentIndex().data(labelqt::services::ReviewPageList::Paired).toBool());
        next->click();
        QCOMPARE(list->currentIndex().row(), 4);
        const auto dir = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QVERIFY(QDir().mkpath(dir));
            QTest::qWait(150);
            QVERIFY(window.grab().save(QDir(dir).filePath("review-dark.png")));
        }
    }

#ifdef LABELQT_DESKTOP_ARCHIVES
    void archiveSourcesAndLabelSelection()
    {
        using namespace labelqt::services;
        QTemporaryDir directory;
        const auto root = directory.path();
        const auto archive = directory.filePath("book.cbz");
        QImage image(80, 120, QImage::Format_RGB32);
        image.fill(Qt::white);
        QVERIFY(image.save(directory.filePath("p.png")));
        const QByteArray text(
            "1,0\n-\ng\n-\n>>>>>>>>[p.png]<<<<<<<<\n----------------[1]----------------[0.4,0.5,1]\n");
        transfer::writeFile(directory.filePath("original.txt"), text + "first");
        transfer::writeFile(directory.filePath("revision.txt"), text + "second");
        transfer::writeZip(root, {"p.png", "original.txt", "revision.txt"}, archive, {});
        const auto stop = std::make_shared<std::atomic_bool>(false);
        auto source = ReviewArchive::open(archive, stop, true);
        QVERIFY2(source, qPrintable(source ? QString{} : source.error()));
        QCOMPARE(source->layers.size(), 2);
        auto folder = ReviewSource::directory(root, stop);
        QVERIFY(folder);
        QCOMPARE(folder->names(), source->names());
        QCOMPARE(folder->pages.first().digest, source->pages.first().digest);
        const auto extracted = source->pages.first().path;
        QVERIFY(QFileInfo::exists(extracted));
        QVERIFY(!QFileInfo::exists(QFileInfo(extracted).absolutePath() + "/original.txt"));
        auto lease = source->pages.first().storage;
        source->pages.clear();
        QVERIFY(QFileInfo::exists(extracted));
        lease.reset();
        QVERIFY(!QFileInfo::exists(extracted));
        stop->store(true);
        QVERIFY(!ReviewArchive::open(archive, stop, true));

        ImageReviewWindow window({});
        window.show();
        window.openArchive(true, archive);
        window.openArchive(false, archive);
        auto* selector = window.findChild<QComboBox*>("reviewLabelSource");
        auto* labels = window.findChild<QCheckBox*>("reviewShowLabels");
        auto* next = window.findChild<QToolButton*>("reviewNextLabel");
        auto* pages = window.findChild<QListView*>("reviewPages");
        QVERIFY(selector && labels && next && pages);
        QTRY_VERIFY(selector->isVisible());
        QCOMPARE(selector->count(), 2);
        QCOMPARE(selector->currentIndex(), -1);
        QVERIFY(!labels->isVisible());
        selector->activated(1);
        QTRY_VERIFY(labels->isChecked() && next->isEnabled());
        QCOMPARE(selector->currentText(), "revision.txt");
        QTRY_COMPARE(pages->model()->rowCount(), 1);
        auto* correct = window.findChild<QPushButton*>("reviewCorrect");
        QVERIFY(correct);
        window.openArchive(true, directory.filePath("original.txt"));
        QTRY_VERIFY(correct->isEnabled());
        QCOMPARE(selector->currentText(), "revision.txt");
        QVERIFY(labels->isChecked());
        QVERIFY(QFileInfo::exists(archive));
    }
#endif

    void continuousZoomAndIndependentViews()
    {
        ImageReviewPair pair;
        auto* a = pair.original();
        auto* b = pair.result();
        const QSizeF pane{400, 600};
        pair.setImageSizes({1600, 4800}, {2400, 7200}, pane);
        QVERIFY(pair.linked());
        QCOMPARE(a->center(), QPointF(0.5, 0.25));
        const QPointF offset{30, 60};
        const QPointF anchor{0.575, 0.30};
        for (int i = 0; i < 500; ++i) {
            a->zoomAt(anchor, offset, 2.0, {400, 1200});
            QCOMPARE(b->center(), QPointF(0.5375, 0.275));
            b->zoomAt(anchor, offset, 1.0, {800, 2400});
        }
        QCOMPARE(a->center(), QPointF(0.5, 0.25));
        pair.setImageSizes({1600, 4800}, {2400, 2400}, pane);
        QVERIFY(!pair.linked());
        b->moveTo({0.8, 0.4}, 4);
        QCOMPARE(a->zoom(), 1.0);
        pair.setLinked(true);
        QCOMPARE(a->center(), b->center());
        pair.setImageSizes({1600, 4800}, {}, pane);
        QVERIFY(!pair.ready() && !pair.linked());
        pair.setLinked(true);
        QVERIFY(!pair.linked());
    }

    void filteredReadOnlyProjection()
    {
        ImageReviewPair pair;
        const Label first("text", "a", {0.1, 0.2}), second("other", "b", {0.7, 0.9});
        Label removed("removed", "b", {0.7, 0.9});
        removed.setDeleted(true);
        pair.setLabels({first, removed, second}, {"a", "b"});
        pair.setImageSizes({300, 400}, {600, 800}, {300, 500});
        pair.result()->moveTo({0.2, 0.3}, 3);
        QCOMPARE(pair.count(), 0);
        pair.setShowLabels(true);
        QCOMPARE(pair.count(), 2);
        pair.setFilter({"b"});
        QCOMPARE(pair.count(), 1);
        pair.select(second.id().toString());
        QCOMPARE(pair.sourceIndex(), 2);
        QCOMPARE(pair.selectedText(), second.text());
        QCOMPARE(pair.original()->center(), QPointF(0.2, 0.3));
        pair.locate(0);
        QCOMPARE(pair.result()->center(), second.position());
        QCOMPARE(pair.result()->zoom(), 3.0);
        pair.locate(0, {300, 500});
        QCOMPARE(pair.original()->center(), QPointF(0.7, 1.0 - 250.0 / 1200.0));
        QCOMPARE(pair.result()->center(), pair.original()->center());
        pair.fitWidth({300, 300});
        pair.locate(0, {300, 300});
        QCOMPARE(pair.original()->center(), QPointF(0.5, 0.625));
        QCOMPARE(pair.result()->zoom(), 1.0);
        pair.setShowLabels(false);
        QCOMPARE(pair.row(), -1);
        QVERIFY(pair.selectedKey().isEmpty());
        pair.setShowLabels(true);
        QCOMPARE(pair.count(), 1);
        pair.setLabels({}, {});
        QCOMPARE(pair.count(), 0);
        QVERIFY(!pair.showLabels());
    }

    void keyboardPanAndReviewActions()
    {
        QTemporaryDir directory;
        QStringList paths;
        QImage page(400, 900, QImage::Format_RGB32);
        page.fill(Qt::white);
        for (const auto* name : {"1.png", "2.png"}) {
            paths.append(directory.filePath(name));
            QVERIFY(page.save(paths.last()));
        }
        ImageReviewWindow window({}, nullptr, directory.path());
        window.show();
        window.openImages(true, paths);
        window.openImages(false, paths);
        auto* a = window.findChild<ReviewCanvas*>("reviewOriginal");
        auto* b = window.findChild<ReviewCanvas*>("reviewResult");
        auto* linked = window.findChild<QToolButton*>("reviewLink");
        auto* mark = window.findChild<QToolButton*>("reviewMark");
        auto* list = window.findChild<QListView*>("reviewPages");
        auto* note = window.findChild<QPlainTextEdit*>("reviewNote");
        QVERIFY(a && b && linked && mark && list && note);
        QTRY_VERIFY(linked->isChecked() && mark->isEnabled());
        a->setFocus();
        QTRY_VERIFY(a->hasFocus());
        const auto start = a->normalizedViewCenter();
        QTest::keyClick(a, Qt::Key_Down);
        QVERIFY(a->normalizedViewCenter().y() > start.y());
        QVERIFY(QLineF(a->normalizedViewCenter(), b->normalizedViewCenter()).length() < 0.005);
        b->setFocus();
        QTest::keyClick(b, Qt::Key_Right);
        QVERIFY(b->normalizedViewCenter().x() > start.x());
        QVERIFY(QLineF(a->normalizedViewCenter(), b->normalizedViewCenter()).length() < 0.005);
        linked->click();
        const auto frozen = b->normalizedViewCenter();
        a->setFocus();
        QTest::keyClick(a, Qt::Key_Up);
        QVERIFY(a->normalizedViewCenter().y() < frozen.y());
        QCOMPARE(b->normalizedViewCenter(), frozen);
        QTest::keyClick(a, Qt::Key_M);
        QVERIFY(mark->isChecked());
        QTest::mouseClick(b->viewport(), Qt::LeftButton, Qt::NoModifier, b->viewport()->rect().center());
        QTRY_VERIFY(note->hasFocus());
        QTest::keyClicks(note, "m");
        QTest::keyClick(note, Qt::Key_PageDown);
        QCOMPARE(note->toPlainText(), "m");
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(note, Qt::Key_Escape);
        QTRY_VERIFY(!note->isVisible());
        b->setFocus();
        QTest::keyClick(b, Qt::Key_PageDown);
        QCOMPARE(list->currentIndex().row(), 1);
        QTest::keyClick(b, Qt::Key_PageUp);
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(b, Qt::Key_PageUp);
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(b, Qt::Key_PageDown);
        QCOMPARE(list->currentIndex().row(), 1);
        QTRY_VERIFY(mark->isEnabled());
        auto values = labelqt::core::AppPreferences{}.values();
        values.imageReviewMarkShortcut = QKeySequence("Ctrl+J");
        values.imageReviewNextPageShortcut = QKeySequence("N");
        values.imageReviewPreviousPageShortcut = QKeySequence("P");
        window.applyShortcuts(labelqt::core::AppPreferences::fromValues(values));
        QTest::keyClick(b, Qt::Key_M);
        QVERIFY(!mark->isChecked());
        QTest::keyClick(b, Qt::Key_J, Qt::ControlModifier);
        QVERIFY(mark->isChecked());
        QTest::keyClick(b, Qt::Key_J, Qt::ControlModifier);
        QVERIFY(!mark->isChecked());
        QTest::keyClick(b, Qt::Key_PageUp);
        QCOMPARE(list->currentIndex().row(), 1);
        QTest::keyClick(b, Qt::Key_P);
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(b, Qt::Key_PageDown);
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(b, Qt::Key_N);
        QCOMPARE(list->currentIndex().row(), 1);
    }

    void deactivationCancelsIssueRegion()
    {
        QTemporaryDir directory;
        auto path = directory.filePath("one.png");
        QImage page(400, 800, QImage::Format_RGB32);
        page.fill(Qt::white);
        QVERIFY(page.save(path));
        ImageReviewWindow w({}, nullptr, directory.path());
        w.show();
        w.openImages(true, {path});
        w.openImages(false, {path});
        auto* c = w.findChild<ReviewCanvas*>("reviewResult");
        auto* mark = w.findChild<QToolButton*>("reviewMark");
        QVERIFY(c && mark);
        QTRY_VERIFY(mark->isEnabled());
        mark->click();
        QSignalSpy sel(c, &ReviewCanvas::selected);
        auto* v = c->viewport();
        auto p = v->rect().center();
        QTest::mousePress(v, Qt::LeftButton, Qt::NoModifier, p);
        QTest::mouseMove(v, p + QPoint(18, 18));
        QEvent event(QEvent::WindowDeactivate);
        QApplication::sendEvent(&w, &event);
        QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, p + QPoint(118, 118));
        QCOMPARE(sel.size(), 0);
        QTest::mouseClick(v, Qt::LeftButton, Qt::NoModifier, p);
        QCOMPARE(sel.size(), 1);
    }
    void dragWhileComparing_data()
    {
        QTest::addColumn<Qt::MouseButton>("button");
        QTest::addColumn<bool>("redirect");
        QTest::newRow("left-redirect") << Qt::LeftButton << true;
        QTest::newRow("middle-redirect") << Qt::MiddleButton << true;
        QTest::newRow("left-grab") << Qt::LeftButton << false;
        QTest::newRow("middle-grab") << Qt::MiddleButton << false;
    }

    void dragWhileComparing()
    {
        QFETCH(Qt::MouseButton, button);
        QFETCH(bool, redirect);
        QTemporaryDir directory;
        const auto path = directory.filePath("page.png");
        QImage page(400, 800, QImage::Format_RGB32);
        page.fill(Qt::white);
        QVERIFY(page.save(path));
        ImageReviewWindow window({}, nullptr, directory.path());
        window.show();
        window.openImages(true, {path});
        window.openImages(false, {path});
        auto* a = window.findChild<ReviewCanvas*>("reviewOriginal");
        auto* b = window.findChild<ReviewCanvas*>("reviewResult");
        auto* split = window.findChild<QToolButton*>("reviewSplit");
        auto* link = window.findChild<QToolButton*>("reviewLink");
        QVERIFY(a && b && split && link);
        QTRY_VERIFY(link->isChecked());
        split->click();
        QTRY_VERIFY(b->isVisible() && !a->isVisible());
        QCoreApplication::processEvents();
        const auto start = b->viewport()->rect().center();
        const auto anchor = b->mapToScene(start);
        auto pointer = b->viewport()->mapToGlobal(start);
        // Hiding the pressed widget can redirect moves and the release to the other viewport.
        auto send = [&](ReviewCanvas* canvas, QEvent::Type type, Qt::MouseButtons held) {
            auto* target = canvas->viewport();
            QMouseEvent event(type, target->mapFromGlobal(pointer), pointer,
                              type == QEvent::MouseMove ? Qt::NoButton : button, held, Qt::NoModifier);
            QApplication::sendEvent(target, &event);
        };
        send(b, QEvent::MouseButtonPress, button);
        for (int step = 0; step < 8; ++step) {
            auto* visible = step % 2 ? a : b;
            QVERIFY(visible->isVisible());
            pointer += QPoint(-13, -9);
            send(redirect ? visible : b, QEvent::MouseMove, button);
            const auto mapped = visible->viewport()->mapToGlobal(visible->mapFromScene(anchor));
            QVERIFY2((mapped - pointer).manhattanLength() <= 2, "The grabbed image point left the cursor");
            if (step == 7)
                break;
            if (visible == b)
                QTest::keyPress(&window, Qt::Key_Space);
            else
                QTest::keyRelease(&window, Qt::Key_Space);
            QCoreApplication::processEvents();
        }
        send(redirect ? a : b, QEvent::MouseButtonRelease, Qt::NoButton);
        QTest::keyRelease(&window, Qt::Key_Space);
        QCoreApplication::processEvents();
        const auto end = b->normalizedViewCenter();
        pointer += QPoint(100, 50);
        send(b, QEvent::MouseMove, Qt::NoButton);
        QCOMPARE(b->normalizedViewCenter(), end);

        // Independent views keep their own centres, even under the original mouse grab.
        link->click();
        send(b, QEvent::MouseButtonPress, button);
        QTest::keyPress(&window, Qt::Key_Space);
        QCoreApplication::processEvents();
        const auto previous = a->normalizedViewCenter();
        pointer += QPoint(30, 20);
        send(redirect ? a : b, QEvent::MouseMove, button);
        QVERIFY(a->normalizedViewCenter() != previous);
        QTest::keyRelease(&window, Qt::Key_Space);
        QCoreApplication::processEvents();
        send(b, QEvent::MouseButtonRelease, Qt::NoButton);
        QCOMPARE(b->normalizedViewCenter(), end);
    }

    void singlePaneComparison()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath("page.png");
        QImage page(400, 800, QImage::Format_RGB32);
        page.fill(Qt::white);
        QVERIFY(page.save(path));
        ImageReviewWindow window({});
        window.show();
        window.openImages(true, {path});
        window.openImages(false, {path});
        auto* a = window.findChild<ImageCanvas*>("reviewOriginal");
        auto* b = window.findChild<ImageCanvas*>("reviewResult");
        auto* split = window.findChild<QToolButton*>("reviewSplit");
        auto* hold = window.findChild<QToolButton*>("reviewHold");
        auto* swap = window.findChild<QToolButton*>("reviewSwitch");
        QVERIFY(a && b && split && hold && swap);
        QTRY_VERIFY(split->isEnabled() && hold->isEnabled());
        QTest::mouseClick(split, Qt::LeftButton);
        QTRY_VERIFY(!a->isVisible() && b->isVisible());
        b->setFocus();
        QTRY_VERIFY(b->hasFocus());
        QTest::keyPress(b, Qt::Key_Space);
        QVERIFY(a->isVisible() && !b->isVisible());
        QTest::keyRelease(QApplication::focusWidget(), Qt::Key_Space);
        QVERIFY(!a->isVisible() && b->isVisible());

        // Opening a menu can redirect key release away from the review window.
        swap->setFocus();
        QTRY_VERIFY(swap->hasFocus());
        QTest::keyPress(swap, Qt::Key_Space);
        QVERIFY(a->isVisible());
        QMenu menu(&window);
        menu.addAction("item");
        menu.popup(swap->mapToGlobal(QPoint{}));
        QTRY_VERIFY(menu.isVisible());
        QTest::keyRelease(&menu, Qt::Key_Space);
        menu.hide();
        QVERIFY(!a->isVisible() && b->isVisible());

        const auto defaultText = hold->text();
        QTest::mouseClick(swap, Qt::LeftButton);
        QVERIFY(a->isVisible() && !b->isVisible());
        QVERIFY(hold->text() != defaultText);
        QTest::mousePress(hold, Qt::LeftButton);
        QVERIFY(!a->isVisible() && b->isVisible());
        QTest::keyPress(&window, Qt::Key_Space);
        QTest::mouseRelease(hold, Qt::LeftButton);
        QVERIFY(!a->isVisible() && b->isVisible());
        QKeyEvent repeat(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier, {}, true);
        QApplication::sendEvent(&window, &repeat);
        QVERIFY(!a->isVisible() && b->isVisible());
        QTest::keyRelease(&window, Qt::Key_Space);
        QVERIFY(a->isVisible() && !b->isVisible());

        auto bindings = labelqt::core::AppPreferences{}.values();
        bindings.imageReviewHoldShortcut = QKeySequence("Ctrl+J");
        window.applyShortcuts(labelqt::core::AppPreferences::fromValues(bindings));
        QTest::keyPress(&window, Qt::Key_Space);
        QVERIFY(a->isVisible());
        QTest::keyRelease(&window, Qt::Key_Space);
        QTest::keyPress(&window, Qt::Key_J, Qt::ControlModifier);
        QVERIFY(b->isVisible());
        QTest::keyRelease(&window, Qt::Key_Control);
        QTest::keyRelease(&window, Qt::Key_J);
        QVERIFY(a->isVisible());
        QTest::keyPress(&window, Qt::Key_J, Qt::ControlModifier);
        QVERIFY(b->isVisible());
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(&window, &deactivate);
        QVERIFY(a->isVisible() && !b->isVisible());
        QTest::keyRelease(&window, Qt::Key_J, Qt::ControlModifier);
        split->click();
        QVERIFY(a->isVisible() && b->isVisible() && !swap->isVisible());
        QTest::keyPress(&window, Qt::Key_J, Qt::ControlModifier);
        split->click();
        QVERIFY(a->isVisible() && !b->isVisible());
        QTest::keyRelease(&window, Qt::Key_J, Qt::ControlModifier);
        bindings.imageReviewHoldShortcut = {};
        window.applyShortcuts(labelqt::core::AppPreferences::fromValues(bindings));
        QTest::keyPress(&window, Qt::Key_Space);
        QVERIFY(a->isVisible() && !b->isVisible());
        QTest::keyRelease(&window, Qt::Key_Space);
    }

    void desktopCanvasAndSourceReplacement()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        labelqt::core::ImageEntry page;
        page.path = directory.filePath("original.png");
        page.labels.append(Label("translation", "a", {0.4, 0.3}));
        const auto result = directory.filePath("result.png");
        QImage grid(600, 900, QImage::Format_RGB32);
        grid.fill(Qt::white);
        QPainter painter(&grid);
        painter.drawRect(20, 20, 560, 860);
        painter.drawLine(0, 450, 600, 450);
        painter.end();
        QVERIFY(grid.save(page.path));
        QVERIFY(grid.scaled(1200, 1800).save(result));
        ImageReviewWindow window({});
        labelqt::core::Project project;
        project.images().append(page);
        project.setGroups({"a", "b"});
        window.setProject(project, 0);
        window.show();
        window.openImages(false, {page.path});
        window.openImages(false, {result});
        auto* a = window.findChild<ImageCanvas*>("reviewOriginal");
        auto* b = window.findChild<ImageCanvas*>("reviewResult");
        auto* toggle = window.findChild<QCheckBox*>("reviewShowLabels");
        auto* next = window.findChild<QToolButton*>("reviewNextLabel");
        auto* filter = window.findChild<GroupFilterComboBox*>();
        QVERIFY(a && b && toggle && next && filter);
        QVERIFY(a->isReadOnly() && b->isReadOnly());
        const auto pixmap = [](ImageCanvas* canvas) {
            for (auto* item : canvas->scene()->items())
                if (auto* image = qgraphicsitem_cast<QGraphicsPixmapItem*>(item))
                    return image->pixmap();
            return QPixmap{};
        };
        QTRY_COMPARE(pixmap(a).width(), 600);
        QTRY_COMPARE(pixmap(b).width(), 1200);
        auto* correct = window.findChild<QPushButton*>("reviewCorrect");
        QVERIFY(correct && correct->isEnabled());
        bool opened = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            if (auto* picker = dialog->findChild<QComboBox*>()) {
                opened = true;
                picker->setCurrentIndex(0);
                picker->setCurrentIndex(1);
            }
            dialog->reject();
        });
        correct->click();
        QVERIFY(opened);
        auto* list = window.findChild<QListView*>("reviewPages");
        auto* collapse = window.findChild<QToolButton*>("reviewTogglePages");
        auto* split = window.findChild<QToolButton*>("reviewSplit");
        auto* hold = window.findChild<QToolButton*>("reviewHold");
        auto* open = window.findChild<QToolButton*>("reviewChooseOriginal");
        QVERIFY(list && collapse && split && hold && open && open->menu());
        if (QImageReader::supportedImageFormats().contains("svg"))
            QVERIFY(!split->icon().isNull());
        QCOMPARE(list->currentIndex().row(), 0);
        const auto key = pixmap(a).cacheKey();
        const int half = b->width();
        collapse->click();
        QTRY_VERIFY(!list->isVisible() && b->width() > half);
        split->click();
        QTRY_VERIFY(!a->isVisible() && b->isVisible() && hold->isVisible());
        QTest::mousePress(hold, Qt::LeftButton);
        QTRY_VERIFY(a->isVisible() && !b->isVisible());
        QTest::mouseRelease(hold, Qt::LeftButton);
        QTRY_VERIFY(!a->isVisible() && b->isVisible());
        split->click();
        collapse->click();
        QTRY_VERIFY(list->isVisible() && a->isVisible() && b->isVisible() && !hold->isVisible());
        QTRY_COMPARE(b->width(), half);
        QCOMPARE(pixmap(a).cacheKey(), key);
        const auto size = a->scene()->items().size();
        const auto center = a->normalizedViewCenter();
        toggle->click();
        QTRY_VERIFY(a->scene()->items().size() > size);
        QCOMPARE(b->scene()->items().size(), size);
        QCOMPARE(a->normalizedViewCenter(), center);
        QCOMPARE(pixmap(a).cacheKey(), key);
        filter->setSelectedGroups({"b"});
        QCOMPARE(a->scene()->items().size(), size);
        QVERIFY(!next->isEnabled());
        filter->setSelectedGroups({"a"});
        QVERIFY(next->isEnabled());
        next->click();
        const auto pane = a->viewport()->size();
        const QPointF target(0.5, std::clamp(pane.height() / (3.0 * pane.width()), 0.3, 0.5));
        QVERIFY(QLineF(a->normalizedViewCenter(), target).length() < 0.005);
        QVERIFY(QLineF(b->normalizedViewCenter(), target).length() < 0.005);
        const auto dir = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QVERIFY(QDir().mkpath(dir));
            QVERIFY(window.grab().save(QDir(dir).filePath("review-desktop.png")));
        }
        const auto middle = a->viewport()->rect().center();
        QSignalSpy edited(a, &ImageCanvas::labelTextEditRequested);
        QSignalSpy removed(a, &ImageCanvas::labelDeleteRequested);
        QTest::mouseDClick(a->viewport(), Qt::LeftButton, Qt::NoModifier, middle);
        QTest::mouseClick(a->viewport(), Qt::RightButton, Qt::NoModifier, middle);
        QVERIFY(edited.isEmpty() && removed.isEmpty());
        toggle->click();
        QCOMPARE(a->scene()->items().size(), size);
        QCOMPARE(pixmap(a).cacheKey(), key);
        const auto zoom = b->transform().m11();
        const auto anchor = middle + QPoint(40, -30);
        const auto before = a->mapToScene(anchor);
        QWheelEvent wheel(anchor, a->viewport()->mapToGlobal(anchor), {}, {0, 120}, Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(a->viewport(), &wheel);
        QVERIFY(b->transform().m11() > zoom);
        QVERIFY(QLineF(a->mapToScene(anchor), before).length() < 3);
        const auto oldCenter = a->normalizedViewCenter();
        QTest::mousePress(a->viewport(), Qt::LeftButton, Qt::NoModifier, middle);
        QTest::mouseMove(a->viewport(), middle + QPoint(-50, 25));
        QTest::mouseRelease(a->viewport(), Qt::LeftButton, Qt::NoModifier, middle + QPoint(-50, 25));
        QVERIFY(QLineF(oldCenter, a->normalizedViewCenter()).length() > 0.02);
        QVERIFY(QLineF(a->normalizedViewCenter(), b->normalizedViewCenter()).length() < 0.005);
        window.openImages(false, {directory.filePath("missing.png")});
        QTRY_VERIFY(pixmap(b).isNull());
        window.openImages(true, {result});
        QTRY_COMPARE(pixmap(a).width(), 1200);
        QVERIFY(!toggle->isVisible());
        QCOMPARE(a->scene()->items().size(), size);
    }
};

QTEST_MAIN(ImageReviewTests)
#include "ImageReviewTests.moc"
