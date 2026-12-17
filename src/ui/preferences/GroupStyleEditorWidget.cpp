#include "ui/preferences/GroupStyleEditorWidget.h"

#include "ui/preferences/PreferenceDialogWidgets.h"
#include "ui/widgets/WorkspaceTools.h"

#include <QAbstractItemView>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>

namespace {
using namespace labelqt::ui::PreferenceDialogWidgets;

constexpr int colorColumn = 0;
constexpr int diameterColumn = 1;
constexpr int fontColumn = 2;
constexpr int shapeColumn = 3;

} // namespace

GroupStyleEditorWidget::GroupStyleEditorWidget(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(4);
    m_table->setHorizontalHeaderLabels({tr("Color"), tr("Marker diameter"), tr("Font size"), tr("Marker style")});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(m_table, 1);

    auto* buttonLayout = new QHBoxLayout;
    auto* addStyleButton = new QPushButton(tr("Add group style"), this);
    auto* removeStyleButton = new QPushButton(tr("Remove selected styles"), this);
    buttonLayout->addWidget(addStyleButton);
    buttonLayout->addWidget(removeStyleButton);
    buttonLayout->addStretch();
    layout->addLayout(buttonLayout);

    connect(addStyleButton, &QPushButton::clicked, this, [this]() {
        addStyleRow();
        emit changed();
    });
    connect(removeStyleButton, &QPushButton::clicked, this, [this]() {
        removeSelectedRows();
        emit changed();
    });
}

void GroupStyleEditorWidget::setMarkerDefaults(double markerDiameter, double fontPointSize)
{
    m_defaultMarkerDiameter = markerDiameter;
    m_defaultFontPointSize = fontPointSize;
}

void GroupStyleEditorWidget::loadStyles(const QVector<labelqt::core::LabelGroupStyle>& styles)
{
    m_table->setRowCount(0);
    for (const labelqt::core::LabelGroupStyle& style : styles) {
        addStyleRow(style);
    }
}

QVector<labelqt::core::LabelGroupStyle> GroupStyleEditorWidget::styles() const
{
    QVector<labelqt::core::LabelGroupStyle> groupStyles;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        auto* colorButton = qobject_cast<QPushButton*>(m_table->cellWidget(row, colorColumn));
        auto* diameterSpinBox = qobject_cast<QDoubleSpinBox*>(m_table->cellWidget(row, diameterColumn));
        auto* fontSpinBox = qobject_cast<QDoubleSpinBox*>(m_table->cellWidget(row, fontColumn));
        auto* shapeComboBox = qobject_cast<QComboBox*>(m_table->cellWidget(row, shapeColumn));
        if (colorButton == nullptr || diameterSpinBox == nullptr || fontSpinBox == nullptr ||
            shapeComboBox == nullptr) {
            continue;
        }

        groupStyles.append({
            QColor(colorButton->property("color").toString()),
            diameterSpinBox->value(),
            fontSpinBox->value(),
            static_cast<labelqt::core::MarkerShape>(shapeComboBox->currentData().toInt()),
        });
    }
    return groupStyles;
}

void GroupStyleEditorWidget::addStyleRow()
{
    addStyleRow({QColor(QStringLiteral("#000000")), m_defaultMarkerDiameter, m_defaultFontPointSize,
                 labelqt::core::MarkerShape::Circle});
}

void GroupStyleEditorWidget::addStyleRow(const labelqt::core::LabelGroupStyle& style)
{
    const int row = m_table->rowCount();
    m_table->insertRow(row);
    m_table->setVerticalHeaderItem(row, new QTableWidgetItem(QString::number(row + 1)));

    const QColor color = style.groupColor.isValid() ? style.groupColor : QColor(QStringLiteral("#000000"));
    auto* colorButton = new QPushButton(color.name(), m_table);
    colorButton->setProperty("color", color.name());
    colorButton->setStyleSheet(QStringLiteral("QPushButton { color: %1; }").arg(color.name()));
    m_table->setCellWidget(row, colorColumn, colorButton);

    auto* diameterSpinBox = makePositiveDoubleSpinBox(style.markerDiameter, 1.0, 256.0);
    m_table->setCellWidget(row, diameterColumn, diameterSpinBox);

    auto* fontSpinBox = makePositiveDoubleSpinBox(style.fontPointSize, 0.1, 256.0);
    m_table->setCellWidget(row, fontColumn, fontSpinBox);

    auto* shapeComboBox = new QComboBox(m_table);
    using labelqt::core::MarkerShape;
    const auto addShape = [shapeComboBox](MarkerShape shape, const QString& name) {
        const auto color = shapeComboBox->palette().color(QPalette::Text);
        shapeComboBox->addItem(workspaceui::markerIcon(shape, color), name, static_cast<int>(shape));
    };
    addShape(MarkerShape::Circle, tr("Circle"));
    addShape(MarkerShape::Square, tr("Square"));
    addShape(MarkerShape::Diamond, tr("Diamond"));
    addShape(MarkerShape::Hexagon, tr("Hexagon"));
    addShape(MarkerShape::Shield, tr("Shield"));
    shapeComboBox->setCurrentIndex(shapeComboBox->findData(static_cast<int>(style.markerShape)));
    m_table->setCellWidget(row, shapeColumn, shapeComboBox);

    connect(colorButton, &QPushButton::clicked, this, [this, row]() { chooseColor(row); });
    connect(diameterSpinBox, &QDoubleSpinBox::valueChanged, this, &GroupStyleEditorWidget::changed);
    connect(fontSpinBox, &QDoubleSpinBox::valueChanged, this, &GroupStyleEditorWidget::changed);
    connect(shapeComboBox, &QComboBox::currentIndexChanged, this, &GroupStyleEditorWidget::changed);
}

void GroupStyleEditorWidget::removeSelectedRows()
{
    QList<int> rows;
    const QModelIndexList selectedRows = m_table->selectionModel()->selectedRows();
    rows.reserve(selectedRows.size());
    for (const QModelIndex& index : selectedRows) {
        rows.append(index.row());
    }
    std::sort(rows.begin(), rows.end(), std::greater<>());
    for (int row : rows) {
        m_table->removeRow(row);
    }
}

void GroupStyleEditorWidget::chooseColor(int row)
{
    auto* colorButton = qobject_cast<QPushButton*>(m_table->cellWidget(row, colorColumn));
    if (colorButton == nullptr) {
        return;
    }

    const QColor currentColor(colorButton->property("color").toString());
    const QColor color = QColorDialog::getColor(currentColor, this, tr("Choose group color"));
    if (!color.isValid()) {
        return;
    }

    colorButton->setProperty("color", color.name());
    colorButton->setText(color.name());
    colorButton->setStyleSheet(QStringLiteral("QPushButton { color: %1; }").arg(color.name()));
    emit changed();
}
