#include "DesktopTestTheme.h"
#include "core/AppPreferences.h"
#include "core/LabelPlusDocument.h"
#include "services/io/ProjectFileTransaction.h"
#include "services/project/SessionStateStore.h"
#include "ui/EditorStateController.h"
#include "ui/MainWindow.h"
#include "ui/MainWindowShortcutController.h"
#include "ui/WorkspaceShell.h"
#include "ui/automation/AutomationReviewPanel.h"
#include "ui/canvas/CanvasBottomBar.h"
#include "ui/canvas/CanvasLabelItems.h"
#include "ui/canvas/ImagePageViewController.h"
#include "ui/imagereview/ImageReviewWindow.h"
#include "ui/labeltable/LabelEditDelegates.h"
#include "ui/labeltable/LabelSelectionController.h"
#include "ui/labeltable/LabelTableView.h"
#include "ui/labeltable/ViewportFittedTableColumns.h"
#include "ui/preferences/PreferenceDialog.h"
#include "ui/project/PageSelectorComboBox.h"
#include "ui/proofread/ProofreadChangeTableModel.h"
#include "ui/proofread/ProofreadingController.h"
#include "ui/proofread/ReviewStatusDelegate.h"
#include "ui/search/ProjectSearchPanel.h"
#include "ui/search/ProjectTextSearchModel.h"
#include "ui/widgets/GroupFilterComboBox.h"
#include "ui/widgets/LicenseDialog.h"
#include "ui/widgets/OperationMessageLabel.h"
#include "ui/widgets/SpecialSymbolController.h"
#include <QAbstractItemModelTester>
#include <QAction>
#include <QCheckBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QHeaderView>
#include <QImage>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSemaphore>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QStyleOptionViewItem>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>
#include <QThreadPool>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>
#include <QWidget>

#include <memory>

class UiInteractionTests : public QObject {
    Q_OBJECT
    QTemporaryDir m_settings;

    static bool hasMarkers(const ImageCanvas* canvas)
    {
        for (auto* item : canvas->scene()->items())
            if (dynamic_cast<CanvasLabelMarkerItem*>(item))
                return true;
        return false;
    }

    static QString createProject(const QTemporaryDir& dir)
    {
        labelqt::core::Project project;
        project.setGroups({"A", "B"});
        for (int page = 0; page < 2; ++page) {
            const QString name = QStringLiteral("%1.png").arg(page);
            QImage image(100, 100, QImage::Format_RGB32);
            image.fill(Qt::white);
            if (!image.save(dir.filePath(name)))
                return {};
            project.images().append({name,
                                     dir.filePath(name),
                                     {labelqt::core::Label(QStringLiteral("page-%1").arg(page), "A", {0.5, 0.5})}});
        }
        const QString path = dir.filePath("project.txt");
        labelqt::core::LabelPlusDocument::saveToFile(project, path);
        return path;
    }

    static bool acceptFileName(QFileDialog* picker, const QString& path)
    {
        // A visible QFileDialog can ignore selectFile while its filename editor has focus.
        auto* name = picker->findChild<QLineEdit*>("fileNameEdit");
        if (!name)
            return false;
        name->setText(path);
        static_cast<QDialog*>(picker)->accept();
        return picker->result() == QDialog::Accepted;
    }

    static QPlainTextEdit* editFirstRow(MainWindow& window)
    {
        auto* table = window.findChild<LabelTableView*>();
        if (!table)
            return nullptr;
        const auto index = table->model()->index(0, LabelTableModel::TextColumn);
        table->setCurrentIndex(index);
        table->edit(index);
        return table->findChild<QPlainTextEdit*>();
    }

    static QAction* actionForShortcut(MainWindow& window, QKeySequence::StandardKey key)
    {
        const auto shortcut =
            key == QKeySequence::Redo ? labelqt::core::AppPreferences{}.redoShortcut() : QKeySequence(key);
        for (auto* action : window.findChildren<QAction*>())
            if (action->shortcut() == shortcut)
                return action;
        return nullptr;
    }

private slots:
    void initTestCase()
    {
        desktoptest::initializeTheme();
        QVERIFY(m_settings.isValid());
        QCoreApplication::setOrganizationName("LabelQtUiTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    }

    void init()
    {
        QSettings().clear();
    }

    void searchNavigatesOncePerGesture()
    {
        QTemporaryDir dir;
        const auto project = labelqt::core::LabelPlusDocument::loadFromFile(createProject(dir));
        QWidget owner;
        int jumps = 0;
        ProjectSearchPanel panel({[&]() -> const labelqt::core::Project& { return project; },
                                  [] { return 0; },
                                  [] { return false; },
                                  [] {},
                                  [&](const auto&) { ++jumps; },
                                  [] {},
                                  {}},
                                 &owner);
        panel.findAction()->trigger();
        panel.findChild<QPlainTextEdit*>()->setPlainText("page-");
        auto* table = panel.findChild<QTableView*>();
        QTRY_COMPARE(table->model()->rowCount(), 2);
        const auto match = table->model()->index(0, ProjectTextSearchModel::MatchColumn);
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, table->visualRect(match).center());
        QCOMPARE(jumps, 1);
        table->setFocus();
        QTRY_VERIFY(table->hasFocus());
        QTest::keyClick(table, Qt::Key_Return);
        QCOMPARE(jumps, 2);
    }

    void automationSelectionDoesNotLocate()
    {
        AutomationReviewPanel panel(nullptr);
        labelqt::services::AutomationReview review;
        review.rows.resize(1);
        review.rows.first().candidate.emplace();
        review.candidateCount = 1;
        panel.present("test", std::move(review));
        auto* table = panel.findChild<QTableView*>();
        QSignalSpy locate(&panel, &AutomationReviewPanel::locateRequested);
        table->setFocus();
        QTRY_VERIFY(table->hasFocus());
        const auto index = table->model()->index(0, 0);
        const auto point = table->visualRect(index).center();
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, point);
        const auto checked = index.data(Qt::CheckStateRole);
        QTest::keyClick(table, Qt::Key_Space);
        QVERIFY(index.data(Qt::CheckStateRole) != checked);
        QCOMPARE(locate.count(), 0);
        QTest::keyClick(table, Qt::Key_Return);
        QCOMPARE(locate.count(), 1);
        QTest::mouseDClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(locate.count(), 2);
    }

    void openSourceLicensesAreAvailableOffline()
    {
        MainWindow window;
        auto* action = window.findChild<QAction*>("openLicensesAction");
        QVERIFY(action);
        action->trigger();
        auto* dialog = window.findChild<labelqt::ui::LicenseDialog*>();
        QVERIFY(dialog && dialog->isVisible());
        auto* list = dialog->findChild<QListWidget*>();
        auto* text = dialog->findChild<QPlainTextEdit*>();
        QVERIFY(list && text && text->isReadOnly());
        QVERIFY(text->toPlainText().contains("The Qt Company"));
        for (int row = 0; row < list->count(); ++row) {
            list->setCurrentRow(row);
            QFile file(list->currentItem()->data(Qt::UserRole).toString());
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto body = QString::fromUtf8(file.readAll()).replace("\r\n", "\n");
            QVERIFY(!body.isEmpty());
            QCOMPARE(text->toPlainText(), body);
        }
        const auto all = labelqt::ui::LicenseDialog::licenseText();
        QVERIFY(all.contains("GNU LESSER GENERAL PUBLIC LICENSE"));
        QVERIFY(all.contains("GNU GENERAL PUBLIC LICENSE"));
        QTest::keyClick(dialog, Qt::Key_Escape);
        QTRY_VERIFY(!window.findChild<labelqt::ui::LicenseDialog*>());
    }

    void missingRecentProject_data()
    {
        QTest::addColumn<QString>("choice");
        for (const char* choice : {"cancel", "remove", "locate"})
            QTest::newRow(choice) << QString::fromLatin1(choice);
    }

