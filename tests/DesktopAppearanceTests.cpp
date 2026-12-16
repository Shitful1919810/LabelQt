#include "DesktopTestTheme.h"
#include "ui/labeltable/LabelEditDelegates.h"
#include "ui/labeltable/LabelTableModel.h"
#include "ui/labeltable/LabelTableView.h"
#include "ui/preferences/PreferenceDialog.h"
#include "ui/project/PageSelectorComboBox.h"
#include "ui/widgets/SpecialSymbolController.h"

#include <QApplication>
#include <QDir>
#include <QFontDatabase>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStyleHints>
#include <QStyleOptionViewItem>
#include <QTableView>
#include <QTest>
#include <QToolButton>
#include <QTranslator>
#include <QVBoxLayout>
#include <QWheelEvent>

using namespace labelqt::ui;
using labelqt::core::ColorScheme;

class DesktopAppearanceTests final : public QObject {
    Q_OBJECT

    ColorScheme scheme{ColorScheme::FollowSystem};

private slots:
    void initTestCase()
    {
        const bool systemDark = qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark;
        scheme = desktoptest::initializeTheme();
        const bool dark = scheme == ColorScheme::FollowSystem ? systemDark : scheme == ColorScheme::Dark;
        QVERIFY(qApp->styleSheet().isEmpty());
        QVERIFY(QFontDatabase::hasFamily(QStringLiteral("Inter")));
        const auto palette = qApp->palette();
        QCOMPARE(palette.window().color().lightness() < 128, dark);
        QCOMPARE(palette.buttonText(), palette.windowText());
        if (!dark) {
            const auto disabled = palette.color(QPalette::Disabled, QPalette::Text).lightness();
            QVERIFY(disabled > palette.text().color().lightness());
            QVERIFY(palette.window().color().lightness() - disabled > 100);
        }
        QVERIFY(qApp->font().pointSizeF() > 0);
    }

