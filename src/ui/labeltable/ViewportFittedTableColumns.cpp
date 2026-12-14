#include "ui/labeltable/ViewportFittedTableColumns.h"

#include <QAbstractItemModel>
#include <QEvent>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QTableView>
#include <QTimer>

#include <algorithm>
#include <numeric>
#include <utility>

namespace {
constexpr int narrowViewportMinimumWidth = 24;
}

ViewportFittedTableColumns::ViewportFittedTableColumns(QTableView* tableView, QVector<Column> columns, QObject* parent)
    : QObject(parent), m_tableView(tableView), m_specs(std::move(columns))
{
    if (m_tableView == nullptr || m_tableView->horizontalHeader() == nullptr || m_specs.isEmpty()) {
        return;
    }

    QHeaderView* header = m_tableView->horizontalHeader();
    header->setStretchLastSection(false);
    header->setSectionsMovable(false);
    refreshVisibleColumns();
    header->setMinimumSectionSize(narrowViewportMinimumWidth);
    m_tableView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tableView->installEventFilter(this);
    m_viewport = m_tableView->viewport();
    m_viewport->installEventFilter(this);
    connect(m_tableView, &QObject::destroyed, this, [this] {
        m_tableView = nullptr;
        m_viewport.clear();
        m_columnsChangedCallback = {};
    });
    attachModel(m_tableView->model());
    scheduleFitToViewport();
}

ViewportFittedTableColumns::~ViewportFittedTableColumns()
{
    if (m_tableView) {
        m_tableView->removeEventFilter(this);
        disconnect(m_tableView, nullptr, this, nullptr);
    }
    if (m_viewport)
        m_viewport->removeEventFilter(this);
    if (m_model)
        disconnect(m_model, nullptr, this, nullptr);
}

void ViewportFittedTableColumns::refreshVisibleColumns()
{
    auto* header = m_tableView->horizontalHeader();
    m_columns.clear();
    for (const auto& spec : m_specs) {
        if (!header->isSectionHidden(spec.logicalIndex))
            m_columns.append(spec);
    }
    header->setSectionResizeMode(QHeaderView::Interactive);
    if (!m_columns.isEmpty())
        header->setSectionResizeMode(m_columns.last().logicalIndex, QHeaderView::Fixed);
}

void ViewportFittedTableColumns::setColumnVisible(int logicalIndex, bool visible)
{
    const bool hidden = !visible;
    if (!m_tableView || m_tableView->isColumnHidden(logicalIndex) == hidden)
        return;

    {
        // Hiding a section emits a zero-width resize, not a user drag.
        const QSignalBlocker blocker(m_tableView->horizontalHeader());
        m_tableView->setColumnHidden(logicalIndex, hidden);
        refreshVisibleColumns();
    }
    fitToViewport();
}

QVector<int> ViewportFittedTableColumns::visibleWidths(QVector<int> previous) const
{
    if (m_tableView) {
        for (const auto& column : m_columns) {
            if (column.logicalIndex >= 0 && column.logicalIndex < previous.size())
                previous[column.logicalIndex] = m_tableView->columnWidth(column.logicalIndex);
        }
    }
    return previous;
}

void ViewportFittedTableColumns::fitToViewport()
{
    if (m_isBalancing || m_tableView == nullptr || m_tableView->horizontalHeader() == nullptr || m_columns.isEmpty()) {
        return;
    }

    const int viewportWidth = m_tableView->viewport()->width();
    if (viewportWidth <= 0) {
        return;
    }

    QHeaderView* header = m_tableView->horizontalHeader();
    QVector<int> widths;
    widths.reserve(m_columns.size());
    for (const Column& column : std::as_const(m_columns)) {
        widths.append(currentColumnWidth(column));
    }

    const int minimumTotal = minimumWidth();
    if (viewportWidth >= minimumTotal) {
        QVector<int> stretchIndexes;
        stretchIndexes.reserve(m_columns.size());
        for (int i = 0; i < m_columns.size(); ++i) {
            if (m_columns.at(i).stretch) {
                stretchIndexes.append(i);
            }
        }
        if (stretchIndexes.isEmpty()) {
            stretchIndexes.append(static_cast<int>(m_columns.size()) - 1);
        }

        int remainingWidth = viewportWidth;
        int remainingMinimum = minimumTotal;
        for (int i = 0; i < m_columns.size(); ++i) {
            if (stretchIndexes.contains(i)) {
                continue;
            }

            const int minimum = m_columns.at(i).minimumWidth;
            remainingMinimum -= minimum;
            widths[i] = std::clamp(widths.at(i), minimum, remainingWidth - remainingMinimum);
            remainingWidth -= widths.at(i);
        }

        // Reserve each remaining minimum before assigning the weighted share.
        int weight = std::accumulate(stretchIndexes.cbegin(), stretchIndexes.cend(), 0,
                                     [this](int total, int i) { return total + m_columns.at(i).defaultWidth; });
        for (const int i : std::as_const(stretchIndexes)) {
            const auto& column = m_columns.at(i);
            remainingMinimum -= column.minimumWidth;
            const int share = remainingWidth * column.defaultWidth / std::max(1, weight);
            widths[i] = std::clamp(share, column.minimumWidth, remainingWidth - remainingMinimum);
            remainingWidth -= widths.at(i);
            weight -= column.defaultWidth;
        }
    }
    else {
        int weight = defaultWidthSum();
        int remaining = viewportWidth;
        for (int i = 0; i < m_columns.size(); ++i) {
            const auto& column = m_columns.at(i);
            const int reserved = narrowViewportMinimumWidth * (static_cast<int>(m_columns.size()) - i - 1);
            const int share = remaining * column.defaultWidth / std::max(1, weight);
            widths[i] = std::clamp(share, narrowViewportMinimumWidth,
                                   std::max(narrowViewportMinimumWidth, remaining - reserved));
            remaining -= widths.at(i);
            weight -= column.defaultWidth;
        }
    }

    const QSignalBlocker blocker(header);
    m_isBalancing = true;
    for (int i = 0; i < m_columns.size(); ++i) {
        header->resizeSection(m_columns.at(i).logicalIndex, widths.at(i));
    }
    m_isBalancing = false;

    if (m_columnsChangedCallback) {
        m_columnsChangedCallback();
    }
}