    void missingRecentProject()
    {
        QFETCH(QString, choice);
        QTemporaryDir directory;
        const auto missing = directory.filePath("missing.txt");
        const auto replacement = createProject(directory);
        const labelqt::services::SessionStateStore store;
        store.addRecentProjectPath(missing);
        MainWindow window;
        window.show();
        QVERIFY(!window.openMostRecentProject());
        QCOMPARE(store.mostRecentProjectPath(), missing);
        auto* shell = window.findChild<WorkspaceShell*>();
        QVERIFY(shell);
        QTimer responder;
        QElapsedTimer elapsed;
        elapsed.start();
        bool answered = false;
        connect(&responder, &QTimer::timeout, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            if (elapsed.hasExpired(3000)) {
                responder.stop();
                dialog->reject();
                return;
            }
            if (auto* box = qobject_cast<QMessageBox*>(dialog)) {
                const auto role = choice == "locate"   ? QMessageBox::AcceptRole
                                  : choice == "remove" ? QMessageBox::DestructiveRole
                                                       : QMessageBox::RejectRole;
                for (auto* button : box->buttons()) {
                    if (box->buttonRole(button) == role) {
                        answered = choice != "locate";
                        button->click();
                        return;
                    }
                }
            }
            else if (auto* picker = qobject_cast<QFileDialog*>(dialog)) {
                answered = acceptFileName(picker, replacement);
            }
        });
        responder.start(10);
        emit shell->openRecent(missing);
        QTRY_VERIFY(answered);
        QCOMPARE(store.mostRecentProjectPath(), choice == "locate"   ? replacement
                                                : choice == "cancel" ? missing
                                                                     : QString());
        QCOMPARE(shell->currentIndex(), choice == "locate" ? 1 : 0);
    }

    void newProjectFitsIndependentlyOfPreviousZoom()
    {
        QTemporaryDir first, second;
        const auto firstFile = createProject(first);
        const auto secondFile = createProject(second);
        QImage large(1400, 2100, QImage::Format_RGB32);
        large.fill(Qt::white);
        QVERIFY(large.save(second.filePath("0.png")));
        MainWindow window;
        window.show();
        auto* bar = window.findChild<CanvasBottomBar*>();
        auto* canvas = window.findChild<ImageCanvas*>();
        QVERIFY(bar && canvas);
        QVERIFY(window.openProjectFile(firstFile));
        QTRY_VERIFY(canvas->scene()->items().size() > 1);
        bar->zoomSlider()->setValue(175);
        QCOMPARE(canvas->zoomPercent(), 175);
        QVERIFY(window.openProjectFile(secondFile));
        QTRY_VERIFY(canvas->scene()->items().size() > 1);
        QTRY_VERIFY(canvas->zoomPercent() < 100);
        QCOMPARE(bar->zoomSlider()->value(), qRound(canvas->transform().m11() * 100));
        const int initial = canvas->zoomPercent();
        window.resize(1150, 600);
        QTRY_VERIFY(canvas->zoomPercent() < initial);
        QCOMPARE(bar->zoomSlider()->value(), canvas->zoomPercent());
    }

    void tableWidthsFollowVisibleNeighbors()
    {
        QStandardItemModel model(1, 4);
        QTableView table;
        table.setModel(&model);
        table.setColumnHidden(3, true);
        ViewportFittedTableColumns columns(
            &table, {{0, 340, 160, true}, {1, 300, 160, true}, {2, 300, 100, true}, {3, 80, 60, false}});
        auto* header = table.horizontalHeader();
        connect(header, &QHeaderView::sectionResized, &columns,
                &ViewportFittedTableColumns::rebalanceFromSectionResize);
        table.resize(660, 200);
        table.show();
        QVERIFY(QTest::qWaitForWindowExposed(&table));
        columns.fitToViewport();
        QCOMPARE(header->length(), table.viewport()->width());
        QCOMPARE(columns.visibleWidths({0, 0, 0, 95}).at(3), 95);
        columns.setColumnVisible(3, true);
        columns.setColumnVisible(1, false);
        QCOMPARE(header->length(), table.viewport()->width());
        const int before = table.columnWidth(2);
        table.setColumnWidth(0, table.columnWidth(0) - 25);
        QCOMPARE(table.columnWidth(2), before + 25);
        columns.setColumnVisible(1, true);
        table.resize(340, 200);
        columns.fitToViewport();
        QCOMPARE(header->length(), table.viewport()->width());
        table.setColumnWidth(1, 210);
        QCOMPARE(header->length(), table.viewport()->width());
    }

    void scriptsPopupSharesCommandsButNotItsAnchor()
    {
        MainWindow window;
        auto* button = window.findChild<QToolButton*>("workspaceScripts");
        QPointer<QAction> refresh = window.findChild<QAction*>("automationRefreshAction");
        QVERIFY(button && refresh);
        auto* menu = qobject_cast<QMenu*>(refresh->parent());
        auto* popup = button->menu();
        QVERIFY(menu && popup && menu != popup);
        emit popup->aboutToShow();
        QCOMPARE(popup->actions(), menu->actions());
        refresh->trigger();
        QTRY_VERIFY(!refresh);
        emit popup->aboutToShow();
        QCOMPARE(popup->actions(), menu->actions());
        QCOMPARE(window.findChildren<QAction*>("automationRefreshAction").size(), 1);
    }

    void compactLabelPreviewPreservesEditorBreaks()
    {
        LabelTextDelegate delegate;
        const QString original = QStringLiteral("one\ntwo");
        QCOMPARE(delegate.displayText(original, QLocale()), "one two");
        QStandardItemModel model(1, 1);
        model.setData(model.index(0, 0), original);
        QTableView table;
        table.setModel(&model);
        table.setItemDelegate(&delegate);
        table.setColumnWidth(0, 300);
        table.resizeRowsToContents();
        const int compact = table.rowHeight(0);
        delegate.setPreserveLineBreaks(true);
        table.resizeRowsToContents();
        QVERIFY(table.rowHeight(0) > compact);
        delegate.setPreserveLineBreaks(false);
        table.resizeRowsToContents();
        QCOMPARE(table.rowHeight(0), compact);
        QPlainTextEdit editor;
        delegate.setEditorData(&editor, model.index(0, 0));
        QCOMPARE(editor.toPlainText(), original);
    }

    void workspaceSwitchesOnlyPresentation()
    {
        QTemporaryDir directory;
        const auto path = createProject(directory);
        auto project = labelqt::core::LabelPlusDocument::loadFromFile(path);
        project.images()[0].labels.append(labelqt::core::Label("second", "B", {0.25, 0.5}));
        labelqt::core::LabelPlusDocument::saveToFile(project, path);
        MainWindow window;
        window.show();
        auto* shell = window.findChild<WorkspaceShell*>();
        auto* review = window.findChild<QAction*>("reviewWorkspace");
        auto* edit = window.findChild<QAction*>("editWorkspace");
        QVERIFY(shell && review && edit);
        QCOMPARE(shell->currentIndex(), 0);
        emit shell->openRecent(path);
        QTRY_COMPARE(shell->currentIndex(), 1);
        auto* bar = window.findChild<CanvasBottomBar*>();
        auto* name = window.findChild<QLabel*>("pageFileName");
        QVERIFY(bar && name);
        QCOMPARE(name->text(), "0.png");
        window.resize(1600, 900);
        QCoreApplication::processEvents();
        QVERIFY(bar->imageComboBox()->width() <= bar->imageComboBox()->sizeHint().width());
        QVERIFY(bar->zoomSlider()->width() <= 150);
        QVERIFY(bar->zoomSlider()->geometry().right() < name->x());
        QVERIFY(name->geometry().right() < bar->previousButton()->x());
        QVERIFY(bar->imageComboBox()->geometry().right() < bar->nextButton()->x());
        auto* search = window.findChild<ProjectSearchPanel*>();
        QVERIFY(search);
        auto* find = search->findAction();
        find->trigger();
        QVERIFY(search->isVisible() && find->isChecked());
        find->trigger();
        QVERIFY(!search->isVisible() && !find->isChecked());
        search->actions().at(1)->trigger();
        QVERIFY(search->isVisible() && find->isChecked());
        auto* query = search->findChild<QPlainTextEdit*>();
        QVERIFY(query);
        QTest::keyClick(query, Qt::Key_Escape);
        QVERIFY(!search->isVisible() && !find->isChecked());
        find->trigger();
        auto* closeSearch = search->findChild<QToolButton*>("closeSearch");
        QVERIFY(closeSearch);
        closeSearch->click();
        QVERIFY(!search->isVisible() && !find->isChecked());
        find->trigger();
        edit->trigger();
        QVERIFY(!search->isVisible() && !find->isChecked());
        auto* table = window.findChild<LabelTableView*>();
        table->selectRow(0);
        const auto title = window.windowTitle();
        auto* batch = window.findChild<QWidget*>("batchLabels");
        QVERIFY(batch && !batch->isVisible());
        table->selectAll();
        QVERIFY(batch->isVisible());
        table->selectRow(0);
        QVERIFY(!batch->isVisible());
        review->trigger();
        QVERIFY(review->isChecked() && !edit->isChecked());
        QCOMPARE(table->currentIndex().row(), 0);
        edit->trigger();
        QVERIFY(edit->isChecked() && !review->isChecked());
        QCOMPARE(window.windowTitle(), title);
        QCOMPARE(table->currentIndex().row(), 0);
    }

    void multiSelectionKeepsLabelRowsUnderPointer()
    {
        QTemporaryDir directory;
        const auto path = createProject(directory);
        auto project = labelqt::core::LabelPlusDocument::loadFromFile(path);
        for (int i = 1; i < 40; ++i)
            project.images()[0].labels.append(labelqt::core::Label(QString::number(i), "A", {0.25, 0.5}));
        labelqt::core::LabelPlusDocument::saveToFile(project, path);
        MainWindow window;
        window.show();
        QVERIFY(window.openProjectFile(path));
        auto* table = window.findChild<LabelTableView*>();
        auto* batch = window.findChild<QWidget*>("batchLabels");
        auto* search = window.findChild<ProjectSearchPanel*>();
        QVERIFY(table && batch && search);
        auto* viewport = table->viewport();
        QTRY_VERIFY(viewport->isVisible());
        table->scrollToBottom();
        QCoreApplication::processEvents();
        const auto rowCenter = [table, viewport](int row) {
            return viewport->mapToGlobal(table->visualRect(table->model()->index(row, 1)).center());
        };
        const auto click = [viewport](QPoint point, Qt::KeyboardModifiers modifiers) {
            QTest::mouseClick(viewport, Qt::LeftButton, modifiers, viewport->mapFromGlobal(point));
            QCoreApplication::processEvents();
        };
        click(rowCenter(37), Qt::NoModifier);
        const auto second = rowCenter(38);
        const auto third = rowCenter(39);
        click(second, Qt::ControlModifier);
        QVERIFY(batch->isVisible());
        QCOMPARE(rowCenter(38), second);
        QCOMPARE(rowCenter(39), third);
        QVERIFY(batch->mapToGlobal(QPoint()).y() > third.y());
        click(third, Qt::ControlModifier);
        QCOMPARE(table->selectionModel()->selectedRows().size(), 3);
        search->findAction()->trigger();
        QVERIFY(!batch->isVisible());
        search->findAction()->trigger();
        QVERIFY(batch->isVisible());
        click(second, Qt::NoModifier);
        QVERIFY(!batch->isVisible());
        QCOMPARE(rowCenter(38), second);
    }

    void imageReviewIsAnIndependentSnapshot()
    {
        QTemporaryDir directory;
        const auto path = createProject(directory);
        MainWindow window;
        window.show();
        auto* action = window.findChild<QAction*>("imageReviewAction");
        QVERIFY(action && action->isEnabled());
        action->trigger();
        auto* review = window.findChild<ImageReviewWindow*>();
        QVERIFY(review);
        auto* projectPage = review->findChild<QAction*>("reviewProjectPage");
        auto* toggle = review->findChild<QCheckBox*>("reviewShowLabels");
        QVERIFY(projectPage && toggle);
        QVERIFY(!projectPage->isVisible() && !toggle->isVisible());
        QVERIFY(window.openProjectFile(path));
        QTRY_VERIFY(projectPage->isVisible());
        projectPage->trigger();
        QTRY_VERIFY(toggle->isVisible() && toggle->isEnabled());
        auto* table = window.findChild<LabelTableView*>();
        auto* model = window.findChild<LabelTableModel*>();
        auto* undo = actionForShortcut(window, QKeySequence::Undo);
        QVERIFY(table && model && undo);
        const auto current = table->currentIndex();
        const auto before = model->index(0, LabelTableModel::TextColumn).data().toString();
        const auto undoAvailable = undo->isEnabled();
        toggle->click();
        auto* next = review->findChild<QToolButton*>("reviewNextLabel");
        QVERIFY(next && next->isEnabled());
        next->click();
        action->trigger();
        QCOMPARE(window.findChildren<ImageReviewWindow*>().size(), 1);
        review->close();
        QTRY_VERIFY(!window.findChild<ImageReviewWindow*>());
        QCOMPARE(table->currentIndex(), current);
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), before);
        QCOMPARE(undo->isEnabled(), undoAvailable);
    }

    void tableCommitPrecedesPageShortcut_data()
    {
        QTest::addColumn<bool>("labelNavigation");
        QTest::newRow("next-page") << false;
        QTest::newRow("next-label-across-pages") << true;
    }

    void tableCommitPrecedesPageShortcut()
    {
        QFETCH(bool, labelNavigation);
        QTemporaryDir dir;
        const QString path = createProject(dir);
        QVERIFY(!path.isEmpty());
        MainWindow window;
        QVERIFY(window.openProjectFile(path));
        window.show();
        window.activateWindow();
        auto* editor = editFirstRow(window);
        QVERIFY(editor);
        editor->setFocus();
        QTRY_COMPARE(QApplication::focusWidget(), editor);
        editor->setPlainText("edited-first-page");
        if (labelNavigation)
            QTest::keyClick(editor, Qt::Key_Tab);
        else
            QTest::keyClick(editor, Qt::Key_Right, Qt::ControlModifier);
        auto* model = window.findChild<LabelTableModel*>();
        QVERIFY(model);
        QCoreApplication::processEvents();
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "page-1");
        const auto combos = window.findChildren<PageSelectorComboBox*>();
        QVERIFY(!combos.isEmpty());
        // Label navigation reopens an editor; commit it before programmatic page selection.
        auto* editorState = window.findChild<EditorStateController*>();
        QVERIFY(editorState);
        editorState->commitActive();
        combos.first()->setCurrentIndex(0);
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "edited-first-page");
    }

    void temporaryStatusMessageOwnsCaptionAreaDuringEdit()
    {
        QTemporaryDir dir;
        MainWindow window;
        QVERIFY(window.openProjectFile(createProject(dir)));
        window.show();
        auto* caption = window.findChild<QLabel*>("projectCaption");
        auto* model = window.findChild<LabelTableModel*>();
        auto* bar = window.statusBar();
        QVERIFY(caption && model);
        bar->clearMessage();
        QTRY_VERIFY(caption->isVisible());
        const auto saved = caption->text();
        bar->showMessage("recent project", 6000);
        QVERIFY(!caption->isVisible());
        QVERIFY(model->setData(model->index(0, LabelTableModel::TextColumn), "dirty"));
        QTRY_VERIFY(caption->text() != saved);
        QVERIFY(!caption->isVisible());
        bar->showMessage("another operation");
        QVERIFY(!caption->isVisible());
        bar->clearMessage();
        QVERIFY(caption->isVisible());
    }

    void tableCommitPrecedesSave()
    {
        QTemporaryDir dir;
        const QString path = createProject(dir);
        QVERIFY(!path.isEmpty());
        MainWindow window;
        QVERIFY(window.openProjectFile(path));
        window.show();
        window.activateWindow();
        auto* editor = editFirstRow(window);
        QVERIFY(editor);
        editor->setFocus();
        QTRY_COMPARE(QApplication::focusWidget(), editor);
        editor->setPlainText("saved-editor-text");
        auto* save = actionForShortcut(window, QKeySequence::Save);
        QVERIFY(save);
        save->trigger();
        const auto saved = labelqt::core::LabelPlusDocument::loadFromFile(path);
        QCOMPARE(saved.images().first().labels.first().text(), "saved-editor-text");
        QCoreApplication::processEvents();
        auto* undo = actionForShortcut(window, QKeySequence::Undo);
        auto* redo = actionForShortcut(window, QKeySequence::Redo);
        QVERIFY(undo);
        QVERIFY(redo);
        undo->trigger();
        auto* model = window.findChild<LabelTableModel*>();
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "page-0");
        redo->trigger();
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "saved-editor-text");
    }

    void deferredTableRefreshDoesNotSelectReloadedDocument()
    {
        QTemporaryDir dir;
        const QString path = createProject(dir);
        MainWindow window;
        QVERIFY(window.openProjectFile(path));
        auto* table = window.findChild<LabelTableView*>();
        auto* model = window.findChild<LabelTableModel*>();
        QVERIFY(table);
        QVERIFY(model);
        QVERIFY(model->setData(model->index(0, LabelTableModel::TextColumn), "old-session-edit"));
        // Reload keeps all persisted identities, but starts a different document session.
        QVERIFY(window.openProjectFile(path));
        QCoreApplication::processEvents();
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "page-0");
        QVERIFY(!table->selectionModel()->hasSelection());
    }

    void deferredLabelNavigationDoesNotEnterNewDocument()
    {
        QTemporaryDir firstDir, secondDir;
        const auto first = createProject(firstDir);
        const auto second = createProject(secondDir);
        MainWindow window;
        QVERIFY(window.openProjectFile(first));
        window.show();
        window.activateWindow();
        auto* editor = editFirstRow(window);
        QVERIFY(editor);
        editor->setFocus();
        QTRY_COMPARE(QApplication::focusWidget(), editor);
        editor->setPlainText("old-document-edit");
        QTest::keyClick(editor, Qt::Key_Tab);
        QVERIFY(window.openProjectFile(second));
        QCoreApplication::processEvents();
        auto* table = window.findChild<LabelTableView*>();
        auto* model = window.findChild<LabelTableModel*>();
        QVERIFY(table && model);
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "page-0");
        QVERIFY(!table->selectionModel()->hasSelection());
        for (auto* input : table->findChildren<QPlainTextEdit*>())
            QVERIFY(!input->isVisible());
        table->setCurrentIndex(model->index(0, 0));
        QVERIFY(table->selectionModel()->hasSelection());
    }

    void undoReorderWhileDragging()
    {
        QTemporaryDir dir;
        const auto path = createProject(dir);
        auto project = labelqt::core::LabelPlusDocument::loadFromFile(path);
        project.images()[0].labels[0].setPosition({0.2, 0.5});
        project.images()[0].labels.append({"second", "A", {0.8, 0.5}});
        labelqt::core::LabelPlusDocument::saveToFile(project, path);
        MainWindow window;
        QVERIFY(window.openProjectFile(path));
        window.show();
        window.activateWindow();
        auto* canvas = window.findChild<ImageCanvas*>();
        auto* model = window.findChild<LabelTableModel*>();
        QVERIFY(canvas && model);
        QVERIFY(QTest::qWaitForWindowActive(&window));
        QTRY_VERIFY(hasMarkers(canvas));
        model->labelsReorderRequested({0}, 2);
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "second");
        QTest::keyClick(canvas, Qt::Key_S, Qt::ControlModifier);
        const auto reordered = labelqt::core::LabelPlusDocument::loadFromFile(path);
        QCOMPARE(reordered.images()[0].labels[0].text(), QString("second"));
        canvas->restoreView(250, {0.5, 0.5});
        auto* v = canvas->viewport();
        const auto p = v->mapFromGlobal(canvas->globalPositionForLabel(0));

        QSignalSpy spy(canvas, &ImageCanvas::labelMoveRequested);
        QTest::mousePress(v, Qt::LeftButton, Qt::ControlModifier, p);
        QTest::mouseMove(v, p + QPoint(36, 36));
        QTest::mouseMove(v, p + QPoint(41, 41));
        QVERIFY(v->mapFromGlobal(canvas->globalPositionForLabel(0)) != p);
        QTest::keyClick(canvas, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "page-0");
        QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, p + QPoint(45, 45));
        QTest::keyClick(canvas, Qt::Key_S, Qt::ControlModifier);
        QVERIFY(spy.isEmpty());
        auto saved = labelqt::core::LabelPlusDocument::loadFromFile(path);
        QCOMPARE(saved.images()[0].labels.size(), 2);
        QCOMPARE(saved.images()[0].labels[1].position(), QPointF(.8, .5));
        QCOMPARE(saved.images()[0].labels[0].text(), QString("page-0"));
        QCOMPARE(saved.images()[0].labels[0].position(), QPointF(.2, .5));
    }

    void committedEditorDoesNotOverrideMarkerSelection_data()
    {
        QTest::addColumn<bool>("rightClick");
        QTest::newRow("revision-right-click-preserves-multiselect") << true;
        QTest::newRow("revision-ctrl-click-clears-selection") << false;
    }

    void committedEditorDoesNotOverrideMarkerSelection()
    {
        QFETCH(bool, rightClick);
        QTemporaryDir dir;
        const auto path = createProject(dir);
        auto project = labelqt::core::LabelPlusDocument::loadFromFile(path);
        project.images()[0].labels[0].setPosition({0.2, 0.5});
        project.images()[0].labels.append({"second", "A", {0.5, 0.5}});
        project.images()[0].labels.append({"third", "A", {0.8, 0.5}});
        labelqt::core::LabelPlusDocument::saveToFile(project, path);
        MainWindow window;
        QVERIFY(window.openProjectFile(path));
        window.show();
        window.activateWindow();
        auto* canvas = window.findChild<ImageCanvas*>();
        auto* table = window.findChild<LabelTableView*>();
        auto* model = window.findChild<LabelTableModel*>();
        auto* proofreading = window.findChild<ProofreadingController*>();
        QVERIFY(canvas && table && model && proofreading);
        proofreading->toggleBaseline();
        QVERIFY(proofreading->isActive());
        QTRY_VERIFY(hasMarkers(canvas));
        auto* editor = editFirstRow(window);
        QVERIFY(editor);
        editor->setFocus();
        QTRY_COMPARE(QApplication::focusWidget(), editor);
        if (rightClick)
            table->selectionModel()->select(model->index(1, 0),
                                            QItemSelectionModel::Select | QItemSelectionModel::Rows);
        canvas->restoreView(150, {0.5, 0.5});
        QTest::qWait(200);
        editor->setPlainText("marker-commit");
        const QPoint marker = canvas->viewport()->mapFromGlobal(canvas->globalPositionForLabel(rightClick ? 2 : 0));
        QTest::mouseClick(canvas->viewport(), rightClick ? Qt::RightButton : Qt::LeftButton,
                          rightClick ? Qt::NoModifier : Qt::ControlModifier, marker);
        const auto selectedBeforeDelivery = table->selectionModel()->selectedRows();
        QCOMPARE(selectedBeforeDelivery.size(), rightClick ? 2 : 0);
        const QPointer<QWidget> focus = QApplication::focusWidget();
        const auto center = canvas->normalizedViewCenter();
        QCoreApplication::processEvents();
        QCOMPARE(table->selectionModel()->selectedRows(), selectedBeforeDelivery);
        QCOMPARE(QApplication::focusWidget(), focus.data());
        QCOMPARE(canvas->normalizedViewCenter(), center);
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "marker-commit");
        QCOMPARE(model->rowCount(), rightClick ? 2 : 3);
    }

    void tableResetCommitsDraftToOriginalPage_data()
    {
        QTest::addColumn<bool>("filter");
        QTest::newRow("page-selector") << false;
        QTest::newRow("group-filter") << true;
    }

    void tableResetCommitsDraftToOriginalPage()
    {
        QFETCH(bool, filter);
        QTemporaryDir dir;
        MainWindow window;
        QVERIFY(window.openProjectFile(createProject(dir)));
        window.show();
        window.activateWindow();
        auto* selector = window.findChild<PageSelectorComboBox*>();
        auto* model = window.findChild<LabelTableModel*>();
        auto* editor = editFirstRow(window);
        QVERIFY(selector && model && editor);
        editor->setFocus();
        QTRY_COMPARE(QApplication::focusWidget(), editor);
        editor->setPlainText("original page draft");
        if (filter) {
            auto* groups = window.findChild<GroupFilterComboBox*>();
            QVERIFY(groups);
            groups->setSelectedGroups({"B"});
            QCoreApplication::processEvents();
            QCOMPARE(model->rowCount(), 0);
            groups->setSelectedGroups({"A", "B"});
        }
        else {
            selector->setCurrentIndex(1);
            QCoreApplication::processEvents();
            QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "page-1");
            selector->setCurrentIndex(0);
        }
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "original page draft");
    }

    void queuedHeightHintDoesNotOutliveDelegate()
    {
        QStandardItemModel model(1, 1);
        QWidget parent;
        QPointer<QWidget> editor;
        {
            LabelTextDelegate delegate;
            editor = delegate.createEditor(&parent, {}, model.index(0, 0));
        }
        QCoreApplication::processEvents();
        QVERIFY(editor);
    }

    void deferredGroupCommitKeepsNewTableDraft()
    {
        QTemporaryDir dir;
        MainWindow window;
        QVERIFY(window.openProjectFile(createProject(dir)));
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());
        auto* model = window.findChild<LabelTableModel*>();
        auto* state = window.findChild<EditorStateController*>();
        QVERIFY(model && state);
        const auto group = model->index(0, LabelTableModel::GroupColumn);
        QVERIFY(model->setData(group, "B", Qt::EditRole));
        QCOMPARE(group.data().toString(), "B");
        QPointer<QPlainTextEdit> editor = editFirstRow(window);
        QVERIFY(editor);
        editor->setFocus();
        editor->setPlainText("draft after group change");
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(editor);
        QCOMPARE(QApplication::focusWidget(), editor.data());
        QCOMPARE(editor->toPlainText(), "draft after group change");
        state->commitActive();
        QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "draft after group change");
    }

    void operationMessagesHighlightOnlyOriginalGroupNames()
    {
        OperationMessageLabel label;
        const QString message = "AB & <span> A";
        label.showMessage("Undo:", message, {"A", "AB", "span"}, labelqt::core::defaultLabelGroupStyles());
        QCOMPARE(label.text().count("<span "), 3);
        QTextDocument doc;
        doc.setHtml(label.text());
        QCOMPARE(doc.toPlainText(), "Undo: " + message);
    }

    void groupFilterSynchronizesProgrammaticChanges()
    {
        GroupFilterComboBox filter;
        filter.setGroups({"A", "B", "C"});
        QSignalSpy changes(&filter, &GroupFilterComboBox::selectedGroupsChanged);
        filter.setSelectedGroups({"B", "missing"});
        QCOMPARE(filter.text(), "B");
        QCOMPARE(filter.selectedGroups(), QStringList{"B"});
        QCOMPARE(changes.count(), 1);
        filter.setGroupStyles(labelqt::core::defaultLabelGroupStyles());
        QCOMPARE(filter.text(), "B");
        QCOMPARE(filter.selectedGroups(), QStringList{"B"});
        QCOMPARE(changes.count(), 1);
        for (auto* box : filter.menu()->findChildren<QCheckBox*>())
            QCOMPARE(box->isChecked(), box->text() == "B");
        filter.selectAll();
        QVERIFY(filter.isAllSelected());
        QCOMPARE(changes.count(), 2);
    }

    void groupFilterPreservesMarkerColor()
    {
        GroupFilterComboBox filter;
        filter.ensurePolished();
        const auto styles = labelqt::core::defaultLabelGroupStyles();
        filter.setGroups({"A", "B"}, styles);
        const auto boxes = filter.menu()->findChildren<QCheckBox*>();
        QCOMPARE(boxes.size(), 2);
        for (auto* box : boxes) {
            const auto color = styles.at(box->text() == "A" ? 0 : 1).groupColor;
            box->resize(box->sizeHint());
            const auto image = box->grab().toImage();
            int pixels = 0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    pixels += image.pixelColor(x, y).rgb() == color.rgb();
            QVERIFY2(pixels > 8, "Group markers must retain their own color inside tool button menus");
        }
    }

    void canvasPanDirection()
    {
        ImageCanvas canvas;
        canvas.resize(480, 360);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        QImage image(1400, 1800, QImage::Format_RGB32);
        image.fill(Qt::white);
        canvas.setImage("page.png", image, {});
        CanvasBottomBar bar;
        connect(&bar, &CanvasBottomBar::panAxesChanged, &canvas, &ImageCanvas::setPanAxes);
        auto* button = bar.findChild<QToolButton*>("panDirection");
        QVERIFY(button && button->menu());
        const auto actions = button->menu()->actions();
        QCOMPARE(actions.size(), 3);
        QVERIFY(actions.first()->isChecked());
        auto* viewport = canvas.viewport();
        const auto center = viewport->rect().center();
        const QPoint delta(42, 34);
        for (auto mouse : {Qt::LeftButton, Qt::MiddleButton}) {
            for (int mode : {1, 2, 0}) {
                actions.at(mode)->trigger();
                canvas.restoreView(100, {0.5, 0.5});
                const auto before = canvas.mapToScene(center);
                QTest::mousePress(viewport, mouse, {}, center);
                QTest::mouseMove(viewport, center + delta);
                QTest::mouseRelease(viewport, mouse, {}, center + delta);
                const auto expected = QPoint(mode == 1 ? 0 : delta.x(), mode == 2 ? 0 : delta.y());
                QCOMPARE((before - canvas.mapToScene(center)).toPoint(), expected);
            }
        }
    }

    void labelNavigationBoundsEachAxis_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QPointF>("target");
        QTest::addColumn<QPointF>("anchor");
        QTest::newRow("upper-right") << QSize(1200, 900) << QPointF(0.96, 0.02) << QPointF(1, 0);
        QTest::newRow("lower-left") << QSize(1200, 900) << QPointF(0.01, 0.99) << QPointF(0, 1);
        QTest::newRow("portrait") << QSize(300, 900) << QPointF(0.9, 0.99) << QPointF(0.5, 1);
        QTest::newRow("landscape") << QSize(1200, 200) << QPointF(0.01, 0.02) << QPointF(0, 0.5);
        QTest::newRow("fits") << QSize(240, 150) << QPointF(0.96, 0.02) << QPointF(0.5, 0.5);
        QTest::newRow("interior") << QSize(1200, 900) << QPointF(0.6, 0.4) << QPointF(0.6, 0.4);
    }

    void labelNavigationBoundsEachAxis()
    {
        QFETCH(QSize, size);
        QFETCH(QPointF, target);
        QFETCH(QPointF, anchor);
        ImageCanvas canvas;
        canvas.resize(540, 420);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        QImage image(size, QImage::Format_RGB32);
        image.fill(Qt::white);
        canvas.setImage("page.png", image, {labelqt::core::Label("test", "A", target)});
        canvas.restoreView(125, {0.1, 0.8});
        canvas.resize(500, 400);
        canvas.centerOnLabel(0);
        QCoreApplication::processEvents();
        QCOMPARE(canvas.zoomPercent(), 125);
        const auto mapped = canvas.viewportTransform().map(QPointF(anchor.x() * size.width(), anchor.y() * size.height()));
        const auto viewport = canvas.viewport()->size();
        const auto expected = [](double fraction, int extent) {
            return extent * (fraction > 0 && fraction < 1 ? 0.5 : fraction);
        };
        QVERIFY(qAbs(mapped.x() - expected(anchor.x(), viewport.width())) <= 1.5);
        QVERIFY(qAbs(mapped.y() - expected(anchor.y(), viewport.height())) <= 1.5);
    }

    void selectedBubbleStaysInViewAtPageEdges()
    {
        ImageCanvas canvas;
        canvas.resize(540, 420);
        canvas.show();
        canvas.setGroups({"A"});
        canvas.setVisibleGroups({"A"});
        QImage image(800, 900, QImage::Format_RGB32);
        image.fill(Qt::white);
        canvas.setImage("page.png", image, {labelqt::core::Label("two lines\nof text", "A", {0.96, 0.02})});
        canvas.restoreView(100, {0.96, 0.02});
        canvas.setSelectedLabel(0);
        const auto bounds = [&]() -> QRectF {
            for (auto* item : canvas.scene()->items())
                if (auto* bubble = dynamic_cast<CanvasLabelTextBubbleItem*>(item))
                    return bubble->deviceTransform(canvas.viewportTransform()).mapRect(bubble->boundingRect());
            return {};
        };
        QTRY_VERIFY(!bounds().isEmpty());
        QTRY_VERIFY(QRectF(canvas.viewport()->rect()).contains(bounds()));
        QTRY_VERIFY(bounds().left() > canvas.mapFromScene(768, 18).x());
        canvas.centerOnLabel(0);
        QTRY_VERIFY(bounds().right() < canvas.mapFromScene(768, 18).x());
        QVERIFY(QRectF(canvas.viewport()->rect()).contains(bounds()));
        canvas.setSelectedLabels({});
        QVERIFY(bounds().isEmpty());
    }

    void oldTableCommitKeepsNewEditorDraftAndPreview()
    {
        QTemporaryDir dir;
        const auto path = createProject(dir);
        MainWindow window;
        QVERIFY(window.openProjectFile(path));
        window.show();
        window.activateWindow();
        auto* table = window.findChild<LabelTableView*>();
        auto* model = window.findChild<LabelTableModel*>();
        auto* canvas = window.findChild<ImageCanvas*>();
        auto* state = window.findChild<EditorStateController*>();
        QVERIFY(table && model && canvas && state);
        auto* oldEditor = editFirstRow(window);
        QVERIFY(oldEditor);
        oldEditor->setFocus();
        QTRY_COMPARE(QApplication::focusWidget(), oldEditor);
        const auto bubbleWidth = [&] {
            for (auto* item : canvas->scene()->items())
                if (auto* bubble = dynamic_cast<CanvasLabelTextBubbleItem*>(item))
                    return bubble->boundingRect().width();
            return 0.0;
        };
        QTRY_VERIFY(bubbleWidth() > 0);
        oldEditor->setPlainText("committed");
        state->commitActive();
        const auto index = model->index(0, LabelTableModel::TextColumn);
        table->setCurrentIndex(index);
        table->edit(index);
        QPointer<QPlainTextEdit> newEditor = qobject_cast<QPlainTextEdit*>(table->indexWidget(index));
        QVERIFY(newEditor && newEditor != oldEditor);
        newEditor->setFocus();
        newEditor->setPlainText("new uncommitted draft with a visibly wider preview");
        const auto width = bubbleWidth();
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(newEditor);
        QCOMPARE(newEditor->toPlainText(), "new uncommitted draft with a visibly wider preview");
        QCOMPARE(bubbleWidth(), width);
        QCOMPARE(QApplication::focusWidget(), newEditor.data());
        QCOMPARE(index.data().toString(), "committed");
        state->commitActive();
    }

    void batchSelectionFollowsIdsAndRespectsFilter()
    {
        QVector<labelqt::core::Label> labels{{"one", "A", {}}, {"hidden", "B", {}}, {"two", "A", {}}};
        const auto before = labels;
        LabelTableModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setLabelsProvider([&] { return &labels; });
        model.setGroupFilter({"A"});
        QTableView table;
        table.setModel(&model);
        ImageCanvas canvas;
        LabelSelectionController selection;
        selection.setWidgets(&model, &table, &canvas);
        int current = -1;
        selection.setCallbacks(
            [&](int row) {
                current = row;
                return true;
            },
            [&] { current = -1; }, {});
        labels.swapItemsAt(0, 2);
        model.refresh();
        selection.restoreAfterBatch(before, labels, {0, 2}, 0);
        QCOMPARE(current, 2);
        QCOMPARE(selection.selectedLabelIndexes(), QVector<int>({0, 2}));
        labels[2].setGroup("B");
        model.refresh();
        selection.restoreAfterBatch(before, labels, {0, 2}, 0);
        QCOMPARE(current, 0);
        QCOMPARE(selection.selectedLabelIndexes(), QVector<int>({0}));
    }

    void singleSelectionRejectsHiddenLabel()
    {
        QVector<labelqt::core::Label> labels{{"hidden", "B", {0.5, 0.5}}};
        LabelTableModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setLabelsProvider([&] { return &labels; });
        model.setGroupFilter({"A"});
        QTableView table;
        table.setModel(&model);
        ImageCanvas canvas;
        LabelSelectionController selection;
        selection.setWidgets(&model, &table, &canvas);
        int details = 0, clears = 0;
        selection.setCallbacks(
            [&](int) {
                ++details;
                return true;
            },
            [&] { ++clears; }, {});
        QVERIFY(!selection.selectSingle(0));
        QCOMPARE(details, 0);
        QCOMPARE(clears, 1);
        QVERIFY(selection.selectedLabelIndexes().isEmpty());
    }

    void changingGroupToHiddenDisablesEditor()
    {
        QTemporaryDir dir;
        const QString path = createProject(dir);
        MainWindow window;
        QVERIFY(window.openProjectFile(path));
        auto* filter = window.findChild<GroupFilterComboBox*>();
        auto* table = window.findChild<LabelTableView*>();
        auto* model = window.findChild<LabelTableModel*>();
        QVERIFY(filter);
        QVERIFY(table);
        QVERIFY(model);
        filter->setSelectedGroups({"A"});
        table->setCurrentIndex(model->index(0, LabelTableModel::NumberColumn));
        QPlainTextEdit* bottom = nullptr;
        for (auto* editor : window.findChildren<QPlainTextEdit*>())
            if (editor->toPlainText() == "page-0")
                bottom = editor;
        QVERIFY(bottom);
        QVERIFY(bottom->isEnabled());
        QVERIFY(model->setData(model->index(0, LabelTableModel::GroupColumn), "B"));
        QTRY_COMPARE(model->rowCount(), 0);
        QVERIFY(!bottom->isEnabled());
        QVERIFY(bottom->toPlainText().isEmpty());
        QVERIFY(!table->selectionModel()->hasSelection());
        auto* undo = actionForShortcut(window, QKeySequence::Undo);
        QVERIFY(undo);
        undo->trigger();
        QCOMPARE(model->rowCount(), 1);
        QVERIFY(bottom->isEnabled());
    }

    void recentProjectSaveWorkflow_data()
    {
        QTest::addColumn<QString>("scenario");
        QTest::newRow("conflict-save-copy") << QStringLiteral("copy");
        QTest::newRow("cancel-unsaved") << QStringLiteral("cancel");
        QTest::newRow("save-failure") << QStringLiteral("failure");
    }

    void recentProjectSaveWorkflow()
    {
        QFETCH(QString, scenario);
        QTemporaryDir firstDir, secondDir;
        const QString first = createProject(firstDir);
        const QString second = createProject(secondDir);
        const QString copy = firstDir.filePath("copy.txt");
        MainWindow window;
        QVERIFY(window.openProjectFile(second));
        QVERIFY(window.openProjectFile(first));
        auto* model = window.findChild<LabelTableModel*>();
        QVERIFY(model);
        QVERIFY(model->setData(model->index(0, LabelTableModel::TextColumn), "local-edit"));
        if (scenario == "copy") {
            QFile file(first);
            QVERIFY(file.open(QIODevice::Append));
            QCOMPARE(file.write("\n"), 1);
        }
        std::unique_ptr<QLockFile> lock;
        if (scenario == "failure") {
            lock = std::make_unique<QLockFile>(labelqt::services::ProjectFileTransaction::lockPath(first));
            QVERIFY(lock->tryLock());
        }
        QPointer<QAction> recent;
        for (auto* action : window.findChildren<QAction*>())
            if (action->data().toString() == second)
                recent = action;
        QVERIFY(recent);
        QElapsedTimer elapsed;
        elapsed.start();
        int prompts = 0;
        bool finished = false, unexpected = false;
        QTimer responder;
        connect(&responder, &QTimer::timeout, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            if (elapsed.hasExpired(5000)) {
                unexpected = true;
                dialog->reject();
                return;
            }
            if (auto* box = qobject_cast<QMessageBox*>(dialog)) {
                ++prompts;
                if (box->standardButtons().testFlag(QMessageBox::Save)) {
                    const auto choice = scenario == "cancel" ? QMessageBox::Cancel : QMessageBox::Save;
                    finished = scenario == "cancel";
                    box->button(choice)->click();
                }
                else if (scenario == "copy") {
                    for (auto* button : box->buttons()) {
                        if (button->text() == "Save current edits as...") {
                            button->click();
                            return;
                        }
                    }
                    unexpected = true;
                    box->reject();
                }
                else if (scenario == "failure" && box->icon() == QMessageBox::Critical) {
                    finished = true;
                    box->accept();
                }
                else {
                    unexpected = true;
                    box->reject();
                }
            }
            else if (auto* file = qobject_cast<QFileDialog*>(dialog); file && scenario == "copy") {
                finished = acceptFileName(file, copy);
            }
            else {
                unexpected = true;
                dialog->reject();
            }
        });
        responder.start(5);
        recent->trigger();
        // No modal workflow or menu destruction is permitted in the trigger stack.
        QCOMPARE(prompts, 0);
        QVERIFY(recent);
        QTRY_VERIFY_WITH_TIMEOUT(finished, 6000);
        QVERIFY(!unexpected);
        if (scenario == "copy") {
            QTRY_VERIFY(window.windowTitle().contains(second));
            QVERIFY(recent.isNull());
            QCOMPARE(labelqt::core::LabelPlusDocument::loadFromFile(copy).images().first().labels.first().text(),
                     "local-edit");
        }
        else {
            QVERIFY(window.windowTitle().contains(first));
            QVERIFY(window.windowTitle().endsWith(" *"));
            QCOMPARE(model->index(0, LabelTableModel::TextColumn).data().toString(), "local-edit");
            QCOMPARE(labelqt::core::LabelPlusDocument::loadFromFile(first).images().first().labels.first().text(),
                     "page-0");
        }
    }

    void labelNavigationSurvivesLateScrollBars()
    {
        ImageCanvas canvas;
        canvas.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        canvas.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        canvas.resize(400, 300);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        QImage image(1200, 900, QImage::Format_RGB32);
        image.fill(Qt::white);
        canvas.setZoomPercent(100);
        canvas.setImage("page.png", image, {labelqt::core::Label("test", "A", {0.96, 0.02})});
        canvas.centerOnLabel(0);

        // Force the ordering where the label is located before the scroll bars take space.
        canvas.setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        canvas.setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        QTRY_VERIFY(canvas.horizontalScrollBar()->isVisible() && canvas.verticalScrollBar()->isVisible());
        QCoreApplication::processEvents();
        QCOMPARE(canvas.mapFromScene(1200, 0), QPoint(canvas.viewport()->width(), 0));

        // A splitter resize, in contrast, must preserve the current scene center.
        const auto center = canvas.normalizedViewCenter();
        canvas.resize(520, 360);
        QCoreApplication::processEvents();
        QVERIFY((canvas.normalizedViewCenter() - center).manhattanLength() < 0.005);

        canvas.centerOnLabel(0);
        canvas.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        canvas.horizontalScrollBar()->triggerAction(QAbstractSlider::SliderPageStepSub);
        const auto manualCenter = canvas.normalizedViewCenter();
        QCoreApplication::processEvents();
        QCOMPARE(canvas.normalizedViewCenter(), manualCenter);
    }

    void delayedLabelNavigation_data()
    {
        QTest::addColumn<QString>("change");
        for (const auto* change : {"none", "cached", "selection", "page", "replacement", "zoom", "wheel", "restore"})
            QTest::newRow(change) << QString::fromLatin1(change);
    }

    void delayedLabelNavigation()
    {
        QFETCH(QString, change);
        QTemporaryDir dir;
        auto project = labelqt::core::LabelPlusDocument::loadFromFile(createProject(dir));
        project.images().resize(1);
        auto& page = project.images().first();
        QImage image(1200, 900, QImage::Format_RGB32);
        image.fill(Qt::white);
        QVERIFY(image.save(page.path));
        page.labels = {labelqt::core::Label("first", "A", {0.01, 0.99}),
                       labelqt::core::Label("second", "A", {0.96, 0.02})};
        ImageCanvas canvas;
        canvas.resize(400, 300);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        canvas.setGroups({"A"});
        canvas.setVisibleGroups({"A"});
        canvas.setZoomPercent(100);
        labelqt::services::ImagePageCache cache;
        ImagePageViewController controller;
        controller.setCanvas(&canvas);
        controller.setCache(&cache);
        controller.setProjectProvider([&]() -> const labelqt::core::Project& { return project; });
        controller.setCurrentImageIndexProvider([] { return 0; });
        QSignalSpy loaded(&cache, &labelqt::services::ImagePageCache::imageLoaded);
        if (change == "cached" || change == "wheel") {
            cache.requestImage(page.path, {});
            QTRY_COMPARE(loaded.count(), 1);
        }
        controller.displayCurrentImage();
        canvas.setSelectedLabel(0);
        controller.locateLabel(0);
        canvas.setSelectedLabel(1);
        controller.locateLabel(1);
        if (change == "selection")
            canvas.setSelectedLabel(0);
        else if (change == "page")
            page.id = QUuid::createUuid();
        else if (change == "replacement")
            page.labels[1] = labelqt::core::Label("different", "A", {0.96, 0.02});
        else if (change == "zoom")
            canvas.setZoomPercent(150);
        else if (change == "wheel") {
            const auto point = canvas.viewport()->rect().center();
            QWheelEvent wheel(point, canvas.viewport()->mapToGlobal(point), {}, {0, 120}, Qt::NoButton,
                              Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(canvas.viewport(), &wheel);
        }
        else if (change == "restore")
            controller.restoreViewAfterCurrentImageDisplayed(125, {0.95, 0.05});
        QTRY_COMPARE(loaded.count(), 1);
        QCoreApplication::processEvents();
        const auto center = canvas.normalizedViewCenter();
        if (change == "none" || change == "cached") {
            QTRY_COMPARE(canvas.mapFromScene(1200, 0), QPoint(canvas.viewport()->width(), 0));
        }
        else if (change == "restore") {
            QCOMPARE(canvas.zoomPercent(), 125);
            QVERIFY((center - QPointF(0.95, 0.05)).manhattanLength() < 0.01);
        }
        else {
            QCOMPARE(canvas.zoomPercent(), change == "zoom" ? 150 : change == "wheel" ? 110 : 100);
            QVERIFY(center.x() < 0.75);
        }
    }

    void imageRestoreBelongsToDisplayRequest_data()
    {
        QTest::addColumn<bool>("cached");
        QTest::addColumn<bool>("restoreNewTarget");
        QTest::newRow("async-discard-old") << false << false;
        QTest::newRow("cached-discard-old") << true << false;
        QTest::newRow("async-restore-new") << false << true;
        QTest::newRow("cached-restore-new") << true << true;
    }

    void imageRestoreBelongsToDisplayRequest()
    {
        QFETCH(bool, cached);
        QFETCH(bool, restoreNewTarget);
        QTemporaryDir dir;
        const auto path = createProject(dir);
        auto project = labelqt::core::LabelPlusDocument::loadFromFile(path);
        const auto first = project.images().first();
        const auto second = project.images().last();
        project.images() = {first};
        const auto gate = std::make_shared<QSemaphore>();
        labelqt::services::ImagePageCache cache([gate, first](const QString& imagePath, QSize size) {
            if (imagePath == first.path)
                gate->tryAcquire(1, 5000);
            labelqt::services::ImagePageLoadResult result;
            result.path = imagePath;
            result.requestedPreviewSize = size;
            result.sourceRevision = *labelqt::services::FileRevision::read(imagePath);
            result.image = QImage(imagePath);
            return result;
        });
        const auto cleanup = qScopeGuard([&] {
            gate->release(10);
            QThreadPool::globalInstance()->waitForDone();
        });
        ImageCanvas canvas;
        canvas.resize(400, 300);
        ImagePageViewController controller;
        controller.setCanvas(&canvas);
        controller.setCache(&cache);
        controller.setProjectProvider([&]() -> const labelqt::core::Project& { return project; });
        controller.setCurrentImageIndexProvider([] { return 0; });
        QSignalSpy restored(&controller, &ImagePageViewController::viewRestored);
        QSignalSpy loaded(&cache, &labelqt::services::ImagePageCache::imageLoaded);
        if (cached) {
            cache.requestImage(second.path, {});
            QTRY_VERIFY(cache.cachedImage(second.path, {}).has_value());
        }
        controller.displayCurrentImage();
        controller.restoreViewAfterCurrentImageDisplayed(250, {0.2, 0.3});
        project.images() = {second};
        controller.displayCurrentImage();
        if (restoreNewTarget)
            controller.restoreViewAfterCurrentImageDisplayed(175, {0.6, 0.7});
        QTRY_VERIFY(cache.cachedImage(second.path, {}).has_value());
        QCOMPARE(restored.count(), restoreNewTarget ? 1 : 0);
        QCOMPARE(canvas.zoomPercent(), restoreNewTarget ? 175 : std::clamp(qRound(canvas.transform().m11() * 100), 10, 400));
        const auto delivered = loaded.count();
        gate->release();
        QTRY_VERIFY(loaded.count() > delivered);
        QCOMPARE(restored.count(), restoreNewTarget ? 1 : 0);
        QCOMPARE(canvas.zoomPercent(), restoreNewTarget ? 175 : std::clamp(qRound(canvas.transform().m11() * 100), 10, 400));
    }

    void symbolShortcutsRequireRegisteredEditor()
    {
        QWidget host;
        host.resize(400, 340);
        QPlainTextEdit editor(&host), other(&host);
        editor.setGeometry(0, 0, 180, 90);
        other.setGeometry(200, 0, 180, 90);
        SpecialSymbolController symbols(&host);
        symbols.button()->move(0, 100);
        symbols.attach(&editor);
        auto values = labelqt::core::AppPreferencesValues{};
        values.specialSymbols = {{QStringLiteral("……"), {}, QKeySequence("Alt+[")}};
        values.symbolPickerShortcut = QKeySequence("Alt+S");
        symbols.setPreferences(labelqt::core::AppPreferences::fromValues(values));
        host.show();
        editor.setFocus();
        QTRY_VERIFY(editor.hasFocus());
        editor.setPlainText("replace");
        editor.selectAll();
        QTest::keyClick(&editor, Qt::Key_BracketLeft, Qt::AltModifier);
        QCOMPARE(editor.toPlainText(), QStringLiteral("……"));
        QVERIFY(!editor.textCursor().hasSelection());
        QCOMPARE(editor.textCursor().position(), 2);
        editor.undo();
        QCOMPARE(editor.toPlainText(), "replace");
        QTest::keyClick(&editor, Qt::Key_A, Qt::AltModifier);
        QVERIFY(!host.findChild<QListWidget*>());
        const auto unboundText = editor.toPlainText();
        QTest::keyClick(&editor, Qt::Key_S, Qt::AltModifier);
        auto* popup = host.findChild<QListWidget*>("specialSymbolPopup");
        QVERIFY(popup && popup->isVisible());
        QTest::keyClick(&editor, Qt::Key_Escape);
        QVERIFY(!popup->isVisible());
        QTest::keyClick(&editor, Qt::Key_S, Qt::AltModifier);
        QTest::mouseClick(&host, Qt::LeftButton, Qt::NoModifier, QPoint(385, 330));
        QVERIFY(!host.findChild<QListWidget*>("specialSymbolPopup"));
        editor.setFocus();
        QTest::keyClick(&editor, Qt::Key_S, Qt::AltModifier);
        other.setFocus();
        QVERIFY(!host.findChild<QListWidget*>("specialSymbolPopup"));
        editor.setFocus();
        QInputMethodEvent composing("pin", {});
        QApplication::sendEvent(&editor, &composing);
        QKeyEvent shortcut(QEvent::KeyPress, Qt::Key_BracketLeft, Qt::AltModifier);
        QApplication::sendEvent(&editor, &shortcut);
        QCOMPARE(editor.toPlainText(), unboundText);
        QInputMethodEvent cancel;
        QApplication::sendEvent(&editor, &cancel);
        editor.setReadOnly(true);
        QTest::keyClick(&editor, Qt::Key_BracketLeft, Qt::AltModifier);
        QCOMPARE(editor.toPlainText(), unboundText);
        other.setFocus();
        QTest::keyClick(&other, Qt::Key_BracketLeft, Qt::AltModifier);
        QVERIFY(!other.toPlainText().contains(QStringLiteral("……")));
    }

    void symbolInsertionUndoIsIndependent()
    {
        QPlainTextEdit editor;
        SpecialSymbolController symbols(&editor);
        symbols.attach(&editor);
        editor.show();
        QTRY_VERIFY(editor.hasFocus());
        QTest::keyClicks(&editor, "text");
        QTest::keyClick(&editor, Qt::Key_N, Qt::AltModifier);
        QTest::keyClick(&editor, Qt::Key_Slash, Qt::AltModifier);
        QCOMPARE(editor.toPlainText(), QStringLiteral("text☆※"));
        editor.undo();
        QCOMPARE(editor.toPlainText(), QStringLiteral("text☆"));
        editor.undo();
        QCOMPARE(editor.toPlainText(), QStringLiteral("text"));
        editor.redo();
        QCOMPARE(editor.toPlainText(), QStringLiteral("text☆"));
    }

    void symbolPopupTracksScrolling()
    {
        QWidget host;
        host.resize(400, 280);
        QPlainTextEdit editor(&host);
        editor.setGeometry(0, 0, 360, 100);
        SpecialSymbolController symbols(&host);
        symbols.attach(&editor);
        symbols.button()->hide();
        editor.setPlainText(QStringLiteral("text\n").repeated(80));
        host.show();
        editor.setFocus();
        QTRY_VERIFY(editor.hasFocus());
        QTest::keyClick(&editor, Qt::Key_A, Qt::AltModifier);
        auto* popup = host.findChild<QListWidget*>("specialSymbolPopup");
        QVERIFY(popup && popup->isVisible());
        QVERIFY(popup->verticalScrollBar()->maximum() > 0);
        QTest::keyClick(&editor, Qt::Key_Up);
        QCOMPARE(popup->currentRow(), popup->count() - 1);
        QTRY_VERIFY(popup->viewport()->rect().contains(popup->visualItemRect(popup->currentItem())));
        editor.verticalScrollBar()->setValue(8);
        QVERIFY(!host.findChild<QListWidget*>("specialSymbolPopup"));
        QVERIFY(editor.hasFocus());
    }

    void applyingPreferencesKeepsFilterAndSelection()
    {
        QTemporaryDir dir;
        const auto path = createProject(dir);
        auto project = labelqt::core::LabelPlusDocument::loadFromFile(path);
        auto& labels = project.images().first().labels;
        labels.append(labelqt::core::Label("hidden", "B", {0.4, 0.4}));
        labels.append(labelqt::core::Label("second", "A", {0.6, 0.6}));
        labelqt::core::LabelPlusDocument::saveToFile(project, path);
        MainWindow window;
        QVERIFY(window.openProjectFile(path));
        window.show();
        auto* table = window.findChild<LabelTableView*>();
        auto* filter = window.findChild<GroupFilterComboBox*>();
        QVERIFY(table && filter);
        filter->setSelectedGroups({"A"});
        QCOMPARE(table->model()->rowCount(), 2);
        table->selectAll();
        auto* button = window.findChild<QToolButton*>("preferencesButton");
        QVERIFY(button);
        button->click();
        auto* dialog = window.findChild<PreferenceDialog*>();
        QVERIFY(dialog);
        dialog->preferencesApplied({});
        QCOMPARE(filter->selectedGroups(), QStringList{"A"});
        QCOMPARE(table->selectionModel()->selectedRows().size(), 2);
    }

    void inlineEditorCoversCellAndRestoresRowOnSelectionChange()
    {
        QTemporaryDir dir;
        const auto path = createProject(dir);
        auto project = labelqt::core::LabelPlusDocument::loadFromFile(path);
        project.images().first().labels.append(labelqt::core::Label("second", "A", {0.6, 0.6}));
        labelqt::core::LabelPlusDocument::saveToFile(project, path);
        MainWindow window;
        QVERIFY(window.openProjectFile(path));
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* table = window.findChild<LabelTableView*>();
        QVERIFY(table);
        const auto first = table->model()->index(0, LabelTableModel::TextColumn);
        const auto second = table->model()->index(1, LabelTableModel::TextColumn);
        const int original = table->rowHeight(0);
        auto* editor = editFirstRow(window);
        QVERIFY(editor);
        QTRY_VERIFY(editor->hasFocus());
        QTRY_VERIFY(table->rowHeight(0) > original);
        QTRY_COMPARE(editor->geometry(), table->visualRect(first));
        QVERIFY(editor->viewport()->autoFillBackground());
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, table->visualRect(second).center());
        QTRY_COMPARE(table->currentIndex().row(), 1);
        QTRY_COMPARE(table->rowHeight(0), original);
    }

    void symbolPopupKeepsInlineEditAndSearchFocus()
    {
        QTemporaryDir dir;
        MainWindow window;
        QVERIFY(window.openProjectFile(createProject(dir)));
        window.show();
        window.activateWindow();
        QPointer<QPlainTextEdit> editor = editFirstRow(window);
        QVERIFY(editor);
        QTRY_VERIFY(editor->hasFocus());
        editor->selectAll();
        QTest::keyClick(editor, Qt::Key_A, Qt::AltModifier);
        auto* popup = window.findChild<QListWidget*>("specialSymbolPopup");
        QVERIFY(popup && popup->isVisible());
        QVERIFY(editor->hasFocus());
        QTest::mouseClick(popup->viewport(), Qt::LeftButton, Qt::NoModifier,
                          popup->visualItemRect(popup->item(2)).center());
        QCoreApplication::processEvents();
        QVERIFY(editor->hasFocus());
        QCOMPARE(editor->toPlainText(), QStringLiteral("※"));
        QTest::keyClick(editor, Qt::Key_A, Qt::AltModifier);
        const auto start = editor->viewport()->mapTo(&window, QPoint(2, 6));
        QTest::mouseClick(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, start);
        QCoreApplication::processEvents();
        QVERIFY(!window.findChild<QListWidget*>("specialSymbolPopup"));
        QVERIFY(editor && editor->hasFocus());
        QCOMPARE(editor->textCursor().position(), 0);
        QTest::keyClick(editor, Qt::Key_H, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_M, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_N, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_Slash, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_BracketLeft, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_BracketRight, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_Less, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_Greater, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_Comma, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_Period, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_Less, Qt::AltModifier | Qt::ShiftModifier);
        QTest::keyClick(editor, Qt::Key_Period, Qt::AltModifier | Qt::ShiftModifier);
        QVERIFY(editor && editor->hasFocus());
        const auto expected = QStringLiteral("♡♪☆※「」『』『』『』※");
        QCOMPARE(editor->toPlainText(), expected);
        QTest::keyClick(editor, Qt::Key_A, Qt::AltModifier);
        QTest::keyClick(editor, Qt::Key_Escape);
        QVERIFY(editor->hasFocus());
        QTest::keyClick(editor, Qt::Key_Return, Qt::ControlModifier);
        auto* table = window.findChild<LabelTableView*>();
        QCOMPARE(table->model()->index(0, LabelTableModel::TextColumn).data().toString(), expected);
        auto* panel = window.findChild<ProjectSearchPanel*>();
        panel->findAction()->trigger();
        const auto edits = panel->findChildren<QPlainTextEdit*>();
        QCOMPARE(edits.size(), 2);
        auto* query = edits.first();
        auto* replacement = edits.last();
        query->setFocus();
        QTest::keyClick(query, Qt::Key_O, Qt::AltModifier);
        QCOMPARE(query->toPlainText(), QStringLiteral("♥"));
        query->undo();
        QVERIFY(query->toPlainText().isEmpty());
        QTest::keyClick(query, Qt::Key_A, Qt::AltModifier);
        QTest::keyClick(query, Qt::Key_Down);
        QTest::keyClick(query, Qt::Key_Return);
        QCOMPARE(query->toPlainText(), QStringLiteral("♥"));
        replacement->setFocus();
        auto* hint = panel->findChild<QToolButton*>("specialSymbolButton");
        QVERIFY(hint);
        QTest::mouseClick(hint, Qt::LeftButton);
        QTest::keyClick(replacement, Qt::Key_Return);
        QCOMPARE(query->toPlainText(), QStringLiteral("♥"));
        QCOMPARE(replacement->toPlainText(), QStringLiteral("♡"));
        QTest::keyClick(replacement, Qt::Key_A, Qt::AltModifier);
        QTest::keyClick(replacement, Qt::Key_Escape);
        QVERIFY(panel->isVisible());
    }

    void symbolsInBottomEditorAndComment()
    {
        QTemporaryDir dir;
        MainWindow window;
        QVERIFY(window.openProjectFile(createProject(dir)));
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        auto* table = window.findChild<LabelTableView*>();
        QVERIFY(table);
        const auto index = table->model()->index(0, LabelTableModel::TextColumn);
        table->setCurrentIndex(index);
        QPlainTextEdit* bottom = nullptr;
        for (auto* editor : window.findChildren<QPlainTextEdit*>())
            if (editor->toPlainText() == "page-0")
                bottom = editor;
        QVERIFY(bottom);
        bottom->setFocus();
        bottom->selectAll();
        QTest::keyClick(bottom, Qt::Key_A, Qt::AltModifier);
        QTest::keyClick(bottom, Qt::Key_Return);
        QCOMPARE(index.data().toString(), QStringLiteral("♡"));
        QVERIFY(bottom->hasFocus());
        table->setFocus();
        QTest::keyClick(table, Qt::Key_A, Qt::AltModifier);
        QVERIFY(!window.findChild<QListWidget*>("specialSymbolPopup"));
        auto* proofreading = window.findChild<ProofreadingController*>();
        auto* notes = window.findChild<ProofreadNotesWidget*>();
        QVERIFY(proofreading && notes);
        proofreading->toggleBaseline();
        QVERIFY(proofreading->isActive());
        bool inserted = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto cleanup = qScopeGuard([dialog] { dialog->accept(); });
            // A timer can fire before the platform activates the modal editor on busy builders.
            QVERIFY(QTest::qWaitForWindowActive(dialog));
            auto* edit = dialog->findChild<QPlainTextEdit*>();
            QVERIFY(edit);
            edit->setFocus();
            QTRY_VERIFY(edit->hasFocus());
            QTest::keyClick(edit, Qt::Key_A, Qt::AltModifier);
            QTest::keyClick(edit, Qt::Key_Escape);
            QVERIFY(dialog->isVisible());
            QTest::keyClick(edit, Qt::Key_A, Qt::AltModifier);
            QTest::keyClick(edit, Qt::Key_Return);
            inserted = edit->toPlainText() == QStringLiteral("♡") && dialog->isVisible();
        });
        emit notes->requested(ProofreadNotesWidget::Operation::AddPage, {});
        QVERIFY(inserted);
    }

    void bundledAndBuiltInPreferencesAgree()
    {
        QFile file(QStringLiteral(LABELQT_SOURCE_DIR "/preference.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto loaded = labelqt::core::AppPreferences::loadFromJson(file.readAll());
        QVERIFY(loaded.warnings.isEmpty());
        QCOMPARE(loaded.preferences.toJsonDocument(), labelqt::core::AppPreferences{}.toJsonDocument());
    }

    void navigationOnlyInterceptsLabelWorkspace()
    {
        QWidget window;
        QPlainTextEdit search(&window), labelEditor(&window);
        MainWindowShortcutController controller(&window);
        controller.setLabelWorkspaceWidgets({&labelEditor});
        int next = 0, previousPage = 0;
        MainWindowShortcutController::Callbacks callbacks;
        callbacks.selectNextLabel = [&] { ++next; };
        callbacks.selectPreviousPage = [&] { ++previousPage; };
        controller.setCallbacks(callbacks);
        for (const auto type : {QEvent::ShortcutOverride, QEvent::KeyPress}) {
            QKeyEvent tab(type, Qt::Key_Tab, Qt::NoModifier);
            QKeyEvent left(type, Qt::Key_Left, Qt::ControlModifier);
            QVERIFY(!controller.handleGlobalShortcut(&search, &tab));
            QVERIFY(!controller.handleGlobalShortcut(search.viewport(), &left));
            QVERIFY(controller.handleGlobalShortcut(&labelEditor, &tab));
            QVERIFY(controller.handleGlobalShortcut(labelEditor.viewport(), &left));
            QKeyEvent copy(type, Qt::Key_C, Qt::ControlModifier);
            QVERIFY(!controller.handleGlobalShortcut(labelEditor.viewport(), &copy));
        }
        QCOMPARE(next, 1);
        QCOMPARE(previousPage, 1);
        auto values = labelqt::core::AppPreferencesValues{};
        values.nextLabelShortcut = QKeySequence("Ctrl+Shift+N");
        controller.setPreferences(labelqt::core::AppPreferences::fromValues(values));
        for (auto modifier : {Qt::NoModifier, Qt::AltModifier}) {
            QKeyEvent letter(QEvent::KeyPress, Qt::Key_N, modifier);
            QVERIFY(!controller.handleGlobalShortcut(&labelEditor, &letter));
        }
        QKeyEvent navigate(QEvent::KeyPress, Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(controller.handleGlobalShortcut(&labelEditor, &navigate));
        QCOMPARE(next, 2);
        auto* transient = new QWidget(&window);
        controller.setLabelWorkspaceWidgets({transient});
        delete transient;
        QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
        QVERIFY(!controller.handleGlobalShortcut(&labelEditor, &tab));
    }

    void reviewColorsSurviveSelection()
    {
        QWidget widget;
        ReviewStatusDelegate delegate(&widget);
        QStandardItemModel model(1, 1);
        const QVector<QColor> colors{QColor("#db505c"), QColor("#299c68"), QColor("#d69a19")};
        for (int status = 0; status < colors.size(); ++status) {
            model.setData(model.index(0, 0), status, ProofreadChangeTableModel::ReviewStatusRole);
            model.setData(model.index(0, 0), QStringLiteral("Review state"));
            for (bool selected : {false, true}) {
                QImage image(240, 40, QImage::Format_ARGB32_Premultiplied);
                image.fill(Qt::white);
                QStyleOptionViewItem option;
                option.initFrom(&widget);
                option.widget = &widget;
                option.rect = image.rect();
                if (selected)
                    option.state |= QStyle::State_Selected;
                QPainter painter(&image);
                delegate.paint(&painter, option, model.index(0, 0));
                painter.end();
                int coloredPixels = 0;
                for (int y = 0; y < image.height(); ++y)
                    for (int x = 0; x < 36; ++x)
                        coloredPixels += image.pixelColor(x, y).rgb() == colors[status].rgb();
                QVERIFY2(coloredPixels > 8, "Review state accent must remain visible in selected rows");
            }
        }
    }
};
QTEST_MAIN(UiInteractionTests)
#include "UiInteractionTests.moc"