    void unfocusedSelectionUsesHighlight()
    {
        QTableView view;
        QStyleOptionViewItem option;
        option.initFrom(&view);
        option.showDecorationSelected = true;
        option.state = QStyle::State_Enabled | QStyle::State_Selected;
        QImage image(60, 30, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        option.rect = image.rect();
        QPainter painter(&image);
        view.style()->drawControl(QStyle::CE_ItemViewItem, &option, &painter, &view);
        painter.end();
        QCOMPARE(image.pixelColor(image.rect().center()),
                 option.palette.color(QPalette::Inactive, QPalette::Highlight));
    }

    void multilineRowHeight()
    {
        QStandardItemModel model(2, 1);
        model.setData(model.index(0, 0), "a");
        model.setData(model.index(1, 0), "a\nb\nc");
        QTableView view;
        view.setModel(&model);
        view.ensurePolished();
        view.resizeRowsToContents();
        QVERIFY(view.rowHeight(1) > view.rowHeight(0));
    }

    void labelRowLimitSurvivesSingleAndBulkResize()
    {
        QStandardItemModel model(1, LabelTableModel::ColumnCount);
        model.setData(model.index(0, LabelTableModel::GroupColumn), QString("group\n").repeated(20));
        LabelTableView table;
        table.setModel(&model);
        auto* text = new LabelTextDelegate(&table);
        table.setItemDelegateForColumn(LabelTableModel::TextColumn, text);
        text->setMaximumTextRows(3);
        table.resizeRowsToContents();
        const int limit = 3 * table.fontMetrics().lineSpacing() + 10;
        QCOMPARE(table.rowHeight(0), limit);
        table.setRowHeight(0, 200);
        table.resizeRowToContents(0);
        QCOMPARE(table.rowHeight(0), limit);
    }

    void staleEditorCannotCollapseReopenedRow()
    {
        QStandardItemModel model(1, 1);
        QWidget host;
        LabelTextDelegate delegate;
        QSignalSpy heights(&delegate, &LabelTextDelegate::editorHeightHintChanged);
        const auto index = model.index(0, 0);
        auto* first = delegate.createEditor(&host, {}, index);
        delegate.destroyEditor(first, index);
        auto* second = delegate.createEditor(&host, {}, index);
        QCoreApplication::processEvents();
        QCOMPARE(heights.count(), 1);
        QVERIFY(heights.first().at(1).toInt() > 0);
        delegate.destroyEditor(second, index);
        model.clear();
        QCoreApplication::processEvents();
        QCOMPARE(heights.count(), 1);
    }

    void inlineEditorCoversSavedText()
    {
        QStandardItemModel model(1, 1);
        model.setData(model.index(0, 0), "old\ntext");
        QTableView view;
        view.setModel(&model);
        view.setItemDelegate(new LabelTextDelegate(&view));
        view.show();
        view.edit(model.index(0, 0));
        auto* editor = view.findChild<QPlainTextEdit*>();
        QVERIFY(editor && editor->isVisible());
        QVERIFY(editor->viewport()->autoFillBackground());
        editor->setPlainText("new");
        QCOMPARE(model.index(0, 0).data().toString(), QStringLiteral("old\ntext"));
    }

    void longComboPopupsRespectVisibleRows()
    {
        PageSelectorComboBox pages;
        QComboBox groups;
        for (int i = 0; i < 150; ++i) {
            pages.addPage(QStringLiteral("p%1.png").arg(i), i);
            groups.addItem(QString::number(i));
        }
        QComboBox* combos[] = {&pages, &groups};
        for (auto* combo : combos) {
            combo->setMaxVisibleItems(6);
            combo->setCurrentIndex(100);
            combo->show();
            combo->showPopup();
            auto* view = combo->view();
            QTRY_VERIFY(view->isVisible());
            const auto current = view->currentIndex();
            QCOMPARE(current.row(), 100);
            QTRY_VERIFY(view->viewport()->rect().intersects(view->visualRect(current)));
            QStyleOptionComboBox option;
            option.initFrom(combo);
            option.editable = combo->isEditable();
            QVERIFY(!combo->style()->styleHint(QStyle::SH_ComboBox_Popup, &option, combo));
            QVERIFY(view->viewport()->height() <= combo->maxVisibleItems() * view->visualRect(current).height());
            QVERIFY(view->verticalScrollBar()->isVisible());
            // Sample the popup itself, including the panel behind unselected rows.
            auto* popup = view->window();
            const auto image = popup->grab().toImage();
            const auto* viewport = view->viewport();
            const int x = viewport->width() - 8;
            for (int y = 6; y < viewport->height() - 6; ++y) {
                const auto point = viewport->mapTo(popup, QPoint(x, y));
                QCOMPARE(image.pixelColor(point * image.devicePixelRatio()).alpha(), 255);
            }
            QTest::keyClick(view, Qt::Key_End);
            QTest::keyClick(view, Qt::Key_Return);
            QCOMPARE(combo->currentIndex(), 149);
        }
    }

    void selectedGroupUsesHighlightedText()
    {
        QComboBox combo;
        combo.addItems({"MMMMMM", "Other"});
        combo.setItemData(0, combo.palette().highlight().color(), Qt::ForegroundRole);
        combo.resize(180, combo.sizeHint().height());
        combo.show();
        combo.showPopup();
        auto* view = combo.view();
        QTRY_VERIFY(view->isVisible());
        const auto bounds = view->visualRect(view->currentIndex());
        const auto image = view->viewport()->grab(bounds).toImage();
        // The selected row should render identically with or without a custom
        // group color, even if that color matches the selection background.
        combo.setItemData(0, QVariant(), Qt::ForegroundRole);
        QCOMPARE(view->viewport()->grab(bounds).toImage(), image);
        combo.hidePopup();
    }

    void wheelReachesUnfocusedControls()
    {
        QSlider slider;
        QSpinBox spin;
        QWidget* controls[] = {&slider, &spin};
        for (auto* control : controls) {
            control->ensurePolished();
            QVERIFY(!control->hasFocus());
            const auto point = control->rect().center();
            QWheelEvent wheel(point, control->mapToGlobal(point), {}, {0, 120}, Qt::NoButton, Qt::NoModifier,
                              Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(control, &wheel);
            QVERIFY(control->property("value").toInt() > 0);
        }
    }

    void preservesComboSizing()
    {
        QComboBox combo;
        combo.setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo.setMinimumContentsLength(8);
        combo.addItem(QString(200, 'W'));
        combo.ensurePolished();
        QCOMPARE(combo.sizeAdjustPolicy(), QComboBox::AdjustToMinimumContentsLengthWithIcon);
        QVERIFY(combo.sizeHint().width() < combo.fontMetrics().horizontalAdvance(QString(40, 'W')));
    }

    void preservesButtonFocus()
    {
        QToolButton tool;
        QPushButton button;
        QAbstractButton* controls[] = {&tool, &button};
        for (auto* control : controls) {
            control->setFocusPolicy(Qt::StrongFocus);
            control->ensurePolished();
            QCOMPARE(control->focusPolicy(), Qt::StrongFocus);
        }
    }

    void buttonPolishPreservesProxyFocus()
    {
        QPlainTextEdit editor;
        QToolButton button;
        button.setFocusPolicy(Qt::NoFocus);
        button.setFocusProxy(&editor);
        const auto policy = editor.focusPolicy();
        button.ensurePolished();
        QCOMPARE(editor.focusPolicy(), policy);
    }

    void pageSelectorKeepsDelegate()
    {
        PageSelectorComboBox pages;
        pages.addPage("01.png", 0);
        auto* delegate = pages.itemDelegate();
        pages.ensurePolished();
        QCOMPARE(pages.itemDelegate(), delegate);
        pages.show();
        pages.showPopup();
        QVERIFY(pages.view()->width() >= 280);
        pages.hidePopup();
        QVERIFY(!pages.grab().isNull());
    }

    void menuClicksActivateSharedActionOnce()
    {
        QMenuBar bar;
        auto* file = bar.addMenu("File");
        auto* recent = file->addMenu("Recent");
        QMenu popup;
        QAction command("Open", &bar);
        command.setCheckable(true);
        QSignalSpy triggered(&command, &QAction::triggered);
        QPoint origin(40, 40);
        for (auto* menu : {file, recent, &popup}) {
            menu->addAction(&command);
            // Avoid Qt's accidental-click protection when opening under the previous click.
            menu->popup(origin);
            QVERIFY(QTest::qWaitForWindowExposed(menu));
            const auto center = menu->actionGeometry(&command).center();
            QTest::mouseMove(menu, center);
            QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, center);
            QCOMPARE(triggered.count(), 1);
            QVERIFY(!menu->isVisible());
            QVERIFY(!menu->signalsBlocked());
            triggered.clear();
            origin.rx() += 120;
        }
        QVERIFY(command.isChecked());
    }

    void menuCancelDoesNotTriggerCommand()
    {
        QMenu menu;
        auto* command = menu.addAction("Open");
        QSignalSpy triggered(command, &QAction::triggered);
        menu.popup({40, 40});
        QVERIFY(QTest::qWaitForWindowExposed(&menu));
        menu.setActiveAction(command);
        QTest::keyClick(&menu, Qt::Key_Escape);
        QVERIFY(!menu.isVisible());
        QCOMPARE(triggered.count(), 0);
    }

    void symbolPalette()
    {
        const auto output = qEnvironmentVariable("LABELQT_TEST_SCREENSHOTS");
        QTranslator translator;
        if (!output.isEmpty() && translator.load(QCoreApplication::applicationDirPath() + "/../src/labelqt_zh_CN.qm"))
            qApp->installTranslator(&translator);
        QWidget host;
        auto* layout = new QVBoxLayout(&host);
        auto* editor = new QPlainTextEdit(&host);
        layout->addWidget(editor);
        SpecialSymbolController controller(&host);
        controller.attach(editor);
        QVERIFY(editor->font().families().contains(QStringLiteral("Inter")));
        layout->addWidget(controller.button(), 0, Qt::AlignLeft);
        editor->setPlainText(QStringLiteral("今天也辛苦了"));
        editor->moveCursor(QTextCursor::End);
        host.resize(360, 440);
        host.show();
        QVERIFY(editor->focusPolicy() & Qt::ClickFocus);
        controller.button()->setFocus();
        QTest::mouseClick(editor->viewport(), Qt::LeftButton);
        QTRY_VERIFY(editor->hasFocus());
        editor->moveCursor(QTextCursor::End);
        QTest::keyClick(editor, Qt::Key_A, Qt::AltModifier);
        auto* popup = host.findChild<QListWidget*>("specialSymbolPopup");
        QVERIFY(popup && popup->isVisible());
        QVERIFY(editor->focusPolicy() & Qt::ClickFocus);
        QVERIFY(host.rect().contains(popup->geometry()));
        const auto point = popup->visualItemRect(popup->item(2)).center();
        QTest::mouseMove(popup->viewport(), point);
        QCOMPARE(popup->currentRow(), 2);
        QVERIFY(editor->hasFocus());
        QTest::keyClick(editor, Qt::Key_Down);
        QCOMPARE(popup->currentRow(), 3);
        QTest::mouseMove(popup->viewport(), point + QPoint(4, 0));
        QCOMPARE(popup->currentRow(), 2);
        QCOMPARE(popup->selectedItems(), QList<QListWidgetItem*>{popup->item(2)});
        if (!output.isEmpty()) {
            QVERIFY(QDir().mkpath(output));
            const auto suffix = qApp->palette().window().color().lightness() < 128 ? "-dark.png" : "-light.png";
            QVERIFY(host.grab().save(QDir(output).filePath(QStringLiteral("symbols") + suffix)));
        }
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(editor->toPlainText(), QStringLiteral("今天也辛苦了※"));
        QTest::keyClick(editor, Qt::Key_A, Qt::AltModifier);
        popup = host.findChild<QListWidget*>("specialSymbolPopup");
        QVERIFY(popup && popup->isVisible());
        QTest::mouseClick(popup->viewport(), Qt::LeftButton, Qt::NoModifier,
                          popup->visualItemRect(popup->item(3)).center());
        QVERIFY(editor->hasFocus());
        QVERIFY(editor->toPlainText().endsWith(QStringLiteral("「")));
        QTest::keyClick(editor, Qt::Key_BracketRight, Qt::AltModifier);
        QVERIFY(editor->toPlainText().endsWith(QStringLiteral("「」")));
        host.resize(215, 200);
        QCoreApplication::processEvents();
        QTest::mouseClick(controller.button(), Qt::LeftButton);
        popup = host.findChild<QListWidget*>("specialSymbolPopup");
        QVERIFY(popup && popup->isVisible());
        QVERIFY(host.rect().contains(popup->geometry()));
        QTest::keyClick(editor, Qt::Key_Up);
        QCOMPARE(popup->currentRow(), popup->count() - 1);
        QTest::keyClick(editor, Qt::Key_Escape);
        QVERIFY(editor->hasFocus());
        QVERIFY(!popup->isVisible());
    }

    void appearanceChoices()
    {
        labelqt::core::AppPreferencesValues values;
        values.colorScheme = scheme;
        PreferenceDialog dialog({}, labelqt::core::AppPreferences::fromValues(values), {});
        auto* schemes = dialog.findChild<QComboBox*>("colorScheme");
        QVERIFY(schemes);
        QCOMPARE(schemes->count(), 3);
        QCOMPARE(schemes->currentData().value<ColorScheme>(), scheme);
        QCOMPARE(schemes->itemData(0).value<ColorScheme>(), ColorScheme::FollowSystem);
        QCOMPARE(schemes->itemData(1).value<ColorScheme>(), ColorScheme::Light);
        QCOMPARE(schemes->itemData(2).value<ColorScheme>(), ColorScheme::Dark);
        QVERIFY(!dialog.hasUnsavedChanges());
        const int initialIndex = schemes->currentIndex();
        schemes->setCurrentIndex((initialIndex + 1) % schemes->count());
        QVERIFY(dialog.hasUnsavedChanges());
        schemes->setCurrentIndex(initialIndex);
        QVERIFY(!dialog.hasUnsavedChanges());
    }
};

QTEST_MAIN(DesktopAppearanceTests)
#include "DesktopAppearanceTests.moc"
