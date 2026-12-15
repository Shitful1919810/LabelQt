#include "ui/preferences/PreferenceDialog.h"
#include "ui/project/PageSelectorComboBox.h"
#include "ui/widgets/ThemeManager.h"

#include <QApplication>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QStyleOptionViewItem>
#include <QTableView>
#include <QTest>

using namespace labelqt::ui;
using labelqt::core::ApplicationStyle;

class DesktopAppearanceTests final : public QObject {
    Q_OBJECT

    const bool dark = qEnvironmentVariableIsSet("LABELQT_TEST_DARK");
    const ApplicationStyle style = dark ? ApplicationStyle::QlementineDark : ApplicationStyle::QlementineLight;

private slots:
    void initTestCase()
    {
        initializeAppearance(style);
        QVERIFY(qApp->styleSheet().isEmpty());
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
        QCOMPARE(image.pixelColor(image.rect().center()), option.palette.color(QPalette::Inactive, QPalette::Highlight));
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

    void pageSelectorKeepsDelegate()
    {
        PageSelectorComboBox pages;
        pages.addPage("01.png", 0);
        auto* delegate = pages.itemDelegate();
        pages.ensurePolished();
        QCOMPARE(pages.itemDelegate(), delegate);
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

    void appearanceChoices()
    {
        labelqt::core::AppPreferencesValues values;
        values.applicationStyle = style;
        PreferenceDialog dialog({}, labelqt::core::AppPreferences::fromValues(values), {});
        auto* styles = dialog.findChild<QComboBox*>("applicationStyle");
        QVERIFY(styles);
        QCOMPARE(styles->count(), 4);
        QCOMPARE(styles->currentData().value<ApplicationStyle>(), style);
        QCOMPARE(styles->itemData(0).value<ApplicationStyle>(), ApplicationStyle::System);
        QVERIFY(!dialog.hasUnsavedChanges());
    }
};

QTEST_MAIN(DesktopAppearanceTests)
#include "DesktopAppearanceTests.moc"