void ViewportFittedTableColumns::rebalanceFromSectionResize(int logicalIndex, int oldSize, int newSize)
{
    const int configIndex = columnConfigIndex(logicalIndex);
    if (m_isBalancing || m_tableView == nullptr || m_tableView->horizontalHeader() == nullptr || configIndex < 0 ||
        configIndex >= m_columns.size() - 1 || oldSize == newSize) {
        return;
    }

    QHeaderView* header = m_tableView->horizontalHeader();
    const Column& currentColumn = m_columns.at(configIndex);
    const Column& neighborColumn = m_columns.at(configIndex + 1);
    const int neighborOldSize = header->sectionSize(neighborColumn.logicalIndex);

    const int combined = oldSize + neighborOldSize;
    // At narrow widths the fitted pair may already be below its normal minima.
    const int lower = std::min(oldSize, currentColumn.minimumWidth);
    const int upper = combined - std::min(neighborOldSize, neighborColumn.minimumWidth);
    const int currentSize = std::clamp(newSize, lower, upper);
    const int neighborSize = combined - currentSize;

    const QSignalBlocker blocker(header);
    m_isBalancing = true;
    header->resizeSection(currentColumn.logicalIndex, currentSize);
    header->resizeSection(neighborColumn.logicalIndex, neighborSize);
    m_isBalancing = false;

    if (m_columnsChangedCallback) {
        m_columnsChangedCallback();
    }
}

void ViewportFittedTableColumns::setColumnsChangedCallback(std::function<void()> callback)
{
    m_columnsChangedCallback = std::move(callback);
}

bool ViewportFittedTableColumns::eventFilter(QObject* watched, QEvent* event)
{
    if (m_tableView == nullptr) {
        return QObject::eventFilter(watched, event);
    }

    // QWidget sends events after QTableView/QAbstractScrollArea have already been destroyed.
    if (watched == m_tableView && event->type() == QEvent::Destroy) {
        m_tableView = nullptr;
        m_columnsChangedCallback = {};
        return false;
    }
    if ((watched == m_viewport && event->type() == QEvent::Resize) ||
        (watched == m_tableView && (event->type() == QEvent::Show || event->type() == QEvent::StyleChange ||
                                    event->type() == QEvent::LayoutRequest || event->type() == QEvent::FontChange ||
                                    event->type() == QEvent::PolishRequest))) {
        scheduleFitToViewport();
    }
    if (watched == m_tableView && (event->type() == QEvent::Show || event->type() == QEvent::StyleChange)) {
        QTimer::singleShot(50, this, &ViewportFittedTableColumns::scheduleFitToViewport);
    }
    return QObject::eventFilter(watched, event);
}

void ViewportFittedTableColumns::attachModel(QAbstractItemModel* model)
{
    if (m_model == model) {
        return;
    }

    if (m_model != nullptr) {
        m_model->disconnect(this);
    }
    m_model = model;
    if (m_model == nullptr) {
        return;
    }

    connect(m_model, &QAbstractItemModel::modelReset, this, &ViewportFittedTableColumns::scheduleFitToViewport);
    connect(m_model, &QAbstractItemModel::layoutChanged, this, &ViewportFittedTableColumns::scheduleFitToViewport);
    connect(m_model, &QAbstractItemModel::rowsInserted, this, &ViewportFittedTableColumns::scheduleFitToViewport);
    connect(m_model, &QAbstractItemModel::rowsRemoved, this, &ViewportFittedTableColumns::scheduleFitToViewport);
    connect(m_model, &QAbstractItemModel::columnsInserted, this, &ViewportFittedTableColumns::scheduleFitToViewport);
    connect(m_model, &QAbstractItemModel::columnsRemoved, this, &ViewportFittedTableColumns::scheduleFitToViewport);
}

void ViewportFittedTableColumns::scheduleFitToViewport()
{
    if (m_fitScheduled) {
        return;
    }

    m_fitScheduled = true;
    QTimer::singleShot(0, this, [this]() {
        m_fitScheduled = false;
        fitToViewport();
    });
}

int ViewportFittedTableColumns::columnConfigIndex(int logicalIndex) const
{
    for (int i = 0; i < m_columns.size(); ++i) {
        if (m_columns.at(i).logicalIndex == logicalIndex) {
            return i;
        }
    }
    return -1;
}

int ViewportFittedTableColumns::minimumWidth() const
{
    int width = 0;
    for (const auto& column : m_columns)
        width += column.minimumWidth;
    return width;
}

int ViewportFittedTableColumns::currentColumnWidth(const Column& column) const
{
    if (m_tableView == nullptr || m_tableView->horizontalHeader() == nullptr) {
        return column.defaultWidth;
    }

    const int width = m_tableView->horizontalHeader()->sectionSize(column.logicalIndex);
    return width <= 0 ? column.defaultWidth : width;
}

int ViewportFittedTableColumns::defaultWidthSum() const
{
    int width = 0;
    for (const Column& column : m_columns) {
        width += column.defaultWidth;
    }
    return width;
}
